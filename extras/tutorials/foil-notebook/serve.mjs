#!/usr/bin/env node
/**
 * Zero-dependency static HTTP server for the built Foil Tutorial Live Notebook.
 * Usage: node serve.mjs [--port 8420] [--host 127.0.0.1]
 */

import http from "node:http";
import { readFile, stat } from "node:fs/promises";
import { dirname, extname, join, normalize, resolve } from "node:path";
import { fileURLToPath } from "node:url";

const HERE = dirname(fileURLToPath(import.meta.url));
const DIST = resolve(HERE, "dist");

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

function parseArgs(argv) {
  let port = Number(process.env.PORT || 8420);
  let host = process.env.HOST || "127.0.0.1";
  for (let i = 0; i < argv.length; i++) {
    if (argv[i] === "--port" && argv[i + 1]) port = Number(argv[++i]);
    else if (argv[i] === "--host" && argv[i + 1]) host = argv[++i];
  }
  return { port, host };
}

async function main() {
  try {
    await stat(join(DIST, "index.html"));
  } catch {
    console.error(`[serve] ${DIST}/index.html not found. Run build first:\n  x/foil-notebook build`);
    process.exit(1);
  }

  const { port, host } = parseArgs(process.argv.slice(2));
  const server = http.createServer(async (req, res) => {
    try {
      const url = new URL(req.url || "/", `http://${req.headers.host || "localhost"}`);
      let rel = decodeURIComponent(url.pathname);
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
  });

  const shutdown = () => {
    server.close(() => process.exit(0));
  };
  process.on("SIGINT", shutdown);
  process.on("SIGTERM", shutdown);
}

main();
