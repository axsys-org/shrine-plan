#!/usr/bin/env node
/**
 * Build the Shrine Reactive UI Subsystem (extras/shrine-ui/dist/):
 *   1. Boot native Reaver ONCE and compile ALL 6 Foil 1.0 apps (`apps/*.foil`)
 *      against `foil/ui.foil` in ONE single Foil publication pass via
 *      `backend/shrine-app-host.rvr`, stripping the entire Foil compiler!
 *   2. Write the deduplicated `.plan` closure into:
 *        - dist/apps-bundle.json.gz (for browser wisp.wasm optimistic execution)
 *        - dist/snaps/              (for native wisp SSR + authoritative server)
 *   3. Run bench.mjs to emit dist/bench.json (metrics + full source texts).
 *   4. Copy wisp.wasm, jplan-host.mjs, wormhole-table.mjs, silo-storage.mjs,
 *      vdom.mjs, highlight.mjs, and web/* into dist/.
 */

import { cp, mkdir, mkdtemp, readFile, rm, stat, writeFile } from "node:fs/promises";
import { tmpdir } from "node:os";
import { dirname, join, resolve } from "node:path";
import { spawnSync } from "node:child_process";
import { gzipSync } from "node:zlib";
import { fileURLToPath } from "node:url";
import { APPS, runBenchmark } from "./bench.mjs";

const HERE = dirname(fileURLToPath(import.meta.url));
const REPO_ROOT = resolve(HERE, "../..");
const REAVER_SRC = join(REPO_ROOT, "src");
const NOTEBOOK_WEB = join(REPO_ROOT, "extras/tutorials/foil-notebook/web");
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

export async function resolveBinaries() {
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
  await stat(nativeWisp);
  await stat(join(wasmShareDir, "wisp.wasm"));
  await stat(join(wasmShareDir, "jplan-host.mjs"));
  return { nativeWisp, wasmShareDir };
}

function foilStr(s) {
  return JSON.stringify(String(s ?? ""));
}

function generateStudioDataFoil(bench, bundleKbApprox = "175 KB") {
  const rowsFoil = bench.rows
    .map(
      (r) =>
        `     (bench_row ${foilStr(r.id)} ${foilStr(r.name)} ${foilStr(r.foil.sloc)} ${foilStr(r.client.sloc)} ${foilStr(r.fullstack.sloc)} ${foilStr(r.foil.tokens)} ${foilStr(r.client.tokens)} ${foilStr(r.fullstack.tokens)} ${foilStr(r.ratios.vsClientSloc + "x")} ${foilStr(r.ratios.vsFullSloc + "x")} ${foilStr(r.fullstack.boundaryLines)})`,
    )
    .join("\n");
  const itersFoil = bench.iterations
    .map(
      (it) =>
        `     (iter_row ${foilStr(it.label)} ${foilStr(`${it.foilSloc} SLOC · ${it.foilTokens} tokens · Beats Client: ${it.beatClientCount}/6 · Beats Full: ${it.beatFullCount}/6`)} ${foilStr(it.changes)})`,
    )
    .join("\n");
  return `~~ next
-* '/sys/types

 ' Generated at build time from bench.mjs for studio.foil.

 + bench_row
   @ id=str name=str foil_sloc=str client_sloc=str full_sloc=str foil_tok=str client_tok=str full_tok=str vs_client=str vs_full=str full_glue=str

 + iter_row
   @ label=str stat=str changes=str

 + bench_rows
   ^ row[bench_row]
   [
${rowsFoil}
   ]

 + iter_rows
   ^ row[iter_row]
   [
${itersFoil}
   ]

 + total_foil_sloc
   ^ str
   ${foilStr(bench.totals.foil.sloc)}

 + total_client_sloc
   ^ str
   ${foilStr(bench.totals.client.sloc)}

 + total_full_sloc
   ^ str
   ${foilStr(bench.totals.fullstack.sloc)}

 + total_foil_tok
   ^ str
   ${foilStr(bench.totals.foil.tokens)}

 + total_vs_client_sloc
   ^ str
   ${foilStr(bench.totalRatios.vsClientSloc + "x")}

 + total_vs_full_sloc
   ^ str
   ${foilStr(bench.totalRatios.vsFullSloc + "x")}

 + total_glue_label
   ^ str
   ${foilStr("0 vs " + bench.totals.fullstack.boundaryLines)}

 + bundle_kb_label
   ^ str
   ${foilStr(bundleKbApprox)}
`;
}

function buildBenchWithIterations() {
  const bench = runBenchmark();
  bench.iterations = [
    {
      iter: 1,
      label: "Iter 1 — Baseline Foil UI",
      changes: "Initial ui.foil: ui/bag, ui/ev, selector VDOM, zero-useState inputs/forms/tabs, SVG bars, pure-Foil JSON/HTML serializers.",
      foilSloc: 381,
      foilTokens: 3353,
      foilChars: 9150,
      beatClientCount: 3,
      beatFullCount: 6,
    },
    {
      iter: 2,
      label: "Iter 2 — Bind guards, shells & ui/hist[a]",
      changes: "Added ui/card, ui/add_bar, ev.req0 + ui/srv_max for Foil `<` bind propagation, multi-slot ui/set_btn + ui/form_set, and polymorphic ui/hist[a].",
      foilSloc: 272,
      foilTokens: 2649,
      foilChars: 7035,
      beatClientCount: 6,
      beatFullCount: 6,
    },
    {
      iter: 3,
      label: "Iter 3 — Polymorphic ui/tbl[a] entity table",
      changes: "Added polymorphic auto-ID entity table ui/tbl[a] (.of, .add, .upd, .del, .keep, .filter, .count, .any, .sum, .find_or), eliminating manual next_id/state boilerplate.",
      foilSloc: 240,
      foilTokens: 2353,
      foilChars: 6410,
      beatClientCount: 6,
      beatFullCount: 6,
    },
    {
      iter: 4,
      label: "Iter 4 — ~| pug_html Rex DSL + Foil Studio",
      changes: "Real ~| pug_html Rex-to-Rex macro (snake_case -> camelCase) powering all 6 apps, inline SVG bars, AND this Studio shell itself — all typechecked by Foil 1.0.",
      foilSloc: bench.totals.foil.sloc,
      foilTokens: bench.totals.foil.tokens,
      foilChars: bench.totals.foil.chars,
      beatClientCount: bench.rows.filter((r) => r.beatsClient).length,
      beatFullCount: bench.rows.filter((r) => r.beatsFullstack).length,
    },
  ];
  return bench;
}

async function compileAllApps(nativeWisp, bench, onlyIds = null) {
  const temp = await mkdtemp(join(tmpdir(), "shrine-ui-build-"));
  const work = join(temp, "src");
  const baseIds = onlyIds ? APPS.filter((a) => onlyIds.includes(a.id)).map((a) => a.id) : APPS.map((a) => a.id);
  const targetIds = onlyIds ? baseIds : [...baseIds, "studio"];
  try {
    await mkdir(work, { recursive: true });
    for (const sub of ["plan", "reaver"]) {
      await cp(join(REAVER_SRC, sub), join(work, sub), { recursive: true });
    }
    await cp(join(REAVER_SRC, "foil", "sys"), join(work, "foil", "sys"), { recursive: true });
    await mkdir(join(work, "foil", "stdlib"), { recursive: true });
    await cp(join(REAVER_SRC, "foil", "types.foil"), join(work, "foil", "types.foil"));
    await cp(join(HERE, "foil", "ui.foil"), join(work, "foil", "ui.foil"));
    for (const app of APPS) {
      await cp(join(HERE, "apps", `${app.id}.foil`), join(work, "foil", `${app.id}.foil`));
    }
    await writeFile(join(work, "foil", "studio_data.foil"), generateStudioDataFoil(bench), "utf8");
    await cp(join(HERE, "apps", "studio.foil"), join(work, "foil", "studio.foil"));
    await cp(join(HERE, "backend", "pug-dsl.rvr"), join(work, "reaver", "pug-dsl.rvr"));
    await cp(join(HERE, "backend", "shrine-app-host.rvr"), join(work, "reaver", "shrine-app-host.rvr"));
    await writeFile(join(work, "target_apps.txt"), targetIds.join("\n"));
    await mkdir(join(work, "snap"), { recursive: true });

    // Strip (Install compile) so --text-hash snapshots stay portable across native & wasm32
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
(#bind h (#module shrine-app-host))
(Seq (DeepSeq h:compiled-apps (DeepSeq h:ui-to-json (DeepSeq h:ui-to-html (Save (Pin h:main))))) (Recv 0))
`;
    const comp = execChecked(nativeWisp, ["--text-hash", "--file-root", work, "snap", "root", "_"], {
      cwd: work,
      input: compileInput,
    });
    if (!comp.stderr.includes("deadlock")) {
      const diagMatches = [...comp.stderr.matchAll(/\(0 "in-decl"[\s\S]{0,600}/g)].map((m) => m[0]);
      const snippet =
        diagMatches.length > 0
          ? diagMatches.join("\n---\n").slice(0, 4000)
          : comp.stderr.slice(-2500);
      throw new Error(`Multi-app compile failed:\nSTDOUT:\n${comp.stdout}\nSTDERR:\n${snippet}`);
    }
    console.log(
      `[build] Compiled ALL ${targetIds.length} Foil 1.0 apps in ONE pass: ${Date.now() - t1}ms`,
    );

    const rootLines = (await readFile(join(work, "snap", "root.plan"), "utf8")).trim().split("\n");
    const rootHash = rootLines.at(-1).match(/^@([1-9A-HJ-NP-Za-km-z]+)$/)?.[1];
    if (!rootHash) throw new Error(`Missing root hash: ${rootLines.at(-1)}`);

    const pins = {};
    const pending = [rootHash];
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

    console.log(
      `[build] Deduplicated closure (${targetIds.length} apps + ui.foil, NO Foil compiler): ${Object.keys(pins).length} pins (${(rawBytes / 1024).toFixed(1)} KB raw)`,
    );
    return { root: rootHash, apps: targetIds, pins, rawBytes };
  } finally {
    await rm(temp, { recursive: true, force: true });
  }
}

async function main() {
  const args = process.argv.slice(2);
  const onlyIdx = args.indexOf("--only");
  const onlyIds = onlyIdx >= 0 ? args[onlyIdx + 1].split(",") : null;

  const bench = buildBenchWithIterations();
  const { nativeWisp, wasmShareDir } = await resolveBinaries();
  const { root, apps, pins, rawBytes } = await compileAllApps(nativeWisp, bench, onlyIds);

  await mkdir(DIST, { recursive: true });
  const snapsDir = join(DIST, "snaps");
  await rm(snapsDir, { recursive: true, force: true });
  await mkdir(snapsDir, { recursive: true });

  // Write deduplicated pins for native wisp server (SSR + authoritative validation)
  for (const [h, txt] of Object.entries(pins)) {
    await writeFile(join(snapsDir, `${h}.plan`), txt);
  }
  await writeFile(join(snapsDir, "apps.plan"), `((#pin 66) ("Install" 0))\n@${root}\n`);
  await writeFile(join(snapsDir, "manifest.json"), JSON.stringify({ root, apps }, null, 2));

  // Write single compressed browser bundle for all apps + studio shell
  const bundleJson = JSON.stringify({ root, apps, pins });
  const bundleGz = gzipSync(Buffer.from(bundleJson), { level: 9 });
  await writeFile(join(DIST, "apps-bundle.json.gz"), bundleGz);
  console.log(
    `[build] Wrote dist/apps-bundle.json.gz (${(bundleGz.length / 1024).toFixed(1)} KB gzipped for all ${apps.length} modules!)`,
  );

  // Write benchmark metrics + source code for Studio UI
  bench.meta = {
    bundleGzBytes: bundleGz.length,
    bundleRawBytes: rawBytes,
    totalPins: Object.keys(pins).length,
    uiLibLines: (await readFile(join(HERE, "foil", "ui.foil"), "utf8")).split("\n").length,
  };
  await writeFile(join(DIST, "bench.json"), JSON.stringify(bench, null, 2));

  // Copy browser WASM runtime + shared protocol, VDOM & syntax highlighter
  for (const f of ["wisp.wasm", "jplan-host.mjs", "wormhole-table.mjs", "silo-storage.mjs"]) {
    await cp(join(wasmShareDir, f), join(DIST, f));
  }
  for (const f of ["vdom.mjs", "highlight.mjs"]) {
    await cp(join(NOTEBOOK_WEB, f), join(DIST, f));
  }
  await cp(join(HERE, "protocol.mjs"), join(DIST, "protocol.mjs"));
  await cp(join(HERE, "wisp-wasm-host.mjs"), join(DIST, "wisp-wasm-host.mjs"));

  // Copy studio web assets if present
  try {
    await stat(join(HERE, "web"));
    await cp(join(HERE, "web"), DIST, { recursive: true });
  } catch {
    // web/ not created yet
  }

  console.log(`[build] Done! Dist ready at ${DIST}`);
}

main().catch((err) => {
  console.error(err);
  process.exit(1);
});
