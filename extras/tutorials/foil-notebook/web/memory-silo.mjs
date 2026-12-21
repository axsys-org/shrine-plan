/**
 * In-memory binary Silo pin cache for wisp.wasm (`wisp_set_persistent_store(1)`).
 *
 * Implements the 13 `enki` WASM Silo host imports against an in-memory pack
 * buffer and hash-to-extent index, plus a compact binary wire codec so
 * pre-compiled compiler pins load directly in binary Silo format without
 * re-parsing thousands of ASCII `.plan` text-hash files on every run.
 */

const FILE_MAGIC = new Uint8Array([0x45, 0x4e, 0x4b, 0x49, 0x53, 0x49, 0x4c, 0x4f]); // "ENKISILO"
const HASH_BYTES = 32;
const INDEX_BYTES = 24;

function hexKey(bytes, offset = 0) {
  let out = "";
  for (let i = 0; i < HASH_BYTES; i++) {
    out += bytes[offset + i].toString(16).padStart(2, "0");
  }
  return out;
}

function hexToBytes(hex) {
  const out = new Uint8Array(HASH_BYTES);
  for (let i = 0; i < HASH_BYTES; i++) {
    out[i] = parseInt(hex.slice(i * 2, i * 2 + 2), 16);
  }
  return out;
}

export class MemorySilo {
  constructor(memory) {
    this.memory = memory;
    this.objects = new Map();
    this.root = null;
    this.pack = new Uint8Array(1024 * 1024);
    this.packLen = 0;
    this.txs = new Map();
    this.nextTx = 1;
  }

  #ensureCap(need) {
    if (need <= this.pack.length) return;
    let cap = Math.max(1024 * 1024, this.pack.length);
    while (cap < need) cap *= 2;
    const next = new Uint8Array(cap);
    next.set(this.pack.subarray(0, this.packLen));
    this.pack = next;
  }

  loadBinary(buf) {
    const bytes = buf instanceof Uint8Array ? buf : new Uint8Array(buf);
    if (bytes.byteLength < 8 + HASH_BYTES + 4) {
      throw new Error("Invalid binary Silo bundle: too short");
    }
    for (let i = 0; i < FILE_MAGIC.length; i++) {
      if (bytes[i] !== FILE_MAGIC[i]) {
        throw new Error("Invalid binary Silo bundle: bad magic");
      }
    }
    const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
    this.root = bytes.slice(8, 8 + HASH_BYTES);
    const count = view.getUint32(8 + HASH_BYTES, true);
    let pos = 8 + HASH_BYTES + 4;
    this.objects.clear();
    for (let i = 0; i < count; i++) {
      const key = hexKey(bytes, pos);
      pos += HASH_BYTES;
      const val = bytes.slice(pos, pos + INDEX_BYTES);
      pos += INDEX_BYTES;
      this.objects.set(key, val);
    }
    this.pack = bytes.slice(pos);
    this.packLen = this.pack.byteLength;
    return count;
  }

  encodeBinary() {
    if (!this.root || this.root.byteLength !== HASH_BYTES) {
      throw new Error("Cannot encode Silo without a 32-byte root hash");
    }
    const count = this.objects.size;
    const headerLen = 8 + HASH_BYTES + 4 + count * (HASH_BYTES + INDEX_BYTES);
    const out = new Uint8Array(headerLen + this.packLen);
    out.set(FILE_MAGIC, 0);
    out.set(this.root, 8);
    new DataView(out.buffer).setUint32(8 + HASH_BYTES, count, true);
    let pos = 8 + HASH_BYTES + 4;
    for (const [hex, val] of this.objects) {
      out.set(hexToBytes(hex), pos);
      pos += HASH_BYTES;
      out.set(val, pos);
      pos += INDEX_BYTES;
    }
    out.set(this.pack.subarray(0, this.packLen), pos);
    return out;
  }

  imports() {
    return {
      silo_begin: () => {
        if (this.txs.size !== 0) return 0;
        const id = this.nextTx++ >>> 0 || this.nextTx++ >>> 0;
        this.txs.set(id, {
          start: this.packLen,
          end: this.packLen,
          objects: new Map(),
          root: null,
        });
        return id;
      },
      silo_index_get: (id, hashPtr, valPtr) => {
        const mem = new Uint8Array(this.memory().buffer);
        const k = hexKey(mem, hashPtr);
        const tx = id === 0 ? null : this.txs.get(id);
        const v = tx?.objects.get(k) ?? this.objects.get(k);
        if (!v) return 0;
        mem.set(v, valPtr);
        return 1;
      },
      silo_index_put: (id, hashPtr, valPtr) => {
        const tx = this.txs.get(id);
        if (!tx) return 0;
        const mem = new Uint8Array(this.memory().buffer);
        tx.objects.set(hexKey(mem, hashPtr), mem.slice(valPtr, valPtr + INDEX_BYTES));
        return 1;
      },
      silo_root_get: (id, ptr) => {
        const tx = id === 0 ? null : this.txs.get(id);
        const r = tx?.root ?? this.root;
        if (!r) return 0;
        new Uint8Array(this.memory().buffer, ptr, HASH_BYTES).set(r);
        return 1;
      },
      silo_root_put: (id, ptr) => {
        const tx = this.txs.get(id);
        if (!tx) return 0;
        tx.root = new Uint8Array(this.memory().buffer, ptr, HASH_BYTES).slice();
        return 1;
      },
      silo_pack_size: (id) => {
        if (id !== 0 && !this.txs.has(id)) return 0xffffffffffffffffn;
        return BigInt(this.packLen);
      },
      silo_pack_append: (id, offset, ptr, len) => {
        const tx = this.txs.get(id);
        const off = Number(offset);
        if (!tx || off !== tx.end) return 0;
        this.#ensureCap(off + len);
        this.pack.set(new Uint8Array(this.memory().buffer, ptr, len), off);
        tx.end = off + len;
        if (tx.end > this.packLen) this.packLen = tx.end;
        return 1;
      },
      silo_pack_read: (offset, ptr, len) => {
        const off = Number(offset);
        if (off + len > this.packLen) return 0;
        new Uint8Array(this.memory().buffer, ptr, len).set(
          this.pack.subarray(off, off + len),
        );
        return 1;
      },
      silo_pack_flush: (id) => (this.txs.has(id) ? 1 : 0),
      silo_pack_truncate: (id, len) => {
        const tx = this.txs.get(id);
        const n = Number(len);
        if (!tx || n < tx.start || n > tx.end) return 0;
        tx.end = n;
        this.packLen = n;
        return 1;
      },
      silo_commit: (id) => {
        const tx = this.txs.get(id);
        if (!tx) return 0;
        this.txs.delete(id);
        for (const [k, v] of tx.objects) this.objects.set(k, v);
        if (tx.root) this.root = tx.root;
        return 1;
      },
      silo_abort: (id) => {
        const tx = this.txs.get(id);
        if (!tx) return;
        this.txs.delete(id);
        this.packLen = tx.start;
      },
      silo_close: () => {},
    };
  }
}
