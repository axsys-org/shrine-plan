/**
 * Rich declarative React-style visualizers for Foil values (SVG geometry,
 * structured rows/records/sums, interactive JSON) and normalized Rex trees.
 */

import { h, Fragment, useState } from "./vdom.mjs";
import { highlightCodeHtml } from "./highlight.mjs";

// ── PLAN Value S-expr Parser (for rich typed visualization) ─────────────

export function parsePlanValue(str) {
  const s = String(str ?? "").trim();
  if (!s) return null;
  let i = 0;

  function skipWs() {
    while (i < s.length && /\s/.test(s[i])) i++;
  }

  function parse() {
    skipWs();
    if (i >= s.length) return null;
    if (s[i] === "(") {
      i++;
      const items = [];
      skipWs();
      while (i < s.length && s[i] !== ")") {
        const item = parse();
        if (item === null) break;
        items.push(item);
        skipWs();
      }
      if (s[i] === ")") i++;
      return { kind: "list", items };
    }
    if (s[i] === '"') {
      i++;
      let out = "";
      while (i < s.length) {
        if (s[i] === '"') {
          if (s[i + 1] === '"') {
            out += '"';
            i += 2;
          } else {
            i++;
            break;
          }
        } else {
          out += s[i++];
        }
      }
      return { kind: "atom", text: out, quoted: true };
    }
    const start = i;
    while (i < s.length && !/[\s()]/.test(s[i])) i++;
    return { kind: "atom", text: s.slice(start, i), quoted: false };
  }

  return parse();
}

export function cleanTypeText(raw) {
  if (!raw) return "";
  return raw.replace(/\/foil-module\d+\//g, "").replace(/\/boot\/types\//g, "");
}

function asNat(node) {
  if (!node || node.kind !== "atom") return null;
  return /^\d+$/.test(node.text) ? Number(node.text) : null;
}

// ── Mini SVG Coordinate Grid for point / coords ─────────────────────────

function PointSvg({ x, y, label }) {
  const maxCoord = Math.max(8, x + 2, y + 2);
  const w = 156;
  const hPx = 110;
  const pad = 22;
  const plotW = w - pad * 2;
  const plotH = hPx - pad * 2;
  const sx = (vx) => pad + (vx / maxCoord) * plotW;
  const sy = (vy) => hPx - pad - (vy / maxCoord) * plotH;
  const px = sx(x);
  const py = sy(y);

  return h(
    "svg",
    {
      className: "val-svg",
      viewBox: `0 0 ${w} ${hPx}`,
      width: w,
      height: hPx,
      role: "img",
      "aria-label": `${label || "point"}(${x}, ${y})`,
    },
    // Grid lines
    ...[0.25, 0.5, 0.75, 1].map((f) =>
      h(
        Fragment,
        { key: String(f) },
        h("line", {
          x1: pad,
          y1: hPx - pad - f * plotH,
          x2: w - pad,
          y2: hPx - pad - f * plotH,
          className: "svg-grid",
        }),
        h("line", {
          x1: pad + f * plotW,
          y1: pad,
          x2: pad + f * plotW,
          y2: hPx - pad,
          className: "svg-grid",
        }),
      ),
    ),
    // Axes
    h("line", { x1: pad, y1: hPx - pad, x2: w - pad, y2: hPx - pad, className: "svg-axis" }),
    h("line", { x1: pad, y1: pad, x2: pad, y2: hPx - pad, className: "svg-axis" }),
    // Guide dashed lines to point
    h("line", { x1: pad, y1: py, x2: px, y2: py, className: "svg-guide" }),
    h("line", { x1: px, y1: hPx - pad, x2: px, y2: py, className: "svg-guide" }),
    // Point dot
    h("circle", { cx: px, cy: py, r: 4.5, className: "svg-dot" }),
    // Coordinate label
    h("text", { x: Math.min(px + 7, w - 48), y: Math.max(py - 6, 14), className: "svg-label" }, `(${x}, ${y})`),
    h("text", { x: w - pad + 4, y: hPx - pad + 3, className: "svg-axis-lbl" }, "x"),
    h("text", { x: pad - 10, y: pad - 4, className: "svg-axis-lbl" }, "y"),
  );
}

// ── Mini SVG Geometry for shape values ──────────────────────────────────

function ShapeSvg({ variant, wVal, hVal }) {
  const boxW = 140;
  const boxH = 88;
  if (variant === "dot") {
    return h(
      "svg",
      { className: "val-svg", viewBox: `0 0 ${boxW} ${boxH}`, width: boxW, height: boxH },
      h("circle", { cx: boxW / 2, cy: boxH / 2, r: 5, className: "svg-dot" }),
      h("text", { x: boxW / 2 + 10, y: boxH / 2 + 4, className: "svg-label" }, "dot (0)"),
    );
  }
  const maxDim = Math.max(1, wVal, hVal);
  const rw = Math.max(18, (wVal / maxDim) * 76);
  const rh = Math.max(18, (hVal / maxDim) * 52);
  const rx = (boxW - rw) / 2;
  const ry = (boxH - rh) / 2;
  return h(
    "svg",
    { className: "val-svg", viewBox: `0 0 ${boxW} ${boxH}`, width: boxW, height: boxH },
    h("rect", { x: rx, y: ry, width: rw, height: rh, rx: 3, className: "svg-shape" }),
    h("text", { x: boxW / 2, y: ry - 5, "text-anchor": "middle", className: "svg-label" }, `${wVal} × ${hVal}`),
  );
}

// ── Recursive Structured Value Node ─────────────────────────────────────

function renderStructuredValue(node, typeStr) {
  if (!node) return null;
  const t = typeStr.trim();

  // either[E T] -> (ok x) | (err e)
  if (t.startsWith("either[") && node.kind === "list" && node.items.length >= 2) {
    const tag = node.items[0]?.text;
    const inner = node.items[1];
    if (tag === "ok" || tag === "err") {
      // Extract inner type if simple
      const innerMatch = t.match(/^either\[(\S+)\s+(.+)\]$/);
      const innerType = innerMatch ? (tag === "ok" ? innerMatch[2] : innerMatch[1]) : "";
      return h(
        "div",
        { className: `val-sum val-sum-${tag}` },
        h("span", { className: `val-pill val-pill-${tag}` }, `./${tag}`),
        h("div", { className: "val-sum-body" }, renderStructuredValue(inner, innerType)),
      );
    }
  }

  // maybe[T] -> 0 (none) | (1 x) (some x)
  if (t.startsWith("maybe[")) {
    const innerType = t.slice(6, -1);
    if (node.kind === "atom" && node.text === "0") {
      return h("span", { className: "val-pill val-pill-muted" }, "./none");
    }
    if (node.kind === "list" && node.items.length >= 2 && node.items[0]?.text === "1") {
      return h(
        "div",
        { className: "val-sum val-sum-ok" },
        h("span", { className: "val-pill val-pill-ok" }, "./some"),
        h("div", { className: "val-sum-body" }, renderStructuredValue(node.items[1], innerType)),
      );
    }
  }

  // row[T] -> (0 a b c) or 0 (empty)
  if (t.startsWith("row[")) {
    const innerType = t.slice(4, -1);
    if (node.kind === "atom" && node.text === "0") {
      return h("span", { className: "val-pill val-pill-muted" }, "[] (empty)");
    }
    if (node.kind === "list" && node.items[0]?.text === "0") {
      const elems = node.items.slice(1);
      return h(
        "div",
        { className: "val-row-grid" },
        ...elems.map((el, idx) =>
          h(
            "div",
            { className: "val-row-cell", key: String(idx) },
            h("span", { className: "val-idx" }, String(idx)),
            h("span", { className: "val-cell-v" }, renderStructuredValue(el, innerType)),
          ),
        ),
        h("span", { className: "val-row-len" }, `len ${elems.length}`),
      );
    }
  }

  // point / coords -> (0 x y) with live SVG plot!
  if ((t === "point" || t === "coords") && node.kind === "list" && node.items[0]?.text === "0" && node.items.length === 3) {
    const x = asNat(node.items[1]);
    const y = asNat(node.items[2]);
    if (x !== null && y !== null) {
      return h(
        "div",
        { className: "val-geo-wrap" },
        h(
          "div",
          { className: "val-record" },
          h("span", { className: "val-rec-name" }, t),
          h("span", { className: "val-field" }, h("em", null, t === "point" ? "x" : "0"), "=", String(x)),
          h("span", { className: "val-field" }, h("em", null, t === "point" ? "y" : "1"), "=", String(y)),
        ),
        h(PointSvg, { x, y, label: t }),
      );
    }
  }

  // shape/rect or shape/square or shape/dot
  if (t.startsWith("shape") && node.kind === "list" && node.items[0]?.text === "0") {
    if (node.items.length === 3) {
      const wv = asNat(node.items[1]);
      const hv = asNat(node.items[2]);
      if (wv !== null && hv !== null) {
        return h("div", { className: "val-geo-wrap" }, h(ShapeSvg, { variant: "rect", wVal: wv, hVal: hv }));
      }
    } else if (node.items.length === 2) {
      const sv = asNat(node.items[1]);
      if (sv !== null) {
        return h("div", { className: "val-geo-wrap" }, h(ShapeSvg, { variant: "square", wVal: sv, hVal: sv }));
      }
    }
  }

  // pair[A B] or tuple [A B] -> (0 fst snd)
  if ((t.startsWith("pair[") || t.startsWith("[")) && node.kind === "list" && node.items[0]?.text === "0") {
    const items = node.items.slice(1);
    const labels = t.startsWith("pair[") ? ["fst", "snd"] : items.map((_, idx) => `#${idx}`);
    return h(
      "div",
      { className: "val-record" },
      h("span", { className: "val-rec-name" }, t.startsWith("pair[") ? "pair" : "tuple"),
      ...items.map((it, idx) =>
        h(
          "span",
          { className: "val-field", key: String(idx) },
          h("em", null, labels[idx] || `#${idx}`),
          "=",
          renderStructuredValue(it, ""),
        ),
      ),
    );
  }

  // bool
  if (t === "bool" && node.kind === "atom") {
    const truthy = node.text !== "0" && node.text !== "false";
    return h(
      "span",
      { className: `val-pill ${truthy ? "val-pill-ok" : "val-pill-muted"}` },
      truthy ? "./true" : "./false",
    );
  }

  // str
  if (t === "str" && node.kind === "atom") {
    return h("span", { className: "val-str" }, JSON.stringify(node.text));
  }

  // nat
  if (t === "nat" && node.kind === "atom") {
    return h("span", { className: "val-nat" }, node.text);
  }

  // Generic atom or list fallback
  if (node.kind === "atom") {
    return h("span", { className: /^\d+$/.test(node.text) ? "val-nat" : "val-atom" }, node.text);
  }
  return h(
    "span",
    { className: "val-generic-list" },
    "(",
    ...node.items.flatMap((it, idx) => (idx === 0 ? [renderStructuredValue(it, "")] : [" ", renderStructuredValue(it, "")])),
    ")",
  );
}

export function ValueVisualizer({ value, rawType }) {
  const [viewMode, setViewMode] = useState("visual");
  const cleanTy = cleanTypeText(rawType);
  const parsed = parsePlanValue(value);

  return h(
    "div",
    { className: "eval-result-card" },
    h(
      "div",
      { className: "eval-result-main" },
      viewMode === "visual" && parsed
        ? h("div", { className: "eval-visual" }, renderStructuredValue(parsed, cleanTy))
        : h("span", { className: "eval-value" }, value),
      h("span", { className: "eval-type", title: rawType }, `: ${cleanTy}`),
    ),
    h(
      "div",
      { className: "mini-tabs" },
      h(
        "button",
        {
          type: "button",
          className: `mini-tab ${viewMode === "visual" ? "active" : ""}`,
          onClick: () => setViewMode("visual"),
        },
        "Visual",
      ),
      h(
        "button",
        {
          type: "button",
          className: `mini-tab ${viewMode === "raw" ? "active" : ""}`,
          onClick: () => setViewMode("raw"),
        },
        "Raw",
      ),
    ),
  );
}

// ── Rex Shorthand & Interactive Collapsible Tree ────────────────────────

export function rexShorthand(node) {
  if (!node) return "";
  if (node.tag === "leaf") {
    const sh = typeof node.shape === "string" ? node.shape : `bad(${node.shape?.bad || "?"})`;
    if (sh === "word" || sh === "quip") return node.text;
    if (sh === "cord" || sh === "tape") return JSON.stringify(node.text);
    return `${sh}(${JSON.stringify(node.text)})`;
  }
  if (node.tag === "juxt") {
    return `juxt(${(node.kids || []).map(rexShorthand).join(", ")})`;
  }
  if (node.tag === "nest") {
    const brackets = {
      paren: ["(", ")"],
      brack: ["[", "]"],
      curly: ["{", "}"],
      clear: ["<", ">"],
    }[node.color] || ["<", ">"];
    const parts = [];
    if (node.rune) parts.push(node.rune);
    for (const k of node.kids || []) parts.push(rexShorthand(k));
    return `${brackets[0]}${parts.join(" ")}${brackets[1]}`;
  }
  return String(node.tag);
}

export function RexTreeNode({ node, depth = 0 }) {
  const [collapsed, setCollapsed] = useState(false);

  if (!node) return null;

  if (node.tag === "leaf") {
    const sh = typeof node.shape === "string" ? node.shape : `bad:${node.shape?.bad || "?"}`;
    return h(
      "div",
      { className: "rex-node rex-node-leaf" },
      h(
        "div",
        { className: "rex-node-head" },
        h("span", { className: "rex-tag kind-leaf" }, `Leaf · ${sh}`),
        h("span", { className: "rex-leaf-text" }, JSON.stringify(node.text)),
      ),
    );
  }

  const kids = node.kids || [];
  const isJuxt = node.tag === "juxt";
  const color = node.color || "clear";

  return h(
    "div",
    { className: `rex-node ${collapsed ? "is-collapsed" : ""}` },
    h(
      "div",
      {
        className: "rex-node-head rex-collapsible",
        onClick: () => setCollapsed((c) => !c),
        title: collapsed ? "Click to expand subtree" : "Click to collapse subtree",
      },
      h("span", { className: "rex-caret" }, collapsed ? "▸" : "▾"),
      isJuxt
        ? h("span", { className: "rex-tag kind-juxt" }, "Juxt")
        : h(
            Fragment,
            null,
            h("span", { className: `rex-tag color-${color}` }, `Nest · ${color}`),
            node.rune
              ? h("span", { className: "rex-rune" }, node.rune)
              : h("span", { className: "rex-empty-rune" }, "(empty rune)"),
          ),
      h("span", { className: "rex-kid-count" }, `${kids.length} ${kids.length === 1 ? "kid" : "kids"}`),
      collapsed ? h("span", { className: "rex-collapsed-preview" }, rexShorthand(node)) : null,
    ),
    !collapsed && kids.length > 0
      ? h(
          "div",
          { className: "rex-kids" },
          ...kids.map((k, idx) => h(RexTreeNode, { key: String(idx), node: k, depth: depth + 1 })),
        )
      : null,
  );
}

export function RexCompareView({ haskell, reaver }) {
  const hsShort = haskell?.ok ? rexShorthand(haskell.tree) : "(error)";
  const rvShort = reaver?.ok ? rexShorthand(reaver.tree) : "(error)";
  const identical = hsShort === rvShort;

  return h(
    "div",
    { className: "rex-compare" },
    h(
      "div",
      { className: "rex-compare-banner" },
      h(
        "span",
        { className: `val-pill ${identical ? "val-pill-ok" : "val-pill-warn"}` },
        identical ? "Identical in both modes" : "Parse trees differ between modes",
      ),
    ),
    h(
      "div",
      { className: "rex-compare-grid" },
      h(
        "div",
        { className: "rex-compare-col" },
        h("div", { className: "out-section-label" }, "haskell (~~ next)"),
        h("div", {
          className: "rex-shorthand",
          dangerouslySetInnerHTML: { __html: highlightCodeHtml(hsShort, { mode: "rex" }) },
        }),
        haskell?.ok ? h("div", { className: "rex-tree" }, h(RexTreeNode, { node: haskell.tree })) : null,
      ),
      h(
        "div",
        { className: "rex-compare-col" },
        h("div", { className: "out-section-label" }, "reaver (legacy)"),
        h("div", {
          className: "rex-shorthand",
          dangerouslySetInnerHTML: { __html: highlightCodeHtml(rvShort, { mode: "rex" }) },
        }),
        reaver?.ok ? h("div", { className: "rex-tree" }, h(RexTreeNode, { node: reaver.tree })) : null,
      ),
    ),
  );
}
