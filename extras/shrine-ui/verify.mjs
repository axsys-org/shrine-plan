#!/usr/bin/env node
/**
 * End-to-end automated verification suite for Shrine Reactive UI:
 *   1. Conciseness benchmark invariants (all 6 apps strictly beat both Full-Stack
 *      and Client-Only React on SLOC, tokens, and chars, with 0 C/S glue lines).
 *   2. Real Native Wisp SSR HTML rendering for all 6 apps.
 *   3. Authoritative server mutations, multiline notes, server-side guards
 *      (todos >80 char reject, poll duplicate reject, chat >200 char reject),
 *      and automatic state preservation on reject.
 *   4. Live SSE multi-client sync broadcast verification.
 *   5. Native Wisp vs wisp.wasm bit-for-bit VDOM parity verification!
 */

import assert from "node:assert/strict";
import { readFile } from "node:fs/promises";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { gunzipSync } from "node:zlib";
import { APPS, runBenchmark } from "./bench.mjs";
import { encodeUiRequest } from "./protocol.mjs";
import { createServer, runNativeApp } from "./server.mjs";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const DIST = path.join(HERE, "dist");

async function bootWasmInNode() {
  const { JPlanHost } = await import(path.join(DIST, "jplan-host.mjs"));
  const wasmBytes = await readFile(path.join(DIST, "wisp.wasm"));
  const bundle = JSON.parse(gunzipSync(await readFile(path.join(DIST, "apps-bundle.json.gz"))).toString("utf8"));

  const encoder = new TextEncoder();
  const decoder = new TextDecoder();
  let instance = null;
  const u8 = () => new Uint8Array(instance.exports.memory.buffer);
  const dv = () => new DataView(instance.exports.memory.buffer);
  const alloc = (bytes, nul = false) => {
    const p = instance.exports.wisp_alloc(bytes.length + (nul ? 1 : 0));
    u8().set(bytes, p);
    if (nul) u8()[p + bytes.length] = 0;
    return p;
  };
  const free = (p, len) => instance.exports.wisp_free(p, len);
  const mount = (pStr, data) => {
    const pb = encoder.encode(pStr);
    const db = typeof data === "string" ? encoder.encode(data) : data;
    const pp = alloc(pb);
    const dp = alloc(db);
    try {
      const rc = instance.exports.wisp_mount_file(pp, pb.length, dp, db.length, 1n);
      assert.equal(rc, 0, `wisp_mount_file failed for ${pStr}`);
    } finally {
      free(pp, pb.length);
      free(dp, db.length);
    }
  };

  const jplanHost = new JPlanHost(() => instance.exports.memory);
  const { instance: inst } = await WebAssembly.instantiate(wasmBytes, {
    enki: jplanHost.imports(),
    wasi_snapshot_preview1: {
      args_get: () => 0,
      args_sizes_get: (a, b) => { dv().setUint32(a, 0, true); dv().setUint32(b, 0, true); return 0; },
      environ_get: () => 0,
      environ_sizes_get: (a, b) => { dv().setUint32(a, 0, true); dv().setUint32(b, 0, true); return 0; },
      clock_time_get: (_id, _p, out) => { dv().setBigUint64(out, BigInt(Date.now()) * 1000000n, true); return 0; },
      fd_close: () => 0,
      fd_fdstat_get: () => 8,
      fd_fdstat_set_flags: () => 0,
      fd_filestat_get: () => 8,
      fd_prestat_get: () => 8,
      fd_prestat_dir_name: () => 8,
      fd_read: () => 8,
      fd_seek: () => 8,
      fd_sync: () => 0,
      fd_write: (_fd, iovs, len, nw) => {
        let tot = 0;
        for (let i = 0; i < len; i++) tot += dv().getUint32(iovs + i * 8 + 4, true);
        dv().setUint32(nw, tot, true);
        return 0;
      },
      proc_exit: (c) => { throw new Error(`wisp proc_exit(${c})`); },
      poll_oneoff: () => 52,
      random_get: (ptr, len) => { u8().fill(42, ptr, ptr + len); return 0; },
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

  mount("snap/apps.plan", `((#pin 66) ("Install" 0))\n@${bundle.root}\n`);
  for (const [h, txt] of Object.entries(bundle.pins)) {
    mount(`snap/${h}.plan`, txt);
  }

  return function runWasm(payload) {
    const t0 = performance.now();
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
      assert.equal(rc, 0, `wisp.wasm rc=${rc}`);
      const out = decoder.decode(
        u8().slice(instance.exports.wisp_output_ptr(1), instance.exports.wisp_output_ptr(1) + instance.exports.wisp_output_len(1)),
      );
      return { data: JSON.parse(out.slice(out.indexOf("{"))), ms: Math.round(performance.now() - t0) };
    } finally {
      ptrs.forEach((p, i) => free(p, encoder.encode(strs[i]).length + 1));
      free(argv, 4);
    }
  };
}

async function main() {
  console.log("[verify] 1/5 Checking conciseness benchmark targets...");
  const bench = runBenchmark();
  assert.equal(bench.allBeatFullstack, true, "All 6 apps must beat Full-Stack React");
  assert.equal(bench.allBeatClient, true, "All 6 apps must beat Client-Only React");
  assert.equal(bench.totals.foil.boundaryLines, 0, "Foil apps must have 0 C/S boundary glue lines");
  console.log(
    `  PASS: ${bench.totals.foil.sloc} SLOC vs ${bench.totals.client.sloc} Client React (${bench.totalRatios.vsClientSloc}x) and ${bench.totals.fullstack.sloc} Full-Stack React (${bench.totalRatios.vsFullSloc}x), 0 vs ${bench.totals.fullstack.boundaryLines} C/S glue lines.`,
  );

  console.log("[verify] 2/5 Checking Native Wisp vs wisp.wasm bit-for-bit VDOM parity across all 6 apps...");
  const runWasm = await bootWasmInNode();
  for (const app of APPS) {
    const nat = await runNativeApp({ appId: app.id, mode: "ssr", actions: [] });
    const wasm = runWasm({ appId: app.id, mode: "ssr", actions: [] });
    assert.equal(nat.ok, true, `Native SSR failed for ${app.id}`);
    assert.equal(wasm.data.ok, true, `WASM SSR failed for ${app.id}`);
    assert.deepEqual(wasm.data.vdom, nat.vdom, `VDOM mismatch between native and WASM for ${app.id}`);
    assert.equal(wasm.data.html, nat.html, `SSR HTML mismatch between native and WASM for ${app.id}`);
    console.log(`  PASS: ${app.id.padEnd(8)} native=${nat.serverMs}ms wasm=${wasm.ms}ms html=${nat.html.length}B (exact parity!)`);
  }

  console.log("[verify] 3/5 Starting ephemeral HTTP/SSE server for full-stack API + rollback + SSR tests...");
  const server = createServer();
  await new Promise((resolve) => server.listen(0, "127.0.0.1", resolve));
  const { port } = server.address();
  const base = `http://127.0.0.1:${port}`;

  try {
    // Reset all 6 apps cleanly
    for (const app of APPS) {
      const r = await fetch(`${base}/api/app/${app.id}/reset`, { method: "POST" });
      assert.equal(r.status, 200);
    }

    // Real SSR HTML route check for all 6 apps
    for (const app of APPS) {
      const html = await (await fetch(`${base}/app/${app.id}`)).text();
      assert.ok(html.includes("Real Native Wisp SSR"), `SSR banner missing for ${app.id}`);
      assert.ok(html.includes('class="appCard"') || html.includes('class="app-card"'), `SSR card missing for ${app.id}`);
    }
    const pollHtml = await (await fetch(`${base}/app/poll`)).text();
    assert.ok(pollHtml.includes('<svg class="uiBars"') || pollHtml.includes('<svg class="ui-bars"'), "Poll SSR must include inline SVG bar chart");
    assert.ok(pollHtml.includes('viewBox="0 0 420 '), "Poll SVG must push snake_case view_box -> camelCase viewBox!");
    assert.ok(pollHtml.includes('<rect class="barFill"'), "Poll SVG must render barFill rects inside <g>!");
    console.log("  PASS: All 6 real native-Wisp SSR routes (/app/:id) returned valid HTML + SVG.");

    // Counter: inc +5, undo, redo
    let r = await (await fetch(`${base}/api/app/counter/act`, { method: "POST", body: JSON.stringify({ op: "inc", arg: "5" }) })).json();
    assert.equal(r.ok, true);
    let st = await (await fetch(`${base}/api/app/counter/state`)).json();
    assert.ok(st.ssrHtml.includes(">5<"), "Counter should display 5 after inc 5");
    await fetch(`${base}/api/app/counter/act`, { method: "POST", body: JSON.stringify({ op: "undo" }) });
    st = await (await fetch(`${base}/api/app/counter/state`)).json();
    assert.ok(st.ssrHtml.includes(">0<"), "Counter should display 0 after undo");
    await fetch(`${base}/api/app/counter/act`, { method: "POST", body: JSON.stringify({ op: "redo" }) });
    st = await (await fetch(`${base}/api/app/counter/state`)).json();
    assert.ok(st.ssrHtml.includes(">5<"), "Counter should display 5 after redo");

    // Todos: optimistic passes client (is_server=0) for 90-char todo, server rejects (is_server=1)!
    const longTodo = "A".repeat(88);
    const clientOpt = runWasm({
      appId: "todos",
      mode: "render",
      actions: [{ now: 1700000001, is_server: 0, op: "add", arg: "", args: [longTodo] }],
    });
    assert.equal(clientOpt.data.err, "", "Client optimistic wisp.wasm should allow >80 chars before server check");

    const srvRejResp = await fetch(`${base}/api/app/todos/act`, {
      method: "POST",
      body: JSON.stringify({ op: "add", args: [longTodo] }),
    });
    assert.equal(srvRejResp.status, 400, "Server must reject >80 char todo with HTTP 400");
    const srvRej = await srvRejResp.json();
    assert.equal(srvRej.ok, false);
    assert.equal(srvRej.error, "Server limit: max 80 chars");
    assert.equal(srvRej.actions.length, 0, "Rejected action must not be persisted");

    // Notes: multiline body roundtrip!
    await fetch(`${base}/api/app/notes/act`, {
      method: "POST",
      body: JSON.stringify({ op: "save", arg: "1", args: ["Updated Title", "Line one\nLine two"] }),
    });
    st = await (await fetch(`${base}/api/app/notes/state`)).json();
    assert.ok(st.ssrHtml.includes("Updated Title"), "Notes save should update title");
    assert.ok(st.ssrHtml.includes("Line one\nLine two"), "Notes save must preserve multiline newlines");

    // Poll: duplicate option rejection
    const dupResp = await fetch(`${base}/api/app/poll/act`, {
      method: "POST",
      body: JSON.stringify({ op: "add", args: ["foil 1.0"] }),
    });
    assert.equal(dupResp.status, 400);
    assert.equal((await dupResp.json()).error, "Option already exists");

    // Chat: send + >200 char reject
    const chatOk = await fetch(`${base}/api/app/chat/act`, {
      method: "POST",
      body: JSON.stringify({ op: "send", args: ["carol", "hello shrine"] }),
    });
    assert.equal(chatOk.status, 200);
    const chatBad = await fetch(`${base}/api/app/chat/act`, {
      method: "POST",
      body: JSON.stringify({ op: "send", args: ["carol", "x".repeat(205)] }),
    });
    assert.equal(chatBad.status, 400);

    // Kanban: add + move right
    await fetch(`${base}/api/app/kanban/act`, { method: "POST", body: JSON.stringify({ op: "add", args: ["Ship PR #85"] }) });
    await fetch(`${base}/api/app/kanban/act`, { method: "POST", body: JSON.stringify({ op: "right", arg: "4" }) });
    st = await (await fetch(`${base}/api/app/kanban/state`)).json();
    assert.ok(st.ssrHtml.includes("Ship PR #85"), "Kanban should contain added card");

    console.log("  PASS: All 6 apps passed authoritative state transitions, multiline notes, and server guards.");

    console.log("[verify] 4/5 Testing live SSE multi-client sync broadcast...");
    const ctrl = new AbortController();
    const sseResp = await fetch(`${base}/api/app/todos/stream`, { signal: ctrl.signal });
    assert.equal(sseResp.status, 200);
    const reader = sseResp.body.getReader();
    const dec = new TextDecoder();

    // Read initial sync event
    let buf = "";
    while (!buf.includes("\n\n")) {
      const { value } = await reader.read();
      buf += dec.decode(value, { stream: true });
    }
    assert.ok(buf.includes('"init":true'), "SSE stream must emit initial sync");

    // Mutate todos from another client and assert SSE pushes the new action!
    await fetch(`${base}/api/app/todos/act`, {
      method: "POST",
      body: JSON.stringify({ op: "add", args: ["Synced via SSE!"] }),
    });
    buf = "";
    while (!buf.includes("Synced via SSE!")) {
      const { value } = await reader.read();
      buf += dec.decode(value, { stream: true });
    }
    ctrl.abort();
    console.log("  PASS: Live SSE stream pushed committed action instantaneously!");

    console.log("[verify] 5/5 Resetting clean initial state for live browser demo...");
    for (const app of APPS) {
      await fetch(`${base}/api/app/${app.id}/reset`, { method: "POST" });
    }
    console.log("\nALL VERIFICATION CHECKS PASSED (5/5)!");
  } finally {
    server.close();
  }
}

main().catch((err) => {
  console.error("\nVERIFY FAILED:", err);
  process.exit(1);
});
