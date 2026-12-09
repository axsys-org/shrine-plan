/**
 * Shrine Reactive UI Benchmark & Full-Stack Studio (`studio.js`).
 */

import { h, render, useEffect, useRef, useState } from "./vdom.mjs";
import { escapeHtml, highlightCodeHtml } from "./highlight.mjs";
import { ShrineAppPane, wasmRuntime } from "./shrine-client.mjs";

const TS_KW = new Set([
  "import", "from", "export", "function", "const", "let", "var", "return", "if", "else",
  "interface", "type", "async", "await", "try", "catch", "new", "true", "false", "null", "void",
]);

function highlightTsHtml(source) {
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

function StudioApp() {
  const params = new URLSearchParams(window.location.search);
  const initialApp = params.get("app") || "todos";

  const [bench, setBench] = useState(null);
  const [appId, setAppId] = useState(initialApp);
  const [mirror, setMirror] = useState(true);
  const [delayMs, setDelayMs] = useState(0);
  const [reactMode, setReactMode] = useState("fullstack");
  const [logs, setLogs] = useState([]);
  const [ssrPreview, setSsrPreview] = useState(null);
  const [bootMeta, setBootMeta] = useState(null);

  const clientARef = useRef(null);

  useEffect(() => {
    fetch("./bench.json")
      .then((r) => r.json())
      .then(setBench)
      .catch(console.error);

    wasmRuntime
      .ensureBoot()
      .then((info) => setBootMeta(info))
      .catch(console.error);
  }, []);

  const addLog = (entry) => {
    setLogs((prev) => [entry, ...prev].slice(0, 40));
  };

  const resetApp = async () => {
    await fetch(`/api/app/${encodeURIComponent(appId)}/reset`, { method: "POST" });
    setSsrPreview(null);
  };

  const fetchSsr = async () => {
    if (ssrPreview && ssrPreview.appId === appId) {
      setSsrPreview(null);
      return;
    }
    const resp = await fetch(`/api/app/${encodeURIComponent(appId)}/state`);
    const data = await resp.json();
    setSsrPreview(data);
  };

  const triggerRollbackDemo = () => {
    if (!clientARef.current) return;
    if (appId === "todos") {
      const tooLong =
        "This 92-char todo passes optimistic WASM at 0ms, then native Wisp server rejects & rolls back!";
      clientARef.current.dispatch("add", "", [tooLong], []);
    } else if (appId === "poll") {
      clientARef.current.dispatch("add", "", ["Foil 1.0"], []);
    }
  };

  const rows = bench?.rows || [];
  const activeRow = rows.find((r) => r.id === appId) || rows[0];
  const totals = bench?.totals;
  const totalRatios = bench?.totalRatios;

  const foilHtml = activeRow ? highlightCodeHtml(activeRow.foil.source, { mode: "foil" }) : "";
  const reactSrc = activeRow
    ? reactMode === "fullstack"
      ? activeRow.fullstack.source
      : activeRow.client.source
    : "";
  const reactHtml = highlightTsHtml(reactSrc);

  return h(
    "div",
    { className: "studio-shell" },

    // Header
    h(
      "header",
      { className: "studio-header" },
      h(
        "div",
        { className: "studio-brand" },
        h(
          "h1",
          null,
          "Shrine Reactive UI",
          h("span", { className: "brand-tag" }, "Zero Client/Server Boundary"),
        ),
        h(
          "p",
          { className: "studio-subtitle" },
          "One typed Foil 1.0 module compiles once and executes identically on the native Wisp server (SSR + authoritative persistence + SSE broadcast) and in the browser via wisp.wasm (0ms optimistic updates + automatic rollback + tab-local UI state).",
        ),
      ),
      totalRatios
        ? h(
            "div",
            { className: "hero-metrics" },
            h(
              "div",
              { className: "metric-chip" },
              h("span", { className: "mv" }, `${totalRatios.vsFullSloc}x`),
              h("span", { className: "ml" }, "shorter than Full-Stack React"),
            ),
            h(
              "div",
              { className: "metric-chip" },
              h("span", { className: "mv" }, `${totalRatios.vsClientSloc}x`),
              h("span", { className: "ml" }, "shorter than Client-Only React"),
            ),
            h(
              "div",
              { className: "metric-chip" },
              h("span", { className: "mv" }, `0 vs ${totals.fullstack.boundaryLines}`),
              h("span", { className: "ml" }, "client/server glue lines"),
            ),
            h(
              "div",
              { className: "metric-chip" },
              h("span", { className: "mv" }, `${Math.round((bench.meta?.bundleGzBytes || 0) / 1024)} KB`),
              h(
                "span",
                { className: "ml" },
                bootMeta ? `all 6 WASM apps (${bootMeta.bootMs}ms boot)` : "all 6 WASM apps (gzip)",
              ),
            ),
          )
        : null,
    ),

    // App Switcher
    h(
      "nav",
      { className: "app-nav", "aria-label": "Demo apps" },
      ...rows.map((r) =>
        h(
          "button",
          {
            key: r.id,
            type: "button",
            className: r.id === appId ? "app-tab active" : "app-tab",
            onClick: () => {
              setAppId(r.id);
              setSsrPreview(null);
            },
          },
          r.name,
          h("span", { className: "sloc-pill" }, `${r.foil.sloc}L`),
        ),
      ),
    ),

    // Interactive Controls Bar
    h(
      "div",
      { className: "controls-bar" },
      h(
        "div",
        { className: "controls-group" },
        h(
          "button",
          {
            type: "button",
            className: mirror ? "ctrl-btn active" : "ctrl-btn",
            onClick: () => setMirror((m) => !m),
          },
          mirror ? "Dual-Client Live Mirror: ON" : "Dual-Client Live Mirror: OFF",
        ),
        h("span", { className: "ctrl-label" }, "Server Latency:"),
        ...[0, 500, 1500].map((ms) =>
          h(
            "button",
            {
              key: ms,
              type: "button",
              className: delayMs === ms ? "ctrl-btn active" : "ctrl-btn",
              onClick: () => setDelayMs(ms),
            },
            `${ms}ms`,
          ),
        ),
      ),
      h(
        "div",
        { className: "controls-group" },
        appId === "todos"
          ? h(
              "button",
              {
                type: "button",
                className: "ctrl-btn warn",
                id: "btn-rollback-demo",
                onClick: triggerRollbackDemo,
              },
              "Test Server Rollback (>80 chars)",
            )
          : null,
        h(
          "button",
          { type: "button", className: "ctrl-btn", onClick: fetchSsr },
          ssrPreview && ssrPreview.appId === appId ? "Hide SSR HTML" : "Inspect Native SSR HTML",
        ),
        h(
          "a",
          { className: "ctrl-btn", href: `/app/${appId}`, target: "_blank", rel: "noreferrer" },
          "Open Real SSR Page ↗",
        ),
        h(
          "button",
          { type: "button", className: "ctrl-btn", id: "btn-reset-app", onClick: resetApp },
          "Reset State",
        ),
      ),
    ),

    // Optional Native SSR HTML preview
    ssrPreview && ssrPreview.appId === appId
      ? h(
          "div",
          { className: "panel ssr-box" },
          h(
            "div",
            { className: "panel-head" },
            h(
              "h3",
              null,
              `Native Wisp SSR Output for apps/${appId}.foil (v${ssrPreview.version}, ${ssrPreview.serverMs}ms on server)`,
            ),
          ),
          h("pre", null, ssrPreview.ssrHtml),
        )
      : null,

    // Live Running Shrine Apps (Single or Dual-Client Mirror)
    h(
      "section",
      { className: mirror ? "live-grid mirror" : "live-grid" },
      h(ShrineAppPane, {
        key: `A-${appId}`,
        appId,
        clientLabel: "Client A (Tab 1)",
        delayMs,
        onLog: addLog,
        apiRef: clientARef,
      }),
      mirror
        ? h(ShrineAppPane, {
            key: `B-${appId}`,
            appId,
            clientLabel: "Client B (Tab 2 · Live SSE Mirror)",
            delayMs,
            onLog: addLog,
          })
        : null,
    ),

    // Live Optimistic / Server / SSE Timeline
    h(
      "section",
      { className: "panel" },
      h(
        "div",
        { className: "panel-head" },
        h("h3", null, "Live Optimistic & Authoritative Sync Timeline"),
        h(
          "button",
          { type: "button", className: "ctrl-btn", onClick: () => setLogs([]) },
          "Clear Log",
        ),
      ),
      h(
        "div",
        { className: "timeline", id: "sync-timeline" },
        logs.length === 0
          ? h("span", { className: "muted" }, "Interact with any app above to trace 0ms optimistic WASM → native Wisp server → SSE sync & rollback…")
          : logs.map((l, i) =>
              h(
                "div",
                { key: i, className: "log-row" },
                h("span", { className: "log-ts" }, l.ts),
                h("span", { className: "log-cli" }, l.client.split(" ")[0] + " " + l.client.split(" ")[1]),
                h("span", { className: `log-kind ${l.kind}` }, `[${l.kind.toUpperCase()}]`),
                h("span", null, l.text),
              ),
            ),
      ),
    ),

    // Side-by-Side Syntax-Highlighted Code Comparison
    activeRow
      ? h(
          "section",
          { className: "panel" },
          h(
            "div",
            { className: "panel-head" },
            h("h3", null, `Side-by-Side Code: ${activeRow.name}`),
            h(
              "div",
              { className: "controls-group" },
              h(
                "button",
                {
                  type: "button",
                  className: reactMode === "fullstack" ? "ctrl-btn active" : "ctrl-btn",
                  onClick: () => setReactMode("fullstack"),
                },
                `vs Full-Stack React (${activeRow.fullstack.sloc} SLOC · ${activeRow.ratios.vsFullSloc}x)`,
              ),
              h(
                "button",
                {
                  type: "button",
                  className: reactMode === "client" ? "ctrl-btn active" : "ctrl-btn",
                  onClick: () => setReactMode("client"),
                },
                `vs Client-Only React (${activeRow.client.sloc} SLOC · ${activeRow.ratios.vsClientSloc}x)`,
              ),
            ),
          ),
          h(
            "div",
            { className: "code-grid" },
            h(
              "div",
              { className: "code-pane" },
              h(
                "div",
                { className: "code-pane-head" },
                h("span", null, `Shrine Foil 1.0 — apps/${activeRow.id}.foil (Full-Stack, 1 file)`),
                h(
                  "span",
                  { className: "ratio-win" },
                  `${activeRow.foil.sloc} SLOC · ${activeRow.foil.tokens} tok · 0 C/S glue`,
                ),
              ),
              h("pre", { dangerouslySetInnerHTML: { __html: foilHtml } }),
            ),
            h(
              "div",
              { className: "code-pane" },
              h(
                "div",
                { className: "code-pane-head" },
                h(
                  "span",
                  null,
                  reactMode === "fullstack"
                    ? `React + Express/SSE — ${activeRow.id}.fullstack.tsx`
                    : `Client-Only React — ${activeRow.id}.client.tsx (no server/sync)`,
                ),
                h(
                  "span",
                  { className: "muted" },
                  reactMode === "fullstack"
                    ? `${activeRow.fullstack.sloc} SLOC · ${activeRow.fullstack.tokens} tok · ${activeRow.fullstack.boundaryLines} C/S glue`
                    : `${activeRow.client.sloc} SLOC · ${activeRow.client.tokens} tok`,
                ),
              ),
              h("pre", { dangerouslySetInnerHTML: { __html: reactHtml } }),
            ),
          ),
        )
      : null,

    // Objective Conciseness Benchmark Table + Iteration Progression
    bench
      ? h(
          "section",
          { className: "panel" },
          h(
            "div",
            { className: "panel-head" },
            h("h3", null, "Objective Conciseness Benchmark (6 Canonical Apps)"),
            h(
              "span",
              { className: "pill pill-ok" },
              `All 6/6 beat BOTH Full-Stack & Client-Only React on SLOC, Tokens & Chars`,
            ),
          ),
          h(
            "div",
            { style: { overflowX: "auto" } },
            h(
              "table",
              { className: "bench-table" },
              h(
                "thead",
                null,
                h(
                  "tr",
                  null,
                  h("th", null, "App"),
                  h("th", null, "Foil SLOC"),
                  h("th", null, "Client React"),
                  h("th", null, "Full-Stack React"),
                  h("th", null, "Foil Tokens"),
                  h("th", null, "vs Client"),
                  h("th", null, "vs Full-Stack"),
                  h("th", null, "C/S Glue Lines"),
                ),
              ),
              h(
                "tbody",
                null,
                ...rows.map((r) =>
                  h(
                    "tr",
                    {
                      key: r.id,
                      className: r.id === appId ? "selected-row" : "",
                      style: { cursor: "pointer" },
                      onClick: () => setAppId(r.id),
                    },
                    h("td", null, r.name),
                    h("td", { className: "ratio-win" }, r.foil.sloc),
                    h("td", null, r.client.sloc),
                    h("td", null, r.fullstack.sloc),
                    h("td", null, r.foil.tokens),
                    h("td", { className: "ratio-win" }, `${r.ratios.vsClientSloc}x`),
                    h("td", { className: "ratio-win" }, `${r.ratios.vsFullSloc}x`),
                    h("td", { className: "glue-zero" }, `0 vs ${r.fullstack.boundaryLines}`),
                  ),
                ),
                h(
                  "tr",
                  { className: "total-row" },
                  h("td", null, "TOTAL (All 6 Apps)"),
                  h("td", { className: "ratio-win" }, totals.foil.sloc),
                  h("td", null, totals.client.sloc),
                  h("td", null, totals.fullstack.sloc),
                  h("td", null, totals.foil.tokens),
                  h("td", { className: "ratio-win" }, `${totalRatios.vsClientSloc}x`),
                  h("td", { className: "ratio-win" }, `${totalRatios.vsFullSloc}x`),
                  h("td", { className: "glue-zero" }, `0 vs ${totals.fullstack.boundaryLines}`),
                ),
              ),
            ),
          ),
          bench.iterations
            ? h(
                "div",
                { className: "iter-grid" },
                ...bench.iterations.map((it) =>
                  h(
                    "div",
                    { key: it.iter, className: "iter-card" },
                    h("h4", null, it.label),
                    h(
                      "div",
                      { className: "iter-stat" },
                      `${it.foilSloc} SLOC · ${it.foilTokens} tokens · Beats Client: ${it.beatClientCount}/6 · Beats Full: ${it.beatFullCount}/6`,
                    ),
                    h("p", null, it.changes),
                  ),
                ),
              )
            : null,
        )
      : null,
  );
}

render(h(StudioApp, null), document.getElementById("root"));
