#!/usr/bin/env node
/**
 * Isomorphic Shrine Reactive UI Server.
 *
 * Executes the EXACT SAME compiled Foil 1.0 `.plan` closure (`dist/snaps/apps.plan`)
 * using native `wisp` for:
 *   1. Real Server-Side Rendering (`GET /app/:id`, `GET /api/app/:id/state`)
 *   2. Authoritative action validation & persistence (`POST /api/app/:id/act`)
 *      with real server timestamps (`ev.now`) and `ev.is_server = true`
 *   3. Live multi-client SSE sync (`GET /api/app/:id/stream`)
 *   4. Static hosting of the Browser WASM Studio (`dist/*`)
 */

import http from "node:http";
import fs from "node:fs";
import { mkdir, mkdtemp, readFile, rm, stat, writeFile } from "node:fs/promises";
import { tmpdir } from "node:os";
import path from "node:path";
import { spawn } from "node:child_process";
import { fileURLToPath } from "node:url";
import { APPS } from "./bench.mjs";
import { encodeUiRequest } from "./protocol.mjs";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const REPO_ROOT = path.resolve(HERE, "../..");
const DIST = path.join(HERE, "dist");
const SNAPS = path.join(DIST, "snaps");
const STATE_DIR = path.join(HERE, ".state");

const APP_IDS = new Set(APPS.map((a) => a.id));

const MIME = {
  ".html": "text/html; charset=utf-8",
  ".js": "application/javascript; charset=utf-8",
  ".mjs": "application/javascript; charset=utf-8",
  ".css": "text/css; charset=utf-8",
  ".json": "application/json; charset=utf-8",
  ".wasm": "application/wasm",
  ".gz": "application/gzip",
  ".svg": "image/svg+xml",
  ".png": "image/png",
};

function spawnAsync(cmd, args, opts = {}) {
  return new Promise((resolvePromise, rejectPromise) => {
    const child = spawn(cmd, args, { ...opts, stdio: ["ignore", "pipe", "pipe"] });
    const outChunks = [];
    const errChunks = [];
    let outLen = 0;
    let errLen = 0;
    const maxBuffer = opts.maxBuffer || 16 * 1024 * 1024;
    let settled = false;

    const fail = (err) => {
      if (settled) return;
      settled = true;
      child.kill();
      rejectPromise(err);
    };

    child.stdout.on("data", (chunk) => {
      outLen += chunk.length;
      if (outLen > maxBuffer) return fail(new Error(`${cmd} stdout exceeded maxBuffer`));
      outChunks.push(chunk);
    });
    child.stderr.on("data", (chunk) => {
      errLen += chunk.length;
      if (errLen > maxBuffer) return fail(new Error(`${cmd} stderr exceeded maxBuffer`));
      errChunks.push(chunk);
    });
    child.on("error", fail);
    child.on("close", (status) => {
      if (settled) return;
      settled = true;
      resolvePromise({
        status,
        stdout: Buffer.concat(outChunks).toString("utf8"),
        stderr: Buffer.concat(errChunks).toString("utf8"),
      });
    });
  });
}

let nativeWispPromise = null;

function getNativeWisp() {
  if (!nativeWispPromise) {
    nativeWispPromise = (async () => {
      if (process.env.WISP && fs.existsSync(process.env.WISP)) return process.env.WISP;
      const res = await spawnAsync("nix", ["build", `${REPO_ROOT}#runtime`, "--no-link", "--print-out-paths"]);
      if (res.status !== 0) throw new Error(`Failed to resolve native wisp:\n${res.stderr}`);
      return path.join(res.stdout.trim().split("\n").pop(), "bin", "wisp");
    })().catch((err) => {
      nativeWispPromise = null;
      throw err;
    });
  }
  return nativeWispPromise;
}

export async function runNativeApp({ appId, mode = "ssr", pending = false, err = "", slots = {}, actions = [] }) {
  const nativeWisp = await getNativeWisp();
  const dir = await mkdtemp(path.join(tmpdir(), "shrine-srv-"));
  const t0 = performance.now();
  try {
    const reqText = encodeUiRequest({ appId, mode, pending, err, slots, actions });
    await writeFile(path.join(dir, "ui_req.txt"), reqText, "utf8");
    const res = await spawnAsync(nativeWisp, ["--text-hash", "--file-root", dir, SNAPS, "apps", "_"], {
      cwd: dir,
      maxBuffer: 16 * 1024 * 1024,
    });
    const ms = Math.round(performance.now() - t0);
    const out = (res.stdout || "").trim();
    const jsonStart = out.indexOf("{");
    if (jsonStart < 0) {
      throw new Error(`Native wisp produced no JSON for ${appId}/${mode}:\nSTDOUT: ${out}\nSTDERR: ${res.stderr}`);
    }
    const parsed = JSON.parse(out.slice(jsonStart));
    return { ...parsed, serverMs: ms };
  } finally {
    await rm(dir, { recursive: true, force: true });
  }
}

// Per-app persistent action log + SSE subscribers + mutation serializer
const appStates = new Map();
const sseClients = new Map();
const appQueues = new Map();

function enqueue(appId, fn) {
  const prev = appQueues.get(appId) || Promise.resolve();
  const next = prev.then(fn, fn);
  appQueues.set(appId, next.catch(() => {}));
  return next;
}

async function loadState(appId) {
  if (appStates.has(appId)) return appStates.get(appId);
  await mkdir(STATE_DIR, { recursive: true });
  const fp = path.join(STATE_DIR, `${appId}.json`);
  let st = { version: 0, actions: [] };
  try {
    const raw = await readFile(fp, "utf8");
    const parsed = JSON.parse(raw);
    if (Array.isArray(parsed.actions)) {
      st = { version: Number(parsed.version) || parsed.actions.length, actions: parsed.actions };
    }
  } catch {
    // Fresh state
  }
  appStates.set(appId, st);
  return st;
}

async function saveState(appId, st) {
  await mkdir(STATE_DIR, { recursive: true });
  await writeFile(path.join(STATE_DIR, `${appId}.json`), JSON.stringify(st, null, 2), "utf8");
}

function broadcast(appId, payload) {
  const clients = sseClients.get(appId);
  if (!clients || clients.size === 0) return;
  const msg = `event: sync\ndata: ${JSON.stringify(payload)}\n\n`;
  for (const res of clients) {
    try {
      res.write(msg);
    } catch {
      clients.delete(res);
    }
  }
}

async function readJsonBody(req) {
  const chunks = [];
  let total = 0;
  for await (const chunk of req) {
    total += chunk.length;
    if (total > 1024 * 1024) throw new Error("Request body too large");
    chunks.push(chunk);
  }
  const raw = Buffer.concat(chunks).toString("utf8").trim();
  return raw ? JSON.parse(raw) : {};
}

function sendJson(res, status, obj) {
  const body = JSON.stringify(obj);
  res.writeHead(status, {
    "Content-Type": "application/json; charset=utf-8",
    "Cache-Control": "no-store",
  });
  res.end(body);
}

function escapeHtml(s) {
  return String(s ?? "")
    .replace(/&/g, "&amp;")
    .replace(/</g, "&lt;")
    .replace(/>/g, "&gt;")
    .replace(/"/g, "&quot;");
}

function renderSsrPage(appId, ssr) {
  return `<!doctype html>
<html lang="en">
<head>
  <meta charset="utf-8" />
  <meta name="viewport" content="width=device-width,initial-scale=1" />
  <title>${escapeHtml(ssr.title)} — Shrine SSR</title>
  <link rel="stylesheet" href="/studio.css" />
  <style>
    body { padding: 28px 20px; max-width: 780px; margin: 0 auto; }
    .ssr-banner { display:flex; justify-content:space-between; align-items:center; gap:12px;
      padding:10px 14px; border-radius:10px; background:rgba(16,185,129,0.12);
      border:1px solid rgba(16,185,129,0.35); margin-bottom:18px; font-size:13px; }
    .ssr-banner a { color:#6ee7b7; text-decoration:none; font-weight:600; }
  </style>
</head>
<body>
  <div class="ssr-banner">
    <span><strong>Real Native Wisp SSR</strong> — rendered on server in ${ssr.serverMs}ms from <code>apps/${appId}.foil</code> (0 JS executed)</span>
    <a href="/?app=${encodeURIComponent(appId)}">Open Interactive WASM Studio &rarr;</a>
  </div>
  <main id="ssr-root">${ssr.html}</main>
</body>
</html>`;
}

export function createServer() {
  return http.createServer(async (req, res) => {
    try {
      const url = new URL(req.url || "/", "http://127.0.0.1");
      let pathname;
      try {
        pathname = decodeURIComponent(url.pathname);
      } catch {
        res.writeHead(400, { "Content-Type": "text/plain" });
        res.end("Bad Request");
        return;
      }

      // 1. Real SSR HTML page: GET /app/:id
      const ssrMatch = pathname.match(/^\/app\/([a-z0-9_-]+)$/);
      if (req.method === "GET" && ssrMatch && APP_IDS.has(ssrMatch[1])) {
        const appId = ssrMatch[1];
        const st = await loadState(appId);
        const ssr = await runNativeApp({ appId, mode: "ssr", actions: st.actions });
        res.writeHead(200, { "Content-Type": "text/html; charset=utf-8", "Cache-Control": "no-store" });
        res.end(renderSsrPage(appId, ssr));
        return;
      }

      // 2. API: GET /api/apps
      if (req.method === "GET" && pathname === "/api/apps") {
        const list = [];
        for (const a of APPS) {
          const st = await loadState(a.id);
          list.push({ ...a, version: st.version, actionCount: st.actions.length });
        }
        sendJson(res, 200, { apps: list });
        return;
      }

      // 3. API: GET /api/app/:id/state
      const stateMatch = pathname.match(/^\/api\/app\/([a-z0-9_-]+)\/state$/);
      if (req.method === "GET" && stateMatch && APP_IDS.has(stateMatch[1])) {
        const appId = stateMatch[1];
        const st = await loadState(appId);
        const ssr = await runNativeApp({ appId, mode: "ssr", actions: st.actions });
        sendJson(res, 200, {
          appId,
          version: st.version,
          actions: st.actions,
          title: ssr.title,
          ssrHtml: ssr.html,
          vdom: ssr.vdom,
          serverMs: ssr.serverMs,
        });
        return;
      }

      // 4. API: SSE live multi-tab sync stream: GET /api/app/:id/stream
      const streamMatch = pathname.match(/^\/api\/app\/([a-z0-9_-]+)\/stream$/);
      if (req.method === "GET" && streamMatch && APP_IDS.has(streamMatch[1])) {
        const appId = streamMatch[1];
        const st = await loadState(appId);
        res.writeHead(200, {
          "Content-Type": "text/event-stream",
          "Cache-Control": "no-cache, no-transform",
          Connection: "keep-alive",
          "X-Accel-Buffering": "no",
        });
        res.write(`event: sync\ndata: ${JSON.stringify({ appId, version: st.version, actions: st.actions, init: true })}\n\n`);
        let set = sseClients.get(appId);
        if (!set) {
          set = new Set();
          sseClients.set(appId, set);
        }
        set.add(res);
        const ping = setInterval(() => {
          try {
            res.write(": ping\n\n");
          } catch {
            clearInterval(ping);
            set.delete(res);
          }
        }, 15000);
        req.on("close", () => {
          clearInterval(ping);
          set.delete(res);
        });
        return;
      }

      // 5. API: Authoritative action dispatch: POST /api/app/:id/act
      const actMatch = pathname.match(/^\/api\/app\/([a-z0-9_-]+)\/act$/);
      if (req.method === "POST" && actMatch && APP_IDS.has(actMatch[1])) {
        const appId = actMatch[1];
        const body = await readJsonBody(req);
        const delayMs = Math.max(0, Math.min(3000, Number(body.delayMs ?? url.searchParams.get("delayMs") ?? 0) || 0));
        if (delayMs > 0) {
          await new Promise((r) => setTimeout(r, delayMs));
        }

        const result = await enqueue(appId, async () => {
          const st = await loadState(appId);
          const candidate = {
            now: Math.floor(Date.now() / 1000),
            is_server: 1,
            op: String(body.op || ""),
            arg: String(body.arg ?? ""),
            args: Array.isArray(body.args) ? body.args.map(String) : [],
          };
          const nextActions = [...st.actions, candidate];
          const check = await runNativeApp({ appId, mode: "validate", actions: nextActions });
          if (!check.ok) {
            return {
              status: 400,
              payload: {
                ok: false,
                error: check.error || "Action rejected by server",
                version: st.version,
                actions: st.actions,
                serverMs: check.serverMs,
              },
            };
          }
          const clientReqId = typeof body.clientReqId === "string" ? body.clientReqId : undefined;
          st.actions = nextActions;
          st.version += 1;
          await saveState(appId, st);
          broadcast(appId, {
            appId,
            version: st.version,
            actions: st.actions,
            lastOp: candidate.op,
            clientReqId,
            serverMs: check.serverMs,
          });
          return {
            status: 200,
            payload: {
              ok: true,
              version: st.version,
              actions: st.actions,
              action: candidate,
              clientReqId,
              serverMs: check.serverMs,
            },
          };
        });
        sendJson(res, result.status, result.payload);
        return;
      }

      // 6. API: Reset app state: POST /api/app/:id/reset
      const resetMatch = pathname.match(/^\/api\/app\/([a-z0-9_-]+)\/reset$/);
      if (req.method === "POST" && resetMatch && APP_IDS.has(resetMatch[1])) {
        const appId = resetMatch[1];
        const st = await enqueue(appId, async () => {
          const s = await loadState(appId);
          s.actions = [];
          s.version += 1;
          await saveState(appId, s);
          broadcast(appId, { appId, version: s.version, actions: s.actions, reset: true });
          return s;
        });
        sendJson(res, 200, { ok: true, version: st.version, actions: st.actions });
        return;
      }

      // 7. Static files from dist/
      const rel = pathname === "/" ? "index.html" : pathname.replace(/^\/+/, "");
      const filePath = path.resolve(DIST, rel);
      if (filePath !== DIST && !filePath.startsWith(DIST + path.sep)) {
        res.writeHead(403);
        res.end("Forbidden");
        return;
      }
      const info = await stat(filePath).catch(() => null);
      if (!info || !info.isFile()) {
        res.writeHead(404);
        res.end("Not found");
        return;
      }
      const ext = path.extname(filePath).toLowerCase();
      const data = await readFile(filePath);
      res.writeHead(200, {
        "Content-Type": MIME[ext] || "application/octet-stream",
        "Cache-Control": ext === ".wasm" || ext === ".gz" ? "public, max-age=3600" : "no-cache",
      });
      res.end(data);
    } catch (err) {
      console.error("[server error]", err);
      if (!res.headersSent) {
        sendJson(res, 500, { ok: false, error: err?.message || String(err) });
      }
    }
  });
}

if (process.argv[1] === fileURLToPath(import.meta.url)) {
  const args = process.argv.slice(2);
  const portIdx = args.indexOf("--port");
  const port = portIdx >= 0 ? Number(args[portIdx + 1]) : Number(process.env.PORT || 8450);
  const host = process.env.HOST || "127.0.0.1";

  const server = createServer();
  server.listen(port, host, async () => {
    const nativeWisp = await getNativeWisp().catch((e) => `(unresolved: ${e.message})`);
    console.log(`[shrine-ui] Isomorphic Shrine Reactive UI server listening at http://${host}:${port}/`);
    console.log(`[shrine-ui] Native Wisp: ${nativeWisp}`);
    console.log(`[shrine-ui] Real SSR endpoints: /app/{counter,todos,notes,chat,kanban,poll}`);
  });
}
