/**
 * Web Worker hosting enki's wisp.wasm + pre-compiled Foil/Rex notebook backend.
 * Runs all compilation and evaluation off the main thread.
 */

import { JPlanHost } from "./jplan-host.mjs";

const encoder = new TextEncoder();
const decoder = new TextDecoder();

let instance = null;
let ready = false;
let pinCount = 0;

function u8() {
  return new Uint8Array(instance.exports.memory.buffer);
}

function dv() {
  return new DataView(instance.exports.memory.buffer);
}

function alloc(bytes, nul = false) {
  const p = instance.exports.wisp_alloc(bytes.length + (nul ? 1 : 0));
  u8().set(bytes, p);
  if (nul) u8()[p + bytes.length] = 0;
  return p;
}

function free(p, len) {
  instance.exports.wisp_free(p, len);
}

function mount(path, data) {
  const pb = encoder.encode(path);
  const db = typeof data === "string" ? encoder.encode(data) : data;
  const pp = alloc(pb);
  const dp = alloc(db);
  try {
    const rc = instance.exports.wisp_mount_file(pp, pb.length, dp, db.length, 1n);
    if (rc !== 0) throw new Error(`wisp_mount_file failed for ${path} (rc=${rc})`);
  } finally {
    free(pp, pb.length);
    free(dp, db.length);
  }
}

async function fetchGzipJson(url) {
  const resp = await fetch(url);
  if (!resp.ok) throw new Error(`Failed to fetch ${url}: ${resp.status}`);
  if (typeof DecompressionStream === "function" && resp.body) {
    const ds = new DecompressionStream("gzip");
    const decompressed = new Response(resp.body.pipeThrough(ds));
    return decompressed.json();
  }
  throw new Error("Browser does not support DecompressionStream('gzip')");
}

function makeWasi(jplanHost) {
  return {
    enki: jplanHost.imports(),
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
      clock_time_get: (_id, _prec, out) => {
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
      fd_write: (_fd, iovs, len, nwritten) => {
        let total = 0;
        for (let i = 0; i < len; i++) {
          total += dv().getUint32(iovs + i * 8 + 4, true);
        }
        dv().setUint32(nwritten, total, true);
        return 0;
      },
      proc_exit: (code) => {
        throw new Error(`wisp proc_exit(${code})`);
      },
      poll_oneoff: () => 52,
      random_get: (ptr, len) => {
        crypto.getRandomValues(u8().subarray(ptr, ptr + len));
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
  };
}

function runBackend(reqText) {
  mount("reaver/src/nb_req.txt", reqText);
  const rootBytes = encoder.encode("reaver/src");
  const rootPtr = alloc(rootBytes, true);
  instance.exports.wisp_set_file_root(rootPtr, rootBytes.length);
  free(rootPtr, rootBytes.length + 1);

  instance.exports.wisp_set_input(0, 0);
  instance.exports.wisp_set_emit_top_level(0);
  instance.exports.wisp_set_now(BigInt(Math.floor(Date.now() / 1000)));

  const strs = ["snap", "nb", "_"];
  const ptrs = strs.map((s) => alloc(encoder.encode(s), true));
  const argv = instance.exports.wisp_alloc(4);
  try {
    const rc = instance.exports.wisp_run(ptrs[0], ptrs[1], ptrs[2], 0, argv);
    const outPtr = instance.exports.wisp_output_ptr(1);
    const outLen = instance.exports.wisp_output_len(1);
    const errPtr = instance.exports.wisp_error_ptr();
    const errLen = instance.exports.wisp_error_len();
    const stdout = decoder.decode(u8().slice(outPtr, outPtr + outLen));
    const stderr = decoder.decode(u8().slice(errPtr, errPtr + errLen));
    if (rc !== 0) {
      return { ok: false, error: stderr || `wisp_run exited with status ${rc}`, diags: [] };
    }
    if (!stdout.trim()) {
      return { ok: false, error: stderr || "Empty response from wisp.wasm", diags: [] };
    }
    return JSON.parse(stdout);
  } finally {
    ptrs.forEach((p, i) => free(p, encoder.encode(strs[i]).length + 1));
    free(argv, 4);
  }
}

async function boot() {
  const t0 = performance.now();
  self.postMessage({ type: "status", message: "Fetching WASM runtime & Foil compiler bundle…" });

  const [wasmBytes, bundle, foilSources] = await Promise.all([
    fetch("./wisp.wasm").then((r) => {
      if (!r.ok) throw new Error(`Failed to fetch wisp.wasm: ${r.status}`);
      return r.arrayBuffer();
    }),
    fetchGzipJson("./foil-notebook-bundle.json.gz"),
    fetch("./foil-sources.json").then((r) => {
      if (!r.ok) throw new Error(`Failed to fetch foil-sources.json: ${r.status}`);
      return r.json();
    }),
  ]);

  self.postMessage({ type: "status", message: "Instantiating wisp.wasm…" });
  const jplanHost = new JPlanHost(() => instance.exports.memory);
  const { instance: inst } = await WebAssembly.instantiate(wasmBytes, makeWasi(jplanHost));
  instance = inst;

  self.postMessage({ type: "status", message: "Mounting pre-compiled Foil compiler closure…" });
  // Disable native P6 compiler on wasm32 (plangrm_native.c uses 32-bit uintptr_t for nv,
  // which truncates direct nats > 31 bits). The reference evaluator runs cleanly at full 64-bit precision.
  mount("snap/nb.plan", `((#pin 66) ("Install" 0))\n@${bundle.root}\n`);
  const entries = Object.entries(bundle.pins);
  pinCount = entries.length;
  for (const [hash, text] of entries) {
    mount(`snap/${hash}.plan`, text);
  }
  for (const [path, text] of Object.entries(foilSources)) {
    mount(path, text);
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
      mount(`reaver/src/foil/${modName}.foil`, msg.source);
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
