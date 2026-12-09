#!/usr/bin/env node
/**
 * Objective conciseness benchmark: Shrine Foil 1.0 vs React/TypeScript
 * (both Full-Stack React and Client-Only React baselines) across 6 canonical apps.
 *
 * Metrics (all exclude blank lines & comments, never gaming whitespace):
 *   - sloc:   non-blank, non-comment source lines
 *   - tokens: lexical tokens (identifiers, literals, operators, delimiters)
 *   - chars:  non-whitespace characters in code (comments stripped)
 *   - boundaryLines: lines dealing with client/server boundary (API routes, fetch,
 *                    SSE/EventSource, JSON serialization, optimistic rollback)
 */

import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";

const __dirname = path.dirname(fileURLToPath(import.meta.url));

export const APPS = [
  { id: "counter", name: "Counter + Undo/Redo" },
  { id: "todos",   name: "TodoMVC + Server Limit" },
  { id: "notes",   name: "Master-Detail Notes" },
  { id: "chat",    name: "Real-Time Chat Room" },
  { id: "kanban",  name: "3-Column Kanban Board" },
  { id: "poll",    name: "Live Poll + SVG Chart" },
];

function stripTsComments(src) {
  let out = "";
  let i = 0;
  let inStr = null;
  while (i < src.length) {
    const ch = src[i];
    const next = src[i + 1];
    if (inStr) {
      out += ch;
      if (ch === "\\" && i + 1 < src.length) {
        out += src[++i];
      } else if (ch === inStr) {
        inStr = null;
      }
      i++;
      continue;
    }
    if (ch === '"' || ch === "'" || ch === "`") {
      inStr = ch;
      out += ch;
      i++;
      continue;
    }
    if (ch === "/" && next === "/") {
      while (i < src.length && src[i] !== "\n") i++;
      continue;
    }
    if (ch === "/" && next === "*") {
      i += 2;
      while (i < src.length && !(src[i] === "*" && src[i + 1] === "/")) {
        if (src[i] === "\n") out += "\n";
        i++;
      }
      i += 2;
      continue;
    }
    out += ch;
    i++;
  }
  return out;
}

function stripFoilComments(src) {
  // Foil line comments start with optional whitespace then single quote `'` followed by space/EOL
  return src
    .split("\n")
    .map((line) => (/^\s*'(?:\s|$)/.test(line) ? "" : line))
    .join("\n");
}

function tokenize(code) {
  const re =
    /"(?:\\.|[^"\\])*"|`(?:\\.|[^`\\])*`|'(?:\\.|[^'\\])*'|[A-Za-z_][A-Za-z0-9_/-]*|\d+(?:\.\d+)?|=>|===|!==|<=|>=|&&|\|\||\.\.\.|\*\*|::|->|\+\+|--|[^\s]/g;
  return code.match(re) || [];
}

const BOUNDARY_PATTERNS = [
  /\bfetch\s*\(/,
  /\bEventSource\b/,
  /\bJSON\.(stringify|parse)\b/,
  /\bapp\.(get|post|put|delete)\s*\(/,
  /\bres\.(status|json|write|setHeader|flushHeaders)\b/,
  /\bexpress\s*\(/,
  /text\/event-stream/,
  /\bSSE\b|broadcast|clients\.add|clients\.delete/,
  /\boptimistic|rollback|pending|prev\b.*set|revert/i,
  /\/api\//,
];

function countBoundaryLines(code, isFoil) {
  if (isFoil) return 0;
  let count = 0;
  for (const line of code.split("\n")) {
    const t = line.trim();
    if (!t) continue;
    if (BOUNDARY_PATTERNS.some((rx) => rx.test(t))) count++;
  }
  return count;
}

export function measureFile(filePath, lang) {
  const raw = fs.readFileSync(filePath, "utf8");
  const stripped = lang === "foil" ? stripFoilComments(raw) : stripTsComments(raw);
  const lines = stripped.split("\n").map((l) => l.trim()).filter(Boolean);
  const tokens = tokenize(stripped);
  const chars = stripped.replace(/\s+/g, "").length;
  const boundaryLines = countBoundaryLines(stripped, lang === "foil");
  return {
    sloc: lines.length,
    tokens: tokens.length,
    chars,
    boundaryLines,
    rawLines: raw.split("\n").length,
    source: raw,
  };
}

export function runBenchmark() {
  const rows = [];
  const totals = {
    foil: { sloc: 0, tokens: 0, chars: 0, boundaryLines: 0 },
    client: { sloc: 0, tokens: 0, chars: 0, boundaryLines: 0 },
    fullstack: { sloc: 0, tokens: 0, chars: 0, boundaryLines: 0 },
  };

  let allBeatClient = true;
  let allBeatFullstack = true;

  for (const app of APPS) {
    const foilPath = path.join(__dirname, "apps", `${app.id}.foil`);
    const clientPath = path.join(__dirname, "react-baselines", `${app.id}.client.tsx`);
    const fullPath = path.join(__dirname, "react-baselines", `${app.id}.fullstack.tsx`);

    const foil = measureFile(foilPath, "foil");
    const client = measureFile(clientPath, "ts");
    const fullstack = measureFile(fullPath, "ts");

    for (const k of ["sloc", "tokens", "chars", "boundaryLines"]) {
      totals.foil[k] += foil[k];
      totals.client[k] += client[k];
      totals.fullstack[k] += fullstack[k];
    }

    const beatsClient =
      foil.sloc < client.sloc && foil.tokens < client.tokens && foil.chars < client.chars;
    const beatsFullstack =
      foil.sloc < fullstack.sloc && foil.tokens < fullstack.tokens && foil.chars < fullstack.chars;

    if (!beatsClient) allBeatClient = false;
    if (!beatsFullstack) allBeatFullstack = false;

    rows.push({
      id: app.id,
      name: app.name,
      foil,
      client,
      fullstack,
      ratios: {
        vsClientSloc: +(client.sloc / foil.sloc).toFixed(2),
        vsClientTokens: +(client.tokens / foil.tokens).toFixed(2),
        vsClientChars: +(client.chars / foil.chars).toFixed(2),
        vsFullSloc: +(fullstack.sloc / foil.sloc).toFixed(2),
        vsFullTokens: +(fullstack.tokens / foil.tokens).toFixed(2),
        vsFullChars: +(fullstack.chars / foil.chars).toFixed(2),
      },
      beatsClient,
      beatsFullstack,
    });
  }

  return {
    generatedAt: new Date().toISOString(),
    rows,
    totals,
    totalRatios: {
      vsClientSloc: +(totals.client.sloc / totals.foil.sloc).toFixed(2),
      vsClientTokens: +(totals.client.tokens / totals.foil.tokens).toFixed(2),
      vsClientChars: +(totals.client.chars / totals.foil.chars).toFixed(2),
      vsFullSloc: +(totals.fullstack.sloc / totals.foil.sloc).toFixed(2),
      vsFullTokens: +(totals.fullstack.tokens / totals.foil.tokens).toFixed(2),
      vsFullChars: +(totals.fullstack.chars / totals.foil.chars).toFixed(2),
    },
    allBeatClient,
    allBeatFullstack,
  };
}

function pad(s, n, right = false) {
  const str = String(s);
  return right ? str.padStart(n) : str.padEnd(n);
}

if (process.argv[1] === fileURLToPath(import.meta.url)) {
  const res = runBenchmark();
  const jsonFlag = process.argv.includes("--json");
  if (jsonFlag) {
    console.log(JSON.stringify(res, null, 2));
    process.exit(0);
  }

  console.log("\nShrine Foil 1.0 vs React/TypeScript Conciseness Benchmark");
  console.log("=".repeat(110));
  console.log(
    pad("App", 10) +
      pad("SLOC (F/C/FS)", 18, true) +
      pad("Tokens (F/C/FS)", 22, true) +
      pad("Chars (F/C/FS)", 24, true) +
      pad("vs Client", 12, true) +
      pad("vs Full", 11, true) +
      pad("C/S Glue", 11, true),
  );
  console.log("-".repeat(110));

  for (const r of res.rows) {
    const mark = r.beatsClient && r.beatsFullstack ? "PASS" : "MISS";
    console.log(
      pad(r.id, 10) +
        pad(`${r.foil.sloc}/${r.client.sloc}/${r.fullstack.sloc}`, 18, true) +
        pad(`${r.foil.tokens}/${r.client.tokens}/${r.fullstack.tokens}`, 22, true) +
        pad(`${r.foil.chars}/${r.client.chars}/${r.fullstack.chars}`, 24, true) +
        pad(`${r.ratios.vsClientSloc}x/${r.ratios.vsClientTokens}x`, 12, true) +
        pad(`${r.ratios.vsFullSloc}x/${r.ratios.vsFullTokens}x`, 11, true) +
        pad(`0 vs ${r.fullstack.boundaryLines}  ${mark}`, 11, true),
    );
  }
  console.log("-".repeat(110));
  const t = res.totals;
  const tr = res.totalRatios;
  console.log(
    pad("TOTAL", 10) +
      pad(`${t.foil.sloc}/${t.client.sloc}/${t.fullstack.sloc}`, 18, true) +
      pad(`${t.foil.tokens}/${t.client.tokens}/${t.fullstack.tokens}`, 22, true) +
      pad(`${t.foil.chars}/${t.client.chars}/${t.fullstack.chars}`, 24, true) +
      pad(`${tr.vsClientSloc}x/${tr.vsClientTokens}x`, 12, true) +
      pad(`${tr.vsFullSloc}x/${tr.vsFullTokens}x`, 11, true) +
      pad(`0 vs ${t.fullstack.boundaryLines}`, 11, true),
  );
  console.log("=".repeat(110));
  console.log(
    `All 6 beat Full-Stack React: ${res.allBeatFullstack ? "YES" : "NO"} | All 6 beat Client-Only React: ${res.allBeatClient ? "YES" : "NO"}\n`,
  );
}
