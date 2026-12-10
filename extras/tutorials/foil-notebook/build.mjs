#!/usr/bin/env node
/**
 * Build the static Foil Tutorial Live Notebook website into dist/.
 *
 * Steps:
 *   1. Locate native `wisp` and `enki-wasm` browser assets (via env or nix).
 *   2. Compile backend/foil-notebook.rvr + backend/nb-base.foil once with
 *      `wisp --text-hash` and collect the reachable .plan pin closure into
 *      dist/foil-notebook-bundle.json.gz (~1.6 MB).
 *   3. Bundle the minimal Foil stdlib/sys sources into dist/foil-sources.json.
 *   4. Parse extras/tutorials/foil.md into dist/tutorial.json (attaching live
 *      Foil cells and Act IV Rex inspector cells).
 *   5. Copy wisp.wasm, jplan-host.mjs, and web/ assets into dist/.
 */

import { cp, mkdir, mkdtemp, readFile, readdir, rm, stat, writeFile } from "node:fs/promises";
import { tmpdir } from "node:os";
import { dirname, join, resolve } from "node:path";
import { spawnSync } from "node:child_process";
import { gzipSync } from "node:zlib";
import { fileURLToPath, pathToFileURL } from "node:url";
import { FOIL_CELL_CONFIGS, REX_INSPECTOR_CELLS } from "./cell-meta.mjs";
import { MemorySilo } from "./web/memory-silo.mjs";

const HERE = dirname(fileURLToPath(import.meta.url));
const REPO_ROOT = resolve(HERE, "../../..");
const REAVER_SRC = join(REPO_ROOT, "src");
const SHRINE_UI = join(REPO_ROOT, "extras/shrine-ui");
const TUTORIAL_MD = join(REPO_ROOT, "extras/tutorials/foil.md");
const DIST = join(HERE, "dist");

function execChecked(cmd, args, opts = {}) {
  const res = spawnSync(cmd, args, {
    encoding: "utf8",
    maxBuffer: 64 * 1024 * 1024,
    ...opts,
  });
  if (res.error) throw res.error;
  return res;
}

function resolveNixStoreOut(attr) {
  const res = execChecked("nix", ["build", `${REPO_ROOT}#${attr}`, "--no-link", "--print-out-paths"]);
  if (res.status !== 0) {
    throw new Error(`nix build .#${attr} failed:\n${res.stderr}`);
  }
  return res.stdout.trim().split("\n").pop();
}

async function resolveBinaries() {
  let nativeWisp = process.env.WISP;
  if (!nativeWisp) {
    const out = resolveNixStoreOut("runtime");
    nativeWisp = join(out, "bin", "wisp");
  }
  let wasmShareDir = process.env.ENKI_WASM_DIR;
  if (!wasmShareDir) {
    const out = resolveNixStoreOut("runtime-wasm");
    wasmShareDir = join(out, "share", "enki", "browser");
  }
  // Verify both exist
  await stat(nativeWisp);
  await stat(join(wasmShareDir, "wisp.wasm"));
  await stat(join(wasmShareDir, "jplan-host.mjs"));
  return { nativeWisp, wasmShareDir };
}

async function buildPlanBundle(nativeWisp) {
  const temp = await mkdtemp(join(tmpdir(), "foil-nb-build-"));
  const work = join(temp, "src");
  try {
    await mkdir(work, { recursive: true });
    for (const sub of ["plan", "reaver"]) {
      await cp(join(REAVER_SRC, sub), join(work, sub), { recursive: true });
    }
    await cp(join(REAVER_SRC, "foil", "sys"), join(work, "foil", "sys"), { recursive: true });
    await mkdir(join(work, "foil", "stdlib"), { recursive: true });
    await cp(join(REAVER_SRC, "foil", "types.foil"), join(work, "foil", "types.foil"));
    await cp(join(REAVER_SRC, "foil", "stdlib", "rex.foil"), join(work, "foil", "stdlib", "rex.foil"));
    await cp(join(HERE, "backend", "nb-base.foil"), join(work, "foil", "stdlib", "base.foil"));
    await cp(join(HERE, "backend", "foil-notebook.rvr"), join(work, "reaver", "foil-notebook.rvr"));
    await mkdir(join(work, "snap"), { recursive: true });

    // Strip (Install compile) in the temporary copy so --text-hash snapshots
    // remain portable across native and wasm32 (mirrors enki's compile-jplan-demo.mjs).
    const reaverPlanPath = join(work, "plan", "reaver.plan");
    let reaverPlan = await readFile(reaverPlanPath, "utf8");
    reaverPlan = reaverPlan
      .replace("(bplan (Install compiler))", "")
      .replace('((#pin "B") ("Install" compile))', "")
      .replace("(Seq (Install compile)\n", "(Seq 0\n");
    await writeFile(reaverPlanPath, reaverPlan, "utf8");

    const t0 = Date.now();
    const boot = execChecked(nativeWisp, ["--text-hash", "--file-root", work, join(work, "plan"), "reaver", "main"], {
      cwd: work,
    });
    if (boot.status !== 0) {
      throw new Error(`Reaver boot failed:\n${boot.stderr}`);
    }
    console.log(`[build] Native Reaver boot: ${Date.now() - t0}ms`);

    const t1 = Date.now();
    const compileInput = `(#bind std (#module std))
(#import std)
(#bind nb (#module foil-notebook))
(Seq (print nb:pre-wire-report) (Seq (DeepSeq nb:pre-wire-state (Save (Pin nb:main))) (Recv 0)))
`;
    const comp = execChecked(nativeWisp, ["--text-hash", "--file-root", work, "snap", "root", "_"], {
      cwd: work,
      input: compileInput,
    });
    if (!comp.stderr.includes("deadlock")) {
      throw new Error(`Notebook compile failed:\n${comp.stderr.slice(-2000)}`);
    }
    console.log(`[build] Pre-compiled Foil backend + stdlib: ${Date.now() - t1}ms`);

    const rootLines = (await readFile(join(work, "snap", "root.plan"), "utf8")).trim().split("\n");
    const mainHash = rootLines.at(-1).match(/^@([1-9A-HJ-NP-Za-km-z]+)$/)?.[1];
    if (!mainHash) throw new Error(`Missing root pin hash in snap/root.plan: ${rootLines.at(-1)}`);

    const pins = {};
    const pending = [mainHash];
    let rawBytes = 0;
    while (pending.length > 0) {
      const h = pending.pop();
      if (h in pins) continue;
      const txt = await readFile(join(work, "snap", `${h}.plan`), "utf8");
      pins[h] = txt;
      rawBytes += Buffer.byteLength(txt);
      for (const m of txt.matchAll(/^@([1-9A-HJ-NP-Za-km-z]+)(?:\s|$)/gm)) {
        pending.push(m[1]);
      }
    }

    // Collect minimal Foil source files needed for foil-publication's file-cache checks.
    const foilSources = {};
    async function collectFoil(dir, prefix) {
      for (const e of await readdir(dir, { withFileTypes: true })) {
        const p = join(dir, e.name);
        if (e.isDirectory()) await collectFoil(p, `${prefix}/${e.name}`);
        else if (e.isFile()) foilSources[`${prefix}/${e.name}`] = await readFile(p, "utf8");
      }
    }
    await collectFoil(join(work, "foil"), "reaver/src/foil");

    console.log(
      `[build] Closure: ${Object.keys(pins).length} pins (${(rawBytes / 1024 / 1024).toFixed(2)} MB raw)`,
    );
    return { bundle: { root: mainHash, pins }, foilSources };
  } finally {
    await rm(temp, { recursive: true, force: true });
  }
}

function slugify(text) {
  return text
    .toLowerCase()
    .replace(/`/g, "")
    .replace(/[^a-z0-9\s-]/g, "")
    .trim()
    .replace(/\s+/g, "-");
}

function findFoilCellConfig(code) {
  const trimmed = code.trimStart();
  for (const cfg of FOIL_CELL_CONFIGS) {
    if (trimmed.startsWith(cfg.match)) return cfg;
  }
  return null;
}

/**
 * Parse extras/tutorials/foil.md into an ordered sequence of notebook blocks:
 *   - { type: "markdown", text }
 *   - { type: "foil-cell", id, title, code, preamble, preambleLabel, defaultExpr, hasTests, hint, inBlockquote }
 *   - { type: "rex-cell", id, title, defaultMode, defaultSource, presets }
 * Plus a structured table of contents derived from ## / ### headings.
 */
function parseTutorialMarkdown(md) {
  const lines = md.replace(/\r\n/g, "\n").split("\n");
  const blocks = [];
  const toc = [];
  const rexByHeading = new Map(REX_INSPECTOR_CELLS.map((c) => [c.afterHeading, c]));
  const insertedRex = new Set();

  let mdBuf = [];
  let inContentsSection = false;
  let currentSubheading = null;

  const flushMd = () => {
    const text = mdBuf.join("\n").trim();
    if (text) blocks.push({ type: "markdown", text });
    mdBuf = [];
  };

  const maybeInsertRexForHeading = (headingText) => {
    if (!headingText) return;
    const cfg = rexByHeading.get(headingText);
    if (cfg && !insertedRex.has(cfg.id)) {
      flushMd();
      blocks.push({ type: "rex-cell", ...cfg });
      insertedRex.add(cfg.id);
    }
  };

  let i = 0;
  while (i < lines.length) {
    const line = lines[i];

    // Skip the static Markdown "## Contents" list because the notebook provides a live sidebar TOC.
    if (/^##\s+Contents\s*$/.test(line)) {
      flushMd();
      inContentsSection = true;
      i++;
      continue;
    }
    if (inContentsSection) {
      if (/^---\s*$/.test(line)) {
        inContentsSection = false;
        i++;
        continue;
      }
      if (/^##\s+/.test(line)) {
        inContentsSection = false;
        // fall through to process heading
      } else {
        i++;
        continue;
      }
    }

    // Track headings for TOC and Act IV Rex inspector injection.
    const hm = line.match(/^(#{1,4})\s+(.*)$/);
    if (hm) {
      const level = hm[1].length;
      const title = hm[2].trim();
      // Before starting a new heading at level <= 4, if the previous heading has a Rex inspector, insert it at the end of that section!
      if (currentSubheading) {
        maybeInsertRexForHeading(currentSubheading);
        currentSubheading = null;
      }
      if (level === 2 || level === 3) {
        toc.push({ level, title, id: slugify(title) });
      }
      if (rexByHeading.has(title)) {
        currentSubheading = title;
      }
      mdBuf.push(line);
      i++;
      continue;
    }

    // Detect fenced code blocks (including indented or blockquoted ```foil blocks).
    const fenceMatch = line.match(/^(\s*(?:>\s*)?)```(\w*)\s*$/);
    if (fenceMatch) {
      const prefix = fenceMatch[1];
      const lang = fenceMatch[2];
      const isBq = prefix.includes(">");
      const codeLines = [];
      let j = i + 1;
      while (j < lines.length) {
        const l = lines[j];
        const stripped = isBq ? l.replace(/^\s*>\s?/, "") : l;
        if (/^\s*```\s*$/.test(stripped)) break;
        codeLines.push(stripped);
        j++;
      }
      if (j < lines.length && lang === "foil") {
        // Dedent list-indented foil blocks (e.g. 3 spaces under "1. ...") while preserving relative Foil column layout
        // Notice: top-level Foil declarations start with 1 leading space (` + name`) or 0 (`~~ next`).
        const rawCode = codeLines.join("\n");
        const cfg = findFoilCellConfig(rawCode);
        if (cfg && !cfg.staticOnly) {
          // Normalize uniform outer markdown list indentation (e.g. 3 spaces in Ch 5 / Ch 7 / Ch 8)
          const nonEmpty = codeLines.filter((l) => l.trim().length > 0);
          let minIndent = Math.min(...nonEmpty.map((l) => l.match(/^ */)[0].length));
          // Keep 1 space if the block starts with `+` (Foil style), or 3 spaces if it's a body snippet (`= first` / `? s`)
          const keepIndent =
            cfg.match.startsWith("= ") || cfg.match.startsWith("? ")
              ? 3
              : cfg.match.startsWith("~~")
                ? 0
                : 1;
          const strip = Math.max(0, minIndent - keepIndent);
          const cleanCode = codeLines.map((l) => (l.length >= strip ? l.slice(strip) : l)).join("\n");

          flushMd();
          blocks.push({
            type: "foil-cell",
            id: cfg.id,
            title: cfg.title,
            code: cleanCode,
            preamble: cfg.preamble,
            preambleLabel: cfg.preambleLabel,
            defaultExpr: cfg.defaultExpr ?? "",
            quickExprs: cfg.quickExprs ?? [],
            hasTests: Boolean(cfg.hasTests),
            hint: cfg.hint ?? "",
            inBlockquote: isBq,
          });
          i = j + 1;
          continue;
        }
      }
      // Keep non-runnable / text / sh code blocks in markdown
      for (let k = i; k <= Math.min(j, lines.length - 1); k++) {
        mdBuf.push(lines[k]);
      }
      i = j + 1;
      continue;
    }

    mdBuf.push(line);
    i++;
  }

  if (currentSubheading) {
    maybeInsertRexForHeading(currentSubheading);
  }
  flushMd();

  const foilCount = blocks.filter((b) => b.type === "foil-cell").length;
  const rexCount = blocks.filter((b) => b.type === "rex-cell").length;
  console.log(`[build] Parsed foil.md -> ${blocks.length} blocks (${foilCount} Foil cells, ${rexCount} Rex cells, ${toc.length} TOC entries)`);
  if (insertedRex.size !== REX_INSPECTOR_CELLS.length) {
    const missing = REX_INSPECTOR_CELLS.filter((c) => !insertedRex.has(c.id)).map((c) => c.id);
    throw new Error(`Unmatched Rex inspector cells: ${missing.join(", ")}`);
  }
  return { toc, blocks };
}

function foilStr(s) {
  return JSON.stringify(String(s ?? ""));
}

function generateNbDataFoil(tutorial) {
  const foilCells = tutorial.blocks.filter((b) => b.type === "foil-cell");
  const allCells = tutorial.blocks.filter((b) => b.type === "foil-cell" || b.type === "rex-cell");
  const tocLines = tutorial.toc
    .map((t) => `     (toc_item ${foilStr(t.id)} ${foilStr(t.title)})`)
    .join("\n");
  const cellIds = allCells.map((c) => foilStr(c.id)).join(" ");
  return `~~ next
-* '/sys/types

 ' Generated at build time from tutorial.json for notebook_ui.foil.

 + toc_item
   @ id=str title=str

 + toc_items
   ^ row[toc_item]
   [
${tocLines}
   ]

 + cell_ids
   ^ row[str]
   [${cellIds}]

 + total_foil_cells
   ^ str
   ${foilStr(foilCells.length)}
`;
}

async function buildNotebookUiBundle(nativeWisp, tutorial) {
  const temp = await mkdtemp(join(tmpdir(), "foil-nb-ui-build-"));
  const work = join(temp, "src");
  try {
    await mkdir(work, { recursive: true });
    for (const sub of ["plan", "reaver"]) {
      await cp(join(REAVER_SRC, sub), join(work, sub), { recursive: true });
    }
    await cp(join(REAVER_SRC, "foil", "sys"), join(work, "foil", "sys"), { recursive: true });
    await mkdir(join(work, "foil", "stdlib"), { recursive: true });
    await cp(join(REAVER_SRC, "foil", "types.foil"), join(work, "foil", "types.foil"));
    await cp(join(SHRINE_UI, "foil", "ui.foil"), join(work, "foil", "ui.foil"));
    await writeFile(join(work, "foil", "nb_data.foil"), generateNbDataFoil(tutorial), "utf8");
    await cp(join(HERE, "foil", "notebook_ui.foil"), join(work, "foil", "notebook_ui.foil"));
    await cp(join(SHRINE_UI, "backend", "pug-dsl.rvr"), join(work, "reaver", "pug-dsl.rvr"));
    await cp(join(SHRINE_UI, "backend", "shrine-app-host.rvr"), join(work, "reaver", "shrine-app-host.rvr"));
    await writeFile(join(work, "target_apps.txt"), "notebook_ui");
    await mkdir(join(work, "snap"), { recursive: true });

    const reaverPlanPath = join(work, "plan", "reaver.plan");
    let reaverPlan = await readFile(reaverPlanPath, "utf8");
    reaverPlan = reaverPlan
      .replace("(bplan (Install compiler))", "")
      .replace('((#pin "B") ("Install" compile))', "")
      .replace("(Seq (Install compile)\n", "(Seq 0\n");
    await writeFile(reaverPlanPath, reaverPlan, "utf8");

    const boot = execChecked(nativeWisp, ["--text-hash", "--file-root", work, join(work, "plan"), "reaver", "main"], {
      cwd: work,
    });
    if (boot.status !== 0) throw new Error(`UI Reaver boot failed:\n${boot.stderr}`);

    const t1 = Date.now();
    const compileInput = `(#bind std (#module std))
(#import std)
(#bind h (#module shrine-app-host))
(Seq (DeepSeq h:compiled-apps (DeepSeq h:ui-to-json (DeepSeq h:ui-to-html (Save (Pin h:main))))) (Recv 0))
`;
    const comp = execChecked(nativeWisp, ["--text-hash", "--file-root", work, "snap", "root", "_"], {
      cwd: work,
      input: compileInput,
    });
    if (!comp.stderr.includes("deadlock")) {
      const diagMatches = [...comp.stderr.matchAll(/\(0 "in-decl"[\s\S]{0,600}/g)].map((m) => m[0]);
      const snippet = diagMatches.length > 0 ? diagMatches.join("\n---\n").slice(0, 3500) : comp.stderr.slice(-2500);
      throw new Error(`notebook_ui.foil compile failed:\n${snippet}`);
    }
    const rootLines = (await readFile(join(work, "snap", "root.plan"), "utf8")).trim().split("\n");
    const rootHash = rootLines.at(-1).match(/^@([1-9A-HJ-NP-Za-km-z]+)$/)?.[1];
    const pins = {};
    const pending = [rootHash];
    let rawBytes = 0;
    while (pending.length > 0) {
      const h = pending.pop();
      if (h in pins) continue;
      const txt = await readFile(join(work, "snap", `${h}.plan`), "utf8");
      pins[h] = txt;
      rawBytes += Buffer.byteLength(txt);
      for (const m of txt.matchAll(/^@([1-9A-HJ-NP-Za-km-z]+)(?:\s|$)/gm)) pending.push(m[1]);
    }
    console.log(
      `[build] Compiled Foil notebook_ui.foil (~| pug_html): ${Object.keys(pins).length} pins (${(rawBytes / 1024).toFixed(1)} KB raw, ${Date.now() - t1}ms)`,
    );
    return { root: rootHash, apps: ["notebook_ui"], pins };
  } finally {
    await rm(temp, { recursive: true, force: true });
  }
}

async function packClosureToSiloBinary(bundle, wasmShareDir) {
  const t0 = Date.now();
  const wasmBytes = await readFile(join(wasmShareDir, "wisp.wasm"));
  const { JPlanHost } = await import(pathToFileURL(join(wasmShareDir, "jplan-host.mjs")).href);

  const encoder = new TextEncoder();
  const decoder = new TextDecoder();
  let instance = null;
  const jplanHost = new JPlanHost(() => instance.exports.memory);
  const silo = new MemorySilo(() => instance.exports.memory);
  const u8 = () => new Uint8Array(instance.exports.memory.buffer);
  const dv = () => new DataView(instance.exports.memory.buffer);

  const { instance: inst } = await WebAssembly.instantiate(wasmBytes, {
    enki: { ...jplanHost.imports(), ...silo.imports() },
    wasi_snapshot_preview1: {
      args_get: () => 0,
      args_sizes_get: (a, b) => {
        dv().setUint32(a, 0, true);
        dv().setUint32(b, 0, true);
        return 0;
      },
      environ_get: () => 0,
      environ_sizes_get: (a, b) => {
        dv().setUint32(a, 0, true);
        dv().setUint32(b, 0, true);
        return 0;
      },
      clock_time_get: (_i, _p, out) => {
        dv().setBigUint64(out, BigInt(Date.now()) * 1000000n, true);
        return 0;
      },
      fd_close: () => 0,
      fd_fdstat_get: () => 8,
      fd_fdstat_set_flags: () => 0,
      fd_filestat_get: () => 8,
      fd_prestat_get: () => 8,
      fd_prestat_dir_name: () => 8,
      fd_read: () => 8,
      fd_seek: () => 8,
      fd_sync: () => 0,
      fd_write: (_f, iovs, len, nw) => {
        let tot = 0;
        for (let i = 0; i < len; i++) tot += dv().getUint32(iovs + i * 8 + 4, true);
        dv().setUint32(nw, tot, true);
        return 0;
      },
      proc_exit: (c) => {
        throw new Error(`wisp proc_exit(${c})`);
      },
      poll_oneoff: () => 52,
      random_get: (p, l) => {
        crypto.getRandomValues(u8().subarray(p, p + l));
        return 0;
      },
      path_create_directory: () => 8,
      path_filestat_get: () => 8,
      path_open: () => 8,
      path_readlink: () => 8,
      path_remove_directory: () => 8,
      path_rename: () => 8,
      path_symlink: () => 8,
      path_unlink_file: () => 8,
    },
  });
  instance = inst;

  const alloc = (bytes, nul = false) => {
    const p = instance.exports.wisp_alloc(bytes.length + (nul ? 1 : 0));
    u8().set(bytes, p);
    if (nul) u8()[p + bytes.length] = 0;
    return p;
  };
  const free = (p, n) => instance.exports.wisp_free(p, n);
  const mount = (path, text) => {
    const pb = encoder.encode(path);
    const db = encoder.encode(text);
    const pp = alloc(pb);
    const dp = alloc(db);
    try {
      const rc = instance.exports.wisp_mount_file(pp, pb.length, dp, db.length, 1n);
      if (rc !== 0) throw new Error(`wisp_mount_file failed for ${path}`);
    } finally {
      free(pp, pb.length);
      free(dp, db.length);
    }
  };

  mount("snap/seed.plan", `((#pin 66) ("Install" 0))\n@${bundle.root}\n((#pin 66) ("Save" _))\n`);
  for (const [h, txt] of Object.entries(bundle.pins)) {
    mount(`snap/${h}.plan`, txt);
  }
  instance.exports.wisp_set_persistent_store(1);
  instance.exports.wisp_set_input(0, 0);
  instance.exports.wisp_set_emit_top_level(0);
  const strs = ["snap", "seed", ""];
  const ptrs = strs.map((s) => alloc(encoder.encode(s), true));
  const argv = instance.exports.wisp_alloc(4);
  try {
    const rc = instance.exports.wisp_run(ptrs[0], ptrs[1], ptrs[2], 0, argv);
    if (rc !== 0) {
      const errPtr = instance.exports.wisp_error_ptr();
      const errLen = instance.exports.wisp_error_len();
      const err = decoder.decode(u8().slice(errPtr, errPtr + errLen));
      throw new Error(`Binary Silo seed failed (rc=${rc}): ${err}`);
    }
  } finally {
    ptrs.forEach((p, i) => free(p, encoder.encode(strs[i]).length + 1));
    free(argv, 4);
  }

  const bin = silo.encodeBinary();
  console.log(
    `[build] Packed binary Silo cache: ${silo.objects.size} pins (${(bin.byteLength / 1024 / 1024).toFixed(2)} MB raw, ${Date.now() - t0}ms)`,
  );
  return bin;
}

async function main() {
  const skipPlan = process.argv.includes("--frontend-only");
  await mkdir(DIST, { recursive: true });

  const { nativeWisp, wasmShareDir } = await resolveBinaries();
  console.log(`[build] native wisp: ${nativeWisp}`);
  console.log(`[build] wasm share:  ${wasmShareDir}`);

  // Generate tutorial.json from extras/tutorials/foil.md first (needed by nb_data.foil)
  const md = await readFile(TUTORIAL_MD, "utf8");
  const tutorial = parseTutorialMarkdown(md);
  await writeFile(join(DIST, "tutorial.json"), JSON.stringify(tutorial), "utf8");

  if (!skipPlan) {
    const { bundle, foilSources } = await buildPlanBundle(nativeWisp);
    const siloBin = await packClosureToSiloBinary(bundle, wasmShareDir);
    const siloGz = gzipSync(siloBin, { level: 9 });
    await writeFile(join(DIST, "foil-notebook-silo.bin.gz"), siloGz);
    await writeFile(join(DIST, "foil-sources.json"), JSON.stringify(foilSources), "utf8");
    // Clean up obsolete text-hash bundle and native snaps dir if present
    await rm(join(DIST, "foil-notebook-bundle.json.gz"), { force: true });
    await rm(join(DIST, "snaps"), { recursive: true, force: true });
    console.log(
      `[build] Wrote dist/foil-notebook-silo.bin.gz (${(siloGz.length / 1024 / 1024).toFixed(2)} MB gzipped)`,
    );

    const uiBundle = await buildNotebookUiBundle(nativeWisp, tutorial);
    const uiGz = gzipSync(Buffer.from(JSON.stringify(uiBundle), "utf8"), { level: 9 });
    await writeFile(join(DIST, "notebook-ui-bundle.json.gz"), uiGz);
    console.log(`[build] Wrote dist/notebook-ui-bundle.json.gz (${(uiGz.length / 1024).toFixed(1)} KB gzipped)`);
  } else {
    console.log("[build] --frontend-only: keeping existing PLAN bundles");
  }

  // Copy WASM runtime assets from enki-wasm + shared protocol.mjs
  await cp(join(wasmShareDir, "wisp.wasm"), join(DIST, "wisp.wasm"));
  await cp(join(wasmShareDir, "jplan-host.mjs"), join(DIST, "jplan-host.mjs"));
  await cp(join(wasmShareDir, "wormhole-table.mjs"), join(DIST, "wormhole-table.mjs"));
  await cp(join(wasmShareDir, "silo-storage.mjs"), join(DIST, "silo-storage.mjs"));
  await cp(join(SHRINE_UI, "protocol.mjs"), join(DIST, "protocol.mjs"));

  // Copy static frontend assets
  const webDir = join(HERE, "web");
  for (const name of await readdir(webDir)) {
    await cp(join(webDir, name), join(DIST, name), { recursive: true });
  }

  console.log(`[build] Static site ready in ${DIST}`);
}

main().catch((err) => {
  console.error(err);
  process.exit(1);
});
