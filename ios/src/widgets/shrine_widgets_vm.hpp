#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <pthread.h>
#include <string>

#include "shrine_widgets_abi.hpp"
#include "shrine_widgets_gc.hpp"

extern "C" {
#include "enki/actor.h"
#include "enki/wisp.h"
#include "plan/eval.h"
#include "plan/heap.h"
#include "plan/store.h"
}

namespace shrine::widgets {

struct WidgetsVMConfig {
  std::string bundle_path;
  std::string resource_dir;
  // Optional 32-byte expected SHRNPK01 root hash (e.g. clim_aot_bundle_root).
  // If non-null, boot fails loudly on mismatch.
  const uint8_t* expected_bundle_root = nullptr;
  // Optional callback invoked on VM thread before loading the store (e.g.
  // clim_aot_register_all).
  std::function<void()> register_aot;
  uint64_t launch_generation = 1;
  size_t heap_cells = (size_t)1 << 22;  // 32 MiB per semispace
  // Keep spawned actors (e.g. helm + mesa_wire UDP pump) running in the
  // background between WidgetsVM step events.
  bool persistent_workers = false;
};

struct StepOutcome {
  bool ok = false;
  std::string error;
  // Retained owner when ok == true; caller MUST call owner->release().
  PresentationOwner* owner = nullptr;
  SubtreeMetrics metrics{};
  size_t validation_cache_hits = 0;
  size_t store_bytes_before = 0;
  size_t store_bytes_after = 0;
  double drive_ms = 0.0;
  double nf_ms = 0.0;
  double snapshot_ms = 0.0;
};

// Dedicated-thread Enki VM driver for the frozen-presentation UIKit ABI v2.
// Owns the bundle mmap, store, heap, wisp, er_scheduler, er_mt_executor,
// single static GC2 RootTable, and 8 MiB worker pthread.
class WidgetsVM {
 public:
  WidgetsVM() = default;
  ~WidgetsVM();

  WidgetsVM(const WidgetsVM&) = delete;
  WidgetsVM& operator=(const WidgetsVM&) = delete;

  // Starts the VM worker thread, loads the pack, verifies bundle/AOT pairing,
  // invokes root(0) -> [next hello], and validates ABI v2 hello.
  bool start(const WidgetsVMConfig& cfg, uint64_t& out_session,
             std::string& out_error);

  // Submits an event asynchronously; callback runs on the VM worker with a
  // retained PresentationOwner* (caller must release it).
  void submit_async(Event ev, std::function<void(StepOutcome)> cb);

  // Synchronous convenience wrapper around submit_async (for harnesses/tests).
  StepOutcome submit_sync(Event ev);

  // Diagnostic / Gate A stress controls (execute on VM worker).
  void force_gc1_and_gc2();
  void drain_retirements();
  size_t live_owner_count() const;
  pl_gc2_stats gc2_stats() const;
  pl_store* store() const noexcept { return store_; }

  // Fences new work, drains retirements, unregisters the static GC2 root
  // source, joins the VM worker, and tears down runtime structures in order.
  void shutdown();

  // Helper: verifies that the exact same SHRNPK01 bundle still accepts a
  // 6-argument legacy row (without launching Metal) by checking that the
  // non-zero branch resolves to run_shuin_chat closure.
  static bool verify_legacy_six_arg_entry(const std::string& bundle_path,
                                          std::string& out_error);

 private:
  struct WorkItem {
    enum class Kind { Event, ForceGC, DrainRetire, Shutdown } kind;
    Event ev{};
    std::function<void(StepOutcome)> on_event;
    std::promise<void> done;
  };

  static void* thread_entry(void* arg);
  void worker_main();
  bool boot_on_worker(uint64_t& out_session, std::string& out_error);
  void process_retirements_on_worker();
  StepOutcome run_event_on_worker(const Event& ev);
  void teardown_runtime_on_worker();
  void enqueue_retire(PresentationOwner* owner);

  WidgetsVMConfig cfg_{};
  uint64_t session_id_ = 0;

  // Owned exclusively by VM worker after start() until join().
  void* bundle_map_ = nullptr;
  size_t bundle_len_ = 0;
  pl_store* store_ = nullptr;
  pl_heap* heap_ = nullptr;
  en_wisp* w_ = nullptr;
  er_scheduler* sched_ = nullptr;
  er_mt_executor* exec_ = nullptr;
  std::unique_ptr<RootTable> roots_;
  size_t next_root_slot_ = 0;
  PresentationOwner* worker_current_owner_ = nullptr;
  ValidationCache prev_validation_cache_;

  // Thread & queues.
  pthread_t thread_{};
  bool thread_started_ = false;
  mutable std::mutex q_mu_;
  std::condition_variable q_cv_;
  std::deque<std::unique_ptr<WorkItem>> work_q_;
  std::deque<PresentationOwner*> retire_q_;
  bool stopping_ = false;

  // Boot handshake.
  std::promise<bool> boot_promise_;
  std::string boot_error_;
};

}  // namespace shrine::widgets
