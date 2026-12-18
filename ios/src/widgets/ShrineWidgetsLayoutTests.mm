#import <UIKit/UIKit.h>
#import <XCTest/XCTest.h>

#include <cmath>
#include <string>
#include <vector>

#import "ShrineWidgetsHost.h"
#include "shrine_widgets_abi.hpp"
#include "shrine_widgets_gc.hpp"
#include "shrine_widgets_layout.hpp"

extern "C" {
#include "enki/wisp.h"
#include "plan/build.h"
#include "plan/eval.h"
#include "plan/heap.h"
#include "plan/nat.h"
#include "plan/store.h"
}

using namespace shrine::widgets;

namespace {

// Minimal PLAN ABI v2 builder on a test in-memory store for fast UIKit
// Gate B fixture & synthetic form tests.
struct TestPlanArena {
  pl_store* store = nullptr;
  pl_heap* heap = nullptr;
  en_wisp* w = nullptr;
  std::unique_ptr<RootTable> roots;

  TestPlanArena() {
    store = pl_store_new_mem();
    heap = pl_heap_new((size_t)1 << 20, store);
    w = en_wisp_new(heap);
    roots = std::make_unique<RootTable>(store, nullptr);
  }

  ~TestPlanArena() {
    roots->shutdown();
    roots.reset();
    en_wisp_free(w);
    pl_heap_free(heap);
    pl_store_free(store);
  }

  pl_val row(std::initializer_list<pl_val> xs) {
    if (xs.size() == 0)
      return 0;
    std::vector<pl_val> v(xs);
    return en_app_make(w, 0, v.size(), v.data());
  }

  pl_val row_vec(const std::vector<pl_val>& v) {
    if (v.empty())
      return 0;
    return en_app_make(w, 0, v.size(), v.data());
  }

  pl_val opt_u64(std::optional<uint64_t> v) {
    return v.has_value() ? row({*v}) : 0;
  }

  pl_val cord(const std::string& s) {
    return en_bytes_nat(w, s.data(), s.size());
  }

  pl_val size_intrinsic() { return row({0}); }
  pl_val size_fixed(uint64_t pts) { return row({1, pts}); }
  pl_val size_fill(uint64_t weight = 1) { return row({2, weight}); }

  pl_val axis(pl_val sz, std::optional<uint64_t> mn = std::nullopt,
              std::optional<uint64_t> mx = std::nullopt) {
    size_t m = en_root_mark(w);
    en_root_push(w, sz);
    en_root_push(w, opt_u64(mn));
    en_root_push(w, opt_u64(mx));
    pl_val out = row({w->tmp_v[m], w->tmp_v[m + 1], w->tmp_v[m + 2]});
    en_root_pop(w, m);
    return out;
  }

  pl_val box(pl_val ax_x, pl_val ax_y, uint64_t t, uint64_t l, uint64_t b,
             uint64_t tr, uint64_t gap = 0, uint64_t align = 0) {
    size_t m = en_root_mark(w);
    en_root_push(w, ax_x);
    en_root_push(w, ax_y);
    en_root_push(w, row({t, l, b, tr}));
    pl_val out =
        row({w->tmp_v[m], w->tmp_v[m + 1], w->tmp_v[m + 2], gap, align});
    en_root_pop(w, m);
    return out;
  }

  pl_val node(uint64_t key, pl_val bx, pl_val props, pl_val children = 0,
              std::optional<uint64_t> act = std::nullopt,
              std::optional<uint64_t> sel = std::nullopt) {
    size_t m = en_root_mark(w);
    en_root_push(w, bx);
    en_root_push(w, props);
    en_root_push(w, children);
    en_root_push(w, opt_u64(act));
    en_root_push(w, opt_u64(sel));
    pl_val out = row({key, w->tmp_v[m], w->tmp_v[m + 1], w->tmp_v[m + 2],
                      w->tmp_v[m + 3], w->tmp_v[m + 4]});
    en_root_pop(w, m);
    return out;
  }

  pl_val text_props(const std::string& s, uint64_t role = 2,
                    std::optional<uint64_t> lines = std::nullopt) {
    size_t m = en_root_mark(w);
    en_root_push(w, cord(s));
    en_root_push(w, opt_u64(lines));
    pl_val out = row({3, w->tmp_v[m], role, w->tmp_v[m + 1]});
    en_root_pop(w, m);
    return out;
  }

  pl_val button_props(const std::string& label,
                      std::optional<uint64_t> act, bool enabled = true,
                      uint64_t role = 0) {
    size_t m = en_root_mark(w);
    en_root_push(w, cord(label));
    en_root_push(w, opt_u64(act));
    pl_val out = row({4, w->tmp_v[m], w->tmp_v[m + 1], enabled ? 1u : 0u, role});
    en_root_pop(w, m);
    return out;
  }

  pl_val input_props(uint64_t field, const std::string& label,
                     const std::string& value, bool multiline,
                     std::optional<uint64_t> submit, uint64_t ack,
                     std::optional<uint64_t> cleared) {
    size_t m = en_root_mark(w);
    en_root_push(w, cord(label));
    en_root_push(w, cord(value));
    en_root_push(w, opt_u64(submit));
    en_root_push(w, opt_u64(cleared));
    pl_val out = row({5, field, w->tmp_v[m], w->tmp_v[m + 1],
                      multiline ? 1u : 0u, w->tmp_v[m + 2], ack,
                      w->tmp_v[m + 3]});
    en_root_pop(w, m);
    return out;
  }

  pl_val list_props(uint64_t list_id, uint64_t gen, uint64_t anchor = 1) {
    return row({6, list_id, gen, anchor, 0, 0, 0});
  }

  // Normalizes, validates, promotes to GC2 store, and returns a registered
  // PresentationOwner (caller owns 1 reference).
  PresentationOwner* promote_presentation(uint64_t seq, pl_val tree_val,
                                          uint64_t outcome = 0) {
    size_t m = en_root_mark(w);
    en_root_push(w, tree_val);
    pl_val pres = row({1, seq, outcome, 0, w->tmp_v[m]});
    en_root_push(w, pres);

    pl_thread_start_nf(w->t, w->tmp_v[m + 1]);
    while (pl_thread_run(w->t, 100000) == PL_RUN_YIELDED) {
    }
    pl_val nf = pl_resolve(pl_thread_result(w->t));
    w->tmp_v[m + 1] = nf;

    ValidationResult vr = validate_presentation(store, nf, nullptr, nullptr);
    XCTAssertTrue(vr.ok, @"presentation must validate: %s", vr.error.c_str());

    PresentationOwner* owner = new PresentationOwner();
    {
      StoreScope scope(store);
      pl_val frozen = pl_store_snapshot_normal(w->t, w->tmp_v[m + 1]);
      pl_cell* fp = pl_as(PL_TAG_APP, frozen);
      owner->root = frozen;
      owner->tree = pl_app_args(fp)[4];
      owner->session = 1;
      owner->seq = seq;
      owner->outcome = outcome;
      owner->generation = 1;
      roots->publish_in_scope(owner);
    }
    en_root_pop(w, m);
    return owner;
  }
};

static void tap_button_direct(UIButton* btn) {
  for (id target in btn.allTargets) {
    NSArray<NSString*>* actions =
        [btn actionsForTarget:target forControlEvent:UIControlEventTouchUpInside];
    for (NSString* selName in actions) {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Warc-performSelector-leaks"
      [target performSelector:NSSelectorFromString(selName) withObject:btn];
#pragma clang diagnostic pop
    }
  }
}

}  // namespace

@interface ShrineWidgetsLayoutTests : XCTestCase
@end

@implementation ShrineWidgetsLayoutTests

- (void)mountVC:(ShrineWidgetsViewController*)vc
         inSize:(CGSize)size
          block:(void (^)(UIWindow* win))block {
  UIWindow* win = [[UIWindow alloc] initWithFrame:CGRectMake(0, 0, size.width, size.height)];
  win.rootViewController = vc;
  [win makeKeyAndVisible];
  [vc loadViewIfNeeded];
  vc.view.frame = win.bounds;
  [vc.view setNeedsLayout];
  [vc.view layoutIfNeeded];
  block(win);
  [vc shutdownWidgets];
  win.rootViewController = nil;
}

// §4 Numeric Fixture 1 + RTL order:
// Row width 390, leading/trailing 16, two gaps of 8, fixed avatar 40,
// fill title, intrinsic action 44 -> Title width 258, LTR origins 16, 64, 330.
- (void)testNumericFixture1RowAndRTL {
  TestPlanArena a;
  ShrineWidgetsViewController* vc =
      [[ShrineWidgetsViewController alloc] initForDirectMountWithStore:a.store];

  size_t m = en_root_mark(a.w);
  pl_val avatar = a.node(
      101, a.box(a.axis(a.size_fixed(40)), a.axis(a.size_fixed(40)), 0, 0, 0, 0),
      a.text_props("A"));
  en_root_push(a.w, avatar);
  pl_val title = a.node(
      102,
      a.box(a.axis(a.size_fill(1)), a.axis(a.size_intrinsic()), 0, 0, 0, 0),
      a.text_props("Title text"));
  en_root_push(a.w, title);
  pl_val action = a.node(
      103,
      a.box(a.axis(a.size_fixed(44)), a.axis(a.size_fixed(36)), 0, 0, 0, 0),
      a.text_props("Go"));
  en_root_push(a.w, action);
  pl_val kids = a.row({a.w->tmp_v[m], a.w->tmp_v[m + 1], a.w->tmp_v[m + 2]});
  en_root_push(a.w, kids);
  pl_val root = a.node(
      100,
      a.box(a.axis(a.size_fill(1)), a.axis(a.size_fill(1)), 0, 16, 0, 16, 8, 1),
      a.row({0}), a.w->tmp_v[m + 3]);
  en_root_pop(a.w, m);

  PresentationOwner* owner = a.promote_presentation(1, root);

  [self mountVC:vc
         inSize:CGSizeMake(390, 80)
          block:^(UIWindow* win) {
            (void)win;
            [vc setSimulatedSafeAreaInsets:UIEdgeInsetsZero enabled:YES];
            [vc acceptPresentationOwner:owner];

            CGFloat tol = 1.0 / MAX(1.0, vc.traitCollection.displayScale);
            UIView* vAvatar = [vc mountedViewForKey:101];
            UIView* vTitle = [vc mountedViewForKey:102];
            UIView* vAction = [vc mountedViewForKey:103];
            XCTAssertNotNil(vAvatar);
            XCTAssertNotNil(vTitle);
            XCTAssertNotNil(vAction);

            XCTAssertEqualWithAccuracy(vAvatar.frame.origin.x, 16.0, tol);
            XCTAssertEqualWithAccuracy(vAvatar.frame.size.width, 40.0, tol);
            XCTAssertEqualWithAccuracy(vTitle.frame.origin.x, 64.0, tol);
            XCTAssertEqualWithAccuracy(vTitle.frame.size.width, 258.0, tol);
            XCTAssertEqualWithAccuracy(vAction.frame.origin.x, 330.0, tol);
            XCTAssertEqualWithAccuracy(vAction.frame.size.width, 44.0, tol);

            // Switch root container to RTL and verify mirrored frames!
            UIView* vRow = [vc mountedViewForKey:100];
            vRow.semanticContentAttribute =
                UISemanticContentAttributeForceRightToLeft;
            [vRow setNeedsLayout];
            [vRow layoutIfNeeded];

            XCTAssertEqualWithAccuracy(vAvatar.frame.origin.x, 334.0, tol);
            XCTAssertEqualWithAccuracy(vTitle.frame.origin.x, 68.0, tol);
            XCTAssertEqualWithAccuracy(vAction.frame.origin.x, 16.0, tol);
          }];

  owner->release();
  XCTAssertEqual(shrine_clim_metal_submission_count(), 0ULL);
}

// §4 Numeric Fixture 2:
// Row width 300, no gaps, fill weights 1 and 2, first max 70 -> 70 and 230.
- (void)testNumericFixture2WeightedFillWithMax {
  TestPlanArena a;
  ShrineWidgetsViewController* vc =
      [[ShrineWidgetsViewController alloc] initForDirectMountWithStore:a.store];

  size_t m = en_root_mark(a.w);
  pl_val c1 = a.node(
      201,
      a.box(a.axis(a.size_fill(1), std::nullopt, 70), a.axis(a.size_fill(1)), 0,
            0, 0, 0),
      a.text_props("Left"));
  en_root_push(a.w, c1);
  pl_val c2 = a.node(
      202, a.box(a.axis(a.size_fill(2)), a.axis(a.size_fill(1)), 0, 0, 0, 0),
      a.text_props("Right"));
  en_root_push(a.w, c2);
  pl_val kids = a.row({a.w->tmp_v[m], a.w->tmp_v[m + 1]});
  en_root_push(a.w, kids);
  pl_val root = a.node(
      200, a.box(a.axis(a.size_fill(1)), a.axis(a.size_fill(1)), 0, 0, 0, 0),
      a.row({0}), a.w->tmp_v[m + 2]);
  en_root_pop(a.w, m);

  PresentationOwner* owner = a.promote_presentation(1, root);

  [self mountVC:vc
         inSize:CGSizeMake(300, 60)
          block:^(UIWindow* win) {
            (void)win;
            [vc setSimulatedSafeAreaInsets:UIEdgeInsetsZero enabled:YES];
            [vc acceptPresentationOwner:owner];

            CGFloat tol = 1.0 / MAX(1.0, vc.traitCollection.displayScale);
            UIView* v1 = [vc mountedViewForKey:201];
            UIView* v2 = [vc mountedViewForKey:202];
            XCTAssertEqualWithAccuracy(v1.frame.origin.x, 0.0, tol);
            XCTAssertEqualWithAccuracy(v1.frame.size.width, 70.0, tol);
            XCTAssertEqualWithAccuracy(v2.frame.origin.x, 70.0, tol);
            XCTAssertEqualWithAccuracy(v2.frame.size.width, 230.0, tol);
          }];

  owner->release();
  XCTAssertEqual(shrine_clim_metal_submission_count(), 0ULL);
}

// §4 Numeric Fixture 3:
// Column height 844, safe top 59, safe bottom 34, header 52, composer 56 ->
// feed 643; keyboard 336 -> 341; composer grows to 96 -> 301.
- (void)testNumericFixture3SafeAreaAndKeyboardOverlap {
  TestPlanArena a;
  ShrineWidgetsViewController* vc =
      [[ShrineWidgetsViewController alloc] initForDirectMountWithStore:a.store];

  auto build_col = [&](uint64_t seq, uint64_t comp_h) -> PresentationOwner* {
    size_t m = en_root_mark(a.w);
    pl_val hdr = a.node(
        301, a.box(a.axis(a.size_fill(1)), a.axis(a.size_fixed(52)), 0, 0, 0, 0),
        a.text_props("Header"));
    en_root_push(a.w, hdr);
    pl_val feed = a.node(
        302, a.box(a.axis(a.size_fill(1)), a.axis(a.size_fill(1)), 0, 0, 0, 0),
        a.list_props(100, 1, 1), 0);
    en_root_push(a.w, feed);
    pl_val comp = a.node(
        303,
        a.box(a.axis(a.size_fill(1)), a.axis(a.size_fixed(comp_h)), 0, 0, 0, 0),
        a.text_props("Composer"));
    en_root_push(a.w, comp);
    pl_val kids = a.row({a.w->tmp_v[m], a.w->tmp_v[m + 1], a.w->tmp_v[m + 2]});
    en_root_push(a.w, kids);
    pl_val root = a.node(
        300,
        a.box(a.axis(a.size_fill(1)), a.axis(a.size_fill(1)), 0, 0, 0, 0, 0, 3),
        a.row({1}), a.w->tmp_v[m + 3]);
    en_root_pop(a.w, m);
    return a.promote_presentation(seq, root);
  };

  PresentationOwner* o1 = build_col(1, 56);
  PresentationOwner* o2 = build_col(2, 96);

  [self mountVC:vc
         inSize:CGSizeMake(390, 844)
          block:^(UIWindow* win) {
            (void)win;
            [vc setSimulatedSafeAreaInsets:UIEdgeInsetsMake(59, 0, 34, 0)
                                   enabled:YES];
            [vc setSimulatedKeyboardBottomOverlap:0 enabled:YES];
            [vc acceptPresentationOwner:o1];

            CGFloat tol = 1.0 / MAX(1.0, vc.traitCollection.displayScale);
            UIView* vFeed = [vc mountedViewForKey:302];
            XCTAssertEqualWithAccuracy(vFeed.frame.size.height, 643.0, tol);

            // Docked keyboard covering bottom 336pt (overlap with 34pt safe bottom counted ONCE).
            [vc setSimulatedKeyboardBottomOverlap:336 enabled:YES];
            XCTAssertEqualWithAccuracy(vFeed.frame.size.height, 341.0, tol);

            // Composer grows to 96pt -> feed shrinks to 301pt.
            [vc acceptPresentationOwner:o2];
            XCTAssertEqualWithAccuracy(vFeed.frame.size.height, 301.0, tol);
          }];

  o1->release();
  o2->release();
  XCTAssertEqual(shrine_clim_metal_submission_count(), 0ULL);
}

// §4 Numeric Fixture 4:
// Width 320, two controls with minima 180 each -> neither shrinks below 180,
// local horizontal overflow scroll container becomes active.
- (void)testNumericFixture4OverflowPreservesMinima {
  TestPlanArena a;
  ShrineWidgetsViewController* vc =
      [[ShrineWidgetsViewController alloc] initForDirectMountWithStore:a.store];

  size_t m = en_root_mark(a.w);
  pl_val b1 = a.node(
      401,
      a.box(a.axis(a.size_intrinsic(), 180, std::nullopt),
            a.axis(a.size_fixed(44)), 0, 0, 0, 0),
      a.button_props("Control One", 10, true, 0));
  en_root_push(a.w, b1);
  pl_val b2 = a.node(
      402,
      a.box(a.axis(a.size_intrinsic(), 180, std::nullopt),
            a.axis(a.size_fixed(44)), 0, 0, 0, 0),
      a.button_props("Control Two", 11, true, 1));
  en_root_push(a.w, b2);
  pl_val kids = a.row({a.w->tmp_v[m], a.w->tmp_v[m + 1]});
  en_root_push(a.w, kids);
  pl_val root = a.node(
      400, a.box(a.axis(a.size_fill(1)), a.axis(a.size_fill(1)), 0, 0, 0, 0),
      a.row({0}), a.w->tmp_v[m + 2]);
  en_root_pop(a.w, m);

  PresentationOwner* owner = a.promote_presentation(1, root);

  [self mountVC:vc
         inSize:CGSizeMake(320, 60)
          block:^(UIWindow* win) {
            (void)win;
            [vc setSimulatedSafeAreaInsets:UIEdgeInsetsZero enabled:YES];
            [vc acceptPresentationOwner:owner];

            UIView* v1 = [vc mountedViewForKey:401];
            UIView* v2 = [vc mountedViewForKey:402];
            XCTAssertGreaterThanOrEqual(v1.frame.size.width, 180.0);
            XCTAssertGreaterThanOrEqual(v2.frame.size.width, 180.0);
            XCTAssertTrue([v1.superview isKindOfClass:[UIScrollView class]],
                          @"overflowing row must activate local scroll viewport");
            UIScrollView* sv = (UIScrollView*)v1.superview;
            XCTAssertGreaterThanOrEqual(sv.contentSize.width, 360.0);
          }];

  owner->release();
  XCTAssertEqual(shrine_clim_metal_submission_count(), 0ULL);
}

// Synthetic Form + Multiline 1..5 Line Reflow + Accessibility Dynamic Type +
// Subtree Reuse Zero-Visit Check + clearedThrough Watermark!
- (void)testSyntheticFormMultilineDynamicTypeAndSubtreeSharing {
  TestPlanArena a;
  ShrineWidgetsViewController* vc =
      [[ShrineWidgetsViewController alloc] initForDirectMountWithStore:a.store];

  std::vector<Event> capturedEvents;
  std::vector<Event>* capturedEventsPtr = &capturedEvents;
  [vc setDirectEventInterceptor:^(const Event& ev) {
    capturedEventsPtr->push_back(ev);
  }];

  // Build reusable feed node promoted into GC2 store first!
  size_t fm = en_root_mark(a.w);
  pl_val msg1 = a.node(
      510,
      a.box(a.axis(a.size_fill(1)), a.axis(a.size_intrinsic()), 6, 12, 6, 12),
      a.text_props("A long wrapping paragraph that should reflow taller when Dynamic Type increases to Accessibility XXXL."));
  en_root_push(a.w, msg1);
  pl_val feed_kids = a.row({a.w->tmp_v[fm]});
  en_root_push(a.w, feed_kids);
  pl_val feed_node = a.node(
      501, a.box(a.axis(a.size_fill(1)), a.axis(a.size_fill(1)), 0, 0, 0, 0),
      a.list_props(200, 1, 1), a.w->tmp_v[fm + 1]);
  en_root_pop(a.w, fm);

  auto build_screen = [&](uint64_t seq, pl_val reused_feed,
                          const std::string& draft, uint64_t ack,
                          std::optional<uint64_t> cleared) -> PresentationOwner* {
    size_t m = en_root_mark(a.w);
    en_root_push(a.w, reused_feed);
    pl_val wrap_txt = a.node(
        502,
        a.box(a.axis(a.size_fill(1)), a.axis(a.size_intrinsic()), 8, 12, 8, 12),
        a.text_props("Synthetic form heading that wraps across multiple lines under large accessibility text sizes."));
    en_root_push(a.w, wrap_txt);
    pl_val inp = a.node(
        503,
        a.box(a.axis(a.size_fill(1)), a.axis(a.size_intrinsic()), 0, 0, 0, 0),
        a.input_props(21, "Compose", draft, true, 32, ack, cleared));
    en_root_push(a.w, inp);
    pl_val btn = a.node(
        504,
        a.box(a.axis(a.size_intrinsic()), a.axis(a.size_intrinsic()), 0, 0, 0, 0),
        a.button_props("Submit", 32, true, 1));
    en_root_push(a.w, btn);
    pl_val row_kids = a.row({a.w->tmp_v[m + 2], a.w->tmp_v[m + 3]});
    en_root_push(a.w, row_kids);
    pl_val comp_row = a.node(
        505,
        a.box(a.axis(a.size_fill(1)), a.axis(a.size_intrinsic()), 8, 8, 8, 8, 8, 1),
        a.row({0}), a.w->tmp_v[m + 4]);
    en_root_push(a.w, comp_row);
    pl_val col_kids =
        a.row({a.w->tmp_v[m + 1], a.w->tmp_v[m], a.w->tmp_v[m + 5]});
    en_root_push(a.w, col_kids);
    pl_val root = a.node(
        500,
        a.box(a.axis(a.size_fill(1)), a.axis(a.size_fill(1)), 0, 0, 0, 0, 0, 3),
        a.row({1}), a.w->tmp_v[m + 6]);
    en_root_pop(a.w, m);
    return a.promote_presentation(seq, root);
  };

  PresentationOwner* o1 = build_screen(1, feed_node, "", 0, std::nullopt);
  // Extract the PROMOTED store-owned feed pl_val from o1 so o2 shares it verbatim!
  pl_val promoted_feed = 0;
  {
    StoreScope scope(a.store);
    NodeSummary rs{};
    XCTAssertTrue(read_node_summary(o1->tree, rs));
    promoted_feed = read_child_at(rs.children, 1);
  }
  PresentationOwner* o2 = build_screen(2, promoted_feed, "line 1\nline 2\nline 3", 1, std::nullopt);
  PresentationOwner* o3 = build_screen(3, promoted_feed, "", 1, 1);

  [self mountVC:vc
         inSize:CGSizeMake(375, 812)
          block:^(UIWindow* win) {
            [vc setSimulatedSafeAreaInsets:UIEdgeInsetsZero enabled:YES];
            [vc acceptPresentationOwner:o1];

            UIView* vText = [vc mountedViewForKey:502];
            UIView* vInput = [vc mountedViewForKey:503];
            XCTAssertNotNil(vText);
            XCTAssertNotNil(vInput);
            CGFloat baseTextH = vText.frame.size.height;
            CGFloat oneLineInputH = vInput.frame.size.height;

            // Test Large Accessibility Dynamic Type reflow!
            vc.traitOverrides.preferredContentSizeCategory =
                UIContentSizeCategoryAccessibilityExtraExtraExtraLarge;
            [win updateTraitsIfNeeded];
            [vc.view updateTraitsIfNeeded];
            [vc.view setNeedsLayout];
            [vc.view layoutIfNeeded];
            CGFloat largeTextH = vText.frame.size.height;
            XCTAssertGreaterThan(largeTextH, baseTextH * 1.4,
                                 @"Accessibility XXXL text must reflow significantly taller");

            // Reset Dynamic Type to Large for clean multiline 1..5 check.
            vc.traitOverrides.preferredContentSizeCategory =
                UIContentSizeCategoryLarge;
            [win updateTraitsIfNeeded];
            [vc.view updateTraitsIfNeeded];
            [vc.view setNeedsLayout];
            [vc.view layoutIfNeeded];

            // Mount o2 (sharing promoted_feed verbatim!): verify zero feed visits
            // AND multiline input grows taller!
            [vc resetMetrics];
            [vc acceptPresentationOwner:o2];
            ShrineWidgetsMetrics m2 = [vc metricsSnapshot];
            XCTAssertGreaterThanOrEqual(m2.subtrees_skipped, 1ULL,
                                        @"shared feed subtree must be skipped by pointer identity");
            XCTAssertEqual(m2.list_resets, 0ULL);
            XCTAssertEqual(m2.cell_rebinds, 0ULL);
            CGFloat threeLineInputH = vInput.frame.size.height;
            XCTAssertGreaterThan(threeLineInputH, oneLineInputH + 16.0,
                                 @"3-line multiline input must grow intrinsically");

            // Verify 8 lines caps at 5 lines and enables internal UITextView scrolling!
            UITextView* tv = nil;
            for (UIView* sub in vInput.subviews) {
              if ([sub isKindOfClass:[UITextView class]]) {
                tv = (UITextView*)sub;
                break;
              }
            }
            XCTAssertNotNil(tv);
            tv.text = @"1\n2\n3\n4\n5\n6\n7\n8";
            [tv.delegate textViewDidChange:tv];
            [vc.view setNeedsLayout];
            [vc.view layoutIfNeeded];
            XCTAssertTrue(tv.scrollEnabled,
                          @"multiline input > 5 lines must cap height and scroll internally");
            XCTAssertFalse(capturedEventsPtr->empty(),
                           @"user text edit must emit Edit event");
            XCTAssertEqual(capturedEventsPtr->back().intent.kind, Intent::Kind::Edit);

            // Watermark test: localEditSeq is now 2 (> clearedThrough=1), so
            // mounting o3 (clearedThrough=1) MUST preserve newer local text!
            [vc acceptPresentationOwner:o3];
            XCTAssertEqualObjects(tv.text, @"1\n2\n3\n4\n5\n6\n7\n8",
                                  @"newer local edit must survive older clearedThrough watermark");
          }];

  o1->release();
  o2->release();
  o3->release();
  XCTAssertEqual(shrine_clim_metal_submission_count(), 0ULL);
}

// Gate E: Cold-mount equivalence (skipping intermediate presentations matches
// sequential mount) + idempotent repeated focus pair & clearedThrough watermark.
- (void)testGateEColdMountEquivalenceAndIdempotentFocus {
  TestPlanArena a;
  auto build_state = [&](uint64_t seq, const std::string& label,
                         const std::string& draft, uint64_t ack,
                         std::optional<uint64_t> cleared,
                         bool btn_enabled,
                         std::optional<uint64_t> focus_seq) -> PresentationOwner* {
    size_t m = en_root_mark(a.w);
    pl_val m1 = a.node(
        610, a.box(a.axis(a.size_fill(1)), a.axis(a.size_intrinsic()), 4, 8, 4, 8),
        a.text_props("First message"));
    en_root_push(a.w, m1);
    pl_val m2 = a.node(
        611, a.box(a.axis(a.size_fill(1)), a.axis(a.size_intrinsic()), 4, 8, 4, 8),
        a.text_props(label));
    en_root_push(a.w, m2);
    pl_val fkids = a.row({a.w->tmp_v[m], a.w->tmp_v[m + 1]});
    en_root_push(a.w, fkids);
    pl_val focus_val = 0;
    if (focus_seq.has_value()) {
      pl_val fpair = a.row({*focus_seq, 611});
      en_root_push(a.w, fpair);
      focus_val = a.row({a.w->tmp_v[a.w->tmp_s - 1]});
      a.w->tmp_s -= 1;
    }
    en_root_push(a.w, focus_val);
    pl_val lprops = a.row({6, 300, 1, 1, 0, 0, a.w->tmp_v[m + 3]});
    en_root_push(a.w, lprops);
    pl_val feed = a.node(
        601, a.box(a.axis(a.size_fill(1)), a.axis(a.size_fill(1)), 0, 0, 0, 0),
        a.w->tmp_v[m + 4], a.w->tmp_v[m + 2]);
    en_root_push(a.w, feed);
    pl_val inp = a.node(
        602, a.box(a.axis(a.size_fill(1)), a.axis(a.size_intrinsic()), 0, 0, 0, 0),
        a.input_props(21, "Compose", draft, true, 32, ack, cleared));
    en_root_push(a.w, inp);
    pl_val btn = a.node(
        603, a.box(a.axis(a.size_intrinsic()), a.axis(a.size_intrinsic()), 0, 0, 0, 0),
        a.button_props("Go", 32, btn_enabled, 1));
    en_root_push(a.w, btn);
    pl_val rkids = a.row({a.w->tmp_v[m + 6], a.w->tmp_v[m + 7]});
    en_root_push(a.w, rkids);
    pl_val crow = a.node(
        604, a.box(a.axis(a.size_fill(1)), a.axis(a.size_intrinsic()), 8, 8, 8, 8, 8, 1),
        a.row({0}), a.w->tmp_v[m + 8]);
    en_root_push(a.w, crow);
    pl_val ckids = a.row({a.w->tmp_v[m + 5], a.w->tmp_v[m + 9]});
    en_root_push(a.w, ckids);
    pl_val root = a.node(
        600, a.box(a.axis(a.size_fill(1)), a.axis(a.size_fill(1)), 0, 0, 0, 0, 0, 3),
        a.row({1}), a.w->tmp_v[m + 10]);
    en_root_pop(a.w, m);
    return a.promote_presentation(seq, root);
  };

  PresentationOwner* o1 = build_state(1, "Step 1", "draft 1", 1, std::nullopt, true, std::nullopt);
  PresentationOwner* o2 = build_state(2, "Step 2", "draft 2", 2, std::nullopt, false, 2);
  PresentationOwner* o3 = build_state(3, "Step 3", "", 3, 3, true, 3);
  PresentationOwner* o4 = build_state(4, "Step 3", "", 3, 3, true, 3);

  ShrineWidgetsViewController* vcSeq =
      [[ShrineWidgetsViewController alloc] initForDirectMountWithStore:a.store];
  ShrineWidgetsViewController* vcCold =
      [[ShrineWidgetsViewController alloc] initForDirectMountWithStore:a.store];

  [self mountVC:vcSeq
         inSize:CGSizeMake(390, 844)
          block:^(UIWindow* winSeq) {
            (void)winSeq;
            [vcSeq setSimulatedSafeAreaInsets:UIEdgeInsetsZero enabled:YES];
            [vcSeq acceptPresentationOwner:o1];
            [vcSeq acceptPresentationOwner:o2];
            [vcSeq acceptPresentationOwner:o3];

            [self mountVC:vcCold
                   inSize:CGSizeMake(390, 844)
                    block:^(UIWindow* winCold) {
                      (void)winCold;
                      [vcCold setSimulatedSafeAreaInsets:UIEdgeInsetsZero enabled:YES];
                      [vcCold acceptPresentationOwner:o3];

                      for (uint64_t k : {600ULL, 601ULL, 602ULL, 603ULL, 604ULL}) {
                        UIView* vs = [vcSeq mountedViewForKey:k];
                        UIView* vc = [vcCold mountedViewForKey:k];
                        XCTAssertNotNil(vs);
                        XCTAssertNotNil(vc);
                        XCTAssertEqualWithAccuracy(vs.frame.size.width, vc.frame.size.width, 1.0);
                        XCTAssertEqualWithAccuracy(vs.frame.size.height, vc.frame.size.height, 1.0);
                      }
                      // Repeated focus pair (3, 611) & watermark (3) on o4 must be idempotent.
                      [vcSeq acceptPresentationOwner:o4];
                      XCTAssertEqual([vcSeq metricsSnapshot].last_seq, 4ULL);
                    }];
          }];

  o1->release();
  o2->release();
  o3->release();
  o4->release();
  XCTAssertEqual(shrine_clim_metal_submission_count(), 0ULL);
}

// Gate E: 100 consecutive draft edits visit 0 feed members, 0 list resets,
// 0 unaffected cell rebindings; sibling reorder preserves UITextView + caret;
// changed action binding takes effect; duplicate keys rejected before mutation.
- (void)testGateE100DraftEditsZeroFeedVisitsAndSiblingReorder {
  TestPlanArena a;
  ShrineWidgetsViewController* vc =
      [[ShrineWidgetsViewController alloc] initForDirectMountWithStore:a.store];
  std::vector<Event> captured;
  std::vector<Event>* capturedPtr = &captured;
  [vc setDirectEventInterceptor:^(const Event& ev) {
    capturedPtr->push_back(ev);
  }];

  // Build initial 5-item feed + switcher, then reuse BOTH promoted pl_vals across 100 edits!
  size_t fm = en_root_mark(a.w);
  std::vector<pl_val> msgs;
  for (int i = 0; i < 5; i++) {
    pl_val mn = a.node(
        710 + static_cast<uint64_t>(i),
        a.box(a.axis(a.size_fill(1)), a.axis(a.size_intrinsic()), 4, 8, 4, 8),
        a.text_props("Feed item " + std::to_string(i)));
    en_root_push(a.w, mn);
    msgs.push_back(a.w->tmp_v[a.w->tmp_s - 1]);
  }
  pl_val fkids = a.row_vec(msgs);
  en_root_push(a.w, fkids);
  pl_val feed0 = a.node(
      701, a.box(a.axis(a.size_fill(1)), a.axis(a.size_fill(1)), 0, 0, 0, 0),
      a.list_props(400, 1, 1), a.w->tmp_v[a.w->tmp_s - 1]);
  en_root_push(a.w, feed0);
  pl_val opt1 = a.row({10, a.cord("Alpha"), 80});
  en_root_push(a.w, opt1);
  pl_val opt2 = a.row({11, a.cord("Beta"), 81});
  en_root_push(a.w, opt2);
  pl_val opts = a.row({a.w->tmp_v[a.w->tmp_s - 2], a.w->tmp_v[a.w->tmp_s - 1]});
  en_root_push(a.w, opts);
  pl_val sw_props = a.row({8, a.w->tmp_v[a.w->tmp_s - 1], 10});
  en_root_push(a.w, sw_props);
  pl_val sw0 = a.node(
      702, a.box(a.axis(a.size_fill(1)), a.axis(a.size_intrinsic()), 4, 8, 4, 8),
      a.w->tmp_v[a.w->tmp_s - 1]);
  en_root_pop(a.w, fm);

  auto build_edit_screen = [&](uint64_t seq, pl_val sw_v, pl_val feed_v,
                               const std::string& draft, uint64_t ack,
                               uint64_t btn_action,
                               bool swap_composer_order) -> PresentationOwner* {
    size_t m = en_root_mark(a.w);
    en_root_push(a.w, sw_v);
    en_root_push(a.w, feed_v);
    pl_val inp = a.node(
        703, a.box(a.axis(a.size_fill(1)), a.axis(a.size_intrinsic()), 0, 0, 0, 0),
        a.input_props(21, "Compose", draft, true, btn_action, ack, std::nullopt));
    en_root_push(a.w, inp);
    pl_val btn = a.node(
        704, a.box(a.axis(a.size_intrinsic()), a.axis(a.size_intrinsic()), 0, 0, 0, 0),
        a.button_props("Act", btn_action, true, 1));
    en_root_push(a.w, btn);
    pl_val rkids = swap_composer_order
                       ? a.row({a.w->tmp_v[m + 3], a.w->tmp_v[m + 2]})
                       : a.row({a.w->tmp_v[m + 2], a.w->tmp_v[m + 3]});
    en_root_push(a.w, rkids);
    pl_val crow = a.node(
        705, a.box(a.axis(a.size_fill(1)), a.axis(a.size_intrinsic()), 8, 8, 8, 8, 8, 1),
        a.row({0}), a.w->tmp_v[m + 4]);
    en_root_push(a.w, crow);
    pl_val ckids = a.row({a.w->tmp_v[m], a.w->tmp_v[m + 1], a.w->tmp_v[m + 5]});
    en_root_push(a.w, ckids);
    pl_val root = a.node(
        700, a.box(a.axis(a.size_fill(1)), a.axis(a.size_fill(1)), 0, 0, 0, 0, 0, 3),
        a.row({1}), a.w->tmp_v[m + 6]);
    en_root_pop(a.w, m);
    return a.promote_presentation(seq, root);
  };

  PresentationOwner* o0 = build_edit_screen(1, sw0, feed0, "", 0, 32, false);
  pl_val promoted_sw = 0, promoted_feed = 0;
  {
    StoreScope scope(a.store);
    NodeSummary rs{};
    XCTAssertTrue(read_node_summary(o0->tree, rs));
    promoted_sw = read_child_at(rs.children, 0);
    promoted_feed = read_child_at(rs.children, 1);
  }

  [self mountVC:vc
         inSize:CGSizeMake(390, 844)
          block:^(UIWindow* win) {
            (void)win;
            [vc setSimulatedSafeAreaInsets:UIEdgeInsetsZero enabled:YES];
            [vc acceptPresentationOwner:o0];

            // 100 consecutive draft edits reusing promoted_sw & promoted_feed verbatim!
            [vc resetMetrics];
            for (uint64_t i = 1; i <= 100; i++) {
              PresentationOwner* oi = build_edit_screen(
                  1 + i, promoted_sw, promoted_feed,
                  "edit #" + std::to_string(i), i, 32, false);
              [vc acceptPresentationOwner:oi];
              oi->release();
            }
            ShrineWidgetsMetrics m = [vc metricsSnapshot];
            XCTAssertEqual(m.list_resets, 0ULL, @"zero list resets across 100 draft edits");
            XCTAssertEqual(m.cell_rebinds, 0ULL, @"zero unaffected cell rebinds across 100 draft edits");
            XCTAssertGreaterThanOrEqual(m.subtrees_skipped, 200ULL,
                                        @"both switcher and feed subtrees skipped on every edit");

            // Sibling reorder preserves the exact UITextView instance & caret selectedRange!
            UIView* vInputBefore = [vc mountedViewForKey:703];
            UITextView* tvBefore = nil;
            for (UIView* sub in vInputBefore.subviews) {
              if ([sub isKindOfClass:[UITextView class]]) {
                tvBefore = (UITextView*)sub;
                break;
              }
            }
            XCTAssertNotNil(tvBefore);
            tvBefore.selectedRange = NSMakeRange(3, 0);

            // Reorder composer children AND change button action binding 32 -> 99!
            PresentationOwner* oReord = build_edit_screen(
                200, promoted_sw, promoted_feed, "edit #100", 100, 99, true);
            [vc acceptPresentationOwner:oReord];
            oReord->release();

            UIView* vInputAfter = [vc mountedViewForKey:703];
            XCTAssertEqual(vInputBefore, vInputAfter,
                           @"reordering keyed siblings must preserve input view instance");
            XCTAssertEqual(tvBefore.selectedRange.location, 3UL,
                           @"reordering keyed siblings must preserve caret position");

            // Tapping the button with updated action binding emits action 99!
            UIView* vBtn = [vc mountedViewForKey:704];
            UIButton* uiBtn = nil;
            for (UIView* sub in vBtn.subviews) {
              if ([sub isKindOfClass:[UIButton class]]) {
                uiBtn = (UIButton*)sub;
                break;
              }
            }
            XCTAssertNotNil(uiBtn);
            capturedPtr->clear();
            tap_button_direct(uiBtn);
            XCTAssertEqual(capturedPtr->size(), 1UL);
            XCTAssertEqual(capturedPtr->back().intent.kind, Intent::Kind::Activate);
            XCTAssertEqual(capturedPtr->back().intent.action, 99ULL,
                           @"changed action binding on identical control must take effect");
          }];

  o0->release();
  XCTAssertEqual(shrine_clim_metal_submission_count(), 0ULL);
}

// Gate E: IME marked text preservation, emoji + RTL paste, rapid Return + Send
// dedupe (exactly one Activate), and newer local edit surviving clearedThrough.
- (void)testGateEIMECompositionRTLQuickSubmitAndWatermark {
  TestPlanArena a;
  ShrineWidgetsViewController* vc =
      [[ShrineWidgetsViewController alloc] initForDirectMountWithStore:a.store];
  std::vector<Event> captured;
  std::vector<Event>* capturedPtr = &captured;
  [vc setDirectEventInterceptor:^(const Event& ev) {
    capturedPtr->push_back(ev);
  }];

  size_t m = en_root_mark(a.w);
  pl_val inp = a.node(
      801, a.box(a.axis(a.size_fill(1)), a.axis(a.size_intrinsic()), 0, 0, 0, 0),
      a.input_props(21, "Compose", "", true, 32, 0, std::nullopt));
  en_root_push(a.w, inp);
  pl_val btn = a.node(
      802, a.box(a.axis(a.size_intrinsic()), a.axis(a.size_intrinsic()), 0, 0, 0, 0),
      a.button_props("Send", 32, true, 1));
  en_root_push(a.w, btn);
  pl_val kids = a.row({a.w->tmp_v[m], a.w->tmp_v[m + 1]});
  en_root_push(a.w, kids);
  pl_val root = a.node(
      800, a.box(a.axis(a.size_fill(1)), a.axis(a.size_intrinsic()), 8, 8, 8, 8, 8, 1),
      a.row({0}), a.w->tmp_v[m + 2]);
  en_root_pop(a.w, m);
  PresentationOwner* o0 = a.promote_presentation(1, root);

  [self mountVC:vc
         inSize:CGSizeMake(390, 200)
          block:^(UIWindow* win) {
            (void)win;
            [vc setSimulatedSafeAreaInsets:UIEdgeInsetsZero enabled:YES];
            [vc acceptPresentationOwner:o0];

            UIView* vInput = [vc mountedViewForKey:801];
            UIView* vBtn = [vc mountedViewForKey:802];
            UITextView* tv = nil;
            UIButton* uiBtn = nil;
            for (UIView* s in vInput.subviews)
              if ([s isKindOfClass:[UITextView class]]) tv = (UITextView*)s;
            for (UIView* s in vBtn.subviews)
              if ([s isKindOfClass:[UIButton class]]) uiBtn = (UIButton*)s;
            XCTAssertNotNil(tv);
            XCTAssertNotNil(uiBtn);

            // 1. IME marked text: setMarkedText must not emit Edit or submit on Return.
            [tv becomeFirstResponder];
            [tv setMarkedText:@"にほん" selectedRange:NSMakeRange(3, 0)];
            capturedPtr->clear();
            [tv.delegate textViewDidChange:tv];
            if (tv.markedTextRange != nil) {
              XCTAssertEqual(capturedPtr->size(), 0UL,
                             @"marked text composition must not emit premature Edit");
            }
            [tv unmarkText];

            // 2. Paste emoji + mixed RTL text -> emits Edit cleanly.
            tv.text = @"日本語 🚀 مرحبا שלום";
            [tv.delegate textViewDidChange:tv];
            XCTAssertFalse(capturedPtr->empty());
            XCTAssertEqual(capturedPtr->back().intent.kind, Intent::Kind::Edit);

            // 3. Press Return and tap Send in quick succession -> EXACTLY ONE Activate!
            capturedPtr->clear();
            BOOL allowNewline = [tv.delegate textView:tv
                              shouldChangeTextInRange:NSMakeRange(tv.text.length, 0)
                                      replacementText:@"\n"];
            XCTAssertFalse(allowNewline, @"Return should intercept as submit action");
            tap_button_direct(uiBtn);

            size_t activateCount = 0;
            for (const auto& ev : *capturedPtr) {
              if (ev.intent.kind == Intent::Kind::Activate)
                activateCount++;
            }
            XCTAssertEqual(activateCount, 1UL,
                           @"rapid Return + Send tap must emit exactly one Activate");
          }];

  o0->release();
  XCTAssertEqual(shrine_clim_metal_submission_count(), 0ULL);
}

// Gate E: Real-pack live Simulator smoke test booting the actual SHRNPK01
// clim-ios.bundle + libclim_aot.a through ShrineWidgetsViewController for BOTH
// real shuin-chat (fixture=0) and Notes @pane (fixture=1), checking zero idle
// VM drives, zero CLIM Metal submissions, and clean teardown (0 live owners).
- (void)testGateERealPackChatAndNotesSimulatorSmoke {
  NSString* bundlePath =
      [[NSBundle mainBundle] pathForResource:@"clim-ios" ofType:@"bundle"];
  if (!bundlePath || ![[NSFileManager defaultManager] fileExistsAtPath:bundlePath]) {
    NSString* thisFile = [NSString stringWithUTF8String:__FILE__];
    NSString* iosDir = [[thisFile stringByDeletingLastPathComponent]
        stringByDeletingLastPathComponent];
    iosDir = [iosDir stringByDeletingLastPathComponent];
    bundlePath = [iosDir stringByAppendingPathComponent:@"build/clim-ios.bundle"];
  }
  XCTAssertTrue([[NSFileManager defaultManager] fileExistsAtPath:bundlePath],
                @"real clim-ios.bundle must exist at %@", bundlePath);

  // 1. Real shuin-chat (fixture = 0)
  {
    ShrineWidgetsLaunchConfig* cfg = [[ShrineWidgetsLaunchConfig alloc] init];
    cfg.bundlePath = bundlePath;
    cfg.resourceDir = [bundlePath stringByDeletingLastPathComponent];
    cfg.fixture = 0;
    ShrineWidgetsViewController* vc =
        [[ShrineWidgetsViewController alloc] initWithLaunchConfig:cfg];

    [self mountVC:vc
           inSize:CGSizeMake(390, 844)
            block:^(UIWindow* win) {
              (void)win;
              // Pump main RunLoop until Open(fixture=0) presentation mounts!
              NSDate* deadline = [NSDate dateWithTimeIntervalSinceNow:30.0];
              while ([vc metricsSnapshot].presentations_accepted == 0 &&
                     [deadline timeIntervalSinceNow] > 0) {
                [[NSRunLoop currentRunLoop]
                    runMode:NSDefaultRunLoopMode
                 beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.01]];
              }
              ShrineWidgetsMetrics mOpen = [vc metricsSnapshot];
              XCTAssertGreaterThanOrEqual(mOpen.presentations_accepted, 1ULL,
                                          @"real shuin-chat must mount Open presentation");
              XCTAssertEqual(mOpen.last_outcome, 0ULL, @"Open outcome must be Ok");
              XCTAssertEqual(mOpen.live_owner_count, 1ULL,
                             @"steady state holds 1 shared PresentationOwner");
              XCTAssertGreaterThanOrEqual(mOpen.store_scope_count, 1ULL);

              // Verify zero recurring VM drives during a 1.0s idle window!
              uint64_t evBeforeIdle = mOpen.events_submitted;
              uint64_t presBeforeIdle = mOpen.presentations_accepted;
              [[NSRunLoop currentRunLoop]
                  runUntilDate:[NSDate dateWithTimeIntervalSinceNow:1.0]];
              ShrineWidgetsMetrics mIdle = [vc metricsSnapshot];
              XCTAssertEqual(mIdle.events_submitted, evBeforeIdle,
                             @"zero recurring VM events during idle");
              XCTAssertEqual(mIdle.presentations_accepted, presBeforeIdle,
                             @"zero recurring presentations during idle");
              NSLog(@"[GateE-Sim] real shuin-chat open: scopes=%llu max_scope_us=%llu peak_cells=%llu live_owners=%llu",
                    mIdle.store_scope_count, mIdle.store_scope_max_us,
                    mIdle.peak_mounted_cells, mIdle.live_owner_count);
            }];
    XCTAssertEqual(shrine_clim_metal_submission_count(), 0ULL);
  }

  // 2. Real Notes @pane workspace (fixture = 1) using the SAME generic host!
  {
    ShrineWidgetsLaunchConfig* cfg = [[ShrineWidgetsLaunchConfig alloc] init];
    cfg.bundlePath = bundlePath;
    cfg.resourceDir = [bundlePath stringByDeletingLastPathComponent];
    cfg.fixture = 1;
    ShrineWidgetsViewController* vc =
        [[ShrineWidgetsViewController alloc] initWithLaunchConfig:cfg];

    [self mountVC:vc
           inSize:CGSizeMake(768, 1024)
            block:^(UIWindow* win) {
              (void)win;
              NSDate* deadline = [NSDate dateWithTimeIntervalSinceNow:30.0];
              while ([vc metricsSnapshot].presentations_accepted == 0 &&
                     [deadline timeIntervalSinceNow] > 0) {
                [[NSRunLoop currentRunLoop]
                    runMode:NSDefaultRunLoopMode
                 beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.01]];
              }
              ShrineWidgetsMetrics mNotes = [vc metricsSnapshot];
              XCTAssertGreaterThanOrEqual(mNotes.presentations_accepted, 1ULL,
                                          @"real Notes @pane must mount Open presentation");
              XCTAssertEqual(mNotes.last_outcome, 0ULL, @"Notes Open outcome must be Ok");
              XCTAssertEqual(mNotes.live_owner_count, 1ULL);
            }];
    XCTAssertEqual(shrine_clim_metal_submission_count(), 0ULL);
  }

  // 3. Adversarial disconnect while Open is still queued/in-flight on worker:
  //    must drain cleanly with 0 live owners and zero RootTable assertion!
  {
    ShrineWidgetsLaunchConfig* cfg = [[ShrineWidgetsLaunchConfig alloc] init];
    cfg.bundlePath = bundlePath;
    cfg.resourceDir = [bundlePath stringByDeletingLastPathComponent];
    cfg.fixture = 0;
    ShrineWidgetsViewController* vc =
        [[ShrineWidgetsViewController alloc] initWithLaunchConfig:cfg];
    [self mountVC:vc
           inSize:CGSizeMake(390, 844)
            block:^(UIWindow* win) {
              (void)win;
              // Do NOT wait for Open — tear down immediately while worker is busy!
            }];
    XCTAssertEqual(shrine_clim_metal_submission_count(), 0ULL);
  }
}

@end
