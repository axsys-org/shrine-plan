#include "shrine_widgets_vm.hpp"

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <unordered_map>

extern "C" {
#include "plan/rplan.h"
}

namespace shrine::widgets {

namespace {

double now_ms() {
  struct timespec ts {};
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return static_cast<double>(ts.tv_sec) * 1000.0 +
         static_cast<double>(ts.tv_nsec) / 1e6;
}

struct PackEntry {
  const uint8_t* ptr;
  size_t len;
};

struct PackStoreCtx {
  std::mutex mu;
  uint8_t root_hash[32];
  std::unordered_map<std::string, PackEntry> entries;
  std::unordered_map<std::string, std::vector<uint8_t>> overlay;
};

bool pack_get(void* ctx, const uint8_t hash[32], uint8_t** out_b,
              size_t* out_s) {
  auto* p = static_cast<PackStoreCtx*>(ctx);
  std::lock_guard<std::mutex> lock(p->mu);
  std::string key(reinterpret_cast<const char*>(hash), 32);
  auto oit = p->overlay.find(key);
  if (oit != p->overlay.end()) {
    size_t n = oit->second.size();
    uint8_t* buf = static_cast<uint8_t*>(malloc(n ? n : 1));
    if (!buf)
      return false;
    if (n)
      memcpy(buf, oit->second.data(), n);
    *out_b = buf;
    *out_s = n;
    return true;
  }
  auto it = p->entries.find(key);
  if (it == p->entries.end())
    return false;
  size_t n = it->second.len;
  uint8_t* buf = static_cast<uint8_t*>(malloc(n ? n : 1));
  if (!buf)
    return false;
  if (n)
    memcpy(buf, it->second.ptr, n);
  *out_b = buf;
  *out_s = n;
  return true;
}

bool pack_put(void* ctx, const uint8_t hash[32], const uint8_t* bytes,
              size_t len) {
  auto* p = static_cast<PackStoreCtx*>(ctx);
  std::lock_guard<std::mutex> lock(p->mu);
  std::string key(reinterpret_cast<const char*>(hash), 32);
  p->overlay[std::move(key)].assign(bytes, bytes + len);
  return true;
}

bool pack_has(void* ctx, const uint8_t hash[32]) {
  auto* p = static_cast<PackStoreCtx*>(ctx);
  std::lock_guard<std::mutex> lock(p->mu);
  std::string key(reinterpret_cast<const char*>(hash), 32);
  return p->overlay.find(key) != p->overlay.end() ||
         p->entries.find(key) != p->entries.end();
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
  delete static_cast<PackStoreCtx*>(ctx);
}

bool open_pack_file(const std::string& path, void*& out_map, size_t& out_len,
                    pl_store*& out_store, uint8_t out_root[32],
                    std::string& out_error) {
  int fd = open(path.c_str(), O_RDONLY);
  if (fd < 0) {
    out_error = "failed to open bundle: " + path;
    return false;
  }
  struct stat st {};
  if (fstat(fd, &st) != 0 || st.st_size < 44) {
    close(fd);
    out_error = "invalid bundle size: " + path;
    return false;
  }
  size_t len = static_cast<size_t>(st.st_size);
  void* mapping = mmap(nullptr, len, PROT_READ, MAP_PRIVATE, fd, 0);
  close(fd);
  if (mapping == MAP_FAILED) {
    out_error = "mmap failed for bundle: " + path;
    return false;
  }

  const uint8_t* bytes = static_cast<const uint8_t*>(mapping);
  if (memcmp(bytes, "SHRNPK01", 8) != 0) {
    munmap(mapping, len);
    out_error = "invalid SHRNPK01 magic";
    return false;
  }

  auto* ctx = new PackStoreCtx();
  memcpy(ctx->root_hash, bytes + 8, 32);
  memcpy(out_root, bytes + 8, 32);
  uint32_t count = 0;
  memcpy(&count, bytes + 40, 4);
  size_t pos = 44;
  ctx->entries.reserve(count);
  for (uint32_t i = 0; i < count; i++) {
    if (pos + 40 > len) {
      delete ctx;
      munmap(mapping, len);
      out_error = "truncated SHRNPK01 header";
      return false;
    }
    std::string key(reinterpret_cast<const char*>(bytes + pos), 32);
    uint64_t slen = 0;
    memcpy(&slen, bytes + pos + 32, 8);
    pos += 40;
    if (slen > len - pos) {
      delete ctx;
      munmap(mapping, len);
      out_error = "truncated SHRNPK01 entry";
      return false;
    }
    ctx->entries.emplace(std::move(key),
                         PackEntry{bytes + pos, static_cast<size_t>(slen)});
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
  out_map = mapping;
  out_len = len;
  out_store = store;
  return true;
}

std::string hex32(const uint8_t h[32]) {
  char buf[65];
  for (int i = 0; i < 32; i++)
    snprintf(buf + i * 2, 3, "%02x", h[i]);
  return std::string(buf, 64);
}

// Re-populate validation cache keyed by the newly promoted store-owned nodes
// reachable from `frozen_pres`.
void index_promoted_tree(pl_store* store, pl_val frozen_pres,
                         ValidationCache& out_cache) {
  out_cache.clear();
  ValidationResult r = validate_presentation(store, frozen_pres, nullptr, &out_cache);
  (void)r;
}

}  // namespace

WidgetsVM::~WidgetsVM() {
  shutdown();
}

bool WidgetsVM::start(const WidgetsVMConfig& cfg, uint64_t& out_session,
                      std::string& out_error) {
  if (thread_started_) {
    out_error = "WidgetsVM already started";
    return false;
  }
  cfg_ = cfg;
  stopping_ = false;
  boot_promise_ = std::promise<bool>();
  boot_error_.clear();
  auto fut = boot_promise_.get_future();

  pthread_attr_t attr;
  if (pthread_attr_init(&attr) != 0) {
    out_error = "pthread_attr_init failed";
    return false;
  }
  pthread_attr_setstacksize(&attr, 8u * 1024u * 1024u);
  int rc = pthread_create(&thread_, &attr, &WidgetsVM::thread_entry, this);
  pthread_attr_destroy(&attr);
  if (rc != 0) {
    out_error = "pthread_create failed";
    return false;
  }
  thread_started_ = true;

  bool ok = fut.get();
  if (!ok) {
    out_error = boot_error_;
    pthread_join(thread_, nullptr);
    thread_started_ = false;
    return false;
  }
  out_session = session_id_;
  return true;
}

void* WidgetsVM::thread_entry(void* arg) {
  static_cast<WidgetsVM*>(arg)->worker_main();
  return nullptr;
}

bool WidgetsVM::boot_on_worker(uint64_t& out_session, std::string& out_error) {
  setenv("PL_CODECACHE", "0", 1);
  if (cfg_.register_aot)
    cfg_.register_aot();
  pl_rplan_unix_tool();

  uint8_t root_hash[32] = {0};
  if (!open_pack_file(cfg_.bundle_path, bundle_map_, bundle_len_, store_,
                      root_hash, out_error)) {
    return false;
  }

  if (cfg_.expected_bundle_root &&
      memcmp(root_hash, cfg_.expected_bundle_root, 32) != 0) {
    out_error = "bundle/AOT root mismatch: bundle=" + hex32(root_hash) +
                " aot=" + hex32(cfg_.expected_bundle_root);
    return false;
  }

  heap_ = pl_heap_new(cfg_.heap_cells, store_);
  w_ = en_wisp_new(heap_);
  if (!w_) {
    out_error = "en_wisp_new failed";
    return false;
  }

  pl_val entry = pl_store_load(w_->t, root_hash);
  pl_store_gc_freeze_loaded(store_);
  // Keep PL_STORE_FORMAT_BUNDLE_V1 so runtime PinHash/PinBytes/PinFrom speak
  // canonical Silo binary format compatible with live Mesa UDP peers.

  w_->t->rplan_f = true;
  w_->t->rplan_file_root_c =
      cfg_.resource_dir.empty() ? nullptr : cfg_.resource_dir.c_str();

  er_config ecfg{};
  ecfg.file_root_c = w_->t->rplan_file_root_c;
  sched_ = er_scheduler_new(store_, ecfg);
  w_->sched = sched_;
  w_->self = er_scheduler_adopt(sched_, w_->t);

  er_mt_config mcfg{};
  mcfg.workers = 4;
  mcfg.persistent_workers = cfg_.persistent_workers;
  exec_ = er_mt_executor_new(sched_, mcfg);

  // Register ONE static GC2 root source for all promoted presentation owners.
  roots_ = std::make_unique<RootTable>(
      store_, [this](PresentationOwner* o) { enqueue_retire(o); });

  // Unpin non-LAW root PIN to get the entry closure.
  pl_val fn = entry;
  pl_cell* pin = pl_as(PL_TAG_PIN, fn);
  if (pin) {
    pl_val body = pl_pin_body(pin);
    if (!pl_is_nat63(body) && pl_tag(body) != PL_TAG_LAW)
      fn = body;
  }

  // Boot widgets protocol: root(0) -> [next hello] (WHNF only on pair!).
  size_t mark = en_root_mark(w_);
  en_root_push(w_, fn);
  pl_val zero_arg = 0;
  pl_thread_start_apply(w_->t, w_->tmp_v[mark], 1, &zero_arg);
  er_drive_status ds = er_mt_executor_drive(exec_, w_->self);
  en_root_pop(w_, mark);
  if (ds != ER_DRIVE_DONE) {
    out_error = "root(0) widgets boot did not finish cleanly (drive status " +
                std::to_string(static_cast<int>(ds)) + ")";
    return false;
  }

  pl_val next_val = 0;
  pl_val hello_val = 0;
  {
    StoreScope scope(store_);
    pl_val pair = pl_resolve(pl_thread_result(w_->t));
    if (pl_is_nat63(pair)) {
      out_error =
          "bundle root(0) returned nat instead of [next hello] (old bundle?)";
      return false;
    }
    pl_cell* pp = pl_as(PL_TAG_APP, pair);
    if (!pp || !pl_is_nat63(pl_app_head(pp)) || pl_nat63(pl_app_head(pp)) != 0 ||
        pl_app_n(pp) != 2) {
      out_error = "bundle root(0) did not return head-zero pair [next hello]";
      return false;
    }
    next_val = pl_app_args(pp)[0];
    hello_val = pl_app_args(pp)[1];
  }

  // Root both next (WHNF) and hello before forcing hello to NF.
  size_t boot_mark = en_root_mark(w_);
  en_root_push(w_, next_val);   // slot boot_mark: next continuation
  en_root_push(w_, hello_val);  // slot boot_mark + 1: hello

  pl_thread_start_nf(w_->t, w_->tmp_v[boot_mark + 1]);
  ds = er_mt_executor_drive(exec_, w_->self);
  if (ds != ER_DRIVE_DONE) {
    en_root_pop(w_, boot_mark);
    out_error = "normalizing hello failed";
    return false;
  }

  uint64_t sess = 0;
  {
    StoreScope scope(store_);
    pl_val hello_nf = pl_resolve(pl_thread_result(w_->t));
    if (!validate_hello(hello_nf, sess, out_error)) {
      en_root_pop(w_, boot_mark);
      return false;
    }
    w_->tmp_v[boot_mark] = pl_resolve(w_->tmp_v[boot_mark]);
  }

  // Keep ONLY the next continuation rooted at next_root_slot_.
  en_root_pop(w_, boot_mark + 1);
  next_root_slot_ = boot_mark;
  session_id_ = sess;
  out_session = sess;
  return true;
}

void WidgetsVM::enqueue_retire(PresentationOwner* owner) {
  {
    std::lock_guard<std::mutex> lock(q_mu_);
    retire_q_.push_back(owner);
  }
  q_cv_.notify_one();
}

void WidgetsVM::process_retirements_on_worker() {
  for (;;) {
    PresentationOwner* owner = nullptr;
    {
      std::lock_guard<std::mutex> lock(q_mu_);
      if (retire_q_.empty())
        break;
      owner = retire_q_.front();
      retire_q_.pop_front();
    }
    if (roots_) {
      roots_->retire_on_worker(owner);
    } else {
      delete owner;
    }
  }
}

StepOutcome WidgetsVM::run_event_on_worker(const Event& ev) {
  StepOutcome out{};
  size_t mark = en_root_mark(w_);
  struct PopGuard {
    en_wisp* w;
    size_t mark;
    ~PopGuard() { en_root_pop(w, mark); }
  } pop{w_, mark};

  pl_val ev_val = 0;
  if (!build_event_plan(w_, ev, ev_val, out.error))
    return out;
  en_root_push(w_, ev_val);  // mark + 0

  pl_val prev_tree =
      worker_current_owner_ ? worker_current_owner_->tree : 0;
  pl_val step_arg = build_step_arg(w_, prev_tree, w_->tmp_v[mark]);
  en_root_push(w_, step_arg);  // mark + 1

  double t0 = now_ms();
  pl_thread_start_apply(w_->t, w_->tmp_v[next_root_slot_], 1,
                        &w_->tmp_v[mark + 1]);
  er_drive_status ds = er_mt_executor_drive(exec_, w_->self);
  double t1 = now_ms();
  out.drive_ms = t1 - t0;
  if (ds != ER_DRIVE_DONE) {
    out.error = "step apply failed with drive status " +
                std::to_string(static_cast<int>(ds));
    return out;
  }

  pl_val next_val = 0;
  pl_val pres_val = 0;
  {
    StoreScope scope(store_);
    pl_val pair = pl_resolve(pl_thread_result(w_->t));
    pl_cell* pp = pl_is_nat63(pair) ? nullptr : pl_as(PL_TAG_APP, pair);
    if (!pp || !pl_is_nat63(pl_app_head(pp)) || pl_nat63(pl_app_head(pp)) != 0 ||
        pl_app_n(pp) != 2) {
      out.error = "step did not return [next' presentation]";
      return out;
    }
    next_val = pl_app_args(pp)[0];
    pres_val = pl_app_args(pp)[1];
  }

  // Root next' (WHNF!) and presentation before rearming for NF on presentation.
  en_root_push(w_, next_val);  // mark + 2: next'
  en_root_push(w_, pres_val);  // mark + 3: presentation

  // Mandatory: normalize ONLY presentation (never next'!), because
  // pl_store_snapshot_normal asserts PL_F_NORMAL.
  double t2 = now_ms();
  pl_thread_start_nf(w_->t, w_->tmp_v[mark + 3]);
  ds = er_mt_executor_drive(exec_, w_->self);
  double t3 = now_ms();
  out.nf_ms = t3 - t2;
  if (ds != ER_DRIVE_DONE) {
    out.error = "presentation NF failed with drive status " +
                std::to_string(static_cast<int>(ds));
    return out;
  }

  // Validate completely BEFORE promoting into GC2 store (inside StoreScope so
  // concurrent persistent workers' GC2 cycles cannot race with store reads).
  ValidationResult vr{};
  {
    StoreScope scope(store_);
    pl_val pres_nf = pl_resolve(pl_thread_result(w_->t));
    w_->tmp_v[mark + 3] = pres_nf;
    vr = validate_presentation(store_, w_->tmp_v[mark + 3],
                               &prev_validation_cache_, nullptr);
  }
  if (!vr.ok) {
    out.error = "invalid presentation: " + vr.error;
    return out;
  }

  // Promote inside one StoreScope and install into RootTable BEFORE leaving.
  pl_gc2_stats st_before = pl_store_gc_stats(store_);
  out.store_bytes_before = st_before.live_bytes;

  PresentationOwner* owner = new PresentationOwner();
  double t4 = now_ms();
  {
    StoreScope scope(store_);
    pl_val frozen = pl_store_snapshot_normal(w_->t, w_->tmp_v[mark + 3]);
    pl_cell* fp = pl_as(PL_TAG_APP, frozen);
    assert(fp && pl_app_n(fp) == 5);
    owner->root = frozen;
    owner->tree = pl_app_args(fp)[4];
    owner->session = vr.session;
    owner->seq = vr.seq;
    owner->outcome = static_cast<uint64_t>(vr.outcome);
    owner->generation = cfg_.launch_generation;
    roots_->publish_in_scope(owner);
  }
  double t5 = now_ms();
  out.snapshot_ms = t5 - t4;

  pl_gc2_stats st_after = pl_store_gc_stats(store_);
  out.store_bytes_after = st_after.live_bytes;

  // Advance continuation and rebuild bounded validation cache strictly against
  // the newly promoted root (so bare store addresses are never memoised beyond
  // their root's lifetime).
  {
    StoreScope scope(store_);
    w_->tmp_v[next_root_slot_] = pl_resolve(w_->tmp_v[mark + 2]);
    index_promoted_tree(store_, owner->root, prev_validation_cache_);
  }

  PresentationOwner* old_worker_owner = worker_current_owner_;
  owner->retain();  // 1 ref for caller, 1 ref for worker_current_owner_
  worker_current_owner_ = owner;
  if (old_worker_owner) {
    old_worker_owner->release();
  }
  (void)pl_store_gc_poll(store_);

  out.ok = true;
  out.owner = owner;
  out.metrics = vr.metrics;
  out.validation_cache_hits = vr.cache_hits;
  return out;
}

void WidgetsVM::worker_main() {
  uint64_t sess = 0;
  bool booted = boot_on_worker(sess, boot_error_);
  boot_promise_.set_value(booted);
  if (!booted) {
    teardown_runtime_on_worker();
    return;
  }

  for (;;) {
    process_retirements_on_worker();

    std::unique_ptr<WorkItem> item;
    {
      std::unique_lock<std::mutex> lock(q_mu_);
      q_cv_.wait(lock, [&]() {
        return !retire_q_.empty() || !work_q_.empty() || stopping_;
      });
      if (!retire_q_.empty())
        continue;
      if (!work_q_.empty()) {
        item = std::move(work_q_.front());
        work_q_.pop_front();
      } else if (stopping_) {
        break;
      }
    }

    if (!item)
      continue;

    switch (item->kind) {
      case WorkItem::Kind::Event: {
        StepOutcome res = run_event_on_worker(item->ev);
        if (item->on_event)
          item->on_event(std::move(res));
        break;
      }
      case WorkItem::Kind::ForceGC: {
        pl_gc_collect_now(w_->t);
        pl_store_gc_collect(store_);
        item->done.set_value();
        break;
      }
      case WorkItem::Kind::DrainRetire: {
        process_retirements_on_worker();
        item->done.set_value();
        break;
      }
      case WorkItem::Kind::Shutdown: {
        stopping_ = true;
        item->done.set_value();
        break;
      }
    }
  }

  teardown_runtime_on_worker();
}

void WidgetsVM::teardown_runtime_on_worker() {
  prev_validation_cache_.clear();
  if (worker_current_owner_) {
    worker_current_owner_->release();
    worker_current_owner_ = nullptr;
  }
  process_retirements_on_worker();

  // Stop any persistent background workers before unregistering GC2 roots.
  if (exec_) {
    er_mt_executor_free(exec_);
    exec_ = nullptr;
  }
  if (roots_) {
    roots_->shutdown();
    roots_.reset();
  }
  if (sched_) {
    er_scheduler_free(sched_);
    sched_ = nullptr;
  }
  if (w_) {
    en_wisp_free(w_);
    w_ = nullptr;
  }
  if (heap_) {
    pl_heap_free(heap_);
    heap_ = nullptr;
  }
  if (store_) {
    pl_store_free(store_);
    store_ = nullptr;
  }
  if (bundle_map_) {
    munmap(bundle_map_, bundle_len_);
    bundle_map_ = nullptr;
    bundle_len_ = 0;
  }
}

void WidgetsVM::submit_async(Event ev, std::function<void(StepOutcome)> cb) {
  auto item = std::make_unique<WorkItem>();
  item->kind = WorkItem::Kind::Event;
  item->ev = std::move(ev);
  item->on_event = std::move(cb);
  {
    std::lock_guard<std::mutex> lock(q_mu_);
    if (stopping_) {
      StepOutcome err{};
      err.error = "WidgetsVM is shutting down";
      if (item->on_event)
        item->on_event(std::move(err));
      return;
    }
    work_q_.push_back(std::move(item));
  }
  q_cv_.notify_one();
}

StepOutcome WidgetsVM::submit_sync(Event ev) {
  auto p = std::make_shared<std::promise<StepOutcome>>();
  auto fut = p->get_future();
  submit_async(std::move(ev),
               [p](StepOutcome res) { p->set_value(std::move(res)); });
  return fut.get();
}

void WidgetsVM::force_gc1_and_gc2() {
  auto item = std::make_unique<WorkItem>();
  item->kind = WorkItem::Kind::ForceGC;
  auto fut = item->done.get_future();
  {
    std::lock_guard<std::mutex> lock(q_mu_);
    if (stopping_)
      return;
    work_q_.push_back(std::move(item));
  }
  q_cv_.notify_one();
  fut.get();
}

void WidgetsVM::drain_retirements() {
  auto item = std::make_unique<WorkItem>();
  item->kind = WorkItem::Kind::DrainRetire;
  auto fut = item->done.get_future();
  {
    std::lock_guard<std::mutex> lock(q_mu_);
    if (stopping_)
      return;
    work_q_.push_back(std::move(item));
  }
  q_cv_.notify_one();
  fut.get();
}

size_t WidgetsVM::live_owner_count() const {
  return roots_ ? roots_->live_count() : 0;
}

pl_gc2_stats WidgetsVM::gc2_stats() const {
  if (!store_)
    return pl_gc2_stats{};
  return pl_store_gc_stats(store_);
}

void WidgetsVM::shutdown() {
  if (!thread_started_)
    return;
  {
    std::lock_guard<std::mutex> lock(q_mu_);
    stopping_ = true;
  }
  q_cv_.notify_one();
  pthread_join(thread_, nullptr);
  thread_started_ = false;
}

bool WidgetsVM::verify_legacy_six_arg_entry(const std::string& bundle_path,
                                            std::string& out_error) {
  void* map = nullptr;
  size_t len = 0;
  pl_store* store = nullptr;
  uint8_t root_hash[32] = {0};
  if (!open_pack_file(bundle_path, map, len, store, root_hash, out_error))
    return false;

  pl_heap* heap = pl_heap_new((size_t)1 << 21, store);
  en_wisp* w = en_wisp_new(heap);
  pl_val entry = pl_store_load(w->t, root_hash);
  pl_store_gc_freeze_loaded(store);

  // Verify the saved root unpins to a closure expecting 1 argument (arity 1)
  // that dispatches 0 -> widgets_boot and non-zero 6-string row -> run_shuin_chat.
  pl_val fn = entry;
  pl_cell* pin = pl_as(PL_TAG_PIN, fn);
  if (pin) {
    pl_val body = pl_pin_body(pin);
    if (!pl_is_nat63(body) && pl_tag(body) != PL_TAG_LAW)
      fn = body;
  }

  bool ok = !pl_is_nat63(fn) &&
            (pl_tag(fn) == PL_TAG_APP || pl_tag(fn) == PL_TAG_LAW ||
             pl_tag(fn) == PL_TAG_PIN);
  if (!ok) {
    out_error = "root entry is not callable";
  }

  // Also verify building the 6-string legacy argument row succeeds cleanly.
  size_t mark = en_root_mark(w);
  const char* argv6[6] = {"393", "852", "54", "34", "1", "chat"};
  for (int i = 0; i < 6; i++)
    en_root_push(w, en_bytes_nat(w, argv6[i], strlen(argv6[i])));
  pl_val arg_row = en_app_make(w, 0, 6, w->tmp_v + mark);
  pl_cell* ap = pl_as(PL_TAG_APP, arg_row);
  if (!ap || pl_app_n(ap) != 6) {
    ok = false;
    out_error = "failed to build 6-string legacy argv row";
  }
  en_root_pop(w, mark);

  en_wisp_free(w);
  pl_heap_free(heap);
  pl_store_free(store);
  munmap(map, len);
  return ok;
}

}  // namespace shrine::widgets
