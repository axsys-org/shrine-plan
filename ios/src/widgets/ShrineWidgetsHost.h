#pragma once

#import <UIKit/UIKit.h>

#include <cstdint>
#include <functional>

#include "shrine_widgets_abi.hpp"
#include "shrine_widgets_gc.hpp"
#include "shrine_widgets_vm.hpp"

NS_ASSUME_NONNULL_BEGIN

// Process-wide counter of legacy CLIM Metal frame submissions so Gate B tests
// can assert zero CLIM GPU submissions while running in widgets mode.
extern "C" uint64_t shrine_clim_metal_submission_count(void);
extern "C" void shrine_clim_metal_record_submission(void);

@interface ShrineWidgetsLaunchConfig : NSObject
@property (nonatomic, copy) NSString* bundlePath;
@property (nonatomic, copy) NSString* resourceDir;
@property (nonatomic, assign) uint64_t fixture;  // 0 = chat, 1 = notes
// Optional periodic live-sync poll interval in ms (0 = disabled, default).
// Used by networked mounts (e.g. Grove Chat over live Mesa UDP) to poll for
// incoming replicated peer updates via Demand(edge=2) without any UIKit coupling.
@property (nonatomic, assign) uint64_t liveSyncIntervalMs;
@end

struct ShrineWidgetsMetrics {
  uint64_t nodes_visited = 0;
  uint64_t subtrees_skipped = 0;
  uint64_t list_resets = 0;
  uint64_t cell_rebinds = 0;
  uint64_t peak_mounted_cells = 0;
  uint64_t store_scope_count = 0;
  uint64_t store_scope_max_us = 0;
  uint64_t live_owner_count = 0;
  uint64_t events_submitted = 0;
  uint64_t presentations_accepted = 0;
  uint64_t last_seq = 0;
  uint64_t last_outcome = 0;
};

@interface ShrineWidgetsViewController : UIViewController

// Production launch: boots WidgetsVM against SHRNPK01 bundle + AOT pairing check.
- (instancetype)initWithLaunchConfig:(ShrineWidgetsLaunchConfig*)config;

// Direct-mount initializer for XCTest numeric fixtures & synthetic forms
// without booting a pack or spawning a VM worker thread.
- (instancetype)initForDirectMountWithStore:(pl_store*)store;

// Directly accepts and reconciles a promoted (or test-rooted) PresentationOwner.
// Retains `owner` internally and releases the previous owner safely after swap.
- (void)acceptPresentationOwner:(shrine::widgets::PresentationOwner*)owner;

// Lookup any currently mounted UIKit node view by its stable ABI v2 key.
- (nullable UIView*)mountedViewForKey:(uint64_t)key;

// Snapshot and reset reconciliation/event counters for automated assertions.
- (ShrineWidgetsMetrics)metricsSnapshot;
- (void)resetMetrics;

// Deterministic layout test overrides (no-op in production unless enabled).
- (void)setSimulatedSafeAreaInsets:(UIEdgeInsets)insets enabled:(BOOL)enabled;
- (void)setSimulatedKeyboardBottomOverlap:(CGFloat)overlap enabled:(BOOL)enabled;

// Intercept emitted semantic events in direct-mount synthetic form tests.
- (void)setDirectEventInterceptor:
    (void (^_Nullable)(const shrine::widgets::Event& ev))interceptor;

// Cleanly tears down mounted roots, data sources, and the VM worker.
- (void)shutdownWidgets;

@end

NS_ASSUME_NONNULL_END
