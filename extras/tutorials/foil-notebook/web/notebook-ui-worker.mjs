/**
 * Lightweight Web Worker running ONLY the compiled `notebook_ui.foil` (~| pug_html)
 * UI closure (~110 KB gzipped, NO Foil compiler!) so UI renders stay at ~40ms
 * and never block on user cell compilation.
 */

import { JPlanHost } from "./jplan-host.mjs";
import { encodeUiRequest } from "./protocol.mjs";

const encoder = new TextEncoder();
const decoder = new TextDecoder();

let instance = null;
let ready = false;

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
  const ds = new DecompressionStream("gzip");
  return new Response(resp.body.pipeThrough(ds)).json();
}

function makeWasi(jplanHost) {
  return {
    enki: jplanHost.imports(),
    wasi_snapshot_preview1: {
      args_get: () => 0,
      args_sizes_get: (a, b) => { dv().setUint32(a, 0, true); dv().setUint32(b, 0, true); return 0; },
      environ_get: () => 0,
      environ_sizes_get: (a, b) => { dv().setUint32(a, 0, true); dv().setUint32(b, 0, true); return 0; },
      clock_time_get: (_id, _prec, out) => { dv().setBigUint64(out, BigInt(Date.now()) * 1000000n, true); return 0; },
      fd_close: () => 0, fd_fdstat_get: () => 8, fd_fdstat_set_flags: () => 0, fd_filestat_get: () => 8,
      fd_prestat_get: () => 8, fd_prestat_dir_name: () => 8, fd_read: () => 8, fd_seek: () => 8, fd_sync: () => 0,
      fd_write: (_fd, iovs, len, nw) => {
        let tot = 0;
        for (let i = 0; i < len; i++) tot += dv().getUint32(iovs + i * 8 + 4, true);
        dv().setUint32(nw, tot, true);
        return 0;
      },
      proc_exit: (c) => { throw new Error(`wisp proc_exit(${c})`); },
      poll_oneoff: () => 52,
      random_get: (ptr, len) => { crypto.getRandomValues(u8().subarray(ptr, ptr + len)); return 0; },
      path_create_directory: () => 8, path_filestat_get: () => 8, path_open: () => 8,
      path_readlink: () => 8, path_remove_directory: () => 8, path_rename: () => 8,
      path_symlink: () => 8, path_unlink_file: () => 8,
    },
  };
}

function runUi(payload) {
  mount("req/ui_req.txt", encodeUiRequest(payload));
  const rb = encoder.encode("req");
  const rp = alloc(rb, true);
  instance.exports.wisp_set_file_root(rp, rb.length);
  free(rp, rb.length + 1);
  instance.exports.wisp_set_input(0, 0);
  instance.exports.wisp_set_emit_top_level(0);
  instance.exports.wisp_set_now(BigInt(Math.floor(Date.now() / 1000)));
  const strs = ["snap", "apps", "_"];
  const ptrs = strs.map((s) => alloc(encoder.encode(s), true));
  const argv = instance.exports.wisp_alloc(4);
  try {
    const rc = instance.exports.wisp_run(ptrs[0], ptrs[1], ptrs[2], 0, argv);
    const out = decoder.decode(
      u8().slice(instance.exports.wisp_output_ptr(1), instance.exports.wisp_output_ptr(1) + instance.exports.wisp_output_len(1)),
    );
    if (rc !== 0) return { ok: false, error: `wisp_run rc=${rc}` };
    const idx = out.indexOf("{");
    if (idx < 0) return { ok: false, error: "Empty UI response" };
    return JSON.parse(out.slice(idx));
  } finally {
    ptrs.forEach((p, i) => free(p, encoder.encode(strs[i]).length + 1));
    free(argv, 4);
  }
}

async function boot() {
  const t0 = performance.now();
  const [wasmBytes, bundle] = await Promise.all([
    fetch("./wisp.wasm").then((r) => r.arrayBuffer()),
    fetchGzipJson("./notebook-ui-bundle.json.gz"),
  ]);
  const jplanHost = new JPlanHost(() => instance.exports.memory);
  const { instance: inst } = await WebAssembly.instantiate(wasmBytes, makeWasi(jplanHost));
  instance = inst;
  mount("snap/apps.plan", `((#pin 66) ("Install" 0))\n@${bundle.root}\n`);
  for (const [h, txt] of Object.entries(bundle.pins)) {
    mount(`snap/${h}.plan`, txt);
  }
  ready = true;
  self.postMessage({ type: "ready", bootMs: Math.round(performance.now() - t0) });
}

self.onmessage = (ev) => {
  const msg = ev.data;
  if (!msg) return;
  if (msg.type === "boot") {
    boot().catch((err) => self.postMessage({ type: "boot-error", error: String(err?.stack || err) }));
    return;
  }
  if (msg.type === "render") {
    if (!ready) {
      self.postMessage({ type: "result", id: msg.id, ok: false, data: { ok: false, error: "UI booting" } });
      return;
    }
    const t0 = performance.now();
    const data = runUi(msg.payload);
    self.postMessage({ type: "result", id: msg.id, ok: Boolean(data?.ok), elapsedMs: Math.round(performance.now() - t0), data });
  }
};
