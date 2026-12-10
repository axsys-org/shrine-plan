/**
 * Foil Tutorial Live Notebook — Declarative React-Equivalent Application.
 *
 * Built on vdom.mjs (Virtual DOM, Hooks, Context, Memo, Keyed Reconciliation, SVG)
 * and highlight.mjs (Foil 1.0 + Rex syntax highlighter), backed by wisp.wasm in a
 * dedicated Web Worker.
 */

import {
  h,
  Fragment,
  memo,
  render,
  createContext,
  useContext,
  useState,
  useEffect,
  useMemo,
  useRef,
  useCallback,
} from "./vdom.mjs";
import { highlightCodeHtml } from "./highlight.mjs";
import { CodeEditor } from "./editor.mjs";
import { MarkdownBlock } from "./markdown.mjs";
import { ValueVisualizer, RexTreeNode, RexCompareView, rexShorthand } from "./renderers.mjs";
import { parseActionSpec, parseSetSpec } from "./protocol.mjs";

// ── Foil UI VDOM Bridge (for notebook_ui.foil ~| pug_html shell) ────────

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

function foilNodeToVNode(node, ctx) {
  if (!node) return null;
  if (node.t === "txt") return node.s;
  if (node.t === "frag") return h(Fragment, null, ...(node.k || []).map((c) => foilNodeToVNode(c, ctx)));
  if (node.t !== "el") return null;

  const { tag, id, className } = parseSelector(node.s);
  const rawProps = Object.fromEntries(node.p || []);
  if ("portal" in rawProps && ctx.portals?.[rawProps.portal]) {
    return ctx.portals[rawProps.portal]({ id, className, rawProps });
  }
  const props = {};
  if (id) props.id = id;
  if (className) props.className = className;

  const DIRECTIVES = new Set(["onClick", "on-click", "uiSet", "ui-set", "portal"]);
  for (const [k, v] of Object.entries(rawProps)) {
    if (DIRECTIVES.has(k)) continue;
    if (k === "key") props.key = v;
    else if (k === "disabled" || k === "checked") props[k] = v === "1" || v === "true";
    else props[k] = v;
  }
  const uiSet = rawProps.uiSet ?? rawProps["ui-set"];
  if (uiSet) {
    const pairs = parseSetSpec(uiSet);
    props.onClick = (e) => {
      if (tag !== "a") e.preventDefault();
      ctx.setSlots(pairs);
    };
  }
  const onClick = rawProps.onClick ?? rawProps["on-click"];
  if (onClick) {
    const spec = parseActionSpec(onClick);
    props.onClick = (e) => {
      e.preventDefault();
      ctx.dispatch(spec.op, spec.arg);
    };
  }
  return h(tag, props, ...(node.k || []).map((c) => foilNodeToVNode(c, ctx)));
}

const uiWorker = new Worker("./notebook-ui-worker.mjs", { type: "module" });
let uiReqId = 0;
const uiPending = new Map();
const uiReadyPromise = new Promise((resolve, reject) => {
  uiWorker.onmessage = (ev) => {
    const msg = ev.data;
    if (!msg) return;
    if (msg.type === "ready") resolve(msg);
    else if (msg.type === "boot-error") reject(new Error(msg.error));
    else if (msg.type === "result") {
      const p = uiPending.get(msg.id);
      if (p) {
        uiPending.delete(msg.id);
        p(msg);
      }
    }
  };
  uiWorker.postMessage({ type: "boot" });
});

async function renderNotebookUi(payload) {
  await uiReadyPromise;
  const id = ++uiReqId;
  return new Promise((resolve) => {
    uiPending.set(id, resolve);
    uiWorker.postMessage({ type: "render", id, payload });
  });
}

// ── Hybrid Cell Compiler Bridge (Native /api/nb fast path + wisp.wasm) ──

function createWorkerBridge(onEvent) {
  let useNative = false;
  let wasmWorker = null;
  const pendingCalls = new Map();
  let reqSeq = 1;

  function bootWasm() {
    wasmWorker = new Worker("./notebook-worker.mjs", { type: "module" });
    wasmWorker.onmessage = (event) => {
      const msg = event.data;
      if (!msg) return;
      if (msg.type === "result") {
        const resolve = pendingCalls.get(msg.id);
        if (resolve) {
          pendingCalls.delete(msg.id);
          resolve(msg);
        }
        onEvent(msg);
      } else {
        onEvent(msg);
      }
    };
    wasmWorker.postMessage({ type: "boot" });
  }

  fetch("/api/nb/status")
    .then((r) => (r.ok ? r.json() : null))
    .then((info) => {
      if (info && info.native) {
        useNative = true;
        onEvent({ type: "ready", backend: "Native Wisp", pinCount: 4719, bootMs: 0 });
      } else {
        bootWasm();
      }
    })
    .catch(() => bootWasm());

  return async (payload) => {
    const id = reqSeq++;
    onEvent({ type: "dispatch-start" });
    if (useNative) {
      try {
        const resp = await fetch("/api/nb", {
          method: "POST",
          headers: { "Content-Type": "application/json" },
          body: JSON.stringify(payload),
        });
        const msg = await resp.json();
        onEvent({ type: "result", id, ...msg });
        return msg;
      } catch (err) {
        const msg = { ok: false, elapsedMs: 0, data: { ok: false, error: String(err), diags: [] } };
        onEvent({ type: "result", id, ...msg });
        return msg;
      }
    }
    return new Promise((resolve) => {
      pendingCalls.set(id, resolve);
      wasmWorker.postMessage({ ...payload, id });
    });
  };
}

// ── Context ─────────────────────────────────────────────────────────────

const NotebookCtx = createContext(null);

function loadSaved(key, fallback) {
  try {
    const v = localStorage.getItem(key);
    return v !== null ? v : fallback;
  } catch {
    return fallback;
  }
}

function saveValue(key, val, orig) {
  try {
    if (val === orig) localStorage.removeItem(key);
    else localStorage.setItem(key, val);
  } catch {
    // ignore storage quota errors
  }
}

function jumpToLine(textarea, lineNum) {
  if (!textarea) return;
  const lines = textarea.value.split("\n");
  const idx = Math.max(0, Math.min(lines.length - 1, lineNum - 1));
  let offset = 0;
  for (let i = 0; i < idx; i++) offset += lines[i].length + 1;
  textarea.focus();
  textarea.setSelectionRange(offset, offset + lines[idx].length);
}

// ── Foil Cell Component ─────────────────────────────────────────────────

const FoilCell = memo(function FoilCell({ block }) {
  const ctx = useContext(NotebookCtx);
  const taRef = useRef(null);
  const storageCodeKey = `foil-nb-code:${block.id}`;
  const storageExprKey = `foil-nb-expr:${block.id}`;

  const [code, setCode] = useState(() => loadSaved(storageCodeKey, block.code));
  const [expr, setExpr] = useState(() => loadSaved(storageExprKey, block.defaultExpr || ""));
  const [showPreamble, setShowPreamble] = useState(false);
  const [running, setRunning] = useState(false);
  const [result, setResult] = useState(null);
  const [outputTab, setOutputTab] = useState("formatted"); // "formatted" | "json"
  const [copied, setCopied] = useState(false);

  const isModified = code !== block.code || expr !== (block.defaultExpr || "");
  const preambleLines = useMemo(
    () => (block.preamble ? block.preamble.split("\n").length - 1 : 0),
    [block.preamble],
  );
  const preambleHtml = useMemo(
    () => (block.preamble ? highlightCodeHtml(block.preamble.trimEnd(), { mode: "foil" }) : ""),
    [block.preamble],
  );

  const modName = `nb_${block.id.replace(/[^a-z0-9]/gi, "_")}`;

  const handleCodeChange = useCallback(
    (next) => {
      setCode(next);
      saveValue(storageCodeKey, next, block.code);
    },
    [storageCodeKey, block.code],
  );

  const handleExprChange = useCallback(
    (next) => {
      setExpr(next);
      saveValue(storageExprKey, next, block.defaultExpr || "");
    },
    [storageExprKey, block.defaultExpr],
  );

  // Keep latest code/expr in refs so Run All always executes current edits
  const latestRef = useRef({ code, expr });
  latestRef.current = { code, expr };

  const runCell = useCallback(
    async (overrideExpr = null) => {
      const curCode = latestRef.current.code;
      const curExpr = overrideExpr !== null ? overrideExpr : latestRef.current.expr;
      if (overrideExpr !== null) handleExprChange(overrideExpr);

      setRunning(true);
      const res = await ctx.callWorker({
        type: "run-foil",
        modName,
        source: (block.preamble || "") + curCode + "\n",
        expr: curExpr.trim(),
      });
      setRunning(false);
      setResult(res);

      const data = res.data || {};
      const evalOk = !data.eval || data.eval.ok;
      const dtOk = !data.doctest || data.doctest.failed === 0;
      const testsOk = !data.tests || data.tests.checks.every((c) => c.pass);
      const passed = Boolean(data.ok && evalOk && dtOk && testsOk);
      if (!block.isScratchpad) {
        ctx.reportCellState(block.id, passed ? "pass" : "error");
      }
      return passed;
    },
    [ctx, modName, block.preamble, block.id, block.isScratchpad, handleExprChange],
  );

  useEffect(() => {
    if (!block.isScratchpad) {
      return ctx.registerRunner(block.id, () => runCell());
    }
  }, [ctx, block.id, block.isScratchpad, runCell]);

  const handleReset = () => {
    handleCodeChange(block.code);
    handleExprChange(block.defaultExpr || "");
    setResult(null);
    if (!block.isScratchpad) ctx.reportCellState(block.id, "idle");
  };

  const handleCopy = () => {
    navigator.clipboard?.writeText(code).then(() => {
      setCopied(true);
      setTimeout(() => setCopied(false), 1200);
    });
  };

  // Compute state & error lines
  const data = result?.data || null;
  let cellState = "idle";
  if (running) cellState = "running";
  else if (data) {
    const evalOk = !data.eval || data.eval.ok;
    const dtOk = !data.doctest || data.doctest.failed === 0;
    const testsOk = !data.tests || data.tests.checks.every((c) => c.pass);
    cellState = data.ok && evalOk && dtOk && testsOk ? "pass" : "error";
  }

  const errorLines = useMemo(() => {
    if (!data || data.ok || !Array.isArray(data.diags)) return null;
    const s = new Set();
    for (const d of data.diags) {
      if (d.line > preambleLines) s.add(d.line - preambleLines);
    }
    return s.size > 0 ? s : null;
  }, [data, preambleLines]);

  const elapsedSec = result ? `${(result.elapsedMs / 1000).toFixed(2)}s` : "";
  const badgeText = running
    ? "compiling…"
    : cellState === "pass"
      ? `pass · ${elapsedSec}`
      : cellState === "error"
        ? `error · ${elapsedSec}`
        : "ready";

  return h(
    "section",
    { className: "cell foil-cell", id: `cell-${block.id}`, "data-state": cellState },
    // Header
    h(
      "div",
      { className: "cell-header" },
      h(
        "div",
        { className: "cell-meta" },
        h("span", { className: "cell-kind" }, "Foil"),
        h("span", { className: "cell-title" }, block.title),
        isModified ? h("span", { className: "mod-dot", title: "Edited (saved in browser)" }, "edited") : null,
        block.preamble
          ? h(
              "button",
              {
                type: "button",
                className: `preamble-toggle ${showPreamble ? "active" : ""}`,
                onClick: () => setShowPreamble((v) => !v),
                title: "Toggle hidden module preamble",
              },
              showPreamble ? `▾ ${block.preambleLabel}` : `▸ ${block.preambleLabel}`,
            )
          : h("span", { className: "preamble-static" }, block.preambleLabel),
      ),
      h(
        "div",
        { className: "cell-actions" },
        h("span", { className: "cell-badge", "data-state": cellState }, badgeText),
        h(
          "button",
          { type: "button", className: "btn btn-sm", onClick: handleCopy, title: "Copy Foil code" },
          copied ? "Copied" : "Copy",
        ),
        isModified || result
          ? h(
              "button",
              { type: "button", className: "btn btn-sm", onClick: handleReset, title: "Reset to tutorial source" },
              "Reset",
            )
          : null,
        h(
          "button",
          {
            type: "button",
            className: "btn btn-sm btn-primary run-btn",
            disabled: running || !ctx.runtime.ready,
            onClick: () => runCell(),
            title: "Compile & run cell (Shift+Enter)",
          },
          running ? "Running…" : "▶ Run",
        ),
      ),
    ),

    // Expandable syntax-highlighted preamble
    showPreamble && block.preamble
      ? h("pre", {
          className: "preamble-box open hl-pre",
          dangerouslySetInnerHTML: { __html: preambleHtml },
        })
      : null,

    // Live syntax-highlighted code editor
    h(CodeEditor, {
      value: code,
      onChange: handleCodeChange,
      onRun: () => runCell(),
      mode: "foil",
      errorLines,
      textareaRef: taRef,
    }),

    // Interactive expression bar + quick-try chips
    h(
      "div",
      { className: "eval-bar" },
      h("span", { className: "eval-prompt" }, "❯"),
      h("input", {
        type: "text",
        className: "eval-input",
        value: expr,
        placeholder: "Optional Foil expression to evaluate (Enter to run)…",
        spellCheck: false,
        onInput: (e) => handleExprChange(e.target.value),
        onKeyDown: (e) => {
          if (e.key === "Enter") {
            e.preventDefault();
            if (!running && ctx.runtime.ready) runCell();
          }
        },
      }),
    ),

    block.quickExprs && block.quickExprs.length > 0
      ? h(
          "div",
          { className: "quick-expr-row" },
          h("span", { className: "quick-label" }, "Try:"),
          ...block.quickExprs.map((q, idx) =>
            h(
              "button",
              {
                key: String(idx),
                type: "button",
                className: `preset-btn ${expr.trim() === q.expr.trim() ? "active" : ""}`,
                disabled: running || !ctx.runtime.ready,
                onClick: () => runCell(q.expr),
              },
              q.label,
            ),
          ),
        )
      : null,

    block.hint ? h("div", { className: "cell-hint" }, block.hint) : null,

    // Structured output drawer
    result
      ? h(
          "div",
          { className: "cell-output visible" },
          h(
            "div",
            { className: "output-toolbar" },
            h("span", { className: "out-section-label", style: { marginBottom: 0 } }, `Output · ${elapsedSec}`),
            h(
              "div",
              { className: "mini-tabs" },
              h(
                "button",
                {
                  type: "button",
                  className: `mini-tab ${outputTab === "formatted" ? "active" : ""}`,
                  onClick: () => setOutputTab("formatted"),
                },
                "Formatted",
              ),
              h(
                "button",
                {
                  type: "button",
                  className: `mini-tab ${outputTab === "json" ? "active" : ""}`,
                  onClick: () => setOutputTab("json"),
                },
                "Raw JSON",
              ),
            ),
          ),
          outputTab === "json"
            ? h("pre", { className: "json-dump" }, JSON.stringify(data, null, 2))
            : h(FoilOutputBody, {
                data,
                preambleLines,
                onJumpLine: (ln) => jumpToLine(taRef.current, ln),
              }),
        )
      : null,
  );
});

function FoilOutputBody({ data, preambleLines, onJumpLine }) {
  if (!data) return null;

  if (!data.ok) {
    const diags = Array.isArray(data.diags) ? data.diags : [];
    return h(
      "div",
      { className: "diag-box" },
      diags.length > 0
        ? h(
            Fragment,
            null,
            h("strong", null, "Compilation error"),
            ...diags.map((d, idx) => {
              const adjLine = d.line > preambleLines ? d.line - preambleLines : d.line;
              return h(
                "div",
                { className: "diag-item", key: String(idx) },
                adjLine > 0
                  ? h(
                      Fragment,
                      null,
                      h(
                        "span",
                        { className: "diag-loc", onClick: () => onJumpLine(adjLine) },
                        `line ${adjLine}:${d.col}`,
                      ),
                      ` — ${d.msg}`,
                    )
                  : d.msg,
              );
            }),
          )
        : data.error || "Unknown compilation error",
    );
  }

  const sections = [];

  if (data.eval) {
    sections.push(
      h(
        "div",
        { key: "eval" },
        h("div", { className: "out-section-label" }, "Evaluated Expression"),
        data.eval.ok
          ? h(ValueVisualizer, { value: data.eval.value, rawType: data.eval.type })
          : h("div", { className: "diag-box" }, data.eval.error || "Evaluation error"),
      ),
    );
  }

  if (data.doctest && Array.isArray(data.doctest.cases) && data.doctest.cases.length > 0) {
    sections.push(
      h(
        "div",
        { key: "doctest" },
        h(
          "div",
          { className: "out-section-label" },
          `Doctests (${data.doctest.passed}/${data.doctest.cases.length} passed)`,
        ),
        h(
          "div",
          { className: "doctest-list" },
          ...data.doctest.cases.map((c, idx) => {
            const pass = c.status === "pass";
            const detail = pass ? `= ${c.got}` : `want ${c.want}, got ${c.got}`;
            return h(
              "div",
              { className: `doctest-item ${pass ? "pass" : "fail"}`, key: String(idx) },
              h("span", null, `${pass ? "✓" : "✗"} ${c.expr}`),
              h("span", null, detail),
            );
          }),
        ),
      ),
    );
  }

  if (data.tests && Array.isArray(data.tests.checks) && data.tests.checks.length > 0) {
    const checks = data.tests.checks;
    const passedCount = checks.filter((c) => c.pass).length;
    sections.push(
      h(
        "div",
        { key: "tests" },
        h("div", { className: "out-section-label" }, `Test Suite (${passedCount}/${checks.length} passed)`),
        h(
          "div",
          { className: "table-wrap", style: { margin: 0 } },
          h(
            "table",
            { className: "tests-table" },
            h(
              "thead",
              null,
              h(
                "tr",
                null,
                h("th", null, "Status"),
                h("th", null, "Case"),
                h("th", null, "Check"),
                h("th", null, "Want"),
                h("th", null, "Got"),
              ),
            ),
            h(
              "tbody",
              null,
              ...checks.map((c, idx) =>
                h(
                  "tr",
                  { key: String(idx) },
                  h("td", { className: c.pass ? "check-pass" : "check-fail" }, c.pass ? "✓ PASS" : "✗ FAIL"),
                  h("td", null, c.case),
                  h("td", null, c.name),
                  h("td", null, c.want),
                  h("td", null, c.got),
                ),
              ),
            ),
          ),
        ),
      ),
    );
  }

  if (sections.length === 0) {
    sections.push(
      h(
        "div",
        { className: "eval-result-card", key: "ok" },
        h("span", { className: "check-pass" }, "✓ Compiled cleanly"),
      ),
    );
  }

  return h(Fragment, null, ...sections);
}

// ── Rex Inspector Cell Component ────────────────────────────────────────

const RexCell = memo(function RexCell({ block }) {
  const ctx = useContext(NotebookCtx);
  const [source, setSource] = useState(block.defaultSource || "");
  const [mode, setMode] = useState(block.defaultMode || "haskell"); // "haskell" | "reaver" | "compare"
  const [running, setRunning] = useState(false);
  const [singleRes, setSingleRes] = useState(null);
  const [compareRes, setCompareRes] = useState(null);

  const srcRef = useRef(source);
  srcRef.current = source;

  const runRex = useCallback(
    async (overrideMode = null, overrideSource = null) => {
      const m = overrideMode || mode;
      const s = overrideSource !== null ? overrideSource : srcRef.current;
      if (overrideMode) setMode(overrideMode);
      if (overrideSource !== null) setSource(overrideSource);

      setRunning(true);
      if (m === "compare") {
        const [rHs, rRv] = await Promise.all([
          ctx.callWorker({ type: "run-rex", mode: "haskell", source: s }),
          ctx.callWorker({ type: "run-rex", mode: "reaver", source: s }),
        ]);
        setRunning(false);
        setSingleRes(null);
        setCompareRes({
          haskell: rHs.data,
          reaver: rRv.data,
          elapsedMs: rHs.elapsedMs + rRv.elapsedMs,
        });
      } else {
        const r = await ctx.callWorker({ type: "run-rex", mode: m, source: s });
        setRunning(false);
        setCompareRes(null);
        setSingleRes(r);
      }
    },
    [ctx, mode],
  );

  const cellState = running
    ? "running"
    : compareRes
      ? "pass"
      : singleRes
        ? singleRes.data?.ok
          ? "pass"
          : "error"
        : "idle";

  const badgeText = running
    ? "parsing…"
    : compareRes
      ? `diff · ${(compareRes.elapsedMs / 1000).toFixed(2)}s`
      : singleRes
        ? `${singleRes.data?.mode || mode} · ${(singleRes.elapsedMs / 1000).toFixed(2)}s`
        : "ready";

  return h(
    "section",
    { className: "cell rex-cell", id: `cell-${block.id}`, "data-state": cellState },
    h(
      "div",
      { className: "cell-header" },
      h(
        "div",
        { className: "cell-meta" },
        h("span", { className: "cell-kind" }, "Rex"),
        h("span", { className: "cell-title" }, block.title),
      ),
      h(
        "div",
        { className: "cell-actions" },
        h("span", { className: "cell-badge", "data-state": cellState }, badgeText),
        h(
          "button",
          {
            type: "button",
            className: "btn btn-sm btn-primary run-btn",
            disabled: running || !ctx.runtime.ready,
            onClick: () => runRex(),
            title: "Parse Rex tree (Shift+Enter)",
          },
          running ? "Parsing…" : "▶ Parse",
        ),
      ),
    ),

    h(
      "div",
      { className: "rex-toolbar" },
      h(
        "div",
        { className: "mode-switch", role: "group", "aria-label": "Rex parse mode" },
        ...[
          { id: "haskell", label: "haskell (~~ next)" },
          { id: "reaver", label: "reaver (legacy)" },
          { id: "compare", label: "Compare Both" },
        ].map((m) =>
          h(
            "button",
            {
              key: m.id,
              type: "button",
              className: `mode-btn ${mode === m.id ? "active" : ""}`,
              onClick: () => {
                setMode(m.id);
                if (ctx.runtime.ready) runRex(m.id);
              },
            },
            m.label,
          ),
        ),
      ),
      h(
        "div",
        { className: "preset-row" },
        ...(block.presets || []).map((p, idx) =>
          h(
            "button",
            {
              key: String(idx),
              type: "button",
              className: `preset-btn ${source === p.src ? "active" : ""}`,
              onClick: () => {
                setSource(p.src);
                if (ctx.runtime.ready) runRex(null, p.src);
              },
            },
            p.label,
          ),
        ),
      ),
    ),

    h(CodeEditor, {
      value: source,
      onChange: setSource,
      onRun: () => runRex(),
      mode: "rex",
      showRuler: true,
    }),

    compareRes
      ? h("div", { className: "cell-output visible" }, h(RexCompareView, compareRes))
      : singleRes
        ? h(
            "div",
            { className: "cell-output visible" },
            !singleRes.data?.ok
              ? h("div", { className: "diag-box" }, singleRes.data?.error || "Rex parse error")
              : h(
                  Fragment,
                  null,
                  h(
                    "div",
                    null,
                    h("div", { className: "out-section-label" }, `Normalized Shorthand (${singleRes.data.mode} mode)`),
                    h("div", {
                      className: "rex-shorthand",
                      dangerouslySetInnerHTML: {
                        __html: highlightCodeHtml(rexShorthand(singleRes.data.tree), { mode: "rex" }),
                      },
                    }),
                  ),
                  h(
                    "div",
                    null,
                    h("div", { className: "out-section-label" }, "Normalized Rex Tree (click nodes to fold)"),
                    h("div", { className: "rex-tree" }, h(RexTreeNode, { node: singleRes.data.tree })),
                  ),
                  singleRes.data.printed
                    ? h(
                        "div",
                        null,
                        h("div", { className: "out-section-label" }, "Printed Rex (rex/print)"),
                        h("div", {
                          className: "rex-shorthand",
                          dangerouslySetInnerHTML: {
                            __html: highlightCodeHtml(singleRes.data.printed, { mode: "rex" }),
                          },
                        }),
                      )
                    : null,
                ),
          )
        : null,
  );
});

// ── TopBar & Sidebar Components ─────────────────────────────────────────

// ── Scratchpad ──────────────────────────────────────────────────────────

const SCRATCHPAD_FOIL = {
  id: "scratchpad-foil",
  title: "Foil Scratchpad",
  preamble: "",
  preambleLabel: "standalone module",
  code: `~~ next
-* '/stdlib/base

 + fib
   ' ?= ((fib 7) 13)
   \\ n=nat
   ^ nat
   % i=nat n a=nat 0 b=nat 1
   ? (eq i 0) a
   | _ i.dec b (add a b)`,
  defaultExpr: "(fib 10)",
  quickExprs: [
    { label: "(fib 10)", expr: "(fib 10)" },
    { label: "(fib 20)", expr: "(fib 20)" },
  ],
  hint: "Edit freely and press Shift+Enter to compile, run doctests, and evaluate.",
  isScratchpad: true,
};

const SCRATCHPAD_REX = {
  id: "scratchpad-rex",
  title: "Rex Scratchpad",
  defaultMode: "haskell",
  defaultSource: ' + greet\n   \\ name=str\n   ^ str\n   | "Hello, ".cat(name)',
  presets: [
    { label: "Foil fn", src: ' + greet\n   \\ name=str\n   ^ str\n   | "Hello, ".cat(name)' },
    { label: "Precedence", src: "(a + b*c - d/e)" },
    { label: "Bloc", src: "section =\n  item 1\n  item 2" },
  ],
};

// ── Root App Component ──────────────────────────────────────────────────

function App() {
  const [theme, setTheme] = useState(() => {
    const saved = loadSaved("foil-nb-theme", null);
    if (saved === "light" || saved === "dark") return saved;
    return window.matchMedia?.("(prefers-color-scheme: dark)").matches ? "dark" : "light";
  });
  const [tutorial, setTutorial] = useState(null);
  const [loadError, setLoadError] = useState(null);
  const [tocOpen, setTocOpen] = useState(false);
  const [activeHeading, setActiveHeading] = useState("");
  const [cellStates, setCellStates] = useState({});
  const [batchProgress, setBatchProgress] = useState(null);
  const cancelBatchRef = useRef(false);
  const runnersRef = useRef(new Map());

  const [runtime, setRuntime] = useState({
    ready: false,
    backend: "wisp.wasm",
    pinCount: 0,
    bootMs: 0,
    busyCount: 0,
    statusText: "Booting Foil runtime…",
    error: null,
  });
  const [shellVdom, setShellVdom] = useState(null);
  const shellSeqRef = useRef(0);

  const callWorkerRef = useRef(null);
  if (!callWorkerRef.current) {
    callWorkerRef.current = createWorkerBridge((msg) => {
      if (msg.type === "status") {
        setRuntime((r) => ({ ...r, statusText: msg.message }));
      } else if (msg.type === "ready") {
        setRuntime((r) => ({
          ...r,
          ready: true,
          backend: msg.backend || "wisp.wasm",
          pinCount: msg.pinCount,
          bootMs: msg.bootMs,
          statusText: msg.backend === "Native Wisp" ? "ready (fast)" : `ready (${msg.bootMs}ms boot)`,
        }));
      } else if (msg.type === "boot-error") {
        setRuntime((r) => ({ ...r, error: msg.error, statusText: "boot failed" }));
      } else if (msg.type === "dispatch-start") {
        setRuntime((r) => ({ ...r, busyCount: r.busyCount + 1 }));
      } else if (msg.type === "result") {
        setRuntime((r) => ({ ...r, busyCount: Math.max(0, r.busyCount - 1) }));
      }
    });
  }

  useEffect(() => {
    document.documentElement.dataset.theme = theme;
    try {
      localStorage.setItem("foil-nb-theme", theme);
    } catch {}
  }, [theme]);

  useEffect(() => {
    fetch("./tutorial.json")
      .then((r) => {
        if (!r.ok) throw new Error(`Failed to load tutorial.json (${r.status})`);
        return r.json();
      })
      .then(setTutorial)
      .catch((err) => setLoadError(String(err)));
  }, []);

  // Scroll spy for sidebar active section
  useEffect(() => {
    if (!tutorial || !("IntersectionObserver" in window)) return;
    const ids = [...tutorial.toc.map((t) => t.id), "scratchpad"];
    const els = ids.map((id) => document.getElementById(id)).filter(Boolean);
    if (els.length === 0) return;
    const obs = new IntersectionObserver(
      (entries) => {
        for (const e of entries) {
          if (e.isIntersecting) setActiveHeading(e.target.id);
        }
      },
      { rootMargin: "-70px 0px -70% 0px", threshold: 0 },
    );
    els.forEach((el) => obs.observe(el));
    return () => obs.disconnect();
  }, [tutorial]);

  const toggleTheme = useCallback(() => {
    setTheme((t) => (t === "dark" ? "light" : "dark"));
  }, []);

  const reportCellState = useCallback((id, state) => {
    setCellStates((prev) => (prev[id] === state ? prev : { ...prev, [id]: state }));
  }, []);

  const registerRunner = useCallback((id, fn) => {
    runnersRef.current.set(id, fn);
    return () => runnersRef.current.delete(id);
  }, []);

  const foilCells = useMemo(
    () => (tutorial ? tutorial.blocks.filter((b) => b.type === "foil-cell") : []),
    [tutorial],
  );
  const allInteractiveCells = useMemo(
    () => (tutorial ? tutorial.blocks.filter((b) => b.type === "foil-cell" || b.type === "rex-cell") : []),
    [tutorial],
  );
  const passCount = useMemo(
    () => foilCells.filter((c) => cellStates[c.id] === "pass").length,
    [foilCells, cellStates],
  );

  const handleRunAll = useCallback(async () => {
    if (!runtime.ready || foilCells.length === 0) return;
    cancelBatchRef.current = false;
    setBatchProgress({ done: 0, total: foilCells.length });
    for (let i = 0; i < foilCells.length; i++) {
      if (cancelBatchRef.current) break;
      const runner = runnersRef.current.get(foilCells[i].id);
      if (runner) await runner();
      setBatchProgress({ done: i + 1, total: foilCells.length });
    }
    setBatchProgress(null);
  }, [runtime.ready, foilCells]);

  const handleCancelRunAll = useCallback(() => {
    cancelBatchRef.current = true;
  }, []);

  const ctxValue = useMemo(
    () => ({
      runtime,
      callWorker: callWorkerRef.current,
      cellStates,
      reportCellState,
      registerRunner,
      theme,
      toggleTheme,
    }),
    [runtime, cellStates, reportCellState, registerRunner, theme, toggleTheme],
  );

  // Render the outer notebook shell via Foil 1.0 + ~| pug_html (`notebook_ui.foil`)
  useEffect(() => {
    const seq = ++shellSeqRef.current;
    const actions = Object.entries(cellStates).map(([id, st]) => ({
      now: 0,
      is_server: 0,
      op: "set_cell",
      arg: "",
      args: [id, st],
    }));
    const slots = {
      theme,
      toc_open: tocOpen ? "1" : "0",
      ready: runtime.ready ? "1" : "0",
      busy: runtime.busyCount > 0 ? "1" : "0",
      rt_err: runtime.error ? String(runtime.error) : "",
      rt_status: runtime.busyCount > 0 ? `running (${runtime.busyCount})…` : runtime.statusText,
      backend: runtime.backend,
      active_hd: activeHeading,
      pass_count: String(passCount),
      batch_done: batchProgress ? String(batchProgress.done) : "",
      batch_tot: batchProgress ? String(batchProgress.total) : "",
      batch_pct: batchProgress ? String(Math.round((batchProgress.done / batchProgress.total) * 100)) : "0",
    };
    renderNotebookUi({ appId: "notebook_ui", mode: "render", slots, actions }).then((res) => {
      if (seq === shellSeqRef.current && res.ok && res.data?.vdom) {
        setShellVdom(res.data.vdom);
      }
    });
  }, [theme, tocOpen, runtime, activeHeading, passCount, batchProgress, cellStates]);

  const articleNode = loadError
    ? h("div", { className: "diag-box" }, loadError)
    : tutorial
      ? h(
          "article",
          { className: "notebook-article", id: "notebookRoot" },
          ...tutorial.blocks.map((block, idx) => {
            if (block.type === "markdown") return h(MarkdownBlock, { key: `md-${idx}`, text: block.text });
            if (block.type === "foil-cell") return h(FoilCell, { key: block.id, block });
            if (block.type === "rex-cell") return h(RexCell, { key: block.id, block });
            return null;
          }),
          h(
            "section",
            { className: "scratchpad-section", id: "scratchpad" },
            h("h2", null, "Interactive Scratchpad"),
            h(
              "p",
              null,
              "Experiment freely with your own Foil modules and Rex trees directly in ",
              h("code", null, runtime.backend),
              ".",
            ),
            h(FoilCell, { key: SCRATCHPAD_FOIL.id, block: SCRATCHPAD_FOIL }),
            h(RexCell, { key: SCRATCHPAD_REX.id, block: SCRATCHPAD_REX }),
          ),
        )
      : null;

  const shellCtx = {
    setSlots(pairs) {
      for (const [k, v] of pairs) {
        if (k === "theme") setTheme(v);
        else if (k === "toc_open") setTocOpen(v === "1");
      }
    },
    dispatch(op) {
      if (op === "host:run_all") handleRunAll();
      else if (op === "host:cancel_all") handleCancelRunAll();
    },
    portals: {
      article: () => articleNode,
    },
  };

  return h(
    NotebookCtx.Provider,
    { value: ctxValue },
    shellVdom
      ? foilNodeToVNode(shellVdom, shellCtx)
      : h("div", { className: "loading-banner" }, "Booting Foil 1.0 Notebook UI…"),
  );
}

render(h(App), document.getElementById("app"));
