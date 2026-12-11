/**
 * Web Worker hosting enki's wisp.wasm + deduplicated 6-app Shrine UI closure.
 *
 * Runs the EXACT SAME compiled Foil 1.0 `.plan` closure as the native Shrine
 * server — completely compiler-free — for fast local optimistic state
 * transitions and VDOM rendering off-thread.
 */

import { JPlanHost } from "./jplan-host.mjs";
import { encodeUiRequest } from "./protocol.mjs";
import { createWispHost, fetchGzipJson } from "./wisp-wasm-host.mjs";

let host = null;
let ready = false;
let pinCount = 0;

function runApp(payload) {
  host.mount("req/ui_req.txt", encodeUiRequest(payload));
  const { rc, stdout, stderr } = host.run({ fileRoot: "req", snapDir: "snap", entry: "apps", arg: "_" });
  if (rc !== 0) return { ok: false, error: stderr || `wisp_run rc=${rc}` };
  const idx = stdout.indexOf("{");
  if (idx < 0) return { ok: false, error: stderr || "No JSON output from wisp.wasm" };
  return JSON.parse(stdout.slice(idx));
}

async function boot() {
  const t0 = performance.now();
  const [wasmBytes, bundle] = await Promise.all([
    fetch("./wisp.wasm").then((r) => {
      if (!r.ok) throw new Error(`wisp.wasm fetch ${r.status}`);
      return r.arrayBuffer();
    }),
    fetchGzipJson("./apps-bundle.json.gz"),
  ]);

  host = await createWispHost(wasmBytes, { JPlanHost });

  // Disable native P6 compiler on wasm32 (32-bit uintptr_t truncation workaround)
  host.mount("snap/apps.plan", `((#pin 66) ("Install" 0))\n@${bundle.root}\n`);
  const entries = Object.entries(bundle.pins);
  pinCount = entries.length;
  for (const [hash, text] of entries) {
    host.mount(`snap/${hash}.plan`, text);
  }

  ready = true;
  self.postMessage({
    type: "ready",
    pinCount,
    apps: bundle.apps,
    bootMs: Math.round(performance.now() - t0),
  });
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

  if (msg.type === "render") {
    if (!ready) {
      self.postMessage({
        type: "result",
        id: msg.id,
        ok: false,
        elapsedMs: 0,
        data: { ok: false, error: "WASM booting…" },
      });
      return;
    }
    const t0 = performance.now();
    try {
      const data = runApp(msg.payload);
      self.postMessage({
        type: "result",
        id: msg.id,
        ok: Boolean(data?.ok),
        elapsedMs: Math.round(performance.now() - t0),
        data,
      });
    } catch (err) {
      self.postMessage({
        type: "result",
        id: msg.id,
        ok: false,
        elapsedMs: Math.round(performance.now() - t0),
        data: { ok: false, error: String(err?.message || err) },
      });
    }
    return;
  }

  if (msg.id !== undefined) {
    self.postMessage({
      type: "result",
      id: msg.id,
      ok: false,
      elapsedMs: 0,
      data: { ok: false, error: `Unknown worker message type: ${msg.type}` },
    });
  }
};
