/**
 * Foil 1.0 (~~ next), Rex, and shell syntax highlighter.
 *
 * Uses the exact Rex ASCII partition (6 brackets, 2 quotes, word connector `_`,
 * 23 rune characters) plus Foil 1.0 semantic token classes so code editors,
 * preambles, static code fences, and Rex outputs share identical highlighting.
 */

const RUNE_CHARS = new Set(Array.from(";,:#$`~@?\\|^&=!<>+-*/%."));

const FOIL_TYPES = new Set([
  "nat",
  "str",
  "bool",
  "sym",
  "path",
  "unit",
  "row",
  "list",
  "maybe",
  "either",
  "uon",
  "axal",
  "any",
  "pail",
  "iota",
]);

const FOIL_BUILTINS = new Set([
  "Try",
  "Throw",
  "Seq",
  "DeepSeq",
  "fit",
  "equal",
  "add",
  "sub",
  "mul",
  "div",
  "mod",
  "eq",
  "ne",
  "lt",
  "gt",
  "le",
  "ge",
  "not",
  "and",
  "or",
  "inc",
  "dec",
  "testing",
]);

const DECL_RUNES = new Set(["+", "@", "&", "!", "!!"]);
const BIND_RUNES = new Set(["\\", "^", "=", "%"]);
const FLOW_RUNES = new Set(["?", ">", "<", "|", ";", "*", "#"]);
const DIR_RUNES = new Set(["~~", "~", "-*", "-@", "-~"]);

export function escapeHtml(s) {
  return String(s)
    .replace(/&/g, "&amp;")
    .replace(/</g, "&lt;")
    .replace(/>/g, "&gt;")
    .replace(/"/g, "&quot;");
}

function isWordChar(ch) {
  if (!ch) return false;
  const c = ch.charCodeAt(0);
  return (c >= 48 && c <= 57) || (c >= 65 && c <= 90) || (c >= 97 && c <= 122) || c === 95;
}

function isDigit(ch) {
  if (!ch) return false;
  const c = ch.charCodeAt(0);
  return c >= 48 && c <= 57;
}

function span(cls, text) {
  if (!text) return "";
  return `<span class="tok-${cls}">${escapeHtml(text)}</span>`;
}

function classifyRune(rune) {
  if (DIR_RUNES.has(rune)) return "directive";
  if (DECL_RUNES.has(rune)) return "decl";
  if (BIND_RUNES.has(rune)) return "bind";
  if (FLOW_RUNES.has(rune)) return "flow";
  if (rune === "./" || rune === ",/" || rune === ":/") return "anchor";
  return "rune";
}

function bracketClass(ch) {
  if (ch === "(" || ch === ")") return "br-paren";
  if (ch === "[" || ch === "]") return "br-brack";
  if (ch === "{" || ch === "}") return "br-curly";
  return "";
}

/**
 * Tokenize a single line of Foil / Rex into an array of { type, text, start, end }.
 * Preserves every character verbatim (essential for overlay textarea alignment!).
 */
export function tokenizeFoilLine(line, mode = "foil") {
  const tokens = [];
  const n = line.length;
  let i = 0;

  const push = (type, start, end) => {
    if (end > start) tokens.push({ type, text: line.slice(start, end), start, end });
  };

  while (i < n) {
    const ch = line[i];

    // Whitespace
    if (ch === " " || ch === "\t") {
      const s = i;
      while (i < n && (line[i] === " " || line[i] === "\t")) i++;
      push("ws", s, i);
      continue;
    }

    // Single tick dispatch (Rex rule):
    //   ') / '] / '} -> line comment
    //   '  or EOL    -> doc slug (with ?= doctest detection!)
    //   ''...''      -> raw span/page
    //   '<form>      -> quip / aura literal
    if (ch === "'") {
      const next = line[i + 1];
      if (next === ")" || next === "]" || next === "}") {
        push("comment", i, n);
        break;
      }
      if (next === " " || next === undefined) {
        // Doc slug line
        const rest = line.slice(i + 1);
        const dtMatch = mode === "foil" ? rest.match(/^(\s*)(\?=)(\s*)(.*)$/) : null;
        if (dtMatch) {
          push("doc-tick", i, i + 1);
          let cur = i + 1;
          if (dtMatch[1]) {
            push("ws", cur, cur + dtMatch[1].length);
            cur += dtMatch[1].length;
          }
          push("doctest", cur, cur + 2);
          cur += 2;
          if (dtMatch[3]) {
            push("ws", cur, cur + dtMatch[3].length);
            cur += dtMatch[3].length;
          }
          if (dtMatch[4]) {
            const sub = tokenizeFoilLine(dtMatch[4], mode);
            for (const t of sub) {
              tokens.push({ ...t, start: cur + t.start, end: cur + t.end });
            }
          }
        } else {
          push("doc", i, n);
        }
        break;
      }
      if (next === "'") {
        // Multi-tick raw span: count opening ticks, scan for matching run on this line
        const s = i;
        let ticks = 0;
        while (i < n && line[i] === "'") {
          ticks++;
          i++;
        }
        const closer = "'".repeat(ticks);
        const closeIdx = line.indexOf(closer, i);
        if (closeIdx !== -1) {
          i = closeIdx + ticks;
        } else {
          i = n;
        }
        push("string", s, i);
        continue;
      }
      // Quip / aura literal ('ready, '/stdlib/base, '0x1f, '@h1.m30)
      const s = i;
      i++;
      while (i < n && line[i] !== " " && line[i] !== "\t" && !"()[]{}".includes(line[i])) {
        i++;
      }
      push("quip", s, i);
      continue;
    }

    // Double-quoted cord / tape ("" escapes a quote; backslashes are literal!)
    if (ch === '"') {
      const s = i;
      i++;
      while (i < n) {
        if (line[i] === '"') {
          if (line[i + 1] === '"') {
            i += 2;
            continue;
          }
          i++;
          break;
        }
        i++;
      }
      push("string", s, i);
      continue;
    }

    // Brackets (color-matched to Rex paren/brack/curly)
    if ("()[]{}".includes(ch)) {
      push(bracketClass(ch), i, i + 1);
      i++;
      continue;
    }

    // Relative anchor + attached name (./some, ./ok, ,/rect, :/dot)
    if ((ch === "." || ch === "," || ch === ":") && line[i + 1] === "/") {
      const s = i;
      i += 2;
      push("anchor", s, i);
      if (i < n && isWordChar(line[i])) {
        const ns = i;
        while (i < n && isWordChar(line[i])) i++;
        push("ctor", ns, i);
      }
      continue;
    }

    // Direct field access (..field) or UFCS method (.method) when attached to word
    if (ch === "." && (isWordChar(line[i + 1]) || (line[i + 1] === "." && isWordChar(line[i + 2])))) {
      const s = i;
      const dbl = line[i + 1] === ".";
      i += dbl ? 2 : 1;
      push("rune", s, i);
      const ns = i;
      while (i < n && isWordChar(line[i])) i++;
      push(dbl ? "field" : "method", ns, i);
      continue;
    }

    // Runes (contiguous run of Rex rune characters)
    if (RUNE_CHARS.has(ch)) {
      const s = i;
      while (i < n && RUNE_CHARS.has(line[i])) i++;
      const rune = line.slice(s, i);
      const cls = mode === "rex" ? "rune" : classifyRune(rune);
      push(cls, s, i);

      // Highlight declaration name right after `+ `
      if (mode === "foil" && rune === "+" && line[i] === " ") {
        const ws = i;
        while (i < n && line[i] === " ") i++;
        push("ws", ws, i);
        if (i < n && isWordChar(line[i])) {
          const ns = i;
          while (i < n && isWordChar(line[i])) i++;
          push("decl-name", ns, i);
        }
      }
      continue;
    }

    // Words & Numbers
    if (isWordChar(ch)) {
      const s = i;
      let allDigits = true;
      while (i < n && isWordChar(line[i])) {
        if (!isDigit(line[i])) allDigits = false;
        i++;
      }
      const word = line.slice(s, i);
      if (allDigits) {
        push("number", s, i);
      } else if (word === "_") {
        push("wild", s, i);
      } else if (mode === "foil" && FOIL_TYPES.has(word)) {
        push("type", s, i);
      } else if (mode === "foil" && FOIL_BUILTINS.has(word)) {
        push("builtin", s, i);
      } else if (mode === "foil" && line[i] === "=" && line[i + 1] !== "=") {
        // Parameter / field / pattern binder name before `=`
        push("param", s, i);
      } else {
        push("ident", s, i);
      }
      continue;
    }

    // Any other char (e.g. non-ASCII)
    push("plain", i, i + 1);
    i++;
  }

  return tokens;
}

/**
 * Highlight multi-line Foil or Rex source into HTML, optionally marking
 * active line, error lines, and matched bracket offsets.
 */
export function highlightCodeHtml(source, opts = {}) {
  const {
    mode = "foil",
    errorLines = null,
    activeLine = -1,
    matchOffsets = null,
  } = opts;
  const lines = String(source ?? "").split("\n");
  let offset = 0;

  return lines
    .map((line, idx) => {
      const lineNum = idx + 1;
      const toks = tokenizeFoilLine(line, mode);
      let html = "";
      for (const t of toks) {
        const absStart = offset + t.start;
        if (matchOffsets && t.end - t.start === 1 && matchOffsets.has(absStart)) {
          html += `<span class="tok-${t.type} tok-br-match">${escapeHtml(t.text)}</span>`;
        } else if (t.type === "ws" || t.type === "plain") {
          html += escapeHtml(t.text);
        } else {
          html += span(t.type, t.text);
        }
      }
      offset += line.length + 1;

      const classes = ["hl-line"];
      if (lineNum === activeLine) classes.push("is-active");
      if (errorLines && errorLines.has(lineNum)) classes.push("is-error");
      // Empty lines need a zero-width/newline sentinel so pre height matches textarea exactly
      return `<span class="${classes.join(" ")}">${html || "&#8203;"}</span>`;
    })
    .join("\n");
}

/**
 * Find matching bracket positions near the caret offset (returns Set of offsets or null).
 */
export function findMatchingBrackets(source, caretPos) {
  const pairs = { "(": ")", "[": "]", "{": "}" };
  const rev = { ")": "(", "]": "[", "}": "{" };
  const candidates = [caretPos, caretPos - 1];

  for (const pos of candidates) {
    if (pos < 0 || pos >= source.length) continue;
    const ch = source[pos];
    if (pairs[ch]) {
      const target = pairs[ch];
      let depth = 0;
      for (let i = pos; i < source.length; i++) {
        if (source[i] === ch) depth++;
        else if (source[i] === target) {
          depth--;
          if (depth === 0) return new Set([pos, i]);
        }
      }
      return new Set([pos]);
    }
    if (rev[ch]) {
      const target = rev[ch];
      let depth = 0;
      for (let i = pos; i >= 0; i--) {
        if (source[i] === ch) depth++;
        else if (source[i] === target) {
          depth--;
          if (depth === 0) return new Set([i, pos]);
        }
      }
      return new Set([pos]);
    }
  }
  return null;
}

/**
 * Lightweight shell command highlighter for `sh` code fences.
 */
export function highlightShellHtml(source) {
  return String(source ?? "")
    .split("\n")
    .map((line) => {
      if (line.trimStart().startsWith("#")) {
        return `<span class="hl-line">${span("comment", line)}</span>`;
      }
      const parts = line.split(/(\s+)/);
      let firstWord = true;
      const html = parts
        .map((part) => {
          if (!part || /^\s+$/.test(part)) return escapeHtml(part);
          if (firstWord) {
            firstWord = false;
            return span("decl-name", part);
          }
          if (part.startsWith("-")) return span("bind", part);
          if (part.startsWith('"') || part.startsWith("'")) return span("string", part);
          if (/^0x[0-9a-fA-F]+$|^\d+$/.test(part)) return span("number", part);
          if (part.includes("/")) return span("quip", part);
          return escapeHtml(part);
        })
        .join("");
      return `<span class="hl-line">${html || "&#8203;"}</span>`;
    })
    .join("\n");
}
