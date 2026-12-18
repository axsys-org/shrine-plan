#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <vector>

extern "C" {
#include "plan/store.h"
#include "plan/value.h"
}

namespace shrine::widgets {

class RootTable;

// RAII mutator scope for reading/manipulating store-owned PLAN values outside
// executor drives. Always acquire StoreScope BEFORE locking RootTable::mu_.
class StoreScope {
 public:
  explicit StoreScope(pl_store* store) : store_(store) {
    if (store_)
      pl_store_mutator_enter(store_);
  }
  ~StoreScope() {
    if (store_)
      pl_store_mutator_leave(store_);
  }
  StoreScope(const StoreScope&) = delete;
  StoreScope& operator=(const StoreScope&) = delete;

 private:
  pl_store* store_;
};

// Reference-counted owner of one promoted, store-owned frozen Presentation root.
// Stable heap address; its `root` slot is visited by RootTable's single static
// GC2 root source while registered.
struct PresentationOwner {
  pl_val root = 0;       // Store-owned Presentation = [session seq outcome msg? tree]
  pl_val tree = 0;       // Cached tree = root.args[4] (reachable from root)
  uint64_t session = 0;
  uint64_t seq = 0;
  uint64_t outcome = 0;
  uint64_t generation = 0;
  std::atomic<uint32_t> refs{1};
  bool registered = false;
  RootTable* table = nullptr;

  void retain() noexcept {
    refs.fetch_add(1, std::memory_order_relaxed);
  }
  void release() noexcept;
};

// Single static GC2 root source backed by a compact host-owned slot table.
// Registered ONCE via pl_store_gc_add_roots at host init and removed ONCE via
// pl_store_gc_del_roots at teardown (avoiding O(N) del_roots churn and teardown
// imbalance aborts).
//
// Lock ordering invariant (CRITICAL):
//   GC2 Pause 1 holds g->stopped=true + s->save_mu -> s->mu -> g->mu while
//   invoking gc2_visit_roots, which locks mu_. Therefore EVERY mutator thread
//   MUST enter StoreScope(store_) BEFORE locking mu_.
class RootTable {
 public:
  using RetireEnqueueFn = std::function<void(PresentationOwner*)>;

  RootTable(pl_store* store, RetireEnqueueFn enqueue_retire);
  ~RootTable();

  RootTable(const RootTable&) = delete;
  RootTable& operator=(const RootTable&) = delete;

  // Must be called inside an active StoreScope(store_) on the VM worker!
  // Registers `owner` in the live GC2 root table.
  void publish_in_scope(PresentationOwner* owner);

  // Called by PresentationOwner::release() when refs hits 0 (any thread).
  // Enqueues retirement onto the VM worker without taking mu_ or StoreScope.
  void schedule_retire(PresentationOwner* owner);

  // Must be called on the VM worker OUTSIDE StoreScope (acquires its own
  // StoreScope -> mu_ lock in the strict required order), unlinks and frees.
  void retire_on_worker(PresentationOwner* owner);

  // Unregisters the single static GC2 root source. Asserts zero live owners!
  void shutdown();

  size_t live_count() const;
  bool is_registered() const noexcept { return registered_; }
  pl_store* store() const noexcept { return store_; }

  // Helper to record per-root validated subtree metrics bounded to owner lifetime.
  uint64_t next_epoch() noexcept {
    return epoch_.fetch_add(1, std::memory_order_relaxed) + 1;
  }

 private:
  static void gc2_visit_roots(pl_root_visit visit, void* gc_ctx, void* src_ctx);

  pl_store* store_ = nullptr;
  RetireEnqueueFn enqueue_retire_;
  mutable std::mutex mu_;
  std::vector<PresentationOwner*> live_;
  bool registered_ = false;
  std::atomic<uint64_t> epoch_{0};
};

}  // namespace shrine::widgets
