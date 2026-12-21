#import "ShrineWidgetsHost.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "shrine_widgets_layout.hpp"

extern "C" {
#include "clim_aot.h"
}

using namespace shrine::widgets;

namespace {

std::atomic<uint64_t> g_clim_metal_submissions{0};

NSString* nsstring_from_std(const std::string& s) {
  if (s.empty())
    return @"";
  NSString* ns = [[NSString alloc] initWithBytes:s.data()
                                          length:s.size()
                                        encoding:NSUTF8StringEncoding];
  return ns ?: @"";
}

std::string stdstring_from_ns(NSString* s) {
  if (!s || s.length == 0)
    return {};
  NSData* data = [s dataUsingEncoding:NSUTF8StringEncoding];
  if (!data || data.length == 0)
    return {};
  return std::string(static_cast<const char*>(data.bytes), data.length);
}

bool read_opt_u64_inline(pl_val v, std::optional<uint64_t>& out) {
  if (pl_is_nat63(v)) {
    if (pl_nat63(v) != 0)
      return false;
    out.reset();
    return true;
  }
  pl_cell* p = pl_as(PL_TAG_APP, v);
  if (!p || !pl_is_nat63(pl_app_head(p)) || pl_nat63(pl_app_head(p)) != 0 ||
      pl_app_n(p) != 1 || !pl_is_nat63(pl_app_args(p)[0]))
    return false;
  out = pl_nat63(pl_app_args(p)[0]);
  return true;
}

bool read_opt_cord_inline(pl_val v, std::optional<std::string>& out,
                          size_t max_bytes) {
  if (pl_is_nat63(v)) {
    if (pl_nat63(v) != 0)
      return false;
    out.reset();
    return true;
  }
  pl_cell* p = pl_as(PL_TAG_APP, v);
  if (!p || !pl_is_nat63(pl_app_head(p)) || pl_nat63(pl_app_head(p)) != 0 ||
      pl_app_n(p) != 1)
    return false;
  std::string s, err;
  if (!decode_cord(pl_app_args(p)[0], s, max_bytes, err))
    return false;
  out = std::move(s);
  return true;
}

UIFont* font_for_text_role(uint64_t role, UITraitCollection* traits) {
  UIFontTextStyle style = UIFontTextStyleBody;
  switch (role) {
    case 0:
      style = UIFontTextStyleTitle2;
      break;
    case 1:
      style = UIFontTextStyleHeadline;
      break;
    case 2:
      style = UIFontTextStyleBody;
      break;
    case 3:
      style = UIFontTextStyleCaption1;
      break;
    case 4: {
      UIFont* base =
          [UIFont monospacedSystemFontOfSize:14.0 weight:UIFontWeightRegular];
      UIFontMetrics* fm = [UIFontMetrics metricsForTextStyle:UIFontTextStyleBody];
      return [fm scaledFontForFont:base compatibleWithTraitCollection:traits];
    }
    default:
      style = UIFontTextStyleBody;
      break;
  }
  return [UIFont preferredFontForTextStyle:style
             compatibleWithTraitCollection:traits];
}

// Decoded immutable snapshots extracted inside a short StoreScope before any
// UIKit mutation or layout call.
struct DecodedTextProps {
  std::string text;
  uint64_t role = 2;
  std::optional<uint64_t> lines;
};

struct DecodedButtonProps {
  std::string label;
  std::optional<uint64_t> action;
  bool enabled = false;
  uint64_t role = 0;
};

struct DecodedInputProps {
  uint64_t field = 0;
  std::string label;
  std::string value;
  bool multiline = false;
  std::optional<uint64_t> submit;
  uint64_t ack = 0;
  std::optional<uint64_t> cleared_through;
};

struct DecodedListProps {
  uint64_t list_id = 0;
  uint64_t generation = 0;
  uint64_t anchor = 0;  // 0 start, 1 end
  std::optional<uint64_t> before;
  std::optional<uint64_t> after;
  std::optional<std::pair<uint64_t, uint64_t>> focus;  // (seq, key)
};

struct DecodedSwitcherOption {
  uint64_t key = 0;
  std::string label;
  uint64_t action = 0;
};

struct DecodedSwitcherProps {
  std::vector<DecodedSwitcherOption> options;
  uint64_t selected_key = 0;
};

struct DecodedNavigationProps {
  std::string title;
  std::optional<uint64_t> back;
};

bool decode_text_props(pl_val props, DecodedTextProps& out) {
  pl_cell* p = pl_as(PL_TAG_APP, props);
  if (!p || pl_app_n(p) != 4)
    return false;
  const pl_val* a = pl_app_args(p);
  std::string err;
  if (!decode_cord(a[1], out.text, kMaxFieldBytes, err))
    return false;
  if (!pl_is_nat63(a[2]))
    return false;
  out.role = pl_nat63(a[2]);
  return read_opt_u64_inline(a[3], out.lines);
}

bool decode_button_props(pl_val props, DecodedButtonProps& out) {
  pl_cell* p = pl_as(PL_TAG_APP, props);
  if (!p || pl_app_n(p) != 5)
    return false;
  const pl_val* a = pl_app_args(p);
  std::string err;
  if (!decode_cord(a[1], out.label, kMaxFieldBytes, err))
    return false;
  if (!read_opt_u64_inline(a[2], out.action))
    return false;
  if (!pl_is_nat63(a[3]) || !pl_is_nat63(a[4]))
    return false;
  out.enabled = (pl_nat63(a[3]) == 1);
  out.role = pl_nat63(a[4]);
  return true;
}

bool decode_input_props(pl_val props, DecodedInputProps& out) {
  pl_cell* p = pl_as(PL_TAG_APP, props);
  if (!p || pl_app_n(p) != 8)
    return false;
  const pl_val* a = pl_app_args(p);
  std::string err;
  if (!pl_is_nat63(a[1]))
    return false;
  out.field = pl_nat63(a[1]);
  if (!decode_cord(a[2], out.label, kMaxFieldBytes, err))
    return false;
  if (!decode_cord(a[3], out.value, kMaxFieldBytes, err))
    return false;
  if (!pl_is_nat63(a[4]) || !pl_is_nat63(a[6]))
    return false;
  out.multiline = (pl_nat63(a[4]) == 1);
  if (!read_opt_u64_inline(a[5], out.submit))
    return false;
  out.ack = pl_nat63(a[6]);
  return read_opt_u64_inline(a[7], out.cleared_through);
}

bool decode_list_props(pl_val props, DecodedListProps& out) {
  pl_cell* p = pl_as(PL_TAG_APP, props);
  if (!p || pl_app_n(p) != 7)
    return false;
  const pl_val* a = pl_app_args(p);
  if (!pl_is_nat63(a[1]) || !pl_is_nat63(a[2]) || !pl_is_nat63(a[3]))
    return false;
  out.list_id = pl_nat63(a[1]);
  out.generation = pl_nat63(a[2]);
  out.anchor = pl_nat63(a[3]);
  if (!read_opt_u64_inline(a[4], out.before) ||
      !read_opt_u64_inline(a[5], out.after))
    return false;
  if (pl_is_nat63(a[6])) {
    out.focus.reset();
  } else {
    pl_cell* fp = pl_as(PL_TAG_APP, a[6]);
    if (!fp || pl_app_n(fp) != 1)
      return false;
    pl_cell* pair = pl_as(PL_TAG_APP, pl_app_args(fp)[0]);
    if (!pair || pl_app_n(pair) != 2 || !pl_is_nat63(pl_app_args(pair)[0]) ||
        !pl_is_nat63(pl_app_args(pair)[1]))
      return false;
    out.focus = {pl_nat63(pl_app_args(pair)[0]), pl_nat63(pl_app_args(pair)[1])};
  }
  return true;
}

bool decode_switcher_props(pl_val props, DecodedSwitcherProps& out) {
  pl_cell* p = pl_as(PL_TAG_APP, props);
  if (!p || pl_app_n(p) != 3 || !pl_is_nat63(pl_app_args(p)[2]))
    return false;
  out.selected_key = pl_nat63(pl_app_args(p)[2]);
  pl_val opts = pl_app_args(p)[1];
  if (pl_is_nat63(opts))
    return true;
  pl_cell* op = pl_as(PL_TAG_APP, opts);
  if (!op)
    return false;
  uint32_t n = pl_app_n(op);
  out.options.reserve(n);
  std::string err;
  for (uint32_t i = 0; i < n; i++) {
    pl_cell* item = pl_as(PL_TAG_APP, pl_app_args(op)[i]);
    if (!item || pl_app_n(item) != 3)
      return false;
    const pl_val* ia = pl_app_args(item);
    DecodedSwitcherOption opt{};
    if (!pl_is_nat63(ia[0]) || !pl_is_nat63(ia[2]))
      return false;
    opt.key = pl_nat63(ia[0]);
    opt.action = pl_nat63(ia[2]);
    if (!decode_cord(ia[1], opt.label, kMaxFieldBytes, err))
      return false;
    out.options.push_back(std::move(opt));
  }
  return true;
}

bool decode_navigation_props(pl_val props, DecodedNavigationProps& out) {
  pl_cell* p = pl_as(PL_TAG_APP, props);
  if (!p || pl_app_n(p) != 3)
    return false;
  const pl_val* a = pl_app_args(p);
  std::string err;
  if (!decode_cord(a[1], out.title, kMaxFieldBytes, err))
    return false;
  return read_opt_u64_inline(a[2], out.back);
}

std::string random_hex_nonce() {
  uint8_t bytes[16];
  arc4random_buf(bytes, sizeof(bytes));
  char hex[33];
  for (int i = 0; i < 16; i++)
    snprintf(hex + i * 2, 3, "%02x", bytes[i]);
  return std::string(hex, 32);
}

struct PendingDelivery {
  std::mutex mu;
  bool cancelled = false;
  std::vector<std::pair<uint64_t, StepOutcome>> items;
};

}  // namespace

extern "C" uint64_t shrine_clim_metal_submission_count(void) {
  return g_clim_metal_submissions.load(std::memory_order_relaxed);
}

extern "C" void shrine_clim_metal_record_submission(void) {
  g_clim_metal_submissions.fetch_add(1, std::memory_order_relaxed);
}

@implementation ShrineWidgetsLaunchConfig
- (instancetype)init {
  if ((self = [super init])) {
    _bundlePath = @"";
    _resourceDir = @"";
    _fixture = 0;
  }
  return self;
}
@end

/* ── Forward Declarations & Host Callback Protocol ──────────────────────── */

@class ShrineWidgetBaseView;
@class ShrineInputView;

@protocol ShrineWidgetsActionSink <NSObject>
- (void)emitEditForField:(uint64_t)field
                 editSeq:(uint64_t)editSeq
                    text:(const std::string&)text;
- (void)emitActivateAction:(uint64_t)action includeFields:(BOOL)includeFields;
- (void)emitDemandForList:(uint64_t)listId
               generation:(uint64_t)generation
                     edge:(uint64_t)edge
                   cursor:(uint64_t)cursor
              visibleKeys:(const std::vector<uint64_t>&)visibleKeys;
- (void)emitBackAction:(uint64_t)action;
- (void)showTransientDiagnostic:(NSString*)message;
- (void)registerInputView:(ShrineInputView*)inputView forField:(uint64_t)field;
- (void)unregisterInputView:(ShrineInputView*)inputView forField:(uint64_t)field;
- (void)registerMountedView:(UIView*)view forKey:(uint64_t)key;
- (void)unregisterMountedViewForKey:(uint64_t)key expectedView:(UIView*)view;
- (ShrineWidgetsMetrics*)mutableMetrics;
- (pl_store*)widgetsStore;
- (ShrineWidgetBaseView*)reconcileOldView:(nullable ShrineWidgetBaseView*)oldView
                                 oldOwner:(nullable PresentationOwner*)oldOwner
                                  oldNode:(pl_val)oldNode
                                 newOwner:(PresentationOwner*)newOwner
                                  newNode:(pl_val)newNode;
- (void)requestRootRelayout;
@end

/* ── Base Widget View ───────────────────────────────────────────────────── */

@interface ShrineWidgetBaseView : UIView {
 @public
  uint64_t _nodeKey;
  PropsTag _nodeKind;
  pl_val _lastNodeVal;
  pl_val _lastChildrenVal;
  BoxSpec _boxSpec;
  std::optional<uint64_t> _activateToken;
  std::optional<bool> _selectedFlag;
}
@property (nonatomic, weak) id<ShrineWidgetsActionSink> sink;
@property (nonatomic, strong, nullable) UITapGestureRecognizer* activateTap;

- (instancetype)initWithKey:(uint64_t)key
                       kind:(PropsTag)kind
                       sink:(id<ShrineWidgetsActionSink>)sink;
- (void)updateCommonBox:(const BoxSpec&)box
               activate:(std::optional<uint64_t>)activate
               selected:(std::optional<bool>)selected;
- (CGSize)shrineMeasureWithWidth:(CGFloat)constrainedWidth
                          height:(CGFloat)constrainedHeight;
- (CGSize)shrineMinIntrinsicSize;
- (void)detachRecursively;
@end

@implementation ShrineWidgetBaseView

- (instancetype)initWithKey:(uint64_t)key
                       kind:(PropsTag)kind
                       sink:(id<ShrineWidgetsActionSink>)sink {
  if ((self = [super initWithFrame:CGRectZero])) {
    _nodeKey = key;
    _nodeKind = kind;
    _lastNodeVal = 0;
    _lastChildrenVal = 0;
    _sink = sink;
    self.accessibilityIdentifier =
        [NSString stringWithFormat:@"shrine.node.%llu",
                                   static_cast<unsigned long long>(key)];
    [sink registerMountedView:self forKey:key];
  }
  return self;
}

- (void)updateCommonBox:(const BoxSpec&)box
               activate:(std::optional<uint64_t>)activate
               selected:(std::optional<bool>)selected {
  _boxSpec = box;
  _activateToken = activate;
  _selectedFlag = selected;

  if (activate.has_value()) {
    if (!self.activateTap) {
      UITapGestureRecognizer* tap =
          [[UITapGestureRecognizer alloc] initWithTarget:self
                                                  action:@selector(handleActivateTap:)];
      tap.cancelsTouchesInView = NO;
      [self addGestureRecognizer:tap];
      self.activateTap = tap;
    }
    self.activateTap.enabled = YES;
  } else if (self.activateTap) {
    self.activateTap.enabled = NO;
  }

  if (selected.has_value() && *selected) {
    self.backgroundColor = [UIColor secondarySystemFillColor];
    self.layer.cornerRadius = 8.0;
  } else if (_nodeKind != PropsTag::Diagnostic) {
    self.backgroundColor = [UIColor clearColor];
  }
}

- (void)handleActivateTap:(UITapGestureRecognizer*)gr {
  if (gr.state != UIGestureRecognizerStateEnded)
    return;
  if (_activateToken.has_value()) {
    [self.sink emitActivateAction:*_activateToken includeFields:NO];
  }
}

- (CGSize)shrineMeasureWithWidth:(CGFloat)constrainedWidth
                          height:(CGFloat)constrainedHeight {
  CGFloat w = (_boxSpec.x.size.kind == SizeTag::Fixed)
                  ? _boxSpec.x.size.value
                  : (constrainedWidth >= 0 ? constrainedWidth : 0);
  CGFloat h = (_boxSpec.y.size.kind == SizeTag::Fixed)
                  ? _boxSpec.y.size.value
                  : (constrainedHeight >= 0 ? constrainedHeight : 0);
  return CGSizeMake(clamp_axis(w, _boxSpec.x), clamp_axis(h, _boxSpec.y));
}

- (CGSize)shrineMinIntrinsicSize {
  return CGSizeMake(_boxSpec.x.min.value_or(0.0), _boxSpec.y.min.value_or(0.0));
}

- (void)detachRecursively {
  _activateToken.reset();
  if (self.activateTap) {
    self.activateTap.enabled = NO;
  }
  [self.sink unregisterMountedViewForKey:_nodeKey expectedView:self];
  [self removeFromSuperview];
}

@end

/* ── Flex / Stack Container View (Row, Col, Stack) ──────────────────────── */

@interface ShrineFlexView : ShrineWidgetBaseView {
 @public
  Align _stackAnchor;
  BOOL _unboundedMain;
}
@property (nonatomic, strong) NSMutableArray<ShrineWidgetBaseView*>* childWidgets;
@property (nonatomic, strong, nullable) UIScrollView* overflowScrollView;
- (void)setChildWidgetsOrdered:(NSArray<ShrineWidgetBaseView*>*)ordered;
@end

@implementation ShrineFlexView

- (instancetype)initWithKey:(uint64_t)key
                       kind:(PropsTag)kind
                       sink:(id<ShrineWidgetsActionSink>)sink {
  if ((self = [super initWithKey:key kind:kind sink:sink])) {
    _childWidgets = [NSMutableArray array];
    _stackAnchor = Align::Start;
    _unboundedMain = NO;
  }
  return self;
}

- (void)setChildWidgetsOrdered:(NSArray<ShrineWidgetBaseView*>*)ordered {
  [self.childWidgets setArray:ordered];
  UIView* host = self.overflowScrollView ?: self;
  for (ShrineWidgetBaseView* child in ordered) {
    if (child.superview != host) {
      [host addSubview:child];
    } else {
      [host bringSubviewToFront:child];
    }
  }
  [self setNeedsLayout];
}

- (std::vector<FlexChildInput>)buildChildInputs {
  std::vector<FlexChildInput> inputs;
  inputs.reserve(self.childWidgets.count);
  for (ShrineWidgetBaseView* ch in self.childWidgets) {
    CGSize minSz = [ch shrineMinIntrinsicSize];
    inputs.push_back(FlexChildInput{ch->_boxSpec, {minSz.width, minSz.height}});
  }
  return inputs;
}

- (MeasureChildFn)makeMeasureFn {
  NSArray<ShrineWidgetBaseView*>* kids = [self.childWidgets copy];
  return [kids](size_t idx, double cw, double ch) -> Size2D {
    if (idx >= kids.count)
      return {0, 0};
    CGSize sz = [kids[idx] shrineMeasureWithWidth:cw height:ch];
    return {sz.width, sz.height};
  };
}

- (CGSize)shrineMeasureWithWidth:(CGFloat)constrainedWidth
                          height:(CGFloat)constrainedHeight {
  auto inputs = [self buildChildInputs];
  auto measure = [self makeMeasureFn];
  Size2D out{};
  if (_nodeKind == PropsTag::Stack) {
    out = measure_stack(_boxSpec, constrainedWidth, constrainedHeight, inputs,
                        measure);
  } else {
    bool is_col = (_nodeKind == PropsTag::Col);
    out = measure_flex(_boxSpec, is_col, constrainedWidth, constrainedHeight,
                       inputs, measure);
  }
  return CGSizeMake(out.width, out.height);
}

- (void)layoutSubviews {
  [super layoutSubviews];
  CGRect b = self.bounds;
  if (b.size.width <= 0 && b.size.height <= 0)
    return;

  bool is_rtl = (self.effectiveUserInterfaceLayoutDirection ==
                 UIUserInterfaceLayoutDirectionRightToLeft);
  double scale = self.traitCollection.displayScale;
  if (!(scale > 0.0))
    scale = 2.0;

  auto inputs = [self buildChildInputs];
  auto measure = [self makeMeasureFn];

  FlexLayoutResult lr{};
  if (_nodeKind == PropsTag::Stack) {
    lr = layout_stack(_boxSpec, _stackAnchor, {b.size.width, b.size.height},
                      is_rtl, scale, inputs, measure);
  } else {
    bool is_col = (_nodeKind == PropsTag::Col);
    lr = layout_flex(_boxSpec, is_col, {b.size.width, b.size.height},
                     _unboundedMain, is_rtl, scale, inputs, measure);
  }

  // §4 Rule 4: If minima exceed finite allocation, contain overflow in a local
  // scroll viewport along that axis rather than emitting negative frames or
  // shrinking controls below minima.
  if (lr.overflows_main_axis) {
    if (!self.overflowScrollView) {
      UIScrollView* sv = [[UIScrollView alloc] initWithFrame:b];
      sv.showsHorizontalScrollIndicator = (_nodeKind == PropsTag::Row);
      sv.showsVerticalScrollIndicator = (_nodeKind == PropsTag::Col);
      sv.alwaysBounceHorizontal = (_nodeKind == PropsTag::Row);
      sv.alwaysBounceVertical = (_nodeKind == PropsTag::Col);
      [self addSubview:sv];
      self.overflowScrollView = sv;
    }
    self.overflowScrollView.frame = b;
    self.overflowScrollView.contentSize =
        CGSizeMake(std::max(b.size.width, lr.content_size.width),
                   std::max(b.size.height, lr.content_size.height));
  } else if (self.overflowScrollView) {
    for (ShrineWidgetBaseView* ch in self.childWidgets) {
      if (ch.superview == self.overflowScrollView)
        [self addSubview:ch];
    }
    [self.overflowScrollView removeFromSuperview];
    self.overflowScrollView = nil;
  }

  UIView* host = self.overflowScrollView ?: self;
  for (NSUInteger i = 0; i < self.childWidgets.count; i++) {
    ShrineWidgetBaseView* ch = self.childWidgets[i];
    if (ch.superview != host)
      [host addSubview:ch];
    const shrine::widgets::Rect& f = lr.frames[i];
    CGRect cgFrame = CGRectMake(f.x, f.y, f.width, f.height);
    if (!CGRectEqualToRect(ch.frame, cgFrame)) {
      ch.frame = cgFrame;
    }
    [ch setNeedsLayout];
    [ch layoutIfNeeded];
  }
}

- (void)detachRecursively {
  for (ShrineWidgetBaseView* ch in [self.childWidgets copy]) {
    [ch detachRecursively];
  }
  [self.childWidgets removeAllObjects];
  [super detachRecursively];
}

@end

/* ── Text Leaf View ─────────────────────────────────────────────────────── */

@interface ShrineTextView : ShrineWidgetBaseView
@property (nonatomic, strong) UILabel* label;
@property (nonatomic, assign) uint64_t textRole;
- (void)applyTextProps:(const DecodedTextProps&)props;
@end

@implementation ShrineTextView

- (instancetype)initWithKey:(uint64_t)key
                       kind:(PropsTag)kind
                       sink:(id<ShrineWidgetsActionSink>)sink {
  if ((self = [super initWithKey:key kind:kind sink:sink])) {
    _label = [[UILabel alloc] initWithFrame:CGRectZero];
    _label.adjustsFontForContentSizeCategory = YES;
    _label.lineBreakMode = NSLineBreakByWordWrapping;
    _label.textAlignment = NSTextAlignmentNatural;
    _label.textColor = [UIColor labelColor];
    [self addSubview:_label];
    __weak ShrineTextView* weakSelf = self;
    [self registerForTraitChanges:@[[UITraitPreferredContentSizeCategory class]]
                      withHandler:^(__kindof id<UITraitEnvironment>,
                                    UITraitCollection*) {
                        ShrineTextView* s = weakSelf;
                        if (!s)
                          return;
                        s.label.font = font_for_text_role(s.textRole,
                                                          s.traitCollection);
                        [s.sink requestRootRelayout];
                      }];
  }
  return self;
}

- (void)applyTextProps:(const DecodedTextProps&)props {
  self.textRole = props.role;
  NSString* txt = nsstring_from_std(props.text);
  if (![self.label.text isEqualToString:txt]) {
    self.label.text = txt;
  }
  self.label.font = font_for_text_role(props.role, self.traitCollection);
  self.label.textColor =
      (props.role == 3) ? [UIColor secondaryLabelColor] : [UIColor labelColor];
  self.label.numberOfLines =
      props.lines.has_value() ? static_cast<NSInteger>(*props.lines) : 0;
  [self setNeedsLayout];
}

- (CGSize)shrineMeasureWithWidth:(CGFloat)constrainedWidth
                          height:(CGFloat)constrainedHeight {
  UIFont* desired = font_for_text_role(self.textRole, self.traitCollection);
  if (![self.label.font isEqual:desired]) {
    self.label.font = desired;
  }
  CGFloat padH = _boxSpec.inset.leading + _boxSpec.inset.trailing;
  CGFloat padV = _boxSpec.inset.top + _boxSpec.inset.bottom;
  CGFloat innerW = (constrainedWidth > 0.0)
                       ? std::max(0.0, static_cast<double>(constrainedWidth) - padH)
                       : CGFLOAT_MAX;
  CGSize fit = [self.label sizeThatFits:CGSizeMake(innerW, CGFLOAT_MAX)];
  double w = clamp_axis(std::ceil(fit.width) + padH, _boxSpec.x);
  double h = clamp_axis(std::ceil(fit.height) + padV, _boxSpec.y);
  return CGSizeMake(w, h);
}

- (void)layoutSubviews {
  [super layoutSubviews];
  bool is_rtl = (self.effectiveUserInterfaceLayoutDirection ==
                 UIUserInterfaceLayoutDirectionRightToLeft);
  CGFloat left = is_rtl ? _boxSpec.inset.trailing : _boxSpec.inset.leading;
  CGFloat right = is_rtl ? _boxSpec.inset.leading : _boxSpec.inset.trailing;
  CGRect b = self.bounds;
  self.label.frame = CGRectMake(
      left, _boxSpec.inset.top,
      std::max(0.0, b.size.width - left - right),
      std::max(0.0, b.size.height - _boxSpec.inset.top - _boxSpec.inset.bottom));
}

@end

/* ── Button Leaf View ───────────────────────────────────────────────────── */

@interface ShrineButtonView : ShrineWidgetBaseView {
 @public
  std::optional<uint64_t> _actionToken;
}
@property (nonatomic, strong) UIButton* button;
- (void)applyButtonProps:(const DecodedButtonProps&)props;
@end

@implementation ShrineButtonView

- (instancetype)initWithKey:(uint64_t)key
                       kind:(PropsTag)kind
                       sink:(id<ShrineWidgetsActionSink>)sink {
  if ((self = [super initWithKey:key kind:kind sink:sink])) {
    _button = [UIButton buttonWithType:UIButtonTypeSystem];
    _button.titleLabel.adjustsFontForContentSizeCategory = YES;
    [_button addTarget:self
                action:@selector(handleButtonTap)
      forControlEvents:UIControlEventTouchUpInside];
    [self addSubview:_button];
  }
  return self;
}

- (void)applyButtonProps:(const DecodedButtonProps&)props {
  _actionToken = props.action;
  UIButtonConfiguration* cfg =
      (props.role == 1) ? [UIButtonConfiguration filledButtonConfiguration]
                        : [UIButtonConfiguration tintedButtonConfiguration];
  cfg.title = nsstring_from_std(props.label);
  cfg.cornerStyle = UIButtonConfigurationCornerStyleMedium;
  cfg.contentInsets = NSDirectionalEdgeInsetsMake(8, 12, 8, 12);
  self.button.configuration = cfg;
  self.button.enabled = props.enabled && props.action.has_value();
  self.button.accessibilityLabel = cfg.title;
  [self setNeedsLayout];
}

- (void)handleButtonTap {
  if (_actionToken.has_value()) {
    [self.sink emitActivateAction:*_actionToken includeFields:YES];
  }
}

- (CGSize)shrineMinIntrinsicSize {
  CGSize fit = [self.button sizeThatFits:CGSizeMake(CGFLOAT_MAX, CGFLOAT_MAX)];
  return CGSizeMake(std::max(_boxSpec.x.min.value_or(0.0),
                             static_cast<double>(std::ceil(fit.width))),
                    std::max(_boxSpec.y.min.value_or(36.0),
                             static_cast<double>(std::ceil(fit.height))));
}

- (CGSize)shrineMeasureWithWidth:(CGFloat)constrainedWidth
                          height:(CGFloat)constrainedHeight {
  CGSize fit = [self.button sizeThatFits:CGSizeMake(
                                             constrainedWidth > 0 ? constrainedWidth : CGFLOAT_MAX,
                                             CGFLOAT_MAX)];
  double w = clamp_axis(std::ceil(fit.width), _boxSpec.x);
  double h = clamp_axis(std::max(36.0, std::ceil(fit.height)), _boxSpec.y);
  return CGSizeMake(w, h);
}

- (void)layoutSubviews {
  [super layoutSubviews];
  self.button.frame = self.bounds;
}

@end

/* ── Input View (Single-line UITextField & 1..5 line UITextView) ────────── */

@interface ShrineInputView : ShrineWidgetBaseView <UITextViewDelegate, UITextFieldDelegate> {
 @public
  uint64_t _fieldToken;
  BOOL _multiline;
  std::optional<uint64_t> _submitToken;
  uint64_t _localEditSeq;
  uint64_t _lastClearedThrough;
  BOOL _hasLocalEdits;
  BOOL _suppressNotifications;
}
@property (nonatomic, strong, nullable) UITextView* textView;
@property (nonatomic, strong, nullable) UITextField* textField;
@property (nonatomic, strong) UILabel* placeholderLabel;
- (void)applyInputProps:(const DecodedInputProps&)props;
- (FieldInput)snapshotCommittedField;
- (void)simulateUserTextChange:(NSString*)text;
@end

@implementation ShrineInputView

- (instancetype)initWithKey:(uint64_t)key
                       kind:(PropsTag)kind
                       sink:(id<ShrineWidgetsActionSink>)sink {
  if ((self = [super initWithKey:key kind:kind sink:sink])) {
    _fieldToken = 0;
    _multiline = NO;
    _localEditSeq = 0;
    _lastClearedThrough = 0;
    _hasLocalEdits = NO;
    _suppressNotifications = NO;
    self.layer.cornerRadius = 10.0;
    self.layer.borderWidth = 1.0;
    self.layer.borderColor = [UIColor separatorColor].CGColor;
    self.backgroundColor = [UIColor secondarySystemBackgroundColor];

    _placeholderLabel = [[UILabel alloc] initWithFrame:CGRectZero];
    _placeholderLabel.textColor = [UIColor placeholderTextColor];
    _placeholderLabel.adjustsFontForContentSizeCategory = YES;
    _placeholderLabel.userInteractionEnabled = NO;
    [self addSubview:_placeholderLabel];
  }
  return self;
}

- (void)ensureControlForMultiline:(BOOL)multiline {
  if (multiline) {
    if (self.textField) {
      [self.textField removeFromSuperview];
      self.textField = nil;
    }
    if (!self.textView) {
      UITextView* tv = [[UITextView alloc] initWithFrame:CGRectZero];
      tv.delegate = self;
      tv.backgroundColor = [UIColor clearColor];
      tv.font = [UIFont preferredFontForTextStyle:UIFontTextStyleBody
                    compatibleWithTraitCollection:self.traitCollection];
      tv.adjustsFontForContentSizeCategory = YES;
      tv.textContainerInset = UIEdgeInsetsMake(8, 8, 8, 8);
      tv.textContainer.lineFragmentPadding = 2.0;
      tv.scrollEnabled = NO;
      [self addSubview:tv];
      [self bringSubviewToFront:self.placeholderLabel];
      self.textView = tv;
    }
  } else {
    if (self.textView) {
      [self.textView removeFromSuperview];
      self.textView = nil;
    }
    if (!self.textField) {
      UITextField* tf = [[UITextField alloc] initWithFrame:CGRectZero];
      tf.delegate = self;
      tf.font = [UIFont preferredFontForTextStyle:UIFontTextStyleBody
                    compatibleWithTraitCollection:self.traitCollection];
      tf.adjustsFontForContentSizeCategory = YES;
      tf.borderStyle = UITextBorderStyleNone;
      [tf addTarget:self
             action:@selector(handleTextFieldChanged:)
   forControlEvents:UIControlEventEditingChanged];
      [self addSubview:tf];
      self.textField = tf;
    }
  }
}

- (NSString*)currentNativeText {
  if (self.textView)
    return self.textView.text ?: @"";
  if (self.textField)
    return self.textField.text ?: @"";
  return @"";
}

- (BOOL)hasMarkedText {
  if (self.textView)
    return self.textView.markedTextRange != nil;
  if (self.textField)
    return self.textField.markedTextRange != nil;
  return NO;
}

- (void)setNativeTextProgrammatically:(NSString*)text {
  if ([[self currentNativeText] isEqualToString:text])
    return;
  _suppressNotifications = YES;
  if (self.textView) {
    self.textView.text = text;
  } else if (self.textField) {
    self.textField.text = text;
  }
  _suppressNotifications = NO;
  self.placeholderLabel.hidden = (text.length > 0) || !self.textView;
  [self.sink requestRootRelayout];
}

- (void)applyInputProps:(const DecodedInputProps&)props {
  if (_fieldToken != props.field) {
    if (_fieldToken != 0) {
      [self.sink unregisterInputView:self forField:_fieldToken];
    }
    _fieldToken = props.field;
    _localEditSeq = props.ack;
    _lastClearedThrough = props.cleared_through.value_or(0);
    _hasLocalEdits = NO;
    [self.sink registerInputView:self forField:_fieldToken];
  }

  _multiline = props.multiline ? YES : NO;
  _submitToken = props.submit;
  [self ensureControlForMultiline:_multiline];

  NSString* labelStr = nsstring_from_std(props.label);
  self.placeholderLabel.text = labelStr;
  self.placeholderLabel.font =
      [UIFont preferredFontForTextStyle:UIFontTextStyleBody
          compatibleWithTraitCollection:self.traitCollection];
  if (self.textField) {
    self.textField.placeholder = labelStr;
    self.textField.accessibilityLabel = labelStr;
    self.placeholderLabel.hidden = YES;
  }
  if (self.textView) {
    self.textView.accessibilityLabel = labelStr;
    self.textView.returnKeyType =
        props.submit.has_value() ? UIReturnKeySend : UIReturnKeyDefault;
  }

  // §5 & §6: Never overwrite active IME marked text.
  if ([self hasMarkedText])
    return;

  NSString* incomingText = nsstring_from_std(props.value);

  // §6 Worked Example: Monotone clearedThrough watermark!
  // Only advance when incoming watermark strictly exceeds our last honoured
  // watermark, and only clear if no newer local edit has occurred since.
  if (props.cleared_through.has_value() &&
      *props.cleared_through > _lastClearedThrough) {
    _lastClearedThrough = *props.cleared_through;
    if (*props.cleared_through >= _localEditSeq) {
      [self setNativeTextProgrammatically:incomingText];
      _hasLocalEdits = NO;
      return;
    }
    // Newer local edit > clearedThrough: preserve local draft!
    return;
  }

  // Clean cold mount: adopt incoming text directly.
  if (!_hasLocalEdits) {
    [self setNativeTextProgrammatically:incomingText];
    _localEditSeq = std::max(_localEditSeq, props.ack);
    return;
  }

  // Acknowledged echo or older ack: identical echo never reassigns text
  // (preserving caret & selection); older ack never clobbers newer local text.
  if (props.ack >= _localEditSeq &&
      ![incomingText isEqualToString:[self currentNativeText]]) {
    [self setNativeTextProgrammatically:incomingText];
  }
}

- (void)commitLocalTextChange {
  if (_suppressNotifications || [self hasMarkedText])
    return;
  NSString* cur = [self currentNativeText];
  self.placeholderLabel.hidden = (cur.length > 0) || !self.textView;
  std::string utf8 = stdstring_from_ns(cur);
  std::string err;
  if (!validate_ingress_text(utf8, kMaxFieldBytes, err)) {
    [self.sink showTransientDiagnostic:nsstring_from_std(err)];
    return;
  }
  _hasLocalEdits = YES;
  _localEditSeq += 1;
  [self.sink emitEditForField:_fieldToken editSeq:_localEditSeq text:utf8];
  [self.sink requestRootRelayout];
}

- (void)simulateUserTextChange:(NSString*)text {
  _suppressNotifications = YES;
  if (self.textView)
    self.textView.text = text;
  else if (self.textField)
    self.textField.text = text;
  _suppressNotifications = NO;
  [self commitLocalTextChange];
}

- (FieldInput)snapshotCommittedField {
  FieldInput fv{};
  fv.field = _fieldToken;
  fv.edit_seq = _localEditSeq;
  fv.text = stdstring_from_ns([self currentNativeText]);
  return fv;
}

- (void)textViewDidChange:(UITextView*)textView {
  (void)textView;
  [self commitLocalTextChange];
}

- (BOOL)textView:(UITextView*)textView
    shouldChangeTextInRange:(NSRange)range
            replacementText:(NSString*)text {
  // §5: When configured for submit and no marked text is active, Return
  // activates the submit action token!
  if (_submitToken.has_value() && textView.markedTextRange == nil &&
      [text isEqualToString:@"\n"]) {
    [self.sink emitActivateAction:*_submitToken includeFields:YES];
    return NO;
  }
  return YES;
}

- (void)handleTextFieldChanged:(UITextField*)tf {
  (void)tf;
  [self commitLocalTextChange];
}

- (BOOL)textFieldShouldReturn:(UITextField*)textField {
  if (_submitToken.has_value() && textField.markedTextRange == nil) {
    [self.sink emitActivateAction:*_submitToken includeFields:YES];
    return NO;
  }
  return YES;
}

- (CGSize)shrineMeasureWithWidth:(CGFloat)constrainedWidth
                          height:(CGFloat)constrainedHeight {
  CGFloat w = (constrainedWidth > 0.0) ? constrainedWidth : 240.0;
  if (_multiline && self.textView) {
    UIFont* f = self.textView.font ?:
        [UIFont preferredFontForTextStyle:UIFontTextStyleBody
            compatibleWithTraitCollection:self.traitCollection];
    CGFloat lineH = std::ceil(f.lineHeight);
    CGFloat vInset = self.textView.textContainerInset.top +
                     self.textView.textContainerInset.bottom;
    CGFloat minH = lineH + vInset;
    CGFloat maxH = (lineH * 5.0) + vInset;  // §7: 1 to 5 native lines, then scroll!
    CGSize fit = [self.textView sizeThatFits:CGSizeMake(w, CGFLOAT_MAX)];
    CGFloat h = std::min(maxH, std::max(minH, std::ceil(fit.height)));
    self.textView.scrollEnabled = (fit.height > maxH + 1.0);
    return CGSizeMake(clamp_axis(w, _boxSpec.x), clamp_axis(h, _boxSpec.y));
  }
  CGSize fit = self.textField
                   ? [self.textField sizeThatFits:CGSizeMake(w, CGFLOAT_MAX)]
                   : CGSizeMake(w, 36.0);
  double h = clamp_axis(std::max(36.0, std::ceil(fit.height) + 12.0), _boxSpec.y);
  return CGSizeMake(clamp_axis(w, _boxSpec.x), h);
}

- (void)layoutSubviews {
  [super layoutSubviews];
  CGRect b = self.bounds;
  if (self.textView) {
    self.textView.frame = b;
    self.placeholderLabel.frame = CGRectMake(
        12, 8, std::max(0.0, b.size.width - 24),
        std::min(24.0, std::max(0.0, b.size.height - 16)));
    self.placeholderLabel.hidden = (self.textView.text.length > 0);
  } else if (self.textField) {
    self.textField.frame = CGRectInset(b, 10, 4);
    self.placeholderLabel.hidden = YES;
  }
}

- (void)detachRecursively {
  if (_fieldToken != 0) {
    [self.sink unregisterInputView:self forField:_fieldToken];
    _fieldToken = 0;
  }
  [super detachRecursively];
}

@end

/* ── Virtualised Collection List View (UICollectionView + Diffable) ─────── */

@interface ShrineListCell : UICollectionViewCell
@property (nonatomic, strong, nullable) ShrineWidgetBaseView* mountedContent;
@property (nonatomic, assign) pl_val mountedNodeVal;
@end

@implementation ShrineListCell

- (void)prepareForReuse {
  [super prepareForReuse];
  if (self.mountedContent) {
    [self.mountedContent detachRecursively];
    self.mountedContent = nil;
  }
  self.mountedNodeVal = 0;
}

- (UICollectionViewLayoutAttributes*)preferredLayoutAttributesFittingAttributes:
    (UICollectionViewLayoutAttributes*)layoutAttributes {
  UICollectionViewLayoutAttributes* attrs = [layoutAttributes copy];
  if (self.mountedContent) {
    CGFloat w = attrs.size.width;
    CGSize sz = [self.mountedContent shrineMeasureWithWidth:w height:-1.0];
    attrs.size = CGSizeMake(w, std::max(24.0, sz.height));
  }
  return attrs;
}

- (void)layoutSubviews {
  [super layoutSubviews];
  if (self.mountedContent) {
    self.mountedContent.frame = self.contentView.bounds;
  }
}

@end

@interface ShrineListView : ShrineWidgetBaseView <UICollectionViewDelegate> {
 @public
  PresentationOwner* _retainedOwner;
  pl_val _childrenRow;
  DecodedListProps _props;
  std::vector<uint64_t> _orderedKeys;
  std::unordered_map<uint64_t, size_t> _keyToIndex;
  std::unordered_map<uint64_t, pl_val> _keyToNodeVal;
  uint64_t _lastHonouredFocusSeq;
  BOOL _hasMountedOnce;
}
@property (nonatomic, strong) UICollectionView* collectionView;
@property (nonatomic, strong)
    UICollectionViewDiffableDataSource<NSNumber*, NSNumber*>* dataSource;
@property (nonatomic, strong) UIButton* loadBeforeBtn;
@property (nonatomic, strong) UIButton* loadAfterBtn;

- (void)applyListOwner:(PresentationOwner*)owner
                 props:(const DecodedListProps&)props
           childrenRow:(pl_val)childrenRow;
@end

@implementation ShrineListView

- (instancetype)initWithKey:(uint64_t)key
                       kind:(PropsTag)kind
                       sink:(id<ShrineWidgetsActionSink>)sink {
  if ((self = [super initWithKey:key kind:kind sink:sink])) {
    _retainedOwner = nullptr;
    _childrenRow = 0;
    _lastHonouredFocusSeq = 0;
    _hasMountedOnce = NO;

    NSCollectionLayoutSize* itemSize = [NSCollectionLayoutSize
        sizeWithWidthDimension:[NSCollectionLayoutDimension fractionalWidthDimension:1.0]
               heightDimension:[NSCollectionLayoutDimension estimatedDimension:44.0]];
    NSCollectionLayoutItem* item = [NSCollectionLayoutItem itemWithLayoutSize:itemSize];
    NSCollectionLayoutGroup* group =
        [NSCollectionLayoutGroup verticalGroupWithLayoutSize:itemSize subitems:@[item]];
    NSCollectionLayoutSection* section =
        [NSCollectionLayoutSection sectionWithGroup:group];
    UICollectionViewCompositionalLayout* layout =
        [[UICollectionViewCompositionalLayout alloc] initWithSection:section];

    _collectionView = [[UICollectionView alloc] initWithFrame:CGRectZero
                                         collectionViewLayout:layout];
    _collectionView.backgroundColor = [UIColor clearColor];
    _collectionView.alwaysBounceVertical = YES;
    _collectionView.keyboardDismissMode = UIScrollViewKeyboardDismissModeInteractive;
    _collectionView.delegate = self;
    [_collectionView registerClass:[ShrineListCell class]
        forCellWithReuseIdentifier:@"ShrineListCell"];
    [self addSubview:_collectionView];

    __weak ShrineListView* weakSelf = self;
    _dataSource = [[UICollectionViewDiffableDataSource alloc]
        initWithCollectionView:_collectionView
                  cellProvider:^UICollectionViewCell*(UICollectionView* cv,
                                                      NSIndexPath* ip,
                                                      NSNumber* itemKeyObj) {
                    ShrineListCell* cell =
                        [cv dequeueReusableCellWithReuseIdentifier:@"ShrineListCell"
                                                      forIndexPath:ip];
                    [weakSelf configureCell:cell forKey:itemKeyObj.unsignedLongLongValue];
                    return cell;
                  }];

    _loadBeforeBtn = [UIButton buttonWithType:UIButtonTypeSystem];
    [_loadBeforeBtn setTitle:@"Load earlier" forState:UIControlStateNormal];
    _loadBeforeBtn.hidden = YES;
    [_loadBeforeBtn addTarget:self
                       action:@selector(handleLoadBefore)
             forControlEvents:UIControlEventTouchUpInside];
    [self addSubview:_loadBeforeBtn];

    _loadAfterBtn = [UIButton buttonWithType:UIButtonTypeSystem];
    [_loadAfterBtn setTitle:@"Load more" forState:UIControlStateNormal];
    _loadAfterBtn.hidden = YES;
    [_loadAfterBtn addTarget:self
                      action:@selector(handleLoadAfter)
            forControlEvents:UIControlEventTouchUpInside];
    [self addSubview:_loadAfterBtn];
  }
  return self;
}

- (void)dealloc {
  if (_retainedOwner) {
    _retainedOwner->release();
    _retainedOwner = nullptr;
  }
}

- (void)configureCell:(ShrineListCell*)cell forKey:(uint64_t)itemKey {
  PresentationOwner* owner = _retainedOwner;
  if (!owner)
    return;
  auto it = _keyToNodeVal.find(itemKey);
  if (it == _keyToNodeVal.end())
    return;
  pl_val memberVal = it->second;
  if (cell.mountedContent && cell.mountedNodeVal == memberVal) {
    return;
  }
  ShrineWidgetsMetrics* m = [self.sink mutableMetrics];
  if (m) {
    m->cell_rebinds += 1;
    uint64_t vis = static_cast<uint64_t>(self.collectionView.visibleCells.count + 1);
    if (vis > m->peak_mounted_cells)
      m->peak_mounted_cells = vis;
  }

  ShrineWidgetBaseView* prev = cell.mountedContent;
  pl_val prevVal = cell.mountedNodeVal;
  ShrineWidgetBaseView* mounted =
      [self.sink reconcileOldView:prev
                         oldOwner:owner
                          oldNode:prevVal
                         newOwner:owner
                          newNode:memberVal];
  if (mounted != prev) {
    if (prev)
      [prev detachRecursively];
    cell.mountedContent = mounted;
    if (mounted)
      [cell.contentView addSubview:mounted];
  }
  cell.mountedNodeVal = memberVal;
  if (mounted) {
    mounted.frame = cell.contentView.bounds;
  }
}

- (std::vector<uint64_t>)currentVisibleKeys {
  std::vector<uint64_t> out;
  for (NSIndexPath* ip in self.collectionView.indexPathsForVisibleItems) {
    NSNumber* k = [self.dataSource itemIdentifierForIndexPath:ip];
    if (k)
      out.push_back(k.unsignedLongLongValue);
  }
  return out;
}

- (void)handleLoadBefore {
  if (_props.before.has_value()) {
    [self.sink emitDemandForList:_props.list_id
                      generation:_props.generation
                            edge:0
                          cursor:*_props.before
                     visibleKeys:[self currentVisibleKeys]];
  }
}

- (void)handleLoadAfter {
  if (_props.after.has_value()) {
    [self.sink emitDemandForList:_props.list_id
                      generation:_props.generation
                            edge:1
                          cursor:*_props.after
                     visibleKeys:[self currentVisibleKeys]];
  }
}

- (BOOL)isPinnedNearBottom {
  CGFloat maxOffset = std::max(
      0.0, self.collectionView.contentSize.height -
               self.collectionView.bounds.size.height);
  return (maxOffset - self.collectionView.contentOffset.y) <= 24.0;
}

- (void)applyListOwner:(PresentationOwner*)owner
                 props:(const DecodedListProps&)props
           childrenRow:(pl_val)childrenRow {
  BOOL wasPinnedEnd = !_hasMountedOnce ? (props.anchor == 1) : [self isPinnedNearBottom];
  bool childrenIdentical =
      (_retainedOwner != nullptr && _childrenRow == childrenRow);

  // Extract ordered keys & member pl_vals under a short StoreScope.
  std::vector<uint64_t> newKeys;
  std::unordered_map<uint64_t, size_t> newKeyToIndex;
  std::unordered_map<uint64_t, pl_val> newKeyToNodeVal;
  std::vector<uint64_t> changedKeys;

  {
    StoreScope scope([self.sink widgetsStore]);
    if (!pl_is_nat63(childrenRow)) {
      pl_cell* cp = pl_as(PL_TAG_APP, childrenRow);
      if (cp) {
        uint32_t n = pl_app_n(cp);
        const pl_val* elems = pl_app_args(cp);
        newKeys.reserve(n);
        for (uint32_t i = 0; i < n; i++) {
          NodeSummary ns{};
          if (read_node_summary(elems[i], ns)) {
            newKeyToIndex[ns.key] = i;
            newKeyToNodeVal[ns.key] = elems[i];
            newKeys.push_back(ns.key);
            auto oldIt = _keyToNodeVal.find(ns.key);
            if (oldIt != _keyToNodeVal.end() && oldIt->second != elems[i]) {
              changedKeys.push_back(ns.key);
            }
          }
        }
      }
    }
  }

  // Swap retained owner AFTER extracting values, keeping old alive until cells rebind.
  PresentationOwner* oldOwner = _retainedOwner;
  owner->retain();
  _retainedOwner = owner;
  _childrenRow = childrenRow;
  _props = props;
  _orderedKeys = std::move(newKeys);
  _keyToIndex = std::move(newKeyToIndex);
  _keyToNodeVal = std::move(newKeyToNodeVal);

  self.loadBeforeBtn.hidden = !props.before.has_value();
  self.loadAfterBtn.hidden = !props.after.has_value();

  if (!childrenIdentical) {
    NSDiffableDataSourceSnapshot<NSNumber*, NSNumber*>* snap =
        [[NSDiffableDataSourceSnapshot alloc] init];
    [snap appendSectionsWithIdentifiers:@[@0]];
    NSMutableArray<NSNumber*>* ids =
        [NSMutableArray arrayWithCapacity:_orderedKeys.size()];
    for (uint64_t k : _orderedKeys) {
      [ids addObject:@(k)];
    }
    [snap appendItemsWithIdentifiers:ids intoSectionWithIdentifier:@0];
    if (!changedKeys.empty()) {
      NSMutableArray<NSNumber*>* reconf =
          [NSMutableArray arrayWithCapacity:changedKeys.size()];
      for (uint64_t k : changedKeys) {
        [reconf addObject:@(k)];
      }
      [snap reconfigureItemsWithIdentifiers:reconf];
    }
    [self.dataSource applySnapshot:snap animatingDifferences:NO];
  }

  // §7: Honour focus = [seq, key] ONCE when seq > lastHonouredFocusSeq.
  if (props.focus.has_value() && props.focus->first > _lastHonouredFocusSeq) {
    auto it = _keyToIndex.find(props.focus->second);
    if (it != _keyToIndex.end()) {
      _lastHonouredFocusSeq = props.focus->first;
      NSIndexPath* ip =
          [NSIndexPath indexPathForItem:static_cast<NSInteger>(it->second)
                              inSection:0];
      [self.collectionView scrollToItemAtIndexPath:ip
                                  atScrollPosition:UICollectionViewScrollPositionBottom
                                          animated:_hasMountedOnce];
    }
  } else if (wasPinnedEnd && !_orderedKeys.empty() && !childrenIdentical) {
    NSIndexPath* lastIp =
        [NSIndexPath indexPathForItem:static_cast<NSInteger>(_orderedKeys.size() - 1)
                            inSection:0];
    [self.collectionView scrollToItemAtIndexPath:lastIp
                                atScrollPosition:UICollectionViewScrollPositionBottom
                                        animated:NO];
  }

  _hasMountedOnce = YES;
  if (oldOwner)
    oldOwner->release();
  [self setNeedsLayout];
}

- (void)layoutSubviews {
  [super layoutSubviews];
  CGRect b = self.bounds;
  CGFloat topH = self.loadBeforeBtn.hidden ? 0.0 : 32.0;
  CGFloat botH = self.loadAfterBtn.hidden ? 0.0 : 32.0;
  if (!self.loadBeforeBtn.hidden) {
    self.loadBeforeBtn.frame = CGRectMake(0, 0, b.size.width, topH);
  }
  if (!self.loadAfterBtn.hidden) {
    self.loadAfterBtn.frame =
        CGRectMake(0, std::max(0.0, b.size.height - botH), b.size.width, botH);
  }
  self.collectionView.frame = CGRectMake(
      0, topH, b.size.width, std::max(0.0, b.size.height - topH - botH));
}

- (void)detachRecursively {
  if (_retainedOwner) {
    _retainedOwner->release();
    _retainedOwner = nullptr;
  }
  _orderedKeys.clear();
  _keyToIndex.clear();
  _keyToNodeVal.clear();
  [super detachRecursively];
}

@end

/* ── Scroll, Switcher, Adaptive, Navigation, Diagnostic Views ───────────── */

@interface ShrineScrollView : ShrineWidgetBaseView
@property (nonatomic, strong) UIScrollView* scrollView;
@property (nonatomic, strong, nullable) ShrineWidgetBaseView* contentWidget;
- (void)setContentWidget:(nullable ShrineWidgetBaseView*)widget;
@end

@implementation ShrineScrollView

- (instancetype)initWithKey:(uint64_t)key
                       kind:(PropsTag)kind
                       sink:(id<ShrineWidgetsActionSink>)sink {
  if ((self = [super initWithKey:key kind:kind sink:sink])) {
    _scrollView = [[UIScrollView alloc] initWithFrame:CGRectZero];
    _scrollView.alwaysBounceVertical = YES;
    [self addSubview:_scrollView];
  }
  return self;
}

- (void)setContentWidget:(nullable ShrineWidgetBaseView*)widget {
  if (_contentWidget == widget)
    return;
  if (_contentWidget)
    [_contentWidget detachRecursively];
  _contentWidget = widget;
  if (widget)
    [self.scrollView addSubview:widget];
  [self setNeedsLayout];
}

- (void)layoutSubviews {
  [super layoutSubviews];
  CGRect b = self.bounds;
  self.scrollView.frame = b;
  if (self.contentWidget) {
    CGSize sz = [self.contentWidget shrineMeasureWithWidth:b.size.width height:-1.0];
    self.contentWidget.frame = CGRectMake(0, 0, b.size.width, sz.height);
    self.scrollView.contentSize = CGSizeMake(b.size.width, sz.height);
  }
}

- (void)detachRecursively {
  if (self.contentWidget) {
    [self.contentWidget detachRecursively];
    self.contentWidget = nil;
  }
  [super detachRecursively];
}

@end

@interface ShrineSwitcherView : ShrineWidgetBaseView {
 @public
  std::vector<DecodedSwitcherOption> _options;
}
@property (nonatomic, strong, nullable) UISegmentedControl* segmented;
@property (nonatomic, strong, nullable) UIButton* menuButton;
- (void)applySwitcherProps:(const DecodedSwitcherProps&)props;
@end

@implementation ShrineSwitcherView

- (void)applySwitcherProps:(const DecodedSwitcherProps&)props {
  _options = props.options;
  if (_options.size() <= 4 && !_options.empty()) {
    if (self.menuButton) {
      [self.menuButton removeFromSuperview];
      self.menuButton = nil;
    }
    if (!self.segmented) {
      UISegmentedControl* seg = [[UISegmentedControl alloc] init];
      [seg addTarget:self
              action:@selector(handleSegmentChanged:)
    forControlEvents:UIControlEventValueChanged];
      [self addSubview:seg];
      self.segmented = seg;
    }
    [self.segmented removeAllSegments];
    NSInteger selIdx = UISegmentedControlNoSegment;
    for (size_t i = 0; i < _options.size(); i++) {
      [self.segmented insertSegmentWithTitle:nsstring_from_std(_options[i].label)
                                     atIndex:i
                                    animated:NO];
      if (_options[i].key == props.selected_key)
        selIdx = static_cast<NSInteger>(i);
    }
    self.segmented.selectedSegmentIndex = selIdx;
  } else {
    if (self.segmented) {
      [self.segmented removeFromSuperview];
      self.segmented = nil;
    }
    if (!self.menuButton) {
      UIButton* btn = [UIButton buttonWithType:UIButtonTypeSystem];
      btn.showsMenuAsPrimaryAction = YES;
      [self addSubview:btn];
      self.menuButton = btn;
    }
    NSString* selectedTitle = @"Select";
    NSMutableArray<UIAction*>* actions = [NSMutableArray array];
    __weak ShrineSwitcherView* weakSelf = self;
    for (const auto& opt : _options) {
      NSString* title = nsstring_from_std(opt.label);
      uint64_t actTok = opt.action;
      if (opt.key == props.selected_key)
        selectedTitle = title;
      UIAction* a = [UIAction actionWithTitle:title
                                        image:nil
                                   identifier:nil
                                      handler:^(__kindof UIAction* _Nonnull) {
                                        [weakSelf.sink emitActivateAction:actTok
                                                            includeFields:NO];
                                      }];
      a.state = (opt.key == props.selected_key) ? UIMenuElementStateOn
                                                : UIMenuElementStateOff;
      [actions addObject:a];
    }
    UIButtonConfiguration* cfg = [UIButtonConfiguration tintedButtonConfiguration];
    cfg.title = selectedTitle;
    self.menuButton.configuration = cfg;
    self.menuButton.menu = [UIMenu menuWithChildren:actions];
  }
  [self setNeedsLayout];
}

- (void)handleSegmentChanged:(UISegmentedControl*)seg {
  NSInteger idx = seg.selectedSegmentIndex;
  if (idx >= 0 && static_cast<size_t>(idx) < _options.size()) {
    [self.sink emitActivateAction:_options[static_cast<size_t>(idx)].action
                    includeFields:NO];
  }
}

- (CGSize)shrineMeasureWithWidth:(CGFloat)constrainedWidth
                          height:(CGFloat)constrainedHeight {
  CGFloat padH = _boxSpec.inset.leading + _boxSpec.inset.trailing;
  CGFloat padV = _boxSpec.inset.top + _boxSpec.inset.bottom;
  UIView* ctrl = self.segmented ?: self.menuButton;
  CGSize fit = ctrl ? [ctrl sizeThatFits:CGSizeMake(constrainedWidth > 0 ? constrainedWidth : CGFLOAT_MAX, CGFLOAT_MAX)]
                    : CGSizeMake(0, 32);
  double w = clamp_axis(
      constrainedWidth > 0 ? constrainedWidth : (fit.width + padH), _boxSpec.x);
  double h = clamp_axis(std::max(34.0, std::ceil(fit.height)) + padV, _boxSpec.y);
  return CGSizeMake(w, h);
}

- (void)layoutSubviews {
  [super layoutSubviews];
  CGRect b = self.bounds;
  UIView* ctrl = self.segmented ?: self.menuButton;
  if (ctrl) {
    bool is_rtl = (self.effectiveUserInterfaceLayoutDirection ==
                   UIUserInterfaceLayoutDirectionRightToLeft);
    CGFloat left = is_rtl ? _boxSpec.inset.trailing : _boxSpec.inset.leading;
    CGFloat right = is_rtl ? _boxSpec.inset.leading : _boxSpec.inset.trailing;
    ctrl.frame = CGRectMake(
        left, _boxSpec.inset.top,
        std::max(0.0, b.size.width - left - right),
        std::max(0.0, b.size.height - _boxSpec.inset.top - _boxSpec.inset.bottom));
  }
}

@end

@interface ShrineAdaptiveView : ShrineWidgetBaseView {
 @public
  double _breakpoint;
  PresentationOwner* _retainedOwner;
  pl_val _compactNode;
  pl_val _wideNode;
  int _activeBranch;  // -1 none, 0 compact, 1 wide
}
@property (nonatomic, strong, nullable) ShrineWidgetBaseView* activeWidget;
- (void)applyAdaptiveOwner:(PresentationOwner*)owner
                breakpoint:(double)breakpoint
               compactNode:(pl_val)compactNode
                  wideNode:(pl_val)wideNode;
@end

@implementation ShrineAdaptiveView

- (instancetype)initWithKey:(uint64_t)key
                       kind:(PropsTag)kind
                       sink:(id<ShrineWidgetsActionSink>)sink {
  if ((self = [super initWithKey:key kind:kind sink:sink])) {
    _breakpoint = 600.0;
    _retainedOwner = nullptr;
    _compactNode = 0;
    _wideNode = 0;
    _activeBranch = -1;
  }
  return self;
}

- (void)dealloc {
  if (_retainedOwner) {
    _retainedOwner->release();
    _retainedOwner = nullptr;
  }
}

- (void)mountBranchForWidth:(CGFloat)width {
  if (!_retainedOwner)
    return;
  int want = (width >= _breakpoint) ? 1 : 0;
  pl_val targetNode = (want == 1) ? _wideNode : _compactNode;
  if (want == _activeBranch && self.activeWidget &&
      self.activeWidget->_lastNodeVal == targetNode) {
    return;
  }
  ShrineWidgetBaseView* oldView = (want == _activeBranch) ? self.activeWidget : nil;
  if (want != _activeBranch && self.activeWidget) {
    [self.activeWidget detachRecursively];
    self.activeWidget = nil;
  }
  pl_val oldNode = oldView ? oldView->_lastNodeVal : 0;
  ShrineWidgetBaseView* mounted =
      [self.sink reconcileOldView:oldView
                         oldOwner:_retainedOwner
                          oldNode:oldNode
                         newOwner:_retainedOwner
                          newNode:targetNode];
  if (mounted != self.activeWidget) {
    if (self.activeWidget)
      [self.activeWidget detachRecursively];
    self.activeWidget = mounted;
    if (mounted)
      [self addSubview:mounted];
  }
  _activeBranch = want;
}

- (void)applyAdaptiveOwner:(PresentationOwner*)owner
                breakpoint:(double)breakpoint
               compactNode:(pl_val)compactNode
                  wideNode:(pl_val)wideNode {
  PresentationOwner* oldOwner = _retainedOwner;
  owner->retain();
  _retainedOwner = owner;
  _breakpoint = breakpoint;
  _compactNode = compactNode;
  _wideNode = wideNode;
  if (self.bounds.size.width > 0) {
    [self mountBranchForWidth:self.bounds.size.width];
  }
  if (oldOwner)
    oldOwner->release();
  [self setNeedsLayout];
}

- (void)layoutSubviews {
  [super layoutSubviews];
  [self mountBranchForWidth:self.bounds.size.width];
  if (self.activeWidget) {
    self.activeWidget.frame = self.bounds;
  }
}

- (void)detachRecursively {
  if (self.activeWidget) {
    [self.activeWidget detachRecursively];
    self.activeWidget = nil;
  }
  if (_retainedOwner) {
    _retainedOwner->release();
    _retainedOwner = nullptr;
  }
  _activeBranch = -1;
  [super detachRecursively];
}

@end

@interface ShrineNavScreenVC : UIViewController
@property (nonatomic, assign) uint64_t screenKey;
@property (nonatomic, strong, nullable) ShrineWidgetBaseView* widgetView;
@end

@implementation ShrineNavScreenVC
- (void)viewDidLayoutSubviews {
  [super viewDidLayoutSubviews];
  if (self.widgetView) {
    CGRect safe = UIEdgeInsetsInsetRect(self.view.bounds, self.view.safeAreaInsets);
    self.widgetView.frame = safe;
  }
}
@end

@interface ShrineNavigationView : ShrineWidgetBaseView <UINavigationControllerDelegate> {
 @public
  std::optional<uint64_t> _backToken;
  BOOL _programmaticUpdate;
  NSUInteger _expectedDepth;
}
@property (nonatomic, strong) UINavigationController* navController;
- (void)applyNavigationProps:(const DecodedNavigationProps&)props
                     screens:(NSArray<ShrineWidgetBaseView*>*)screens;
@end

@implementation ShrineNavigationView

- (instancetype)initWithKey:(uint64_t)key
                       kind:(PropsTag)kind
                       sink:(id<ShrineWidgetsActionSink>)sink {
  if ((self = [super initWithKey:key kind:kind sink:sink])) {
    _navController = [[UINavigationController alloc] init];
    _navController.delegate = self;
    _programmaticUpdate = NO;
    _expectedDepth = 0;
    [self addSubview:_navController.view];
  }
  return self;
}

- (void)applyNavigationProps:(const DecodedNavigationProps&)props
                     screens:(NSArray<ShrineWidgetBaseView*>*)screens {
  _backToken = props.back;
  NSMutableDictionary<NSNumber*, ShrineNavScreenVC*>* existingByKey =
      [NSMutableDictionary dictionary];
  for (UIViewController* vc in self.navController.viewControllers) {
    if ([vc isKindOfClass:[ShrineNavScreenVC class]]) {
      ShrineNavScreenVC* svc = (ShrineNavScreenVC*)vc;
      existingByKey[@(svc.screenKey)] = svc;
    }
  }
  NSMutableArray<UIViewController*>* stack =
      [NSMutableArray arrayWithCapacity:screens.count];
  NSString* title = nsstring_from_std(props.title);
  for (ShrineWidgetBaseView* w in screens) {
    ShrineNavScreenVC* vc = existingByKey[@(w->_nodeKey)];
    if (!vc) {
      vc = [[ShrineNavScreenVC alloc] init];
      vc.screenKey = w->_nodeKey;
      vc.view.backgroundColor = [UIColor systemBackgroundColor];
    }
    if (vc.widgetView != w) {
      [vc.widgetView removeFromSuperview];
      vc.widgetView = w;
      [vc.view addSubview:w];
    }
    vc.navigationItem.title = title;
    [stack addObject:vc];
  }
  _programmaticUpdate = YES;
  _expectedDepth = stack.count;
  [self.navController setViewControllers:stack animated:NO];
  _programmaticUpdate = NO;
}

- (void)navigationController:(UINavigationController*)navigationController
       didShowViewController:(UIViewController*)viewController
                    animated:(BOOL)animated {
  (void)viewController;
  (void)animated;
  if (_programmaticUpdate)
    return;
  NSUInteger newDepth = navigationController.viewControllers.count;
  if (newDepth < _expectedDepth) {
    _expectedDepth = newDepth;
    if (_backToken.has_value()) {
      uint64_t tok = *_backToken;
      _backToken.reset();  // emit once per user pop (§3)
      [self.sink emitBackAction:tok];
    }
  }
}

- (void)layoutSubviews {
  [super layoutSubviews];
  self.navController.view.frame = self.bounds;
}

- (void)detachRecursively {
  for (UIViewController* vc in self.navController.viewControllers) {
    if ([vc isKindOfClass:[ShrineNavScreenVC class]]) {
      [((ShrineNavScreenVC*)vc).widgetView detachRecursively];
    }
  }
  [super detachRecursively];
}

@end

@interface ShrineDiagnosticView : ShrineWidgetBaseView
@property (nonatomic, strong) UILabel* messageLabel;
- (void)applyMessage:(const std::string&)msg;
@end

@implementation ShrineDiagnosticView

- (instancetype)initWithKey:(uint64_t)key
                       kind:(PropsTag)kind
                       sink:(id<ShrineWidgetsActionSink>)sink {
  if ((self = [super initWithKey:key kind:kind sink:sink])) {
    self.backgroundColor = [UIColor secondarySystemBackgroundColor];
    self.layer.cornerRadius = 10.0;
    self.layer.borderWidth = 1.0;
    self.layer.borderColor = [UIColor systemOrangeColor].CGColor;
    _messageLabel = [[UILabel alloc] initWithFrame:CGRectZero];
    _messageLabel.numberOfLines = 0;
    _messageLabel.adjustsFontForContentSizeCategory = YES;
    _messageLabel.font =
        [UIFont preferredFontForTextStyle:UIFontTextStyleCallout
            compatibleWithTraitCollection:self.traitCollection];
    _messageLabel.textColor = [UIColor labelColor];
    [self addSubview:_messageLabel];
  }
  return self;
}

- (void)applyMessage:(const std::string&)msg {
  self.messageLabel.text = nsstring_from_std(msg);
  self.accessibilityLabel = self.messageLabel.text;
  [self setNeedsLayout];
}

- (CGSize)shrineMeasureWithWidth:(CGFloat)constrainedWidth
                          height:(CGFloat)constrainedHeight {
  CGFloat w = (constrainedWidth > 0) ? constrainedWidth : 300.0;
  CGSize fit = [self.messageLabel sizeThatFits:CGSizeMake(std::max(0.0, w - 24.0), CGFLOAT_MAX)];
  return CGSizeMake(clamp_axis(w, _boxSpec.x),
                    clamp_axis(std::ceil(fit.height) + 24.0, _boxSpec.y));
}

- (void)layoutSubviews {
  [super layoutSubviews];
  self.messageLabel.frame = CGRectInset(self.bounds, 12, 12);
}

@end

/* ── Main Widgets Host ViewController ───────────────────────────────────── */

@interface ShrineWidgetsViewController () <ShrineWidgetsActionSink> {
  ShrineWidgetsLaunchConfig* _config;
  std::unique_ptr<WidgetsVM> _vm;
  std::shared_ptr<PendingDelivery> _delivery;
  pl_store* _directStore;
  PresentationOwner* _currentOwner;
  uint64_t _sessionId;
  uint64_t _nextEventSeq;
  uint64_t _launchGen;
  BOOL _eventInFlight;
  std::optional<uint64_t> _inFlightActivateAction;
  std::optional<uint64_t> _lastDirectActivateAction;
  BOOL _shuttingDown;

  // §6 Event queue: FIFO user events prioritised over prefetch demands, with
  // adjacent edit coalescing per field.
  std::deque<Intent> _userQueue;
  std::deque<Intent> _demandQueue;

  ShrineWidgetsMetrics _metrics;
  std::unordered_map<uint64_t, __weak UIView*> _mountedByKey;
  std::unordered_map<uint64_t, __weak ShrineInputView*> _inputsByField;

  CGFloat _keyboardBottomOverlap;
  BOOL _simSafeEnabled;
  UIEdgeInsets _simSafeInsets;
  BOOL _simKbEnabled;
  CGFloat _simKbOverlap;

  void (^_directEventInterceptor)(const Event& ev);
  NSTimer* _liveSyncTimer;
}
@property (nonatomic, strong) UIView* contentHostView;
@property (nonatomic, strong, nullable) ShrineWidgetBaseView* rootWidget;
@property (nonatomic, strong) UILabel* statusBanner;
@end

@implementation ShrineWidgetsViewController

- (instancetype)initWithLaunchConfig:(ShrineWidgetsLaunchConfig*)config {
  if ((self = [super initWithNibName:nil bundle:nil])) {
    _config = config;
    _delivery = std::make_shared<PendingDelivery>();
    _directStore = nullptr;
    _currentOwner = nullptr;
    _sessionId = 0;
    _nextEventSeq = 1;
    _launchGen = 1;
    _eventInFlight = NO;
    _shuttingDown = NO;
    _keyboardBottomOverlap = 0.0;
    _simSafeEnabled = NO;
    _simKbEnabled = NO;
  }
  return self;
}

- (instancetype)initForDirectMountWithStore:(pl_store*)store {
  if ((self = [super initWithNibName:nil bundle:nil])) {
    _config = nil;
    _delivery = std::make_shared<PendingDelivery>();
    _directStore = store;
    _currentOwner = nullptr;
    _sessionId = 1;
    _nextEventSeq = 1;
    _launchGen = 1;
    _eventInFlight = NO;
    _shuttingDown = NO;
    _keyboardBottomOverlap = 0.0;
    _simSafeEnabled = NO;
    _simKbEnabled = NO;
  }
  return self;
}

- (void)dealloc {
  [self shutdownWidgets];
}

- (void)viewDidLoad {
  [super viewDidLoad];
  self.view.backgroundColor = [UIColor systemBackgroundColor];

  _contentHostView = [[UIView alloc] initWithFrame:self.view.bounds];
  _contentHostView.backgroundColor = [UIColor clearColor];
  [self.view addSubview:_contentHostView];

  _statusBanner = [[UILabel alloc] initWithFrame:CGRectZero];
  _statusBanner.backgroundColor = [[UIColor systemOrangeColor] colorWithAlphaComponent:0.15];
  _statusBanner.textColor = [UIColor labelColor];
  _statusBanner.font = [UIFont preferredFontForTextStyle:UIFontTextStyleFootnote];
  _statusBanner.textAlignment = NSTextAlignmentCenter;
  _statusBanner.numberOfLines = 0;
  _statusBanner.hidden = YES;
  [self.view addSubview:_statusBanner];

  [[NSNotificationCenter defaultCenter]
      addObserver:self
         selector:@selector(handleKeyboardWillChangeFrame:)
             name:UIKeyboardWillChangeFrameNotification
           object:nil];
  [[NSNotificationCenter defaultCenter]
      addObserver:self
         selector:@selector(handleKeyboardWillHide:)
             name:UIKeyboardWillHideNotification
           object:nil];

  if (_config) {
    [self bootWidgetsVM];
  }
}

- (void)bootWidgetsVM {
  _vm = std::make_unique<WidgetsVM>();
  WidgetsVMConfig vmCfg{};
  vmCfg.bundle_path = stdstring_from_ns(_config.bundlePath);
  vmCfg.resource_dir = stdstring_from_ns(_config.resourceDir);
  vmCfg.expected_bundle_root = clim_aot_bundle_root;
  vmCfg.register_aot = clim_aot_register_all;
  vmCfg.launch_generation = _launchGen;
  vmCfg.persistent_workers = (_config.liveSyncIntervalMs > 0);

  uint64_t sess = 0;
  std::string err;
  if (!_vm->start(vmCfg, sess, err)) {
    // §6: Requested widget launch that fails MUST show a diagnostic and NEVER
    // silently fall back to Metal!
    [self showTransientDiagnostic:
              [NSString stringWithFormat:@"Widgets boot failed: %s", err.c_str()]];
    return;
  }
  _sessionId = sess;

  // Dispatch Open(fixture, fresh 32-hex nonce).
  Intent openIntent{};
  openIntent.kind = Intent::Kind::Open;
  openIntent.fixture = _config.fixture;
  openIntent.nonce = random_hex_nonce();
  [self enqueueUserIntent:std::move(openIntent)];

  if (_config.liveSyncIntervalMs > 0) {
    NSTimeInterval sec = static_cast<double>(_config.liveSyncIntervalMs) / 1000.0;
    __weak ShrineWidgetsViewController* weakSelf = self;
    _liveSyncTimer = [NSTimer scheduledTimerWithTimeInterval:sec
                                                     repeats:YES
                                                       block:^(NSTimer* t) {
                                                         (void)t;
                                                         ShrineWidgetsViewController* s = weakSelf;
                                                         if (!s || s->_shuttingDown ||
                                                             s->_eventInFlight ||
                                                             !s->_userQueue.empty() ||
                                                             !s->_demandQueue.empty() ||
                                                             !s->_currentOwner) {
                                                           return;
                                                         }
                                                         Intent sync{};
                                                         sync.kind = Intent::Kind::Demand;
                                                         sync.list_id = 1;
                                                         sync.generation = 1;
                                                         sync.edge = 2;
                                                         sync.cursor = 1;
                                                         [s enqueueDemandIntent:std::move(sync)];
                                                       }];
  }
}

- (void)handleKeyboardWillChangeFrame:(NSNotification*)note {
  NSValue* endVal = note.userInfo[UIKeyboardFrameEndUserInfoKey];
  if (!endVal)
    return;
  CGRect kbScreen = [endVal CGRectValue];
  CGRect kbLocal = [self.view convertRect:kbScreen fromView:nil];
  // §4 Rule 1: Floating keyboard must NOT shrink the whole screen!
  if (kbLocal.size.width < self.view.bounds.size.width * 0.9) {
    _keyboardBottomOverlap = 0.0;
  } else {
    CGFloat overlap = CGRectGetMaxY(self.view.bounds) - CGRectGetMinY(kbLocal);
    _keyboardBottomOverlap = std::max(0.0, static_cast<double>(overlap));
  }
  [self.view setNeedsLayout];
  [self.view layoutIfNeeded];
}

- (void)handleKeyboardWillHide:(NSNotification*)note {
  (void)note;
  _keyboardBottomOverlap = 0.0;
  [self.view setNeedsLayout];
  [self.view layoutIfNeeded];
}

- (void)viewDidLayoutSubviews {
  [super viewDidLayoutSubviews];
  CGRect bounds = self.view.bounds;
  UIEdgeInsets sa = _simSafeEnabled ? _simSafeInsets : self.view.safeAreaInsets;
  double kb = _simKbEnabled ? _simKbOverlap : _keyboardBottomOverlap;

  bool is_rtl = (self.view.effectiveUserInterfaceLayoutDirection ==
                 UIUserInterfaceLayoutDirectionRightToLeft);
  Insets safe_insets{
      sa.top,
      is_rtl ? sa.right : sa.left,
      sa.bottom,
      is_rtl ? sa.left : sa.right,
  };
  shrine::widgets::Rect vp = compute_usable_viewport(
      {bounds.size.width, bounds.size.height}, safe_insets, kb);

  CGFloat bannerH = 0.0;
  if (!self.statusBanner.hidden) {
    CGSize bFit = [self.statusBanner sizeThatFits:CGSizeMake(vp.width - 16, CGFLOAT_MAX)];
    bannerH = std::ceil(bFit.height) + 12.0;
    self.statusBanner.frame = CGRectMake(vp.x, vp.y, vp.width, bannerH);
  }

  CGRect hostFrame =
      CGRectMake(vp.x, vp.y + bannerH, vp.width, std::max(0.0, vp.height - bannerH));
  self.contentHostView.frame = hostFrame;
  if (self.rootWidget) {
    self.rootWidget.frame = self.contentHostView.bounds;
    [self.rootWidget setNeedsLayout];
    [self.rootWidget layoutIfNeeded];
  }
}

/* ── Event Queue, Coalescing & VM Dispatch ──────────────────────────────── */

- (void)enqueueUserIntent:(Intent)intent {
  if (_shuttingDown)
    return;
  if (!_vm) {
    if (_directEventInterceptor) {
      if (intent.kind == Intent::Kind::Activate &&
          _lastDirectActivateAction.has_value() &&
          *_lastDirectActivateAction == intent.action) {
        // Dedupe rapid double-trigger of identical Activate (e.g. Return + tap Send)
        // until a new Edit or presentation acceptance clears it.
        return;
      }
      if (intent.kind == Intent::Kind::Activate) {
        _lastDirectActivateAction = intent.action;
      } else if (intent.kind == Intent::Kind::Edit) {
        _lastDirectActivateAction.reset();
      }
      Event ev{};
      ev.session = _sessionId;
      ev.seq = _nextEventSeq++;
      ev.intent = std::move(intent);
      _metrics.events_submitted += 1;
      _directEventInterceptor(ev);
    }
    return;
  }

  // Dedupe rapid double-trigger of identical Activate while in-flight or queued.
  if (intent.kind == Intent::Kind::Activate) {
    if (_eventInFlight && _inFlightActivateAction.has_value() &&
        *_inFlightActivateAction == intent.action) {
      return;
    }
    if (!_userQueue.empty() && _userQueue.back().kind == Intent::Kind::Activate &&
        _userQueue.back().action == intent.action) {
      return;
    }
  }

  // §5 & §6: Coalesce adjacent unsent Edit replacements for the SAME field only.
  if (intent.kind == Intent::Kind::Edit && !_userQueue.empty() &&
      _userQueue.back().kind == Intent::Kind::Edit &&
      _userQueue.back().field == intent.field) {
    _userQueue.back() = std::move(intent);
  } else {
    _userQueue.push_back(std::move(intent));
  }
  [self pumpEventQueue];
}

- (void)enqueueDemandIntent:(Intent)intent {
  if (_shuttingDown || !_vm) {
    if (!_vm && _directEventInterceptor) {
      Event ev{};
      ev.session = _sessionId;
      ev.seq = _nextEventSeq++;
      ev.intent = std::move(intent);
      _metrics.events_submitted += 1;
      _directEventInterceptor(ev);
    }
    return;
  }
  // §7: Coalesce duplicate demands by listId, generation, edge, cursor.
  for (auto& existing : _demandQueue) {
    if (existing.list_id == intent.list_id &&
        existing.generation == intent.generation &&
        existing.edge == intent.edge && existing.cursor == intent.cursor) {
      existing.visible_keys = std::move(intent.visible_keys);
      [self pumpEventQueue];
      return;
    }
  }
  _demandQueue.push_back(std::move(intent));
  [self pumpEventQueue];
}

- (void)pumpEventQueue {
  if (_eventInFlight || _shuttingDown || !_vm)
    return;
  Intent nextIntent{};
  if (!_userQueue.empty()) {
    nextIntent = std::move(_userQueue.front());
    _userQueue.pop_front();
  } else if (!_demandQueue.empty()) {
    nextIntent = std::move(_demandQueue.front());
    _demandQueue.pop_front();
  } else {
    return;
  }

  Event ev{};
  ev.session = _sessionId;
  ev.seq = _nextEventSeq++;
  ev.intent = std::move(nextIntent);
  _eventInFlight = YES;
  if (ev.intent.kind == Intent::Kind::Activate) {
    _inFlightActivateAction = ev.intent.action;
  } else {
    _inFlightActivateAction.reset();
  }
  _metrics.events_submitted += 1;

  uint64_t expectedGen = _launchGen;
  auto delivery = _delivery;
  __weak ShrineWidgetsViewController* weakSelf = self;
  _vm->submit_async(std::move(ev), [weakSelf, delivery, expectedGen](StepOutcome res) {
    {
      std::lock_guard<std::mutex> lock(delivery->mu);
      if (delivery->cancelled) {
        if (res.owner)
          res.owner->release();
        return;
      }
      delivery->items.emplace_back(expectedGen, std::move(res));
    }
    dispatch_async(dispatch_get_main_queue(), ^{
      ShrineWidgetsViewController* strongSelf = weakSelf;
      if (strongSelf)
        [strongSelf drainPendingDeliveries];
    });
  });
}

- (void)drainPendingDeliveries {
  std::vector<std::pair<uint64_t, StepOutcome>> batch;
  {
    std::lock_guard<std::mutex> lock(_delivery->mu);
    batch.swap(_delivery->items);
  }
  for (auto& entry : batch) {
    uint64_t expectedGen = entry.first;
    StepOutcome& res = entry.second;
    if (_shuttingDown || _launchGen != expectedGen) {
      if (res.owner)
        res.owner->release();
      continue;
    }
    _eventInFlight = NO;
    _inFlightActivateAction.reset();
    if (!res.ok || !res.owner) {
      [self showTransientDiagnostic:
                [NSString stringWithFormat:@"VM error: %s",
                                           res.error.c_str()]];
    } else {
      [self acceptPresentationOwner:res.owner];
      res.owner->release();
    }
    [self pumpEventQueue];
  }
}

/* ── Presentation Acceptance & Direct PLAN Reconciler ───────────────────── */

- (void)acceptPresentationOwner:(PresentationOwner*)owner {
  if (!owner || _shuttingDown)
    return;
  if (_currentOwner && owner->seq <= _currentOwner->seq &&
      owner->generation == _currentOwner->generation && owner->seq != 0) {
    // §6: Suppress duplicate or stale presentation acceptance.
    return;
  }

  // Keep BOTH current and incoming owners retained throughout reconciliation.
  PresentationOwner* oldOwner = _currentOwner;
  owner->retain();

  _lastDirectActivateAction.reset();
  std::optional<std::string> msg;
  {
    auto t0 = std::chrono::steady_clock::now();
    StoreScope scope([self widgetsStore]);
    pl_cell* pp = pl_as(PL_TAG_APP, owner->root);
    if (pp && pl_app_n(pp) == 5) {
      read_opt_cord_inline(pl_app_args(pp)[3], msg, kMaxFieldBytes);
    }
    auto t1 = std::chrono::steady_clock::now();
    uint64_t us = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count());
    _metrics.store_scope_count += 1;
    if (us > _metrics.store_scope_max_us)
      _metrics.store_scope_max_us = us;
  }
  if (msg.has_value() && !msg->empty()) {
    self.statusBanner.text = nsstring_from_std(*msg);
    self.statusBanner.hidden = NO;
  } else {
    self.statusBanner.hidden = YES;
  }

  pl_val oldTree = oldOwner ? oldOwner->tree : 0;
  ShrineWidgetBaseView* mounted =
      [self reconcileOldView:self.rootWidget
                    oldOwner:oldOwner
                     oldNode:oldTree
                    newOwner:owner
                     newNode:owner->tree];

  if (mounted != self.rootWidget) {
    if (self.rootWidget)
      [self.rootWidget detachRecursively];
    self.rootWidget = mounted;
    if (mounted)
      [self.contentHostView addSubview:mounted];
  }

  _currentOwner = owner;
  _metrics.presentations_accepted += 1;
  _metrics.last_seq = owner->seq;
  _metrics.last_outcome = owner->outcome;

  if (oldOwner)
    oldOwner->release();

  [self.view setNeedsLayout];
  [self.view layoutIfNeeded];
}

- (ShrineWidgetBaseView*)createWidgetForKey:(uint64_t)key kind:(PropsTag)kind {
  switch (kind) {
    case PropsTag::Row:
    case PropsTag::Col:
    case PropsTag::Stack:
      return [[ShrineFlexView alloc] initWithKey:key kind:kind sink:self];
    case PropsTag::Text:
      return [[ShrineTextView alloc] initWithKey:key kind:kind sink:self];
    case PropsTag::Button:
      return [[ShrineButtonView alloc] initWithKey:key kind:kind sink:self];
    case PropsTag::Input:
      return [[ShrineInputView alloc] initWithKey:key kind:kind sink:self];
    case PropsTag::List:
      return [[ShrineListView alloc] initWithKey:key kind:kind sink:self];
    case PropsTag::Scroll:
      return [[ShrineScrollView alloc] initWithKey:key kind:kind sink:self];
    case PropsTag::Switcher:
      return [[ShrineSwitcherView alloc] initWithKey:key kind:kind sink:self];
    case PropsTag::Adaptive:
      return [[ShrineAdaptiveView alloc] initWithKey:key kind:kind sink:self];
    case PropsTag::Navigation:
      return [[ShrineNavigationView alloc] initWithKey:key kind:kind sink:self];
    case PropsTag::Diagnostic:
      return [[ShrineDiagnosticView alloc] initWithKey:key kind:kind sink:self];
  }
  return [[ShrineDiagnosticView alloc] initWithKey:key
                                              kind:PropsTag::Diagnostic
                                              sink:self];
}

- (ShrineWidgetBaseView*)reconcileOldView:(nullable ShrineWidgetBaseView*)oldView
                                 oldOwner:(nullable PresentationOwner*)oldOwner
                                  oldNode:(pl_val)oldNode
                                 newOwner:(PresentationOwner*)newOwner
                                  newNode:(pl_val)newNode {
  // §6 Fast Path: equal frozen pl_val while both roots are live -> skip ENTIRE
  // presentation subtree without visiting any descendant!
  if (oldView && oldNode != 0 && oldNode == newNode) {
    _metrics.subtrees_skipped += 1;
    return oldView;
  }

  _metrics.nodes_visited += 1;

  // Read node header & props inside ONE short StoreScope before UIKit calls.
  NodeSummary ns{};
  BoxSpec box{};
  Align stackAnchor = Align::Start;
  DecodedTextProps textProps{};
  DecodedButtonProps btnProps{};
  DecodedInputProps inpProps{};
  DecodedListProps listProps{};
  DecodedSwitcherProps swProps{};
  double adaptiveBreakpoint = 600.0;
  DecodedNavigationProps navProps{};
  std::string diagMsg;
  std::vector<pl_val> childNodes;
  bool decodedOk = false;

  {
    StoreScope scope([self widgetsStore]);
    decodedOk = read_node_summary(newNode, ns) && read_box_spec(ns.box, box);
    if (decodedOk) {
      switch (ns.kind) {
        case PropsTag::Row:
        case PropsTag::Col:
        case PropsTag::Scroll:
          break;
        case PropsTag::Stack: {
          pl_cell* sp = pl_as(PL_TAG_APP, ns.props);
          if (sp && pl_app_n(sp) == 2 && pl_is_nat63(pl_app_args(sp)[1])) {
            stackAnchor = static_cast<Align>(pl_nat63(pl_app_args(sp)[1]));
          }
          break;
        }
        case PropsTag::Text:
          decodedOk = decode_text_props(ns.props, textProps);
          break;
        case PropsTag::Button:
          decodedOk = decode_button_props(ns.props, btnProps);
          break;
        case PropsTag::Input:
          decodedOk = decode_input_props(ns.props, inpProps);
          break;
        case PropsTag::List:
          decodedOk = decode_list_props(ns.props, listProps);
          break;
        case PropsTag::Switcher:
          decodedOk = decode_switcher_props(ns.props, swProps);
          break;
        case PropsTag::Adaptive: {
          pl_cell* ap = pl_as(PL_TAG_APP, ns.props);
          if (ap && pl_app_n(ap) == 2 && pl_is_nat63(pl_app_args(ap)[1])) {
            adaptiveBreakpoint = static_cast<double>(pl_nat63(pl_app_args(ap)[1]));
          }
          break;
        }
        case PropsTag::Navigation:
          decodedOk = decode_navigation_props(ns.props, navProps);
          break;
        case PropsTag::Diagnostic: {
          pl_cell* dp = pl_as(PL_TAG_APP, ns.props);
          std::string err;
          if (dp && pl_app_n(dp) == 2) {
            decodedOk = decode_cord(pl_app_args(dp)[1], diagMsg, kMaxFieldBytes, err);
          }
          break;
        }
      }

      if (decodedOk && ns.kind != PropsTag::List && ns.child_count > 0) {
        childNodes.reserve(ns.child_count);
        for (size_t i = 0; i < ns.child_count; i++) {
          childNodes.push_back(read_child_at(ns.children, i));
        }
      }
    }
  }

  if (!decodedOk) {
    ShrineDiagnosticView* dv = [[ShrineDiagnosticView alloc]
        initWithKey:ns.key ? ns.key : 1
               kind:PropsTag::Diagnostic
               sink:self];
    [dv applyMessage:"Invalid presentation node"];
    return dv;
  }

  ShrineWidgetBaseView* view = oldView;
  if (!view || view->_nodeKey != ns.key || view->_nodeKind != ns.kind) {
    view = [self createWidgetForKey:ns.key kind:ns.kind];
  }

  [view updateCommonBox:box activate:ns.activate selected:ns.selected];
  pl_val prevChildrenRow = view->_lastChildrenVal;
  view->_lastNodeVal = newNode;
  view->_lastChildrenVal = ns.children;

  switch (ns.kind) {
    case PropsTag::Row:
    case PropsTag::Col:
    case PropsTag::Stack: {
      ShrineFlexView* fv = (ShrineFlexView*)view;
      fv->_stackAnchor = stackAnchor;
      // §3: Skip shared children row even if parent properties changed!
      if (!(oldView == view && prevChildrenRow == ns.children &&
            prevChildrenRow != 0)) {
        std::unordered_map<uint64_t, ShrineWidgetBaseView*> oldByKey;
        for (ShrineWidgetBaseView* ch in fv.childWidgets) {
          oldByKey[ch->_nodeKey] = ch;
        }
        NSMutableArray<ShrineWidgetBaseView*>* nextKids =
            [NSMutableArray arrayWithCapacity:childNodes.size()];
        std::unordered_set<uint64_t> usedKeys;
        for (pl_val chNode : childNodes) {
          uint64_t chKey = 0;
          {
            StoreScope scope([self widgetsStore]);
            NodeSummary chs{};
            if (read_node_summary(chNode, chs))
              chKey = chs.key;
          }
          ShrineWidgetBaseView* prevChild = nullptr;
          auto it = oldByKey.find(chKey);
          if (it != oldByKey.end()) {
            prevChild = it->second;
            usedKeys.insert(chKey);
          }
          pl_val prevChildVal = prevChild ? prevChild->_lastNodeVal : 0;
          ShrineWidgetBaseView* mountedChild =
              [self reconcileOldView:prevChild
                            oldOwner:oldOwner
                             oldNode:prevChildVal
                            newOwner:newOwner
                             newNode:chNode];
          if (prevChild && mountedChild != prevChild) {
            [prevChild detachRecursively];
          }
          [nextKids addObject:mountedChild];
        }
        for (const auto& kv : oldByKey) {
          if (usedKeys.find(kv.first) == usedKeys.end()) {
            [kv.second detachRecursively];
          }
        }
        [fv setChildWidgetsOrdered:nextKids];
      }
      break;
    }
    case PropsTag::Text:
      [(ShrineTextView*)view applyTextProps:textProps];
      break;
    case PropsTag::Button:
      [(ShrineButtonView*)view applyButtonProps:btnProps];
      break;
    case PropsTag::Input:
      [(ShrineInputView*)view applyInputProps:inpProps];
      break;
    case PropsTag::List:
      [(ShrineListView*)view applyListOwner:newOwner
                                      props:listProps
                                childrenRow:ns.children];
      break;
    case PropsTag::Scroll: {
      ShrineScrollView* sv = (ShrineScrollView*)view;
      if (!childNodes.empty()) {
        ShrineWidgetBaseView* prevC = sv.contentWidget;
        pl_val prevCVal = prevC ? prevC->_lastNodeVal : 0;
        ShrineWidgetBaseView* mountedC =
            [self reconcileOldView:prevC
                          oldOwner:oldOwner
                           oldNode:prevCVal
                          newOwner:newOwner
                           newNode:childNodes[0]];
        if ([mountedC isKindOfClass:[ShrineFlexView class]]) {
          ((ShrineFlexView*)mountedC)->_unboundedMain = YES;
        }
        [sv setContentWidget:mountedC];
      } else {
        [sv setContentWidget:nil];
      }
      break;
    }
    case PropsTag::Switcher:
      [(ShrineSwitcherView*)view applySwitcherProps:swProps];
      break;
    case PropsTag::Adaptive: {
      pl_val compactN = childNodes.size() >= 1 ? childNodes[0] : 0;
      pl_val wideN = childNodes.size() >= 2 ? childNodes[1] : compactN;
      [(ShrineAdaptiveView*)view applyAdaptiveOwner:newOwner
                                         breakpoint:adaptiveBreakpoint
                                        compactNode:compactN
                                           wideNode:wideN];
      break;
    }
    case PropsTag::Navigation: {
      ShrineNavigationView* nv = (ShrineNavigationView*)view;
      std::unordered_map<uint64_t, ShrineWidgetBaseView*> oldByKey;
      for (UIViewController* vc in nv.navController.viewControllers) {
        if ([vc isKindOfClass:[ShrineNavScreenVC class]]) {
          ShrineNavScreenVC* svc = (ShrineNavScreenVC*)vc;
          if (svc.widgetView)
            oldByKey[svc.screenKey] = svc.widgetView;
        }
      }
      NSMutableArray<ShrineWidgetBaseView*>* screens =
          [NSMutableArray arrayWithCapacity:childNodes.size()];
      for (pl_val sn : childNodes) {
        uint64_t sk = 0;
        {
          StoreScope scope([self widgetsStore]);
          NodeSummary ss{};
          if (read_node_summary(sn, ss))
            sk = ss.key;
        }
        ShrineWidgetBaseView* prevS = oldByKey.count(sk) ? oldByKey[sk] : nil;
        pl_val prevSVal = prevS ? prevS->_lastNodeVal : 0;
        ShrineWidgetBaseView* mS = [self reconcileOldView:prevS
                                                 oldOwner:oldOwner
                                                  oldNode:prevSVal
                                                 newOwner:newOwner
                                                  newNode:sn];
        [screens addObject:mS];
      }
      [nv applyNavigationProps:navProps screens:screens];
      break;
    }
    case PropsTag::Diagnostic:
      [(ShrineDiagnosticView*)view applyMessage:diagMsg];
      break;
  }

  return view;
}

/* ── ShrineWidgetsActionSink Implementation ─────────────────────────────── */

- (void)emitEditForField:(uint64_t)field
                 editSeq:(uint64_t)editSeq
                    text:(const std::string&)text {
  Intent in{};
  in.kind = Intent::Kind::Edit;
  in.field = field;
  in.edit_seq = editSeq;
  in.text = text;
  [self enqueueUserIntent:std::move(in)];
}

- (void)emitActivateAction:(uint64_t)action includeFields:(BOOL)includeFields {
  Intent in{};
  in.kind = Intent::Kind::Activate;
  in.action = action;
  if (includeFields) {
    for (const auto& kv : _inputsByField) {
      ShrineInputView* iv = kv.second;
      if (iv && iv.superview != nil && iv->_fieldToken != 0) {
        in.fields.push_back([iv snapshotCommittedField]);
      }
    }
  }
  [self enqueueUserIntent:std::move(in)];
}

- (void)emitDemandForList:(uint64_t)listId
               generation:(uint64_t)generation
                     edge:(uint64_t)edge
                   cursor:(uint64_t)cursor
              visibleKeys:(const std::vector<uint64_t>&)visibleKeys {
  Intent in{};
  in.kind = Intent::Kind::Demand;
  in.list_id = listId;
  in.generation = generation;
  in.edge = edge;
  in.cursor = cursor;
  in.visible_keys = visibleKeys;
  [self enqueueDemandIntent:std::move(in)];
}

- (void)emitBackAction:(uint64_t)action {
  Intent in{};
  in.kind = Intent::Kind::Back;
  in.action = action;
  [self enqueueUserIntent:std::move(in)];
}

- (void)showTransientDiagnostic:(NSString*)message {
  self.statusBanner.text = message;
  self.statusBanner.hidden = NO;
  [self.view setNeedsLayout];
}

- (void)registerInputView:(ShrineInputView*)inputView forField:(uint64_t)field {
  _inputsByField[field] = inputView;
}

- (void)unregisterInputView:(ShrineInputView*)inputView forField:(uint64_t)field {
  auto it = _inputsByField.find(field);
  if (it != _inputsByField.end() && it->second == inputView) {
    _inputsByField.erase(it);
  }
}

- (void)registerMountedView:(UIView*)view forKey:(uint64_t)key {
  _mountedByKey[key] = view;
}

- (void)unregisterMountedViewForKey:(uint64_t)key expectedView:(UIView*)view {
  auto it = _mountedByKey.find(key);
  if (it != _mountedByKey.end() && it->second == view) {
    _mountedByKey.erase(it);
  }
}

- (ShrineWidgetsMetrics*)mutableMetrics {
  return &_metrics;
}

- (pl_store*)widgetsStore {
  return _vm ? _vm->store() : _directStore;
}

- (void)requestRootRelayout {
  [self.view setNeedsLayout];
  [self.rootWidget setNeedsLayout];
}

/* ── Public Inspection & Teardown API ───────────────────────────────────── */

- (nullable UIView*)mountedViewForKey:(uint64_t)key {
  auto it = _mountedByKey.find(key);
  return (it != _mountedByKey.end()) ? it->second : nil;
}

- (ShrineWidgetsMetrics)metricsSnapshot {
  ShrineWidgetsMetrics snap = _metrics;
  snap.live_owner_count = _vm ? _vm->live_owner_count() : (_currentOwner ? 1 : 0);
  return snap;
}

- (void)resetMetrics {
  _metrics = ShrineWidgetsMetrics{};
}

- (void)setSimulatedSafeAreaInsets:(UIEdgeInsets)insets enabled:(BOOL)enabled {
  _simSafeInsets = insets;
  _simSafeEnabled = enabled;
  [self.view setNeedsLayout];
  [self.view layoutIfNeeded];
}

- (void)setSimulatedKeyboardBottomOverlap:(CGFloat)overlap enabled:(BOOL)enabled {
  _simKbOverlap = overlap;
  _simKbEnabled = enabled;
  [self.view setNeedsLayout];
  [self.view layoutIfNeeded];
}

- (void)setDirectEventInterceptor:
    (void (^_Nullable)(const Event& ev))interceptor {
  _directEventInterceptor = [interceptor copy];
}

- (void)shutdownWidgets {
  if (_shuttingDown)
    return;
  _shuttingDown = YES;
  if (_liveSyncTimer) {
    [_liveSyncTimer invalidate];
    _liveSyncTimer = nil;
  }
  [[NSNotificationCenter defaultCenter] removeObserver:self];
  _userQueue.clear();
  _demandQueue.clear();
  if (_vm && _config && _config.liveSyncIntervalMs > 0 && _sessionId > 0) {
    // Gracefully stop any live background actors (e.g. Mesa UDP socket) via Close.
    Event closeEv{};
    closeEv.session = _sessionId;
    closeEv.seq = _nextEventSeq++;
    closeEv.intent.kind = Intent::Kind::Close;
    StepOutcome cr = _vm->submit_sync(std::move(closeEv));
    if (cr.owner)
      cr.owner->release();
  }
  if (self.rootWidget) {
    [self.rootWidget detachRecursively];
    self.rootWidget = nil;
  }
  _mountedByKey.clear();
  _inputsByField.clear();
  if (_delivery) {
    std::vector<std::pair<uint64_t, StepOutcome>> leftover;
    {
      std::lock_guard<std::mutex> lock(_delivery->mu);
      _delivery->cancelled = true;
      leftover.swap(_delivery->items);
    }
    for (auto& entry : leftover) {
      if (entry.second.owner)
        entry.second.owner->release();
    }
  }
  if (_currentOwner) {
    _currentOwner->release();
    _currentOwner = nullptr;
  }
  if (_vm) {
    _vm->drain_retirements();
    _vm->shutdown();
    _vm.reset();
  }
}

@end
