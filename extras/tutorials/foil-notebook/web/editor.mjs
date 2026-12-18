/**
 * React-style Live Syntax-Highlighted Code Editor Component.
 *
 * Uses a synchronized transparent-ink <textarea> over a syntax-highlighted <pre>
 * layer with live bracket matching, active-line tracking, 80-col Foil linter guide,
 * optional live-highlighted column ruler (for Rex), and error-line gutter markers.
 */

import { h, useState, useRef, useMemo, useLayoutEffect } from "./vdom.mjs";
import { highlightCodeHtml, findMatchingBrackets } from "./highlight.mjs";

function cursorLineCol(value, offset) {
  let line = 1;
  let col = 1;
  for (let i = 0; i < offset && i < value.length; i++) {
    if (value[i] === "\n") {
      line++;
      col = 1;
    } else {
      col++;
    }
  }
  return { line, col };
}

function ColumnRuler({ activeCol }) {
  const cols = 80;
  const cells = [];
  for (let c = 1; c <= cols; c++) {
    const ch = String(c % 10);
    cells.push(
      c === activeCol
        ? h("span", { key: String(c), className: "ruler-active" }, ch)
        : ch,
    );
  }
  return h(
    "div",
    { className: "column-ruler", "aria-hidden": "true" },
    h("span", { className: "ruler-gutter" }, activeCol > 0 ? `c${activeCol}` : "col"),
    h("span", { className: "ruler-track" }, ...cells),
  );
}

export function CodeEditor({
  value,
  onChange,
  onRun,
  mode = "foil",
  errorLines = null,
  showRuler = false,
  textareaRef: externalRef = null,
}) {
  const innerRef = useRef(null);
  const taRef = externalRef || innerRef;
  const hlRef = useRef(null);

  const [caret, setCaret] = useState({ offset: 0, line: -1, col: 0, focused: false });

  const lines = useMemo(() => String(value ?? "").split("\n"), [value]);
  const lineCount = Math.max(1, lines.length);
  const maxLineWidth = useMemo(() => Math.max(0, ...lines.map((l) => l.length)), [lines]);

  const matchOffsets = useMemo(
    () => (caret.focused ? findMatchingBrackets(value, caret.offset) : null),
    [value, caret.offset, caret.focused],
  );

  const highlightedHtml = useMemo(
    () =>
      highlightCodeHtml(value, {
        mode,
        errorLines,
        activeLine: caret.focused ? caret.line : -1,
        matchOffsets,
      }),
    [value, mode, errorLines, caret.focused, caret.line, matchOffsets],
  );

  const syncScroll = () => {
    const ta = taRef.current;
    const hl = hlRef.current;
    if (ta && hl) {
      hl.scrollLeft = ta.scrollLeft;
      hl.scrollTop = ta.scrollTop;
    }
  };

  useLayoutEffect(() => {
    syncScroll();
  }, [value]);

  const updateCaret = (focused = true) => {
    const ta = taRef.current;
    if (!ta) return;
    const pos = ta.selectionStart ?? 0;
    const { line, col } = cursorLineCol(ta.value, pos);
    setCaret({ offset: pos, line, col, focused });
  };

  const handleKeyDown = (e) => {
    const ta = taRef.current;
    if ((e.shiftKey || e.metaKey || e.ctrlKey) && e.key === "Enter") {
      e.preventDefault();
      if (onRun) onRun();
      return;
    }
    if (e.key === "Tab" && ta) {
      e.preventDefault();
      const start = ta.selectionStart;
      const end = ta.selectionEnd;
      if (e.shiftKey) {
        // Outdent current line by up to 2 spaces
        const lineStart = value.lastIndexOf("\n", start - 1) + 1;
        const prefix = value.slice(lineStart, lineStart + 2);
        const rm = prefix === "  " ? 2 : prefix.startsWith(" ") ? 1 : 0;
        if (rm > 0) {
          const next = value.slice(0, lineStart) + value.slice(lineStart + rm);
          onChange(next);
          queueMicrotask(() => {
            ta.selectionStart = Math.max(lineStart, start - rm);
            ta.selectionEnd = Math.max(lineStart, end - rm);
            updateCaret(true);
          });
        }
      } else {
        const next = value.slice(0, start) + "  " + value.slice(end);
        onChange(next);
        queueMicrotask(() => {
          ta.selectionStart = ta.selectionEnd = start + 2;
          updateCaret(true);
        });
      }
      return;
    }
    if (e.key === "Enter" && !e.shiftKey && !e.metaKey && !e.ctrlKey && ta) {
      // Preserve leading indentation on Enter
      const start = ta.selectionStart;
      const end = ta.selectionEnd;
      const lineStart = value.lastIndexOf("\n", start - 1) + 1;
      const indent = value.slice(lineStart, start).match(/^ */)?.[0] || "";
      if (indent.length > 0) {
        e.preventDefault();
        const next = value.slice(0, start) + "\n" + indent + value.slice(end);
        onChange(next);
        queueMicrotask(() => {
          ta.selectionStart = ta.selectionEnd = start + 1 + indent.length;
          updateCaret(true);
        });
      }
    }
  };

  const editorHeight = `${Math.max(lineCount * 21 + 24, 46)}px`;

  return h(
    "div",
    { className: "code-editor-wrap" },
    showRuler ? h(ColumnRuler, { activeCol: caret.focused ? caret.col : 0 }) : null,
    h(
      "div",
      { className: "editor-shell" },
      h(
        "div",
        { className: "editor-gutter", "aria-hidden": "true" },
        ...Array.from({ length: lineCount }, (_, idx) => {
          const ln = idx + 1;
          const isErr = errorLines && errorLines.has(ln);
          const isAct = caret.focused && caret.line === ln;
          return h(
            "div",
            {
              key: String(ln),
              className: `gutter-line${isErr ? " has-error" : ""}${isAct ? " is-active" : ""}`,
            },
            String(ln),
          );
        }),
      ),
      h(
        "div",
        { className: "editor-stage", style: { height: editorHeight } },
        h("div", { className: "col80-guide", "aria-hidden": "true" }),
        h("pre", {
          ref: hlRef,
          className: "editor-highlight",
          "aria-hidden": "true",
          dangerouslySetInnerHTML: { __html: highlightedHtml },
        }),
        h("textarea", {
          ref: taRef,
          className: "editor-area editor-overlay",
          value,
          rows: lineCount,
          spellCheck: false,
          autoComplete: "off",
          autoCapitalize: "off",
          autoCorrect: "off",
          onInput: (e) => {
            onChange(e.target.value);
            updateCaret(true);
          },
          onKeyDown: handleKeyDown,
          onKeyUp: () => updateCaret(true),
          onClick: () => updateCaret(true),
          onSelect: () => updateCaret(true),
          onFocus: () => updateCaret(true),
          onBlur: () => setCaret((c) => ({ ...c, focused: false })),
          onScroll: syncScroll,
        }),
      ),
    ),
    h(
      "div",
      { className: "editor-statusbar" },
      h(
        "span",
        null,
        caret.focused ? `Ln ${caret.line}, Col ${caret.col}` : `${lineCount} ${lineCount === 1 ? "line" : "lines"}`,
      ),
      h(
        "span",
        { className: maxLineWidth > 80 ? "status-warn" : "" },
        maxLineWidth > 80 ? `max col ${maxLineWidth} (>80)` : "Shift+Enter to run",
      ),
    ),
  );
}
