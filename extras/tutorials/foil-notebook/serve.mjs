#!/usr/bin/env node
/**
 * Local HTTP server for the Foil Tutorial Live Notebook.
 *
 * Serves static assets from dist/ AND exposes POST /api/nb backed by native
 * PGO `wisp` (~400-500ms per cell compile+doctest+eval!) when available, while
 * static deployments seamlessly fall back to browser wisp.wasm.
 *
 * Usage: node serve.mjs [--port 8420] [--host 127.0.0.1]
 */

import http from "node:http";
import fs from "node:fs";
import { mkdir, mkdtemp, readFile, rm, stat, writeFile } from "node:fs/promises";
import { tmpdir } from "node:os";
import { spawnSync } from "node:child_process";
import { dirname, extname, join, normalize, resolve } from "node:path";
import { fileURLToPath } from "node:url";

const HERE = dirname(fileURLToPath(import.meta.url));
const REPO_ROOT = resolve(HERE, "../../..");
const DIST = resolve(HERE, "dist");
const SNAPS = join(DIST, "snaps");

const MIME = {
  ".html": "text/html; charset=utf-8",
  ".css": "text/css; charset=utf-8",
  ".js": "application/javascript; charset=utf-8",
  ".mjs": "application/javascript; charset=utf-8",
  ".json": "application/json; charset=utf-8",
  ".gz": "application/gzip",
  ".wasm": "application/wasm",
  ".svg": "image/svg+xml",
  ".png": "image/png",
  ".txt": "text/plain; charset=utf-8",
};

function resolveNativeWisp() {
  if (process.env.WISP && fs.existsSync(process.env.WISP)) return process.env.WISP;
  try {
    const res = spawnSync("nix", ["build", `${REPO_ROOT}#runtime`, "--no-link", "--print-out-paths"], {
      encoding: "utf8",
    });
    if (res.status === 0) {
      const p = join(res.stdout.trim().split("\n").pop(), "bin", "wisp");
      if (fs.existsSync(p)) return p;
    }
  } catch {
    // Fallback to static-only WASM mode
  }
  return null;
}

function parseArgs(argv) {
  let port = Number(process.env.PORT || 8420);
  let host = process.env.HOST || "127.0.0.1";
  for (let i = 0; i < argv.length; i++) {
    if (argv[i] === "--port" && argv[i + 1]) port = Number(argv[++i]);
    else if (argv[i] === "--host" && argv[i + 1]) host = argv[++i];
  }
  return { port, host };
}

async function readJsonBody(req) {
  const chunks = [];
  for await (const c of req) chunks.push(c);
  const raw = Buffer.concat(chunks).toString("utf8").trim();
  return raw ? JSON.parse(raw) : {};
}

async function main() {
  try {
    await stat(join(DIST, "index.html"));
  } catch {
    console.error(`[serve] ${DIST}/index.html not found. Run build first:\n  x/foil-notebook build`);
    process.exit(1);
  }

  const nativeWisp = fs.existsSync(join(SNAPS, "nb.plan")) ? resolveNativeWisp() : null;
  let foilSources = null;
  let workDir = null;

  if (nativeWisp) {
    foilSources = JSON.parse(await readFile(join(DIST, "foil-sources.json"), "utf8"));
    workDir = await mkdtemp(join(tmpdir(), "foil-nb-native-"));
    for (const [p, txt] of Object.entries(foilSources)) {
      const fp = join(workDir, p);
      await mkdir(dirname(fp), { recursive: true });
      await writeFile(fp, txt, "utf8");
    }
  }

  // Serialize native runs so nb_req.txt never races across concurrent cells
  let queue = Promise.resolve();
  function runNative(msg) {
    const task = async () => {
      const t0 = performance.now();
      const rootDir = join(workDir, "reaver", "src");
      let reqText = "";
      if (msg.type === "run-foil") {
        const modName = String(msg.modName || "cell").replace(/[^A-Za-z0-9_/-]/g, "_");
        await writeFile(join(rootDir, "foil", `${modName}.foil`), String(msg.source || ""), "utf8");
        reqText = `run\n${modName}\n${String(msg.expr || "").trim()}`;
      } else if (msg.type === "run-rex") {
        const mode = msg.mode === "reaver" ? "reaver" : "haskell";
        reqText = `rex\n${mode}\n${String(msg.source || "")}`;
      } else {
        throw new Error(`Unknown op type: ${msg.type}`);
      }
      await writeFile(join(rootDir, "nb_req.txt"), reqText, "utf8");
      const res = spawnSync(nativeWisp, ["--text-hash", "--file-root", rootDir, SNAPS, "nb", "_"], {
        cwd: workDir,
        encoding: "utf8",
        maxBuffer: 16 * 1024 * 1024,
      });
      const elapsedMs = Math.round(performance.now() - t0);
      const out = (res.stdout || "").trim();
      const idx = out.indexOf("{");
      if (res.status !== 0 || idx < 0) {
        return {
          ok: false,
          elapsedMs,
          backend: "native-wisp",
          data: { ok: false, error: res.stderr || `wisp exited ${res.status}`, diags: [] },
        };
      }
      const data = JSON.parse(out.slice(idx));
      return { ok: Boolean(data.ok), elapsedMs, backend: "native-wisp", data };
    };
    const next = queue.then(task, task);
    queue = next.catch(() => {});
    return next;
  }

  const { port, host } = parseArgs(process.argv.slice(2));
  const server = http.createServer(async (req, res) => {
    try {
      const url = new URL(req.url || "/", `http://${req.headers.host || "localhost"}`);
      let rel = decodeURIComponent(url.pathname);

      if (req.method === "GET" && rel === "/api/nb/status") {
        res.writeHead(200, { "content-type": "application/json; charset=utf-8", "cache-control": "no-store" });
        res.end(JSON.stringify({ native: Boolean(nativeWisp) }));
        return;
      }

      if (req.method === "POST" && rel === "/api/nb") {
        if (!nativeWisp) {
          res.writeHead(503, { "content-type": "application/json; charset=utf-8" });
          res.end(JSON.stringify({ ok: false, error: "Native wisp unavailable" }));
          return;
        }
        const body = await readJsonBody(req);
        const result = await runNative(body);
        res.writeHead(200, { "content-type": "application/json; charset=utf-8", "cache-control": "no-store" });
        res.end(JSON.stringify(result));
        return;
      }

      if (rel === "/" || rel === "") rel = "/index.html";
      const filePath = resolve(DIST, "." + normalize(rel));
      if (!filePath.startsWith(DIST)) {
        res.writeHead(403, { "content-type": "text/plain" });
        res.end("Forbidden");
        return;
      }
      const data = await readFile(filePath);
      const ext = extname(filePath);
      res.writeHead(200, {
        "content-type": MIME[ext] || "application/octet-stream",
        "cache-control": ext === ".wasm" || ext === ".gz" ? "public, max-age=3600" : "no-cache",
      });
      res.end(data);
    } catch (err) {
      if (err && (err.code === "ENOENT" || err.code === "EISDIR")) {
        res.writeHead(404, { "content-type": "text/plain" });
        res.end("Not found");
      } else {
        res.writeHead(500, { "content-type": "text/plain" });
        res.end(String(err));
      }
    }
  });

  server.listen(port, host, () => {
    const addr = server.address();
    console.log(`Foil Tutorial Live Notebook serving ${DIST}`);
    console.log(`  http://${host}:${addr.port}/`);
    console.log(`  Backend: ${nativeWisp ? `Native PGO wisp (${nativeWisp}) + wisp.wasm fallback` : "Browser wisp.wasm only"}`);
  });

  const shutdown = async () => {
    server.close();
    if (workDir) await rm(workDir, { recursive: true, force: true }).catch(() => {});
    process.exit(0);
  };
  process.on("SIGINT", shutdown);
  process.on("SIGTERM", shutdown);
}

main();
