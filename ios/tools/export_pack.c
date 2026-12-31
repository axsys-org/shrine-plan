/*
 * Exports the reachable canonical Silo PIN closure of a native Enki store root
 * into a flat, portable, read-only pack file ("SHRNPK01") with NO 8 MiB per-pin
 * nat limit and NO LMDB lockfile or fixed-address mmap requirements on iOS.
 *
 * Format:
 *   8  bytes: magic "SHRNPK01"
 *   32 bytes: root pin SHA-256 hash
 *   4  bytes: uint32_t LE pin_count
 *   For each pin (in topological dependency order, root last):
 *     32 bytes: pin SHA-256 hash
 *     8  bytes: uint64_t LE stream_len
 *     N  bytes: canonical Silo stream bytes
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "axsys/ds.h"
#include "plan/eval.h"
#include "plan/heap.h"
#include "plan/store.h"
#include "store_internal.h"

typedef struct visit_entry {
  pl_val key;
  unsigned value;
} visit_entry;

static bool walk_closure(pl_val pin, visit_entry** seen, pl_val** order,
                         unsigned depth) {
  if (depth > PL_SILO_MAX_DEPTH || !pl_pin_is_hashed(pin))
    return false;
  pl_cell* p = pl_pin_resolved(pl_ptr(pin));
  pin = pl_make(PL_TAG_PIN, p);
  ptrdiff_t at = ax_hmgeti(*seen, pin);
  if (at >= 0)
    return (*seen)[at].value == 2;
  ax_hmput(*seen, pin, 1);
  for (uint32_t i = 0; i < pl_pin_npins(p); i++) {
    if (!walk_closure(pl_pin_subpins(p)[i], seen, order, depth + 1))
      return false;
  }
  ax_hmput(*seen, pin, 2);
  ax_arrpush(*order, pin);
  return true;
}

int main(int argc, char** argv) {
  if (argc != 3) {
    fprintf(stderr, "usage: export_pack <snap_dir> <out_pack_file>\n");
    return 2;
  }
  const char* snap_dir = argv[1];
  const char* out_path = argv[2];

  char err[256] = {0};
  pl_store* store = pl_store_new_native_ro(snap_dir, err, sizeof(err));
  if (!store) {
    fprintf(stderr, "export_pack: cannot open native store %s: %s\n", snap_dir, err);
    return 1;
  }

  uint8_t root_hash[32];
  if (!pl_store_get_root(store, root_hash)) {
    fprintf(stderr, "export_pack: store has no root\n");
    pl_store_free(store);
    return 1;
  }

  pl_heap* heap = pl_heap_new(1U << 16, store);
  pl_thread* t = pl_thread_new(heap);
  pl_val root_pin = pl_store_load(t, root_hash);

  visit_entry* seen = NULL;
  pl_val* order = NULL;
  if (!walk_closure(root_pin, &seen, &order, 0)) {
    fprintf(stderr, "export_pack: failed to walk pin closure\n");
    return 1;
  }

  uint32_t count = (uint32_t)ax_arrlen(order);
  FILE* f = fopen(out_path, "wb");
  if (!f) {
    perror("fopen");
    return 1;
  }

  const uint8_t magic[8] = {'S', 'H', 'R', 'N', 'P', 'K', '0', '1'};
  fwrite(magic, 1, 8, f);
  fwrite(root_hash, 1, 32, f);
  fwrite(&count, 4, 1, f);

  size_t total_stream_bytes = 0;
  for (uint32_t i = 0; i < count; i++) {
    pl_cell* p = pl_ptr(order[i]);
    uint8_t* stream = NULL;
    size_t n = 0;
    uint8_t hash[32];
    if (!pl_silo_encode_buffer(pl_pin_body(p), pl_pin_subpins(p),
                               pl_pin_npins(p), NULL, NULL, &stream, &n, hash,
                               err, sizeof(err))) {
      fprintf(stderr, "export_pack: encode pin %u failed: %s\n", i, err);
      fclose(f);
      return 1;
    }
    if (memcmp(hash, pl_pin_hash(order[i]), 32) != 0) {
      fprintf(stderr, "export_pack: hash mismatch on pin %u\n", i);
      fclose(f);
      return 1;
    }
    uint64_t len64 = (uint64_t)n;
    fwrite(hash, 1, 32, f);
    fwrite(&len64, 8, 1, f);
    fwrite(stream, 1, n, f);
    total_stream_bytes += n;
    ax_arrfree(stream);
  }
  fclose(f);

  printf("Exported %u pins (%zu bytes) -> %s\n", count, total_stream_bytes, out_path);
  ax_hmfree(seen);
  ax_arrfree(order);
  pl_thread_free(t);
  pl_heap_free(heap);
  pl_store_free(store);
  return 0;
}
