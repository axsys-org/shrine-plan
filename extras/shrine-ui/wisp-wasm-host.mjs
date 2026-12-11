/**
 * Shared WASI + wisp.wasm runtime host helper used by Browser Web Workers
 * (`notebook-worker.mjs`, `notebook-ui-worker.mjs`, `shrine-worker.mjs`)
 * and Node.js build/test scripts (`build.mjs`, `verify.mjs`).
 */

const encoder = new TextEncoder();
const decoder = new TextDecoder();

export async function fetchGzipBytes(url) {
  const resp = await fetch(url);
  if (!resp.ok) throw new Error(`Failed to fetch ${url}: ${resp.status}`);
  if (typeof DecompressionStream === "function" && resp.body) {
    const ds = new DecompressionStream("gzip");
    const ab = await new Response(resp.body.pipeThrough(ds)).arrayBuffer();
    return new Uint8Array(ab);
  }
  throw new Error("Environment does not support DecompressionStream('gzip')");
}

export async function fetchGzipJson(url) {
  const bytes = await fetchGzipBytes(url);
  return JSON.parse(decoder.decode(bytes));
}

export async function createWispHost(wasmBytes, { JPlanHost, extraEnki = {}, deterministicRandom = false } = {}) {
  let instance = null;

  const u8 = () => new Uint8Array(instance.exports.memory.buffer);
  const dv = () => new DataView(instance.exports.memory.buffer);

  const jplanHost = new JPlanHost(() => instance.exports.memory);
  const enkiImports = { ...jplanHost.imports(), ...extraEnki };

  const wasi = {
    enki: enkiImports,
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
        if (deterministicRandom) {
          u8().fill(42, ptr, ptr + len);
        } else {
          crypto.getRandomValues(u8().subarray(ptr, ptr + len));
        }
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

  const { instance: inst } = await WebAssembly.instantiate(wasmBytes, wasi);
  instance = inst;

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

  function run({ fileRoot = null, snapDir = "snap", entry = "apps", arg = "_", emitTopLevel = 0 } = {}) {
    if (fileRoot !== null) {
      const rb = encoder.encode(fileRoot);
      const rp = alloc(rb, true);
      instance.exports.wisp_set_file_root(rp, rb.length);
      free(rp, rb.length + 1);
    }
    instance.exports.wisp_set_input(0, 0);
    instance.exports.wisp_set_emit_top_level(emitTopLevel);
    instance.exports.wisp_set_now(BigInt(Math.floor(Date.now() / 1000)));

    const strs = [snapDir, entry, arg];
    const encoded = strs.map((s) => encoder.encode(s));
    const ptrs = encoded.map((b) => alloc(b, true));
    const argv = instance.exports.wisp_alloc(4);
    try {
      const rc = instance.exports.wisp_run(ptrs[0], ptrs[1], ptrs[2], 0, argv);
      const outPtr = instance.exports.wisp_output_ptr(1);
      const outLen = instance.exports.wisp_output_len(1);
      const errPtr = instance.exports.wisp_error_ptr();
      const errLen = instance.exports.wisp_error_len();
      const stdout = decoder.decode(u8().slice(outPtr, outPtr + outLen));
      const stderr = decoder.decode(u8().slice(errPtr, errPtr + errLen));
      return { rc, stdout, stderr };
    } finally {
      ptrs.forEach((p, i) => free(p, encoded[i].length + 1));
      free(argv, 4);
    }
  }

  return {
    get instance() {
      return instance;
    },
    get memory() {
      return instance.exports.memory;
    },
    mount,
    run,
  };
}
