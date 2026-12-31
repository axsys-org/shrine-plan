#include "shrine_widgets_gc.hpp"

#include <algorithm>
#include <cassert>

namespace shrine::widgets {

void PresentationOwner::release() noexcept {
  uint32_t prev = refs.fetch_sub(1, std::memory_order_acq_rel);
  assert(prev > 0);
  if (prev == 1) {
    if (table) {
      table->schedule_retire(this);
    } else {
      delete this;
    }
  }
}

RootTable::RootTable(pl_store* store, RetireEnqueueFn enqueue_retire)
    : store_(store), enqueue_retire_(std::move(enqueue_retire)) {
  assert(store_ != nullptr);
  pl_store_gc_add_roots(store_, &RootTable::gc2_visit_roots, this);
  registered_ = true;
}

RootTable::~RootTable() {
  shutdown();
}

void RootTable::gc2_visit_roots(pl_root_visit visit, void* gc_ctx,
                                void* src_ctx) {
  auto* self = static_cast<RootTable*>(src_ctx);
  // Safe: Pause 1 runs with all mutators stopped (active == 0) and every
  // mutator acquires StoreScope BEFORE locking mu_, so mu_ is guaranteed free.
  std::lock_guard<std::mutex> lock(self->mu_);
  for (PresentationOwner* owner : self->live_) {
    if (owner && owner->root != 0) {
      visit(&owner->root, gc_ctx);
    }
  }
}

void RootTable::publish_in_scope(PresentationOwner* owner) {
  assert(owner != nullptr);
  assert(!owner->registered);
  std::lock_guard<std::mutex> lock(mu_);
  owner->table = this;
  owner->registered = true;
  live_.push_back(owner);
}

void RootTable::schedule_retire(PresentationOwner* owner) {
  if (enqueue_retire_) {
    enqueue_retire_(owner);
  } else {
    retire_on_worker(owner);
  }
}

void RootTable::retire_on_worker(PresentationOwner* owner) {
  if (!owner)
    return;
  if (owner->registered) {
    // Strict lock order: StoreScope BEFORE mu_.
    StoreScope scope(store_);
    std::lock_guard<std::mutex> lock(mu_);
    auto it = std::find(live_.begin(), live_.end(), owner);
    if (it != live_.end()) {
      *it = live_.back();
      live_.pop_back();
    }
    owner->registered = false;
    owner->root = 0;
    owner->tree = 0;
  }
  delete owner;
}

void RootTable::shutdown() {
  if (!registered_)
    return;
  {
    StoreScope scope(store_);
    std::lock_guard<std::mutex> lock(mu_);
    assert(live_.empty() &&
           "RootTable::shutdown called with live PresentationOwners");
  }
  pl_store_gc_del_roots(store_, &RootTable::gc2_visit_roots, this);
  registered_ = false;
}

size_t RootTable::live_count() const {
  // Diagnostic helper: must not be called while holding a conflicting lock.
  StoreScope scope(store_);
  std::lock_guard<std::mutex> lock(mu_);
  return live_.size();
}

}  // namespace shrine::widgets
