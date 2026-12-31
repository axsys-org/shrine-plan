/* Offline PLAN bytecode-to-C AOT transpiler for SHRNPK01 bundles.
 *
 * Usage:
 *   plan_aot_gen <bundle.bundle> <out_dir> [num_shards]
 *
 * Loads every LAW pin in the bundle using the exact same deterministic native
 * P6 bytecode compiler (pl_store_put_code) used on iOS, and emits sharded C
 * translation units (clim_aot_0.c .. clim_aot_<N-1>.c), clim_aot_table.c, and
 * clim_aot.h ready to compile with clang -O2 into libclim_aot.a.
 */

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <string>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <unordered_map>
#include <vector>

extern "C" {
#include "plan/aot.h"
#include "plan/bytecode.h"
#include "plan/eval.h"
#include "plan/heap.h"
#include "plan/nat.h"
#include "plan/store.h"
#include "plan/value.h"
}

struct PackEntry {
  const uint8_t* ptr;
  size_t len;
};

struct PackStoreCtx {
  uint8_t root_hash[32];
  std::unordered_map<std::string, PackEntry> entries;
};

static bool pack_get(void* ctx, const uint8_t hash[32], uint8_t** out_b,
                     size_t* out_s) {
  auto* p = static_cast<PackStoreCtx*>(ctx);
  std::string key(reinterpret_cast<const char*>(hash), 32);
  auto it = p->entries.find(key);
  if (it == p->entries.end())
    return false;
  uint8_t* buf = static_cast<uint8_t*>(malloc(it->second.len ? it->second.len : 1));
  if (!buf)
    return false;
  if (it->second.len)
    memcpy(buf, it->second.ptr, it->second.len);
  *out_b = buf;
  *out_s = it->second.len;
  return true;
}

static bool pack_has(void* ctx, const uint8_t hash[32]) {
  auto* p = static_cast<PackStoreCtx*>(ctx);
  std::string key(reinterpret_cast<const char*>(hash), 32);
  return p->entries.find(key) != p->entries.end();
}

static bool pack_get_root(void* ctx, uint8_t hash[32]) {
  auto* p = static_cast<PackStoreCtx*>(ctx);
  memcpy(hash, p->root_hash, 32);
  return true;
}

static void pack_close(void* ctx) {
  delete static_cast<PackStoreCtx*>(ctx);
}

struct EmittedEntry {
  uint8_t hash[32];
  uint32_t nops;
  uint64_t code_fp;
  std::string fn_name;
};

static std::string extract_law_name(pl_val body) {
  pl_val name = pl_law_name(pl_ptr(body));
  if (!pl_is_nat(name))
    return "";
  size_t n = pl_nat_byte_len(name);
  if (n > 48)
    n = 48;
  std::string out;
  out.reserve(n);
  for (size_t i = 0; i < n; i++) {
    uint8_t b = pl_nat_byte_at(name, i);
    if (b >= 0x20 && b <= 0x7e && b != '*' && b != '/')
      out.push_back(static_cast<char>(b));
    else
      out.push_back('_');
  }
  return out;
}

static uint64_t now_ms(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return static_cast<uint64_t>(ts.tv_sec) * 1000ULL +
         static_cast<uint64_t>(ts.tv_nsec) / 1000000ULL;
}

int main(int argc, char** argv) {
  if (argc < 3) {
    fprintf(stderr, "Usage: %s <clim-ios.bundle> <out_dir> [num_shards]\n",
            argv[0]);
    return 2;
  }
  const char* bundle_path = argv[1];
  const char* out_dir = argv[2];
  int num_shards = (argc >= 4) ? atoi(argv[3]) : 8;
  if (num_shards < 1)
    num_shards = 1;
  if (num_shards > 32)
    num_shards = 32;

  setenv("PL_CODECACHE", "0", 1);

  uint64_t t0 = now_ms();
  int fd = open(bundle_path, O_RDONLY);
  if (fd < 0) {
    perror("open bundle");
    return 1;
  }
  struct stat st {};
  if (fstat(fd, &st) != 0 || st.st_size < 44) {
    fprintf(stderr, "invalid bundle size\n");
    close(fd);
    return 1;
  }
  size_t len = static_cast<size_t>(st.st_size);
  void* mapping = mmap(nullptr, len, PROT_READ, MAP_PRIVATE, fd, 0);
  close(fd);
  if (mapping == MAP_FAILED) {
    perror("mmap bundle");
    return 1;
  }

  const uint8_t* bytes = static_cast<const uint8_t*>(mapping);
  if (memcmp(bytes, "SHRNPK01", 8) != 0) {
    fprintf(stderr, "bad SHRNPK01 magic\n");
    munmap(mapping, len);
    return 1;
  }

  auto* ctx = new PackStoreCtx();
  memcpy(ctx->root_hash, bytes + 8, 32);
  uint32_t count = 0;
  memcpy(&count, bytes + 40, 4);

  std::vector<std::string> all_hashes;
  all_hashes.reserve(count);
  ctx->entries.reserve(count);

  size_t pos = 44;
  for (uint32_t i = 0; i < count; i++) {
    if (pos + 40 > len) {
      fprintf(stderr, "truncated bundle at entry %u\n", i);
      delete ctx;
      munmap(mapping, len);
      return 1;
    }
    std::string key(reinterpret_cast<const char*>(bytes + pos), 32);
    uint64_t slen = 0;
    memcpy(&slen, bytes + pos + 32, 8);
    pos += 40;
    if (slen > len - pos) {
      fprintf(stderr, "truncated payload at entry %u\n", i);
      delete ctx;
      munmap(mapping, len);
      return 1;
    }
    ctx->entries.emplace(key, PackEntry{bytes + pos, static_cast<size_t>(slen)});
    all_hashes.push_back(std::move(key));
    pos += static_cast<size_t>(slen);
  }

  std::sort(all_hashes.begin(), all_hashes.end());
  all_hashes.erase(std::unique(all_hashes.begin(), all_hashes.end()),
                   all_hashes.end());

  pl_store_backend be{};
  be.ctx = ctx;
  be.get = pack_get;
  be.has = pack_has;
  be.get_root = pack_get_root;
  be.close = pack_close;

  uint8_t root_hash[32];
  memcpy(root_hash, ctx->root_hash, 32);

  pl_store* store = pl_store_new(be);
  store->format = PL_STORE_FORMAT_BUNDLE_V1;
  pl_heap* heap = pl_heap_new(static_cast<size_t>(1) << 24, store);
  pl_thread* t = pl_thread_new(heap);

  /* Load root first so canonical store pins are interned. */
  (void)pl_store_load(t, root_hash);
  store->format = PL_STORE_FORMAT_LEGACY_V1;

  mkdir(out_dir, 0755);

  std::vector<FILE*> shard_files(static_cast<size_t>(num_shards), nullptr);
  for (int s = 0; s < num_shards; s++) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/clim_aot_%d.c", out_dir, s);
    shard_files[s] = fopen(path, "w");
    if (!shard_files[s]) {
      perror(path);
      return 1;
    }
    fprintf(shard_files[s],
            "/* Auto-generated by plan_aot_gen (shard %d/%d) */\n"
            "#include \"plan/aot_rt.h\"\n\n",
            s, num_shards);
  }

  size_t law_count = 0;
  size_t compiled_count = 0;
  size_t emitted_count = 0;
  size_t skipped_small = 0;
  size_t total_ops = 0;
  size_t total_batches = 0;

  std::vector<EmittedEntry> emitted;
  emitted.reserve(4096);

  for (size_t i = 0; i < all_hashes.size(); i++) {
    const uint8_t* h = reinterpret_cast<const uint8_t*>(all_hashes[i].data());
    pl_val pin = pl_store_load(t, h);
    pl_cell* p = pl_as(PL_TAG_PIN, pin);
    if (!p)
      continue;
    pl_val body = pl_pin_body(p);
    if (pl_is_nat63(body) || pl_tag(body) != PL_TAG_LAW)
      continue;
    law_count++;

    pl_store_put_code(store, h);
    const pl_code* code = static_cast<const pl_code*>(pl_pin_code(p));
    if (!code)
      continue;
    compiled_count++;

    char fn_name[64];
    snprintf(fn_name, sizeof(fn_name), "aot_%02x%02x%02x%02x%02x%02x%02x%02x_%zu",
             h[0], h[1], h[2], h[3], h[4], h[5], h[6], h[7], emitted_count);

    std::string lname = extract_law_name(body);
    FILE* out = shard_files[emitted_count % static_cast<size_t>(num_shards)];
    if (pl_aot_emit_code(out, code, fn_name, lname.c_str())) {
      EmittedEntry e{};
      memcpy(e.hash, h, 32);
      e.nops = static_cast<uint32_t>(code->nops);
      e.code_fp = pl_aot_code_fingerprint(code);
      e.fn_name = fn_name;
      emitted.push_back(std::move(e));
      emitted_count++;
      total_ops += code->nops;
      total_batches += code->nbatches;
    } else {
      skipped_small++;
    }
  }

  for (int s = 0; s < num_shards; s++)
    fclose(shard_files[s]);

  /* Emit clim_aot.h */
  {
    char path[1024];
    snprintf(path, sizeof(path), "%s/clim_aot.h", out_dir);
    FILE* hf = fopen(path, "w");
    if (!hf) {
      perror(path);
      return 1;
    }
    fprintf(hf,
            "#ifndef CLIM_AOT_H\n"
            "#define CLIM_AOT_H\n"
            "#include <stdint.h>\n"
            "#ifdef __cplusplus\n"
            "extern \"C\" {\n"
            "#endif\n"
            "extern const uint8_t clim_aot_bundle_root[32];\n"
            "void clim_aot_register_all(void);\n"
            "#ifdef __cplusplus\n"
            "}\n"
            "#endif\n"
            "#endif\n");
    fclose(hf);
  }

  /* Emit clim_aot_table.c (entries are already strictly sorted by hash) */
  {
    char path[1024];
    snprintf(path, sizeof(path), "%s/clim_aot_table.c", out_dir);
    FILE* tf = fopen(path, "w");
    if (!tf) {
      perror(path);
      return 1;
    }
    fprintf(tf,
            "/* Auto-generated AOT dispatch table (%zu laws) */\n"
            "#include \"plan/aot.h\"\n"
            "#include \"clim_aot.h\"\n\n",
            emitted.size());
    for (const auto& e : emitted) {
      fprintf(tf, "extern uint32_t %s(pl_thread* t, pl_frame* fr, uint32_t pc);\n",
              e.fn_name.c_str());
    }
    fprintf(tf, "\nstatic const pl_aot_entry clim_aot_entries[] = {\n");
    for (const auto& e : emitted) {
      fprintf(tf, "  { {");
      for (int k = 0; k < 32; k++)
        fprintf(tf, "%s0x%02x", k ? "," : "", e.hash[k]);
      fprintf(tf, "}, %uu, UINT64_C(0x%016llx), %s },\n",
              e.nops, static_cast<unsigned long long>(e.code_fp),
              e.fn_name.c_str());
    }
    fprintf(tf,
            "};\n\n"
            "const uint8_t clim_aot_bundle_root[32] = {");
    for (int k = 0; k < 32; k++)
      fprintf(tf, "%s0x%02x", k ? "," : "", root_hash[k]);
    fprintf(tf,
            "};\n\n"
            "void clim_aot_register_all(void) {\n"
            "  pl_aot_register(clim_aot_entries, %zuu);\n"
            "}\n",
            emitted.size());
    fclose(tf);
  }

  uint64_t t1 = now_ms();
  fprintf(stderr,
          "[plan_aot_gen] pins=%zu laws=%zu compiled=%zu emitted=%zu "
          "skipped=%zu ops=%zu batches=%zu shards=%d time=%llums\n",
          all_hashes.size(), law_count, compiled_count, emitted_count,
          skipped_small, total_ops, total_batches, num_shards,
          static_cast<unsigned long long>(t1 - t0));

  pl_thread_free(t);
  pl_heap_free(heap);
  pl_store_free(store);
  munmap(mapping, len);
  return 0;
}
