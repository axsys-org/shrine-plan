/*
 * Native macOS desktop runner for the compiled Foil CLIM bundle
 * (ios/build/clim-ios.bundle) using enki-three's SDL3 + Metal 4 + SLJIT runtime.
 *
 * Usage:
 *   shrine_macos [chat|docs] [--width W] [--height H] [--ticks N]
 *                [--bundle PATH] [--res-dir PATH]
 */
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

extern "C" {
#include "axsys/allocator.h"
#include "enki/actor.h"
#include "enki/wisp.h"
#include "plan/build.h"
#include "plan/debug.h"
#include "plan/eval.h"
#include "plan/heap.h"
#include "plan/nat.h"
#include "plan/rplan.h"
#include "plan/store.h"
void ng_set_render_thread(void);
void ng_clear_render_thread(void);
void ng_os_main_prepare(void);
void ng_os_main_run(void);
void ng_os_main_stop(void);
}

namespace {

struct PackEntry {
  const uint8_t* ptr;
  size_t len;
};

struct PackStoreCtx {
  const uint8_t* base = nullptr;
  size_t map_len = 0;
  std::mutex mu;
  uint8_t root_hash[32] = {};
  std::unordered_map<std::string, PackEntry> entries;
  std::unordered_map<std::string, std::vector<uint8_t>> overlay;
};

bool pack_get(void* ctx, const uint8_t hash[32], uint8_t** out_b, size_t* out_s) {
  auto* p = static_cast<PackStoreCtx*>(ctx);
  std::lock_guard<std::mutex> lock(p->mu);
  std::string key(reinterpret_cast<const char*>(hash), 32);
  auto oit = p->overlay.find(key);
  if (oit != p->overlay.end()) {
    size_t n = oit->second.size();
    uint8_t* buf = static_cast<uint8_t*>(malloc(n ? n : 1));
    if (!buf) return false;
    if (n) memcpy(buf, oit->second.data(), n);
    *out_b = buf;
    *out_s = n;
    return true;
  }
  auto it = p->entries.find(key);
  if (it == p->entries.end()) return false;
  uint8_t* buf = static_cast<uint8_t*>(malloc(it->second.len ? it->second.len : 1));
  if (!buf) return false;
  if (it->second.len) memcpy(buf, it->second.ptr, it->second.len);
  *out_b = buf;
  *out_s = it->second.len;
  return true;
}

bool pack_has(void* ctx, const uint8_t hash[32]) {
  auto* p = static_cast<PackStoreCtx*>(ctx);
  std::lock_guard<std::mutex> lock(p->mu);
  std::string key(reinterpret_cast<const char*>(hash), 32);
  return p->overlay.find(key) != p->overlay.end() ||
         p->entries.find(key) != p->entries.end();
}

bool pack_put(void* ctx, const uint8_t hash[32], const uint8_t* bytes, size_t len) {
  auto* p = static_cast<PackStoreCtx*>(ctx);
  std::lock_guard<std::mutex> lock(p->mu);
  std::string key(reinterpret_cast<const char*>(hash), 32);
  std::vector<uint8_t> copy;
  if (bytes && len) copy.assign(bytes, bytes + len);
  p->overlay[std::move(key)] = std::move(copy);
  return true;
}

bool pack_put_root(void* ctx, const uint8_t hash[32]) {
  auto* p = static_cast<PackStoreCtx*>(ctx);
  std::lock_guard<std::mutex> lock(p->mu);
  memcpy(p->root_hash, hash, 32);
  return true;
}

bool pack_get_root(void* ctx, uint8_t hash[32]) {
  auto* p = static_cast<PackStoreCtx*>(ctx);
  std::lock_guard<std::mutex> lock(p->mu);
  memcpy(hash, p->root_hash, 32);
  return true;
}

void pack_close(void* ctx) {
  auto* p = static_cast<PackStoreCtx*>(ctx);
  if (p->base && p->map_len)
    munmap(const_cast<uint8_t*>(p->base), p->map_len);
  delete p;
}

pl_store* open_shrine_pack_store(const char* path, uint8_t out_root[32]) {
  int fd = open(path, O_RDONLY);
  if (fd < 0) {
    perror("open bundle");
    return nullptr;
  }
  struct stat st{};
  if (fstat(fd, &st) != 0 || st.st_size < 44) {
    close(fd);
    return nullptr;
  }
  size_t len = static_cast<size_t>(st.st_size);
  void* mapped = mmap(nullptr, len, PROT_READ, MAP_PRIVATE, fd, 0);
  close(fd);
  if (mapped == MAP_FAILED) {
    perror("mmap bundle");
    return nullptr;
  }
  const uint8_t* bytes = static_cast<const uint8_t*>(mapped);
  if (memcmp(bytes, "SHRNPK01", 8) != 0) {
    munmap(mapped, len);
    fprintf(stderr, "shrine_macos: invalid SHRNPK01 header in %s\n", path);
    return nullptr;
  }
  auto* ctx = new PackStoreCtx();
  ctx->base = bytes;
  ctx->map_len = len;
  memcpy(ctx->root_hash, bytes + 8, 32);
  memcpy(out_root, bytes + 8, 32);
  uint32_t count = 0;
  memcpy(&count, bytes + 40, 4);
  size_t pos = 44;
  ctx->entries.reserve(count);
  for (uint32_t i = 0; i < count; i++) {
    if (pos + 40 > len) {
      pack_close(ctx);
      return nullptr;
    }
    std::string key(reinterpret_cast<const char*>(bytes + pos), 32);
    uint64_t slen = 0;
    memcpy(&slen, bytes + pos + 32, 8);
    pos += 40;
    if (slen > len - pos) {
      pack_close(ctx);
      return nullptr;
    }
    ctx->entries.emplace(std::move(key), PackEntry{bytes + pos, static_cast<size_t>(slen)});
    pos += static_cast<size_t>(slen);
  }
  pl_store_backend be{};
  be.ctx = ctx;
  be.get = pack_get;
  be.put = pack_put;
  be.has = pack_has;
  be.put_root = pack_put_root;
  be.get_root = pack_get_root;
  be.close = pack_close;
  pl_store* store = pl_store_new(be);
  store->format = PL_STORE_FORMAT_BUNDLE_V1;
  return store;
}

pl_val make_str_row(en_wisp* w, int argc, const char* const* argv) {
  size_t mark = en_root_mark(w);
  for (int i = 0; i < argc; i++)
    en_root_push(w, en_string_nat(w, argv[i]));
  pl_val row = 0;
  if (argc > 0) {
    pl_gc_reserve(w->t, PL_APP_CELLS(static_cast<size_t>(argc)));
    row = pl_mk_app_from(w->t, 0, static_cast<uint32_t>(argc), &w->tmp_v[mark]);
  }
  en_root_pop(w, mark);
  return row;
}

struct VmArgs {
  std::string mode;
  std::string bundle;
  std::string res_dir;
  int width;
  int height;
  int max_ticks;
  int rc = 1;
};

void* vm_render_thread_main(void* raw) {
  auto* a = static_cast<VmArgs*>(raw);
  ng_set_render_thread();

  pl_rplan_unix_tool();

  uint8_t root_hash[32] = {0};
  pl_store* store = open_shrine_pack_store(a->bundle.c_str(), root_hash);
  if (!store) {
    a->rc = 1;
    ng_clear_render_thread();
    ng_os_main_stop();
    return nullptr;
  }

  pl_heap* heap = pl_heap_new(static_cast<size_t>(1) << 23, store);
  en_wisp* w = en_wisp_new(heap);
  if (!w) {
    fprintf(stderr, "shrine_macos: en_wisp_new failed\n");
    pl_heap_free(heap);
    pl_store_free(store);
    a->rc = 1;
    ng_clear_render_thread();
    ng_os_main_stop();
    return nullptr;
  }

  pl_val entry = pl_store_load(w->t, root_hash);
  pl_store_gc_freeze_loaded(store);
  store->format = PL_STORE_FORMAT_LEGACY_V1;

  w->t->rplan_f = true;
  w->t->rplan_file_root_c = a->res_dir.c_str();

  er_config cfg{};
  cfg.file_root_c = a->res_dir.c_str();
  er_scheduler* sched = er_scheduler_new(store, cfg);
  w->sched = sched;
  w->self = er_scheduler_adopt(sched, w->t);

  char w_s[32], h_s[32], t_s[32];
  snprintf(w_s, sizeof(w_s), "%d", a->width);
  snprintf(h_s, sizeof(h_s), "%d", a->height);
  snprintf(t_s, sizeof(t_s), "%d", a->max_ticks);
  const char* app_argv[6] = {w_s, h_s, "0", "0", t_s, a->mode.c_str()};

  pl_val fn = entry;
  for (;;) {
    pl_cell* pin = pl_as(PL_TAG_PIN, fn);
    if (pin == nullptr || pl_as(PL_TAG_LAW, pl_pin_body(pin)) != nullptr)
      break;
    fn = pl_pin_body(pin);
  }

  size_t mark = en_root_mark(w);
  en_root_push(w, fn);
  en_root_push(w, 0);
  w->tmp_v[mark + 1] = make_str_row(w, 6, app_argv);

  fprintf(stderr, "[shrine_macos] Booting Foil CLIM [%s] (%dx%d, ticks=%d, split OS-main/render)...\n",
          a->mode.c_str(), a->width, a->height, a->max_ticks);

  er_mt_config mt_cfg{};
  mt_cfg.workers = 0; /* auto-scale to host CPU cores */
  er_mt_executor* exec = er_mt_executor_new(sched, mt_cfg);
  pl_thread_start_call_nf(w->t, w->tmp_v[mark], w->tmp_v[mark + 1]);
  er_drive_status ds = er_mt_executor_drive(exec, w->self);
  er_mt_executor_free(exec);
  en_root_pop(w, mark);

  int rc = 0;
  if (ds != ER_DRIVE_DONE) {
    if (ds == ER_DRIVE_DEADLOCK) {
      fprintf(stderr, "[shrine_macos] Exited with error: deadlock\n");
    } else {
      size_t dn = 0;
      char* ds_s = pl_show(ax_allocator_system(), w->t->exn, &dn);
      fprintf(stderr, "[shrine_macos] Exited with error: %s (%.*s)\n",
              w->t->exn_msg ? w->t->exn_msg : "PLAN exception",
              (int)dn, ds_s ? ds_s : "");
      if (ds_s) free(ds_s);
    }
    rc = 1;
  }

  er_scheduler_free(sched);
  en_wisp_free(w);
  pl_heap_free(heap);
  pl_store_free(store);
  a->rc = rc;
  ng_clear_render_thread();
  ng_os_main_stop();
  return nullptr;
}

} // namespace

int main(int argc, char** argv) {
  VmArgs args;
  args.mode = "chat";
  args.bundle = "/Users/test/dev/reaver-two/ios/build/clim-ios.bundle";
  args.res_dir = "/Users/test/dev/reaver-two/ios/build/macos-res";
  args.width = 1280;
  args.height = 800;
  args.max_ticks = 0;

  for (int i = 1; i < argc; i++) {
    std::string a = argv[i];
    if (a == "chat" || a == "docs") {
      args.mode = a;
    } else if (a == "--width" && i + 1 < argc) {
      args.width = atoi(argv[++i]);
    } else if (a == "--height" && i + 1 < argc) {
      args.height = atoi(argv[++i]);
    } else if (a == "--ticks" && i + 1 < argc) {
      args.max_ticks = atoi(argv[++i]);
    } else if (a == "--bundle" && i + 1 < argc) {
      args.bundle = argv[++i];
    } else if (a == "--res-dir" && i + 1 < argc) {
      args.res_dir = argv[++i];
    } else if (a == "-h" || a == "--help") {
      fprintf(stderr,
              "Usage: %s [chat|docs] [--width W] [--height H] [--ticks N] "
              "[--bundle PATH] [--res-dir PATH]\n",
              argv[0]);
      return 0;
    }
  }

  /* Prepare SDL3/AppKit on the OS main thread, spawn the dedicated 8 MiB
   * Render/VM coordinator pthread, and keep Cocoa's main thread purely on
   * event pumping + SDL_RunOnMainThread callbacks. */
  ng_os_main_prepare();

  pthread_t vm_tid;
  pthread_attr_t attr;
  pthread_attr_init(&attr);
  pthread_attr_setstacksize(&attr, static_cast<size_t>(8) * 1024 * 1024);
  if (pthread_create(&vm_tid, &attr, vm_render_thread_main, &args) != 0) {
    pthread_attr_destroy(&attr);
    fprintf(stderr, "shrine_macos: failed to spawn VM/render thread\n");
    return 1;
  }
  pthread_attr_destroy(&attr);

  ng_os_main_run();
  pthread_join(vm_tid, nullptr);
  return args.rc;
}
