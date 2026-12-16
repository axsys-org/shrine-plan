/**
 * Web Worker hosting enki's wisp.wasm + pre-compiled Foil/Rex notebook backend.
 *
 * Uses wisp.wasm's binary Silo store (`wisp_set_persistent_store(1)`) backed by
 * MemorySilo so compiler pins are cached in binary pack format and loaded via
 * `snap/root` without re-parsing thousands of ASCII `.plan` files on each run.
 */

import { JPlanHost } from "./jplan-host.mjs";
import { MemorySilo } from "./memory-silo.mjs";
import { createWispHost, fetchGzipBytes } from "./wisp-wasm-host.mjs";

let host = null;
let silo = null;
let ready = false;
let pinCount = 0;

function runBackend(reqText) {
  host.mount("reaver/src/nb_req.txt", reqText);
  const { rc, stdout, stderr } = host.run({
    fileRoot: "reaver/src",
    snapDir: "snap",
    entry: "root",
    arg: "_",
  });
  if (rc !== 0) {
    return { ok: false, error: stderr || `wisp_run exited with status ${rc}`, diags: [] };
  }
  if (!stdout.trim()) {
    return { ok: false, error: stderr || "Empty response from wisp.wasm", diags: [] };
  }
  return JSON.parse(stdout);
}

async function boot() {
  const t0 = performance.now();
  self.postMessage({ type: "status", message: "Fetching wisp.wasm & cached Silo pin pack…" });

  const [wasmBytes, siloBytes, foilSources] = await Promise.all([
    fetch("./wisp.wasm").then((r) => {
      if (!r.ok) throw new Error(`Failed to fetch wisp.wasm: ${r.status}`);
      return r.arrayBuffer();
    }),
    fetchGzipBytes("./foil-notebook-silo.bin.gz"),
    fetch("./foil-sources.json").then((r) => {
      if (!r.ok) throw new Error(`Failed to fetch foil-sources.json: ${r.status}`);
      return r.json();
    }),
  ]);

  self.postMessage({ type: "status", message: "Instantiating wisp.wasm…" });
  silo = new MemorySilo(() => host.memory);
  pinCount = silo.loadBinary(siloBytes);

  host = await createWispHost(wasmBytes, { JPlanHost, extraEnki: silo.imports() });
  host.instance.exports.wisp_set_persistent_store(1);

  for (const [path, text] of Object.entries(foilSources)) {
    host.mount(path, text);
  }

  ready = true;
  const bootMs = Math.round(performance.now() - t0);
  self.postMessage({ type: "ready", pinCount, bootMs });
}

self.onmessage = (event) => {
  const msg = event.data;
  if (!msg || !msg.type) return;

  if (msg.type === "boot") {
    boot().catch((err) => {
      self.postMessage({ type: "boot-error", error: String(err?.stack || err) });
    });
    return;
  }

  if (!ready) {
    self.postMessage({
      type: "result",
      id: msg.id,
      ok: false,
      elapsedMs: 0,
      data: { ok: false, error: "WASM runtime is still initializing…", diags: [] },
    });
    return;
  }

  const t0 = performance.now();
  try {
    if (msg.type === "run-foil") {
      const modName = msg.modName || "cell";
      host.mount(`reaver/src/foil/${modName}.foil`, msg.source);
      const expr = (msg.expr || "").trim();
      const data = runBackend(`run\n${modName}\n${expr}`);
      self.postMessage({
        type: "result",
        id: msg.id,
        ok: Boolean(data.ok),
        elapsedMs: Math.round(performance.now() - t0),
        data,
      });
    } else if (msg.type === "run-rex") {
      const mode = msg.mode === "reaver" ? "reaver" : "haskell";
      const data = runBackend(`rex\n${mode}\n${msg.source || ""}`);
      self.postMessage({
        type: "result",
        id: msg.id,
        ok: Boolean(data.ok),
        elapsedMs: Math.round(performance.now() - t0),
        data,
      });
    } else if (msg.id !== undefined) {
      self.postMessage({
        type: "result",
        id: msg.id,
        ok: false,
        elapsedMs: 0,
        data: { ok: false, error: `Unknown worker message type: ${msg.type}`, diags: [] },
      });
    }
  } catch (err) {
    self.postMessage({
      type: "result",
      id: msg.id,
      ok: false,
      elapsedMs: Math.round(performance.now() - t0),
      data: { ok: false, error: String(err?.stack || err), diags: [] },
    });
  }
};
