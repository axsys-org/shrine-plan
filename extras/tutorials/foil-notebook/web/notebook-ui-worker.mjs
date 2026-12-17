/**
 * Lightweight Web Worker running ONLY the compiled `notebook_ui.foil` (~| pug_html)
 * UI closure (~110 KB gzipped, NO Foil compiler!) so UI renders stay at ~40ms
 * and never block on user cell compilation.
 */

import { JPlanHost } from "./jplan-host.mjs";
import { encodeUiRequest } from "./protocol.mjs";
import { createWispHost, fetchGzipJson } from "./wisp-wasm-host.mjs";

let host = null;
let ready = false;

function runUi(payload) {
  host.mount("req/ui_req.txt", encodeUiRequest(payload));
  const { rc, stdout, stderr } = host.run({ fileRoot: "req", snapDir: "snap", entry: "apps", arg: "_" });
  if (rc !== 0) return { ok: false, error: stderr || `wisp_run rc=${rc}` };
  const idx = stdout.indexOf("{");
  if (idx < 0) return { ok: false, error: stderr || "Empty UI response" };
  return JSON.parse(stdout.slice(idx));
}

async function boot() {
  const t0 = performance.now();
  const [wasmBytes, bundle] = await Promise.all([
    fetch("./wisp.wasm").then((r) => {
      if (!r.ok) throw new Error(`wisp.wasm fetch ${r.status}`);
      return r.arrayBuffer();
    }),
    fetchGzipJson("./notebook-ui-bundle.json.gz"),
  ]);
  host = await createWispHost(wasmBytes, { JPlanHost });
  host.mount("snap/apps.plan", `((#pin 66) ("Install" 0))\n@${bundle.root}\n`);
  for (const [h, txt] of Object.entries(bundle.pins)) {
    host.mount(`snap/${h}.plan`, txt);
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
    try {
      const data = runUi(msg.payload);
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
