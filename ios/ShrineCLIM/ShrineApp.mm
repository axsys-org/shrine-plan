#import <UIKit/UIKit.h>
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>
#include <cmath>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <shrine/input.h>
#include "shrine_uikit_bridge.h"
#import "ShrineWidgetsHost.h"

extern "C" {
#include "axsys/allocator.h"
#include "clim_aot.h"
#include "enki/actor.h"
#include "enki/bundle.h"
#include "enki/wisp.h"
#include "plan/aot.h"
#include "plan/build.h"
#include "plan/eval.h"
#include "plan/heap.h"
#include "plan/nat.h"
#include "plan/rplan.h"
#include "plan/store.h"
}

/* ── Shrine VM Background Runner ────────────────────────────────────────── */

struct ShrineBootParams {
  char bundle_path[1024];
  char resource_dir[1024];
  char app_mode[64];
  int width_pt;
  int height_pt;
  int safe_top;
  int safe_bottom;
};

static pl_val make_str_row(en_wisp* w, int argc, const char* const* argv) {
  size_t mark = en_root_mark(w);
  for (int i = 0; i < argc; i++)
    en_root_push(w, en_string_nat(w, argv[i]));
  pl_val row = 0;
  if (argc > 0) {
    pl_gc_reserve(w->t, PL_APP_CELLS((size_t)argc));
    row = pl_mk_app_from(w->t, 0, (uint32_t)argc, &w->tmp_v[mark]);
  }
  en_root_pop(w, mark);
  return row;
}

#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

/* ── Portable SHRNPK01 Silo Store + Writable In-Memory Overlay ─────────── */

struct PackEntry {
  const uint8_t* ptr;
  size_t len;
};

struct PackStoreCtx {
  NSData* data; /* retained while store lives */
  std::mutex mu;
  uint8_t root_hash[32];
  std::unordered_map<std::string, PackEntry> entries;
  std::unordered_map<std::string, std::vector<uint8_t>> overlay;
};

static bool pack_get(void* ctx, const uint8_t hash[32], uint8_t** out_b,
                     size_t* out_s) {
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
  if (it == p->entries.end())
    return false;
  uint8_t* buf = static_cast<uint8_t*>(malloc(it->second.len));
  if (!buf)
    return false;
  memcpy(buf, it->second.ptr, it->second.len);
  *out_b = buf;
  *out_s = it->second.len;
  return true;
}

static bool pack_has(void* ctx, const uint8_t hash[32]) {
  auto* p = static_cast<PackStoreCtx*>(ctx);
  std::lock_guard<std::mutex> lock(p->mu);
  std::string key(reinterpret_cast<const char*>(hash), 32);
  return p->overlay.find(key) != p->overlay.end() ||
         p->entries.find(key) != p->entries.end();
}

static bool pack_put(void* ctx, const uint8_t hash[32], const uint8_t* bytes,
                     size_t len) {
  auto* p = static_cast<PackStoreCtx*>(ctx);
  std::lock_guard<std::mutex> lock(p->mu);
  std::string key(reinterpret_cast<const char*>(hash), 32);
  std::vector<uint8_t> copy;
  if (bytes && len) copy.assign(bytes, bytes + len);
  p->overlay[std::move(key)] = std::move(copy);
  return true;
}

static bool pack_put_root(void* ctx, const uint8_t hash[32]) {
  auto* p = static_cast<PackStoreCtx*>(ctx);
  std::lock_guard<std::mutex> lock(p->mu);
  memcpy(p->root_hash, hash, 32);
  return true;
}

static bool pack_get_root(void* ctx, uint8_t hash[32]) {
  auto* p = static_cast<PackStoreCtx*>(ctx);
  std::lock_guard<std::mutex> lock(p->mu);
  memcpy(hash, p->root_hash, 32);
  return true;
}

static void pack_close(void* ctx) {
  auto* p = static_cast<PackStoreCtx*>(ctx);
  p->data = nil;
  delete p;
}

static pl_store* open_shrine_pack_store(NSData* blob, uint8_t out_root[32]) {
  const uint8_t* bytes = static_cast<const uint8_t*>(blob.bytes);
  size_t len = blob.length;
  if (len < 44 || memcmp(bytes, "SHRNPK01", 8) != 0)
    return nullptr;
  auto* ctx = new PackStoreCtx();
  ctx->data = blob;
  memcpy(ctx->root_hash, bytes + 8, 32);
  memcpy(out_root, bytes + 8, 32);
  uint32_t count = 0;
  memcpy(&count, bytes + 40, 4);
  size_t pos = 44;
  ctx->entries.reserve(count);
  for (uint32_t i = 0; i < count; i++) {
    if (pos + 40 > len) {
      delete ctx;
      return nullptr;
    }
    std::string key(reinterpret_cast<const char*>(bytes + pos), 32);
    uint64_t slen = 0;
    memcpy(&slen, bytes + pos + 32, 8);
    pos += 40;
    if (slen > len - pos) {
      delete ctx;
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

static void* shrine_vm_thread_main(void* arg) {
  ShrineBootParams params = *static_cast<ShrineBootParams*>(arg);
  delete static_cast<ShrineBootParams*>(arg);

  shrine_ios_set_vm_thread();
  setenv("PL_CODECACHE", "0", 1);
  clim_aot_register_all();
  pl_rplan_unix_tool();

  dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(4 * NSEC_PER_SEC)),
                 dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
    pl_aot_stats st = pl_aot_get_stats();
    NSLog(@"[ShrineCLIM] AOT stats (+4s): attached=%llu mismatched=%llu entries=%llu direct_calls=%llu",
          (unsigned long long)st.attached, (unsigned long long)st.mismatched,
          (unsigned long long)st.entries, (unsigned long long)st.direct_calls);
  });
  dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(12 * NSEC_PER_SEC)),
                 dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
    pl_aot_stats st = pl_aot_get_stats();
    NSLog(@"[ShrineCLIM] AOT stats (+12s): attached=%llu mismatched=%llu entries=%llu direct_calls=%llu",
          (unsigned long long)st.attached, (unsigned long long)st.mismatched,
          (unsigned long long)st.entries, (unsigned long long)st.direct_calls);
  });

  @autoreleasepool {
    chdir(NSTemporaryDirectory().UTF8String);
    NSString* bPath = [NSString stringWithUTF8String:params.bundle_path];
    NSError* mapErr = nil;
    NSData* blob = [NSData dataWithContentsOfFile:bPath
                                          options:NSDataReadingMappedAlways
                                            error:&mapErr];
    if (!blob || blob.length == 0) {
      NSLog(@"[ShrineCLIM] FATAL: failed to map bundle at %@: %@", bPath, mapErr);
      return nullptr;
    }

    uint8_t root_hash[32] = {0};
    pl_store* store = open_shrine_pack_store(blob, root_hash);
    if (!store) {
      NSLog(@"[ShrineCLIM] FATAL: invalid SHRNPK01 bundle at %@", bPath);
      return nullptr;
    }

    if (memcmp(root_hash, clim_aot_bundle_root, 32) != 0) {
      char got_hex[65], want_hex[65];
      for (int i = 0; i < 32; i++) {
        snprintf(got_hex + i * 2, 3, "%02x", root_hash[i]);
        snprintf(want_hex + i * 2, 3, "%02x", clim_aot_bundle_root[i]);
      }
      NSLog(@"[ShrineCLIM] FATAL: bundle/AOT root mismatch (bundle=%s aot=%s); rebuild with ios/build-ios-aot.sh --regen",
            got_hex, want_hex);
      pl_store_free(store);
      return nullptr;
    }

    /* 32 MiB per semispace (grows on demand) — friendly to iPhone memory budget */
    pl_heap* heap = pl_heap_new((size_t)1 << 22, store);
    en_wisp* w = en_wisp_new(heap);
    if (!w) {
      NSLog(@"[ShrineCLIM] FATAL: en_wisp_new failed");
      pl_heap_free(heap);
      pl_store_free(store);
      return nullptr;
    }

    pl_val entry = pl_store_load(w->t, root_hash);
    /* Freeze all loaded bundle spans as immortal terminals so GC2 never
     * re-traces or sweeps the static bundle image (~1 GB). */
    pl_store_gc_freeze_loaded(store);
    /* All 9,616 Silo pins from clim-ios.bundle are now loaded & interned in RAM;
     * switch to writable overlay mode so live sov/step / Ice / Save commits succeed! */
    store->format = PL_STORE_FORMAT_LEGACY_V1;

    w->t->rplan_f = true;
    w->t->rplan_file_root_c = params.resource_dir;

    er_config cfg{};
    cfg.file_root_c = params.resource_dir;
    er_scheduler* sched = er_scheduler_new(store, cfg);
    w->sched = sched;
    w->self = er_scheduler_adopt(sched, w->t);

    char w_s[32], h_s[32], st_s[32], sb_s[32];
    snprintf(w_s, sizeof(w_s), "%d", params.width_pt);
    snprintf(h_s, sizeof(h_s), "%d", params.height_pt);
    snprintf(st_s, sizeof(st_s), "%d", params.safe_top);
    snprintf(sb_s, sizeof(sb_s), "%d", params.safe_bottom);
    const char* argv[6] = {w_s, h_s, st_s, sb_s, "0", params.app_mode};

    /* Unpin non-LAW pins (matching wisp.c boot_repl_fun) */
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
    w->tmp_v[mark + 1] = make_str_row(w, 6, argv);

    NSLog(@"[ShrineCLIM] Booting Foil CLIM [%s] (%dx%d pt, safe=%d/%d)...",
          params.app_mode, params.width_pt, params.height_pt, params.safe_top, params.safe_bottom);

    er_mt_config mt_cfg{};
    mt_cfg.workers = 2;
    er_mt_executor* exec = er_mt_executor_new(sched, mt_cfg);
    pl_thread_start_call_nf(w->t, w->tmp_v[mark], w->tmp_v[mark + 1]);
    er_drive_status ds = er_mt_executor_drive(exec, w->self);
    er_mt_executor_free(exec);
    en_root_pop(w, mark);

    if (ds != ER_DRIVE_DONE) {
      NSLog(@"[ShrineCLIM] Runtime exited with error: %s",
            ds == ER_DRIVE_DEADLOCK ? "deadlock"
            : (w->t->exn_msg ? w->t->exn_msg : "PLAN exception"));
    } else {
      NSLog(@"[ShrineCLIM] Runtime exited cleanly.");
    }

    er_scheduler_free(sched);
    en_wisp_free(w);
    pl_heap_free(heap);
    pl_store_free(store);
  }
  return nullptr;
}

/* ── Native UIKit Metal + Touch + Keyboard Surface ──────────────────────── */

@interface ShrineMetalView : UIView <UIKeyInput, UIGestureRecognizerDelegate>
@property (nonatomic, assign) BOOL vmStarted;
@property (nonatomic, assign) CGPoint touchDownPt;
@property (nonatomic, assign) BOOL touchDragged;
@property (nonatomic, assign) BOOL longPressFired;
@property (nonatomic, assign) int panAxis; /* 0=undecided, 1=horizontal, 2=vertical */
@property (nonatomic, assign) CGFloat lastPinchScale;
@property (nonatomic, strong) UIToolbar* accessoryToolbar;
/* Native iOS UIScrollView inertial scrolling (UIScrollViewDecelerationRateNormal = 0.998/ms) */
@property (nonatomic, strong) CADisplayLink* inertiaDisplayLink;
@property (nonatomic, assign) double inertiaVelY;       /* pt/s (+ scrolls content down) */
@property (nonatomic, assign) CFTimeInterval inertiaLastTS;
@property (nonatomic, assign) CGPoint inertiaPt;
@property (nonatomic, assign) double scrollAccumY;      /* sub-step residual accumulator (pt) */
@property (nonatomic, assign) double lastArrestedVelY;  /* for consecutive-flick momentum boost */
@property (nonatomic, assign) CFTimeInterval lastArrestedTime;
@property (nonatomic, assign) CGFloat keyboardHeight;
@property (nonatomic, assign) BOOL isChatMode;
@end

static __weak ShrineMetalView* g_shrine_view = nil;

static void handle_keyboard_request(bool visible) {
  ShrineMetalView* view = g_shrine_view;
  if (!view) return;
  if (visible) {
    if (![view isFirstResponder])
      [view becomeFirstResponder];
  } else {
    if ([view isFirstResponder])
      [view resignFirstResponder];
  }
}

@implementation ShrineMetalView

+ (Class)layerClass {
  return [CAMetalLayer class];
}

- (instancetype)initWithFrame:(CGRect)frame {
  self = [super initWithFrame:frame];
  if (self) {
    self.backgroundColor = [UIColor colorWithRed:0.984 green:0.973 blue:0.941 alpha:1.0];
    self.multipleTouchEnabled = YES;
    self.userInteractionEnabled = YES;
    CGFloat initScale = self.traitCollection.displayScale > 0 ? self.traitCollection.displayScale : 3.0;
    self.contentScaleFactor = initScale;

    CAMetalLayer* ml = (CAMetalLayer*)self.layer;
    ml.contentsScale = self.contentScaleFactor;
    ml.pixelFormat = MTLPixelFormatBGRA8Unorm_sRGB;
    ml.framebufferOnly = YES;
    ml.maximumDrawableCount = 3;

    NSString* modeStr = [[NSBundle mainBundle] objectForInfoDictionaryKey:@"ShrineAppMode"] ?: @"docs";
    self.isChatMode = [modeStr isEqualToString:@"chat"];

    /* Keyboard accessory toolbar: docs editor gets Tab/Esc/Undo/Save/Done;
     * chat keeps the keyboard clean (composer sits flush right above the keyboard). */
    if (!self.isChatMode) {
      UIToolbar* tb = [[UIToolbar alloc] initWithFrame:CGRectMake(0, 0, 393, 40)];
      tb.barTintColor = [UIColor colorWithRed:0.95 green:0.93 blue:0.89 alpha:1.0];
      tb.tintColor = [UIColor colorWithRed:0.18 green:0.16 blue:0.14 alpha:1.0];
      UIBarButtonItem* bTab = [[UIBarButtonItem alloc] initWithTitle:@"Tab" style:UIBarButtonItemStylePlain target:self action:@selector(onAccessoryTab)];
      UIBarButtonItem* bEsc = [[UIBarButtonItem alloc] initWithTitle:@"Esc" style:UIBarButtonItemStylePlain target:self action:@selector(onAccessoryEsc)];
      UIBarButtonItem* bUndo = [[UIBarButtonItem alloc] initWithTitle:@"Undo" style:UIBarButtonItemStylePlain target:self action:@selector(onAccessoryUndo)];
      UIBarButtonItem* bSave = [[UIBarButtonItem alloc] initWithTitle:@"Save" style:UIBarButtonItemStyleDone target:self action:@selector(onAccessorySave)];
      UIBarButtonItem* flex = [[UIBarButtonItem alloc] initWithBarButtonSystemItem:UIBarButtonSystemItemFlexibleSpace target:nil action:nil];
      UIBarButtonItem* bDone = [[UIBarButtonItem alloc] initWithTitle:@"Done" style:UIBarButtonItemStylePlain target:self action:@selector(onAccessoryDone)];
      tb.items = @[bTab, bEsc, bUndo, bSave, flex, bDone];
      self.accessoryToolbar = tb;
    }

    [[NSNotificationCenter defaultCenter] addObserver:self
                                             selector:@selector(onKeyboardFrameChange:)
                                                 name:UIKeyboardWillChangeFrameNotification
                                               object:nil];
    [[NSNotificationCenter defaultCenter] addObserver:self
                                             selector:@selector(onKeyboardWillHide:)
                                                 name:UIKeyboardWillHideNotification
                                               object:nil];

    /* 1-finger Pan -> smooth scrolling / swipe */
    UIPanGestureRecognizer* pan = [[UIPanGestureRecognizer alloc] initWithTarget:self action:@selector(onPan:)];
    pan.minimumNumberOfTouches = 1;
    pan.maximumNumberOfTouches = 1;
    pan.cancelsTouchesInView = NO;
    pan.delegate = self;
    [self addGestureRecognizer:pan];

    /* 2-finger Pinch -> Constellation zoom gesture */
    UIPinchGestureRecognizer* pinch = [[UIPinchGestureRecognizer alloc] initWithTarget:self action:@selector(onPinch:)];
    pinch.cancelsTouchesInView = NO;
    pinch.delegate = self;
    [self addGestureRecognizer:pinch];

    /* Long-press -> cursor-aware M10 Context Menu (SI_SECONDARY = 2) */
    UILongPressGestureRecognizer* lp = [[UILongPressGestureRecognizer alloc] initWithTarget:self action:@selector(onLongPress:)];
    lp.minimumPressDuration = 0.42;
    lp.allowableMovement = 14.0;
    lp.cancelsTouchesInView = NO;
    lp.delegate = self;
    [self addGestureRecognizer:lp];

    g_shrine_view = self;
    shrine_uikit_set_keyboard_callback(handle_keyboard_request);
  }
  return self;
}

- (BOOL)gestureRecognizer:(UIGestureRecognizer*)g1
    shouldRecognizeSimultaneouslyWithGestureRecognizer:(UIGestureRecognizer*)g2 {
  return YES;
}

- (void)dealloc {
  [[NSNotificationCenter defaultCenter] removeObserver:self];
}

- (void)pushCurrentMetrics {
  CGRect b = self.bounds;
  if (b.size.width < 1.0 || b.size.height < 1.0 || !self.vmStarted)
    return;
  CGFloat scale = (self.window && self.window.windowScene)
      ? self.window.windowScene.screen.scale
      : (self.traitCollection.displayScale > 0 ? self.traitCollection.displayScale : 3.0);
  UIEdgeInsets sa = self.safeAreaInsets;
  float st = (float)(sa.top > 0 ? sa.top : 44.0);
  float base_sb = (float)(sa.bottom > 0 ? sa.bottom : 20.0);
  float eff_sb = self.keyboardHeight > base_sb ? (float)self.keyboardHeight : base_sb;
  shrine_uikit_update_metrics((float)b.size.width, (float)b.size.height,
                              (float)scale, st, (float)sa.right, eff_sb, (float)sa.left);
}

- (void)onKeyboardFrameChange:(NSNotification*)note {
  CGRect endFrame = [note.userInfo[UIKeyboardFrameEndUserInfoKey] CGRectValue];
  CGRect kbInView = [self convertRect:endFrame fromView:nil];
  CGFloat overlap = MAX(0.0, CGRectGetMaxY(self.bounds) - CGRectGetMinY(kbInView));
  if (fabs(overlap - self.keyboardHeight) > 0.5) {
    self.keyboardHeight = overlap;
    [self pushCurrentMetrics];
  }
}

- (void)onKeyboardWillHide:(NSNotification*)note {
  (void)note;
  if (self.keyboardHeight > 0.0) {
    self.keyboardHeight = 0.0;
    [self pushCurrentMetrics];
  }
}

- (UIView*)inputAccessoryView {
  return self.accessoryToolbar;
}

- (void)onAccessoryTab  { shrine_uikit_push_key(43, 9,  SI_KEY_DOWN, 0); }
- (void)onAccessoryEsc  { shrine_uikit_push_key(41, 27, SI_KEY_DOWN, 0); }
- (void)onAccessoryUndo { shrine_uikit_push_key(29, 'z', SI_KEY_DOWN, SI_META); }
- (void)onAccessorySave { shrine_uikit_push_key(22, 's', SI_KEY_DOWN, SI_META); }
- (void)onAccessoryDone {
  /* Send Escape so Foil blurs focused input and keeps kb_on in sync with UIKit. */
  shrine_uikit_push_key(41, 27, SI_KEY_DOWN, 0);
  [self resignFirstResponder];
}

- (void)layoutSubviews {
  [super layoutSubviews];
  CGRect b = self.bounds;
  if (b.size.width < 1.0 || b.size.height < 1.0)
    return;
  CGFloat scale = (self.window && self.window.windowScene)
      ? self.window.windowScene.screen.scale
      : (self.traitCollection.displayScale > 0 ? self.traitCollection.displayScale : 3.0);
  self.contentScaleFactor = scale;
  CAMetalLayer* ml = (CAMetalLayer*)self.layer;
  ml.contentsScale = scale;
  ml.drawableSize = CGSizeMake(round(b.size.width * scale), round(b.size.height * scale));

  UIEdgeInsets sa = self.safeAreaInsets;
  float st = (float)(sa.top > 0 ? sa.top : 44.0);
  float sb = (float)(sa.bottom > 0 ? sa.bottom : 20.0);

  if (!self.vmStarted) {
    self.vmStarted = YES;
    shrine_clim_metal_record_submission();
    shrine_uikit_bind_metal_layer((__bridge void*)ml,
                                  (float)b.size.width, (float)b.size.height,
                                  (float)scale, st, (float)sa.right, sb, (float)sa.left);
    [self startShrineVMWithWidth:(int)round(b.size.width)
                          height:(int)round(b.size.height)
                         safeTop:(int)round(st)
                      safeBottom:(int)round(sb)];
  } else {
    float eff_sb = self.keyboardHeight > sb ? (float)self.keyboardHeight : sb;
    shrine_uikit_update_metrics((float)b.size.width, (float)b.size.height,
                                (float)scale, st, (float)sa.right, eff_sb, (float)sa.left);
  }
}

- (void)startShrineVMWithWidth:(int)w height:(int)h safeTop:(int)st safeBottom:(int)sb {
  NSBundle* bundle = [NSBundle mainBundle];
  NSString* bundlePath = [bundle pathForResource:@"clim-ios" ofType:@"bundle"];
  NSString* resDir = [bundle resourcePath];
  if (!bundlePath || !resDir) {
    NSLog(@"[ShrineCLIM] FATAL: clim-ios.bundle missing from app bundle");
    return;
  }
  NSString* modeStr = [bundle objectForInfoDictionaryKey:@"ShrineAppMode"] ?: @"docs";
  auto* params = new ShrineBootParams();
  strlcpy(params->bundle_path, bundlePath.UTF8String, sizeof(params->bundle_path));
  strlcpy(params->resource_dir, resDir.UTF8String, sizeof(params->resource_dir));
  strlcpy(params->app_mode, modeStr.UTF8String, sizeof(params->app_mode));
  params->width_pt = w;
  params->height_pt = h;
  params->safe_top = st;
  params->safe_bottom = sb;

  pthread_attr_t attr;
  pthread_attr_init(&attr);
  pthread_attr_setstacksize(&attr, 8 * 1024 * 1024);
  pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
  pthread_t tid;
  pthread_create(&tid, &attr, shrine_vm_thread_main, params);
  pthread_attr_destroy(&attr);
}

/* ── Native iOS Inertial Scroll Physics (UIScrollViewDecelerationRateNormal) ── */

- (void)willMoveToWindow:(UIWindow*)newWindow {
  [super willMoveToWindow:newWindow];
  if (!newWindow) {
    [self stopScrollInertiaAndNotifyEnd:NO];
  }
}

- (void)emitVerticalScrollPoints:(double)dy_pt atPoint:(CGPoint)pt {
  self.scrollAccumY += dy_pt;
  /* Quantize to exact 1/64 Foil scroll units (= 24/64 = 0.375 pt) so Foil's
   * exact rational scroll_y denominator stays <= 8 with zero bigint growth. */
  double raw_steps = self.scrollAccumY * (64.0 / 24.0);
  long long steps = (raw_steps >= 0.0) ? (long long)floor(raw_steps) : (long long)ceil(raw_steps);
  if (steps != 0) {
    self.scrollAccumY -= (double)steps * (24.0 / 64.0);
    float dy = (float)((double)steps / 64.0);
    shrine_uikit_push_scroll((float)pt.x, (float)pt.y, 0.0f, dy, SI_UPDATE, 0, 0);
  }
}

- (void)startScrollInertiaWithVelocity:(double)vel_pt_s atPoint:(CGPoint)pt {
  [self stopScrollInertiaAndNotifyEnd:NO];
  self.inertiaVelY = vel_pt_s;
  self.inertiaPt = pt;
  self.inertiaLastTS = 0.0;
  CADisplayLink* dl = [CADisplayLink displayLinkWithTarget:self selector:@selector(onScrollInertiaTick:)];
  if (@available(iOS 15.0, *)) {
    dl.preferredFrameRateRange = CAFrameRateRangeMake(60.0f, 120.0f, 120.0f);
  }
  [dl addToRunLoop:[NSRunLoop mainRunLoop] forMode:NSRunLoopCommonModes];
  self.inertiaDisplayLink = dl;
}

- (void)stopScrollInertiaAndNotifyEnd:(BOOL)notifyEnd {
  if (self.inertiaDisplayLink) {
    [self.inertiaDisplayLink invalidate];
    self.inertiaDisplayLink = nil;
    self.inertiaVelY = 0.0;
    self.inertiaLastTS = 0.0;
    self.scrollAccumY = 0.0;
    if (notifyEnd) {
      shrine_uikit_push_scroll((float)self.inertiaPt.x, (float)self.inertiaPt.y,
                               0.0f, 0.0f, SI_END, 0, 0);
    }
  }
}

- (void)onScrollInertiaTick:(CADisplayLink*)dl {
  static constexpr double kIOSDecelRate = 0.998;          /* UIScrollViewDecelerationRateNormal */
  static constexpr double kIOSLambda = 2.002002670673079; /* -1000.0 * ln(0.998) */

  double dt = 0.0;
  if (self.inertiaLastTS <= 0.0) {
    dt = dl.targetTimestamp - dl.timestamp;
    if (dt < 0.004 || dt > 0.033) dt = 1.0 / 60.0;
  } else {
    dt = dl.timestamp - self.inertiaLastTS;
    if (dt < 0.001) dt = 0.001;
    if (dt > 0.05) dt = 0.05;
  }
  self.inertiaLastTS = dl.timestamp;

  double decay = pow(kIOSDecelRate, dt * 1000.0);
  double disp_pt = self.inertiaVelY * (1.0 - decay) / kIOSLambda;
  self.inertiaVelY *= decay;

  [self emitVerticalScrollPoints:disp_pt atPoint:self.inertiaPt];

  if (fabs(self.inertiaVelY) < 12.0) {
    [self stopScrollInertiaAndNotifyEnd:YES];
  }
}

/* ── Touch Handling ── */

- (void)touchesBegan:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
  UITouch* t = [touches anyObject];
  if (!t) return;
  self.touchDownPt = [t locationInView:self];
  self.touchDragged = NO;
  self.longPressFired = NO;
  if (self.inertiaDisplayLink) {
    /* Native iOS UIScrollView arrest: touching glass stops coasting immediately,
     * suppresses accidental taps while fast-scrolling, and primes consecutive flick boost. */
    double prevV = self.inertiaVelY;
    self.lastArrestedVelY = prevV;
    self.lastArrestedTime = CACurrentMediaTime();
    if (fabs(prevV) > 60.0) {
      self.touchDragged = YES;
    }
    [self stopScrollInertiaAndNotifyEnd:YES];
  }
}

- (void)touchesMoved:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
  UITouch* t = [touches anyObject];
  if (!t) return;
  CGPoint p = [t locationInView:self];
  CGFloat dx = p.x - self.touchDownPt.x;
  CGFloat dy = p.y - self.touchDownPt.y;
  if (dx * dx + dy * dy > 100.0)
    self.touchDragged = YES;
}

- (void)touchesEnded:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
  UITouch* t = [touches anyObject];
  if (!t) return;
  CGPoint p = [t locationInView:self];
  if (!self.touchDragged && !self.longPressFired) {
    shrine_uikit_push_pointer(1, SI_TOUCH, SI_DOWN, SI_PRIMARY, SI_PRIMARY, 0,
                              (float)p.x, (float)p.y);
    shrine_uikit_push_pointer(1, SI_TOUCH, SI_UP, 0, SI_PRIMARY, 0,
                              (float)p.x, (float)p.y);
  }
}

- (void)onPan:(UIPanGestureRecognizer*)gr {
  CGPoint p = [gr locationInView:self];
  CGPoint tr = [gr translationInView:self];
  if (gr.state == UIGestureRecognizerStateBegan) {
    self.touchDragged = YES;
    self.panAxis = 0;
    self.scrollAccumY = 0.0;
    if (self.inertiaDisplayLink) {
      self.lastArrestedVelY = self.inertiaVelY;
      self.lastArrestedTime = CACurrentMediaTime();
      [self stopScrollInertiaAndNotifyEnd:NO];
    }
    /* Wait until panAxis locks (horizontal vs vertical) before emitting SI_BEGIN
     * so horizontal drawer drags receive SI_BEGIN with momentum=1 cleanly. */
  } else if (gr.state == UIGestureRecognizerStateChanged) {
    self.touchDragged = YES;
    if (self.panAxis == 0) {
      CGFloat ax = fabs(tr.x);
      CGFloat ay = fabs(tr.y);
      if (ax + ay < 5.0)
        return;
      self.panAxis = (ax > ay * 1.15) ? 1 : 2;
      shrine_uikit_push_scroll((float)p.x, (float)p.y, 0.0f, 0.0f, SI_BEGIN,
                               self.panAxis == 1 ? 1 : 0, 0);
    }
    if (self.panAxis == 1) {
      /* Exact 1:1 point-for-point horizontal slide tracking (Foil multiplies delta.x by 24). */
      float dx = (float)tr.x / 24.0f;
      if (fabsf(dx) > 0.002f) {
        shrine_uikit_push_scroll((float)p.x, (float)p.y, dx, 0.0f, SI_UPDATE, 1, 0);
        [gr setTranslation:CGPointZero inView:self];
      }
    } else {
      /* Exact 1:1 point-for-point vertical touch tracking: dragging finger UP scrolls DOWN. */
      double dy_pt = -(double)tr.y;
      if (fabs(dy_pt) >= 0.1) {
        [self emitVerticalScrollPoints:dy_pt atPoint:p];
        [gr setTranslation:CGPointZero inView:self];
      }
    }
  } else if (gr.state == UIGestureRecognizerStateEnded || gr.state == UIGestureRecognizerStateCancelled) {
    if (self.panAxis == 1) {
      CGPoint vel = [gr velocityInView:self];
      float vx = (float)vel.x / 24.0f;
      shrine_uikit_push_scroll((float)p.x, (float)p.y, vx, 0.0f, SI_END, 1, 0);
    } else if (self.panAxis == 2 && gr.state == UIGestureRecognizerStateEnded) {
      CGPoint vel = [gr velocityInView:self];
      double v_pt_s = -(double)vel.y;
      /* Native iOS consecutive-flick momentum boost */
      CFTimeInterval now = CACurrentMediaTime();
      if ((now - self.lastArrestedTime) < 0.45 && (self.lastArrestedVelY * v_pt_s) > 0.0) {
        v_pt_s += self.lastArrestedVelY * 0.55;
      }
      self.lastArrestedVelY = 0.0;
      if (v_pt_s > 10000.0) v_pt_s = 10000.0;
      if (v_pt_s < -10000.0) v_pt_s = -10000.0;
      if (fabs(v_pt_s) > 35.0) {
        [self startScrollInertiaWithVelocity:v_pt_s atPoint:p];
      } else {
        shrine_uikit_push_scroll((float)p.x, (float)p.y, 0.0f, 0.0f, SI_END, 0, 0);
      }
    } else if (self.panAxis == 2) {
      shrine_uikit_push_scroll((float)p.x, (float)p.y, 0.0f, 0.0f, SI_END, 0, 0);
    }
    self.panAxis = 0;
  }
}

- (void)onPinch:(UIPinchGestureRecognizer*)gr {
  CGPoint c = [gr locationInView:self];
  if (gr.state == UIGestureRecognizerStateBegan) {
    self.touchDragged = YES;
    [self stopScrollInertiaAndNotifyEnd:YES];
    self.lastPinchScale = 1.0;
    shrine_uikit_push_gesture(1, SI_TRANSFORM, SI_BEGIN, 0,
                              (float)c.x, (float)c.y, 0.0f, 0.0f, 1.0f, 0.0f);
  } else if (gr.state == UIGestureRecognizerStateChanged) {
    self.touchDragged = YES;
    CGFloat ratio = self.lastPinchScale > 0.01 ? (gr.scale / self.lastPinchScale) : 1.0;
    self.lastPinchScale = gr.scale;
    shrine_uikit_push_gesture(1, SI_TRANSFORM, SI_UPDATE, 0,
                              (float)c.x, (float)c.y, 0.0f, 0.0f, (float)ratio, 0.0f);
  } else if (gr.state == UIGestureRecognizerStateEnded || gr.state == UIGestureRecognizerStateCancelled) {
    shrine_uikit_push_gesture(1, SI_TRANSFORM, SI_END, 0,
                              (float)c.x, (float)c.y, 0.0f, 0.0f, 1.0f, 0.0f);
  }
}

- (void)onLongPress:(UILongPressGestureRecognizer*)gr {
  if (gr.state == UIGestureRecognizerStateBegan) {
    self.longPressFired = YES;
    CGPoint p = [gr locationInView:self];
    UIImpactFeedbackGenerator* fb = [[UIImpactFeedbackGenerator alloc] initWithStyle:UIImpactFeedbackStyleMedium];
    [fb impactOccurred];
    /* Right-click / secondary button opens cursor-aware M10 Context Menu! */
    shrine_uikit_push_pointer(1, SI_TOUCH, SI_DOWN, SI_SECONDARY, SI_SECONDARY, 0,
                              (float)p.x, (float)p.y);
    shrine_uikit_push_pointer(1, SI_TOUCH, SI_UP, 0, SI_SECONDARY, 0,
                              (float)p.x, (float)p.y);
  }
}

/* ── UIKeyInput (Native iOS Software Keyboard) ── */

- (BOOL)canBecomeFirstResponder { return YES; }
- (BOOL)hasText { return YES; }
- (UITextAutocorrectionType)autocorrectionType { return self.isChatMode ? UITextAutocorrectionTypeDefault : UITextAutocorrectionTypeNo; }
- (UITextAutocapitalizationType)autocapitalizationType { return self.isChatMode ? UITextAutocapitalizationTypeSentences : UITextAutocapitalizationTypeNone; }
- (UIReturnKeyType)returnKeyType { return self.isChatMode ? UIReturnKeySend : UIReturnKeyDefault; }
- (UITextSmartQuotesType)smartQuotesType { return UITextSmartQuotesTypeNo; }
- (UITextSmartDashesType)smartDashesType { return UITextSmartDashesTypeNo; }

- (void)insertText:(NSString*)text {
  if (!text || text.length == 0) return;
  if ([text isEqualToString:@"\n"]) {
    shrine_uikit_push_key(40, '\n', SI_KEY_DOWN, 0);
    return;
  }
  const char* utf8 = text.UTF8String;
  if (utf8)
    shrine_uikit_push_text_commit(utf8, strlen(utf8));
}

- (void)deleteBackward {
  shrine_uikit_push_key(42, 8, SI_KEY_DOWN, 0);
}

/* ── Hardware Keyboard Support (iPad / Simulator Mac Keyboard) ── */

- (void)pressesBegan:(NSSet<UIPress*>*)presses withEvent:(UIPressesEvent*)event {
  BOOL handled = NO;
  for (UIPress* press in presses) {
    UIKey* k = press.key;
    if (!k) continue;
    uint32_t mods = 0;
    if (k.modifierFlags & UIKeyModifierShift) mods |= SI_SHIFT;
    if (k.modifierFlags & UIKeyModifierControl) mods |= SI_CTRL;
    if (k.modifierFlags & UIKeyModifierAlternate) mods |= SI_ALT;
    if (k.modifierFlags & UIKeyModifierCommand) mods |= SI_META;
    uint32_t hid = (uint32_t)k.keyCode;
    if (hid == 40 || hid == 41 || hid == 42 || hid == 43 ||
        (hid >= 79 && hid <= 82) || (mods & (SI_META | SI_CTRL))) {
      shrine_uikit_push_key(hid, hid, SI_KEY_DOWN, mods);
      handled = YES;
    }
  }
  if (!handled)
    [super pressesBegan:presses withEvent:event];
}

@end

/* ── ViewController, SceneDelegate & AppDelegate ────────────────────────── */

@interface ShrineViewController : UIViewController
@end

@implementation ShrineViewController
- (void)loadView {
  self.view = [[ShrineMetalView alloc] initWithFrame:CGRectZero];
}
- (UIStatusBarStyle)preferredStatusBarStyle {
  return UIStatusBarStyleDarkContent;
}
@end

static BOOL shrine_wants_widgets_backend(uint64_t* out_fixture) {
  NSArray<NSString*>* args = [[NSProcessInfo processInfo] arguments];
  BOOL widgets = NO;
  uint64_t fixture = 0;
  for (NSUInteger i = 0; i < args.count; i++) {
    NSString* a = args[i];
    if ([a isEqualToString:@"-ShrineBackend"] && i + 1 < args.count) {
      NSString* val = args[i + 1];
      if ([val caseInsensitiveCompare:@"widgets"] == NSOrderedSame) {
        widgets = YES;
      }
    } else if ([a isEqualToString:@"-ShrineFixture"] && i + 1 < args.count) {
      NSString* val = args[i + 1];
      if ([val caseInsensitiveCompare:@"notes"] == NSOrderedSame) {
        fixture = 1;
      } else if ([val caseInsensitiveCompare:@"chat"] == NSOrderedSame) {
        fixture = 0;
      }
    }
  }
  if (!widgets) {
    NSString* envBackend =
        [[NSProcessInfo processInfo] environment][@"SHRINE_BACKEND"];
    if (envBackend &&
        [envBackend caseInsensitiveCompare:@"widgets"] == NSOrderedSame) {
      widgets = YES;
    }
  }
  if (out_fixture)
    *out_fixture = fixture;
  return widgets;
}

@interface ShrineSceneDelegate : UIResponder <UIWindowSceneDelegate>
@property (nonatomic, strong) UIWindow* window;
@property (nonatomic, assign) BOOL widgetsMode;
@property (nonatomic, strong, nullable) ShrineWidgetsViewController* widgetsVC;
@end

@implementation ShrineSceneDelegate

- (void)scene:(UIScene*)scene
    willConnectToSession:(UISceneSession*)session
                 options:(UISceneConnectionOptions*)connectionOptions {
  (void)session;
  (void)connectionOptions;
  if (![scene isKindOfClass:[UIWindowScene class]])
    return;
  UIWindowScene* windowScene = (UIWindowScene*)scene;
  UIWindow* win = [[UIWindow alloc] initWithWindowScene:windowScene];

  // §6 Split BEFORE creating ShrineMetalView, binding any Metal layer,
  // installing the old gesture/keyboard bridge, or starting any display link.
  uint64_t fixture = 0;
  if (shrine_wants_widgets_backend(&fixture)) {
    self.widgetsMode = YES;
    NSBundle* bundle = [NSBundle mainBundle];
    ShrineWidgetsLaunchConfig* cfg = [[ShrineWidgetsLaunchConfig alloc] init];
    cfg.bundlePath = [bundle pathForResource:@"clim-ios" ofType:@"bundle"] ?: @"";
    cfg.resourceDir = [bundle resourcePath] ?: @"";
    cfg.fixture = fixture;
    ShrineWidgetsViewController* wvc =
        [[ShrineWidgetsViewController alloc] initWithLaunchConfig:cfg];
    self.widgetsVC = wvc;
    win.rootViewController = wvc;
  } else {
    self.widgetsMode = NO;
    win.rootViewController = [[ShrineViewController alloc] init];
  }

  self.window = win;
  [win makeKeyAndVisible];
}

- (void)sceneDidDisconnect:(UIScene*)scene {
  (void)scene;
  if (self.widgetsVC) {
    [self.widgetsVC shutdownWidgets];
    self.widgetsVC = nil;
  }
}

- (void)sceneDidBecomeActive:(UIScene*)scene {
  (void)scene;
  if (!self.widgetsMode) {
    shrine_uikit_push_surface_focus(true);
  }
}

- (void)sceneWillResignActive:(UIScene*)scene {
  (void)scene;
  if (!self.widgetsMode) {
    shrine_uikit_push_surface_focus(false);
  }
}

@end

@interface ShrineAppDelegate : UIResponder <UIApplicationDelegate>
@end

@implementation ShrineAppDelegate

- (BOOL)application:(UIApplication*)application
    didFinishLaunchingWithOptions:(NSDictionary*)launchOptions {
  (void)application;
  (void)launchOptions;
  return YES;
}

- (UISceneConfiguration*)application:(UIApplication*)application
    configurationForConnectingSceneSession:(UISceneSession*)connectingSceneSession
                                   options:(UISceneConnectionOptions*)options {
  (void)application;
  (void)options;
  UISceneConfiguration* cfg =
      [[UISceneConfiguration alloc] initWithName:@"Default Configuration"
                                     sessionRole:connectingSceneSession.role];
  cfg.delegateClass = [ShrineSceneDelegate class];
  return cfg;
}

@end

int main(int argc, char* argv[]) {
  @autoreleasepool {
    return UIApplicationMain(argc, argv, nil, NSStringFromClass([ShrineAppDelegate class]));
  }
}
