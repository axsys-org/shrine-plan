/**
 * Shrine Reactive Client Engine (`shrine-client.mjs`).
 *
 * Bridges Foil 1.0's declarative VDOM JSON (`ui/node`) into our React-equivalent
 * `vdom.mjs` reconciler, automatically managing:
 *   - Shared Web Worker pool (`wisp.wasm`)
 *   - Zero-boilerplate tab-local client slots (`ui-bind`, `ui-set`, `ui-fields`, `ui-clear`)
 *   - 0ms optimistic local WASM execution (`is_server: 0`)
 *   - Authoritative server commits (`POST /api/app/:id/act`)
 *   - Automatic rollback on server rejection (HTTP 400 -> restore canonical state + inline error)
 *   - Live multi-client SSE synchronization (`GET /api/app/:id/stream`)
 */

import { h, Fragment, useEffect, useRef, useState } from "./vdom.mjs";
import { parseActionSpec, parseSetSpec } from "./protocol.mjs";
import { escapeHtml, highlightCodeHtml } from "./highlight.mjs";

const TS_KW = new Set([
  "import", "from", "export", "function", "const", "let", "var", "return", "if", "else",
  "interface", "type", "async", "await", "try", "catch", "new", "true", "false", "null", "void",
]);

export function highlightTsHtml(source) {
  return String(source ?? "")
    .split("\n")
    .map((line) => {
      const cIdx = line.indexOf("//");
      const codePart = cIdx >= 0 ? line.slice(0, cIdx) : line;
      const commentPart = cIdx >= 0 ? line.slice(cIdx) : "";
      const re = /("(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*'|`(?:\\.|[^`\\])*`|<\/?[A-Za-z][A-Za-z0-9]*|\b\d+\b|\b[A-Za-z_][A-Za-z0-9_]*\b)/g;
      let out = "";
      let last = 0;
      for (const m of codePart.matchAll(re)) {
        out += escapeHtml(codePart.slice(last, m.index));
        const tok = m[0];
        if (tok.startsWith('"') || tok.startsWith("'") || tok.startsWith("`")) {
          out += `<span class="hl-string">${escapeHtml(tok)}</span>`;
        } else if (tok.startsWith("<")) {
          out += `<span class="hl-jsx">${escapeHtml(tok)}</span>`;
        } else if (/^\d+$/.test(tok)) {
          out += `<span class="hl-number">${escapeHtml(tok)}</span>`;
        } else if (TS_KW.has(tok)) {
          out += `<span class="hl-kw">${escapeHtml(tok)}</span>`;
        } else if (/^[A-Z]/.test(tok)) {
          out += `<span class="hl-type">${escapeHtml(tok)}</span>`;
        } else {
          out += escapeHtml(tok);
        }
        last = m.index + tok.length;
      }
      out += escapeHtml(codePart.slice(last));
      if (commentPart) out += `<span class="hl-comment">${escapeHtml(commentPart)}</span>`;
      return out || "&#8203;";
    })
    .join("\n");
}

// ── Shared WASM Worker Bridge ──────────────────────────────────────────

class WasmRuntime {
  constructor() {
    this.worker = null;
    this.readyPromise = null;
    this.reqId = 0;
    this.pending = new Map();
    this.bootInfo = null;
  }

  ensureBoot() {
    if (this.readyPromise) return this.readyPromise;
    this.worker = new Worker("./shrine-worker.mjs", { type: "module" });
    this.readyPromise = new Promise((resolve, reject) => {
      this.worker.onmessage = (ev) => {
        const msg = ev.data;
        if (!msg) return;
        if (msg.type === "ready") {
          this.bootInfo = msg;
          resolve(msg);
          return;
        }
        if (msg.type === "boot-error") {
          reject(new Error(msg.error));
          return;
        }
        if (msg.type === "result") {
          const entry = this.pending.get(msg.id);
          if (entry) {
            this.pending.delete(msg.id);
            entry.resolve({ ok: msg.ok, elapsedMs: msg.elapsedMs, data: msg.data });
          }
        }
      };
      this.worker.onerror = (e) => reject(new Error(e.message || "Worker error"));
      this.worker.postMessage({ type: "boot" });
    });
    return this.readyPromise;
  }

  async render(payload) {
    await this.ensureBoot();
    const id = ++this.reqId;
    return new Promise((resolve) => {
      this.pending.set(id, { resolve });
      this.worker.postMessage({ type: "render", id, payload });
    });
  }
}

export const wasmRuntime = new WasmRuntime();

// ── Foil VDOM JSON -> vdom.mjs VNode Translator ────────────────────────

function parseSelector(sel) {
  const s = String(sel || "div");
  const parts = s.match(/([.#]?[^.#]+)/g) || ["div"];
  let tag = "div";
  let id = "";
  const classes = [];
  for (let i = 0; i < parts.length; i++) {
    const p = parts[i];
    if (p.startsWith("#")) id = p.slice(1);
    else if (p.startsWith(".")) classes.push(p.slice(1));
    else if (i === 0) tag = p;
  }
  return { tag, id, className: classes.join(" ") };
}

export function foilNodeToVNode(node, ctx) {
  if (!node) return null;
  if (node.t === "txt") return node.s;
  if (node.t === "frag") {
    return h(Fragment, null, ...(node.k || []).map((c) => foilNodeToVNode(c, ctx)));
  }
  if (node.t !== "el") return null;

  const { tag, id, className } = parseSelector(node.s);
  const props = {};
  if (id) props.id = id;
  if (className) props.className = className;

  const rawProps = Object.fromEntries(node.p || []);
  const getDir = (camel, kebab) => (camel in rawProps ? rawProps[camel] : rawProps[kebab]);
  const hasDir = (camel, kebab) => camel in rawProps || kebab in rawProps;

  // Embedded host portal (e.g. live WASM client panes or code editor overlays)
  if ("portal" in rawProps && ctx.portals && ctx.portals[rawProps.portal]) {
    return ctx.portals[rawProps.portal]({ id, className, rawProps });
  }

  // Pass standard HTML/SVG attributes + key
  const DIRECTIVES = new Set([
    "on-click", "onClick", "on-change", "onChange", "on-submit", "onSubmit", "on-input", "onInput",
    "ui-bind", "uiBind", "ui-seed", "uiSeed", "ui-set", "uiSet",
    "ui-fields", "uiFields", "ui-clear", "uiClear",
    "portal", "hl",
  ]);
  for (const [k, v] of Object.entries(rawProps)) {
    if (DIRECTIVES.has(k)) continue;
    if (k === "key") {
      props.key = v;
    } else if (k === "disabled" || k === "checked") {
      props[k] = v === "1" || v === "true";
    } else {
      props[k] = v;
    }
  }

  // Declarative syntax-highlighted <pre hl="foil"|"ts">
  if ("hl" in rawProps) {
    const rawText = (node.k || [])
      .map((c) => (c && c.t === "txt" ? c.s : ""))
      .join("");
    const html =
      rawProps.hl === "foil"
        ? highlightCodeHtml(rawText, { mode: "foil" })
        : rawProps.hl === "ts"
          ? highlightTsHtml(rawText)
          : escapeHtml(rawText);
    props.dangerouslySetInnerHTML = { __html: html };
    return h(tag, props);
  }

  // Zero-boilerplate client-bound input/textarea/search
  if (hasDir("uiBind", "ui-bind")) {
    const slot = getDir("uiBind", "ui-bind");
    if (hasDir("uiSeed", "ui-seed")) {
      ctx.registerSeed?.(slot, getDir("uiSeed", "ui-seed"));
    }
    props.value = ctx.getSlot(slot, rawProps.value ?? "");
    props.onInput = (e) => {
      ctx.setSlot(slot, e.target.value);
    };
  }

  // Continuous controls dispatch the live value, including keyboard steps.
  if (hasDir("onInput", "on-input")) {
    const { op } = parseActionSpec(getDir("onInput", "on-input"));
    // An earlier acknowledgement must not pull a moving thumb backwards.
    props.value = ctx.pendingValue?.(op) ?? props.value;
    const bind = props.onInput;
    props.onInput = (e) => {
      bind?.(e);
      ctx.dispatch(op, e.target.value, []);
    };
  }

  // Click handler: compose local uiSet and/or shared authoritative onClick
  const hasUiSetClick = hasDir("uiSet", "ui-set") && !hasDir("onSubmit", "on-submit");
  const hasOnClick = hasDir("onClick", "on-click");
  if (hasUiSetClick || hasOnClick) {
    const pairs = hasUiSetClick ? parseSetSpec(getDir("uiSet", "ui-set")) : null;
    const spec = hasOnClick ? parseActionSpec(getDir("onClick", "on-click")) : null;
    props.onClick = (e) => {
      e.preventDefault();
      if (pairs) ctx.setSlots(pairs);
      if (spec) ctx.dispatch(spec.op, spec.arg, []);
    };
  }

  // Shared authoritative action on checkbox change
  if (hasDir("onChange", "on-change")) {
    const spec = parseActionSpec(getDir("onChange", "on-change"));
    props.onChange = () => {
      ctx.dispatch(spec.op, spec.arg, []);
    };
  }

  // Form collecting named client slots -> shared authoritative action
  if (hasDir("onSubmit", "on-submit")) {
    const spec = parseActionSpec(getDir("onSubmit", "on-submit"));
    const fields = (getDir("uiFields", "ui-fields") || "")
      .split(",")
      .map((s) => s.trim())
      .filter(Boolean);
    const clearSpec = (getDir("uiClear", "ui-clear") || "").trim();
    const afterSetRaw = getDir("uiSet", "ui-set");
    const afterSet = afterSetRaw ? parseSetSpec(afterSetRaw) : null;

    props.onSubmit = (e) => {
      e.preventDefault();
      const args = fields.map((slot) => ctx.readFieldValue(slot));
      const postLocal = [];
      if (clearSpec === "1" || clearSpec === "true") {
        for (const f of fields) postLocal.push([f, ""]);
      } else if (clearSpec && clearSpec !== "0" && clearSpec !== "false") {
        for (const f of clearSpec.split(",").map((s) => s.trim()).filter(Boolean)) {
          postLocal.push([f, ""]);
        }
      }
      if (afterSet) postLocal.push(...afterSet);
      ctx.dispatch(spec.op, spec.arg, args, postLocal);
    };
  }

  const kids = (node.k || []).map((c) => foilNodeToVNode(c, ctx));
  return h(tag, props, ...kids);
}

// ── Live Reactive Shrine App Component ─────────────────────────────────

export function ShrineAppPane({ appId, clientLabel = "Client A", delayMs = 0, onLog, apiRef }) {
  const [vdom, setVdom] = useState(null);
  const [meta, setMeta] = useState({ version: 0, pending: 0, wasmMs: 0, connected: false, error: "" });

  const stateRef = useRef({
    serverVersion: 0,
    serverActions: [],
    optimistic: [], // [{ id, action }]
    slots: {},
    seeds: {},
    err: "",
    renderSeq: 0,
    unmounted: false,
  });

  const delayRef = useRef(delayMs);
  delayRef.current = delayMs;
  const logRef = useRef(onLog);
  logRef.current = onLog;

  function log(kind, text) {
    logRef.current?.({
      ts: new Date().toLocaleTimeString([], { hour12: false, hour: "2-digit", minute: "2-digit", second: "2-digit" }),
      client: clientLabel,
      appId,
      kind,
      text,
    });
  }

  async function rerenderWasm(reason = "local") {
    const st = stateRef.current;
    const seq = ++st.renderSeq;
    const allActions = [...st.serverActions, ...st.optimistic.map((o) => o.action)];
    const res = await wasmRuntime.render({
      appId,
      mode: "render",
      pending: st.optimistic.length > 0,
      err: st.err,
      slots: st.slots,
      actions: allActions,
    });
    if (st.unmounted || seq !== st.renderSeq) return res;
    if (res.ok && res.data?.vdom) {
      setVdom(res.data.vdom);
      setMeta((m) => ({
        ...m,
        version: st.serverVersion,
        pending: st.optimistic.length,
        wasmMs: res.elapsedMs,
        error: res.data.err || st.err,
      }));
      if (reason !== "typing") {
        log("wasm", `wisp.wasm rendered ${appId} (${reason}) in ${res.elapsedMs}ms`);
      }
    } else {
      setMeta((m) => ({ ...m, error: res.data?.error || "WASM render failed" }));
    }
    return res;
  }

  function restorePostLocalSlots(st, postLocalSlots, prevSlots) {
    for (const [k, appliedVal] of postLocalSlots) {
      if (st.slots[k] === appliedVal) {
        if (k in prevSlots) st.slots[k] = prevSlots[k];
        else delete st.slots[k];
      }
    }
  }

  async function dispatch(op, arg = "", args = [], postLocalSlots = []) {
    const st = stateRef.current;
    const prevSlots = { ...st.slots };
    const tempId = `${Date.now()}-${Math.random().toString(36).slice(2, 7)}`;
    const optAction = {
      now: Math.floor(Date.now() / 1000),
      is_server: 0,
      op,
      arg: String(arg ?? ""),
      args: (args || []).map(String),
    };

    // 1. Apply local UI transitions & optimistic action at 0ms in wisp.wasm!
    st.err = "";
    for (const [k, v] of postLocalSlots) st.slots[k] = v;
    st.optimistic = [...st.optimistic, { id: tempId, action: optAction }];
    log("optimistic", `0ms optimistic "${op}"${arg ? ` (${arg})` : ""} — running Foil in wisp.wasm`);
    const optRes = await rerenderWasm(`optimistic:${op}`);

    // If even client-side Foil validation rejected it (e.g. empty input), don't bother server
    if (optRes?.data?.err) {
      st.optimistic = st.optimistic.filter((o) => o.id !== tempId);
      restorePostLocalSlots(st, postLocalSlots, prevSlots);
      st.err = optRes.data.err;
      log("client-reject", `Client Foil guard rejected "${op}": ${optRes.data.err}`);
      await rerenderWasm("client-guard");
      return;
    }

    // 2. Send authoritative action to native Wisp server
    try {
      const resp = await fetch(`/api/app/${encodeURIComponent(appId)}/act`, {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({
          op,
          arg: String(arg ?? ""),
          args: (args || []).map(String),
          clientReqId: tempId,
          delayMs: delayRef.current,
        }),
      });
      const data = await resp.json();
      if (st.unmounted) return;

      st.optimistic = st.optimistic.filter((o) => o.id !== tempId);

      if (!resp.ok || !data.ok) {
        // AUTOMATIC ROLLBACK! Restore canonical server state, draft slots & surface server error!
        st.serverVersion = data.version ?? st.serverVersion;
        if (Array.isArray(data.actions)) st.serverActions = data.actions;
        restorePostLocalSlots(st, postLocalSlots, prevSlots);
        st.err = data.error || "Server rejected action";
        log("rollback", `SERVER REJECTED "${op}" (${data.serverMs ?? 0}ms) → rolled back automatically: "${st.err}"`);
        await rerenderWasm("rollback");
        return;
      }

      if (data.version >= st.serverVersion) {
        st.serverVersion = data.version;
        st.serverActions = data.actions;
      }
      st.err = "";
      log("commit", `Server committed "${op}" → v${data.version} (native wisp ${data.serverMs}ms)`);
      await rerenderWasm(`commit:v${data.version}`);
    } catch (err) {
      if (st.unmounted) return;
      st.optimistic = st.optimistic.filter((o) => o.id !== tempId);
      restorePostLocalSlots(st, postLocalSlots, prevSlots);
      st.err = `Network error: ${err.message}`;
      log("rollback", `Network failure → rolled back "${op}"`);
      await rerenderWasm("net-err");
    }
  }

  // Expose imperative handle for Studio demo buttons (e.g. rollback test)
  useEffect(() => {
    if (apiRef) {
      apiRef.current = { dispatch, rerenderWasm };
    }
    return () => {
      if (apiRef) apiRef.current = null;
    };
  });

  // Subscribe to SSE live sync stream whenever appId changes
  useEffect(() => {
    const st = stateRef.current;
    st.unmounted = false;
    st.serverVersion = 0;
    st.serverActions = [];
    st.optimistic = [];
    st.slots = {};
    st.seeds = {};
    st.err = "";
    setVdom(null);

    let es = null;
    let cancelled = false;

    async function connect() {
      await wasmRuntime.ensureBoot();
      if (cancelled) return;
      es = new EventSource(`/api/app/${encodeURIComponent(appId)}/stream`);
      es.addEventListener("sync", (ev) => {
        if (cancelled) return;
        const msg = JSON.parse(ev.data);
        if (msg.clientReqId) {
          st.optimistic = st.optimistic.filter((o) => o.id !== msg.clientReqId);
        }
        if (msg.version >= st.serverVersion || msg.reset || msg.init) {
          const changed = msg.version !== st.serverVersion || msg.init || msg.reset;
          st.serverVersion = msg.version;
          st.serverActions = msg.actions || [];
          if (msg.reset) {
            st.optimistic = [];
            st.err = "";
          }
          setMeta((m) => ({ ...m, connected: true, version: msg.version }));
          if (changed) {
            const label = msg.init ? `SSE connected (v${msg.version})` : msg.reset ? `SSE reset (v${msg.version})` : `SSE sync v${msg.version} (${msg.lastOp || "update"})`;
            log("sse", label);
            rerenderWasm(msg.init ? "init" : "sse-sync");
          }
        }
      });
      es.onerror = () => {
        if (!cancelled) setMeta((m) => ({ ...m, connected: false }));
      };
    }

    connect().catch((err) => {
      if (!cancelled) setMeta((m) => ({ ...m, error: err.message }));
    });

    return () => {
      cancelled = true;
      st.unmounted = true;
      if (es) es.close();
    };
  }, [appId]);

  const ctx = {
    registerSeed(slot, val) {
      stateRef.current.seeds[slot] = val;
    },
    getSlot(slot, fallback) {
      const st = stateRef.current;
      return slot in st.slots ? st.slots[slot] : fallback;
    },
    readFieldValue(slot) {
      const st = stateRef.current;
      if (slot in st.slots) return st.slots[slot];
      if (slot in st.seeds) return st.seeds[slot];
      return "";
    },
    setSlot(slot, val) {
      const st = stateRef.current;
      st.slots[slot] = val;
      if (st.err) st.err = "";
      rerenderWasm("typing");
    },
    setSlots(pairs) {
      const st = stateRef.current;
      for (const [k, v] of pairs) st.slots[k] = v;
      if (st.err) st.err = "";
      rerenderWasm("local-ui");
    },
    dispatch,
  };

  return h(
    "div",
    { className: "client-pane", "data-client": clientLabel },
    h(
      "div",
      { className: "client-pane-bar" },
      h("span", { className: "client-pane-name" }, clientLabel),
      h(
        "div",
        { className: "client-pane-pills" },
        h(
          "span",
          { className: meta.connected ? "pill pill-ok" : "pill pill-warn" },
          meta.connected ? `SSE live · v${meta.version}` : "Connecting…",
        ),
        meta.pending > 0
          ? h("span", { className: "pill pill-opt" }, `Optimistic (${meta.pending} in flight)`)
          : null,
        h("span", { className: "pill pill-dim" }, `WASM ${meta.wasmMs}ms`),
      ),
    ),
    vdom
      ? foilNodeToVNode(vdom, ctx)
      : h("div", { className: "app-card loading-card" }, "Booting wisp.wasm & syncing state…"),
  );
}
