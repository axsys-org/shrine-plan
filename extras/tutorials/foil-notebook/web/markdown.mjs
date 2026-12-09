/**
 * Markdown prose renderer component for tutorial blocks.
 * Syntax-highlights static `foil`, `rex`, and `sh` fences via highlight.mjs
 * and styles Layout Notes / Important / Watch Out / Preview callouts.
 */

import { h, memo, useMemo } from "./vdom.mjs";
import { escapeHtml, highlightCodeHtml, highlightShellHtml } from "./highlight.mjs";

export function slugify(text) {
  return text
    .toLowerCase()
    .replace(/`/g, "")
    .replace(/[^a-z0-9\s-]/g, "")
    .trim()
    .replace(/\s+/g, "-");
}

function renderInline(raw) {
  const spans = [];
  let s = raw.replace(/`([^`]+)`/g, (_m, code) => {
    const idx = spans.length;
    spans.push(`<code>${escapeHtml(code)}</code>`);
    return `\u0000CODE${idx}\u0000`;
  });

  s = escapeHtml(s);

  s = s.replace(/\$([^$]+)\$/g, (_m, expr) => {
    const pretty = expr.replace(/\\ge/g, "≥").replace(/\\le/g, "≤").replace(/\\ne/g, "≠");
    return `<span class="math">${pretty}</span>`;
  });

  s = s.replace(/\[([^\]]+)\]\(([^)]+)\)/g, (_m, label, href) => {
    if (href.startsWith("#")) return `<a href="${href}">${label}</a>`;
    if (href.startsWith("http://") || href.startsWith("https://")) {
      return `<a href="${href}" target="_blank" rel="noopener">${label}</a>`;
    }
    return `<span class="repo-link" title="${href}">${label}</span>`;
  });

  s = s.replace(/\*\*([^*]+)\*\*/g, "<strong>$1</strong>");
  s = s.replace(/(^|[^*])\*([^*\n]+)\*/g, "$1<em>$2</em>");

  s = s.replace(/\u0000CODE(\d+)\u0000/g, (_m, i) => spans[Number(i)]);
  return s;
}

function splitTableRow(line) {
  const trimmed = line.trim().replace(/^\|/, "").replace(/\|$/, "");
  const cells = [];
  let cur = "";
  for (let i = 0; i < trimmed.length; i++) {
    if (trimmed[i] === "\\" && trimmed[i + 1] === "|") {
      cur += "|";
      i++;
    } else if (trimmed[i] === "|") {
      cells.push(cur.trim());
      cur = "";
    } else {
      cur += trimmed[i];
    }
  }
  cells.push(cur.trim());
  return cells;
}

function renderFenceHtml(lang, rawCode) {
  const l = (lang || "text").toLowerCase();
  if (l === "foil") {
    return `<pre class="lang-foil hl-pre"><code>${highlightCodeHtml(rawCode, { mode: "foil" })}</code></pre>`;
  }
  if (l === "rex") {
    return `<pre class="lang-rex hl-pre"><code>${highlightCodeHtml(rawCode, { mode: "rex" })}</code></pre>`;
  }
  if (l === "sh" || l === "bash") {
    return `<pre class="lang-sh hl-pre"><code>${highlightShellHtml(rawCode)}</code></pre>`;
  }
  return `<pre class="lang-${escapeHtml(l)}"><code>${escapeHtml(rawCode)}</code></pre>`;
}

export function renderMarkdownHtml(md) {
  const lines = md.split("\n");
  const out = [];
  let i = 0;

  while (i < lines.length) {
    const line = lines[i];

    if (/^\s*$/.test(line)) {
      i++;
      continue;
    }

    if (/^---\s*$/.test(line)) {
      out.push("<hr />");
      i++;
      continue;
    }

    const hm = line.match(/^(#{1,4})\s+(.*)$/);
    if (hm) {
      const level = hm[1].length;
      const title = hm[2].trim();
      const id = slugify(title);
      out.push(`<h${level} id="${id}">${renderInline(title)}</h${level}>`);
      i++;
      continue;
    }

    const fm = line.match(/^```(\w*)\s*$/);
    if (fm) {
      const lang = fm[1] || "text";
      const code = [];
      i++;
      while (i < lines.length && !/^```\s*$/.test(lines[i])) {
        code.push(lines[i]);
        i++;
      }
      i++;
      out.push(renderFenceHtml(lang, code.join("\n")));
      continue;
    }

    if (/^>\s?/.test(line)) {
      const bqLines = [];
      while (i < lines.length && /^>\s?/.test(lines[i])) {
        bqLines.push(lines[i].replace(/^>\s?/, ""));
        i++;
      }
      const bqText = bqLines.join("\n");
      let cls = "";
      if (/^\*\*(?:Important|Watch out)/.test(bqText.trim())) cls = "callout-warn";
      else if (/^\*\*Coming in full Foil/.test(bqText.trim())) cls = "callout-preview";
      out.push(`<blockquote class="${cls}">${renderMarkdownHtml(bqText)}</blockquote>`);
      continue;
    }

    if (line.trim().startsWith("|") && i + 1 < lines.length && /^\|\s*[-:]+/.test(lines[i + 1].trim())) {
      const headers = splitTableRow(line);
      i += 2;
      const rows = [];
      while (i < lines.length && lines[i].trim().startsWith("|")) {
        rows.push(splitTableRow(lines[i]));
        i++;
      }
      const thead = `<thead><tr>${headers.map((hd) => `<th>${renderInline(hd)}</th>`).join("")}</tr></thead>`;
      const tbody = `<tbody>${rows
        .map((r) => `<tr>${r.map((c) => `<td>${renderInline(c)}</td>`).join("")}</tr>`)
        .join("")}</tbody>`;
      out.push(`<div class="table-wrap"><table>${thead}${tbody}</table></div>`);
      continue;
    }

    const listMatch = line.match(/^(\s*)([-*]|\d+\.)\s+(.*)$/);
    if (listMatch) {
      const ordered = /\d+\./.test(listMatch[2]);
      const tag = ordered ? "ol" : "ul";
      const items = [];
      while (i < lines.length) {
        const lm = lines[i].match(/^(\s*)([-*]|\d+\.)\s+(.*)$/);
        if (!lm || (/\d+\./.test(lm[2]) !== ordered && lm[1].length === 0)) break;
        const itemLines = [lm[3]];
        i++;
        while (i < lines.length) {
          const next = lines[i];
          if (/^\s*$/.test(next)) {
            if (i + 1 < lines.length && /^\s{2,}/.test(lines[i + 1])) {
              itemLines.push("");
              i++;
              continue;
            }
            break;
          }
          if (/^(\s*)([-*]|\d+\.)\s+/.test(next) && next.match(/^ */)[0].length <= lm[1].length) break;
          if (/^#{1,4}\s+|^---\s*$|^>\s?|^```/.test(next)) break;
          itemLines.push(next.replace(/^ {1,4}/, ""));
          i++;
        }
        const itemText = itemLines.join("\n");
        const hasBlock = /\n```|\n[-*]\s|\n\n/.test(itemText);
        items.push(`<li>${hasBlock ? renderMarkdownHtml(itemText) : renderInline(itemText)}</li>`);
      }
      out.push(`<${tag}>${items.join("")}</${tag}>`);
      continue;
    }

    const para = [];
    while (
      i < lines.length &&
      !/^\s*$/.test(lines[i]) &&
      !/^(#{1,4}\s+|---\s*$|```|>\s?|\|\s)/.test(lines[i]) &&
      !/^(\s*)([-*]|\d+\.)\s+/.test(lines[i])
    ) {
      para.push(lines[i]);
      i++;
    }
    if (para.length > 0) {
      out.push(`<p>${renderInline(para.join(" "))}</p>`);
    } else {
      i++;
    }
  }

  return out.join("\n");
}

export const MarkdownBlock = memo(function MarkdownBlock({ text }) {
  const html = useMemo(() => renderMarkdownHtml(text), [text]);
  return h("div", { className: "md-block", dangerouslySetInnerHTML: { __html: html } });
});
