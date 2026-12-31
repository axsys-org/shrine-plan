#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "shrine_widgets_abi.hpp"

namespace shrine::widgets {

enum class SizeTag : uint64_t {
  Intrinsic = 0,
  Fixed = 1,
  Fill = 2,
};

enum class Align : uint64_t {
  Start = 0,
  Center = 1,
  End = 2,
  Stretch = 3,
};

struct SizeSpec {
  SizeTag kind = SizeTag::Intrinsic;
  double value = 0.0;  // points for Fixed, positive integer weight for Fill
};

struct AxisSpec {
  SizeSpec size{};
  std::optional<double> min;
  std::optional<double> max;
};

struct Insets {
  double top = 0.0;
  double leading = 0.0;
  double bottom = 0.0;
  double trailing = 0.0;
};

struct BoxSpec {
  AxisSpec x{};
  AxisSpec y{};
  Insets inset{};
  double gap = 0.0;
  Align align = Align::Start;
};

struct Size2D {
  double width = 0.0;
  double height = 0.0;
};

struct Rect {
  double x = 0.0;
  double y = 0.0;
  double width = 0.0;
  double height = 0.0;
};

// Extracts a validated ABI v2 Box PLAN row into a typed BoxSpec.
// Caller must be inside a StoreScope (or hold a rooted local value).
bool read_box_spec(pl_val box_val, BoxSpec& out);

// Returns effective usable viewport rectangle given outer bounds, safe area
// insets, and keyboard overlap from the bottom edge (counting safe-bottom and
// keyboard overlap ONCE, per §4 Rule 1). Floating keyboards pass keyboard_bottom = 0.
Rect compute_usable_viewport(Size2D bounds, Insets safe_area,
                             double keyboard_bottom_overlap);

// Callback measuring a child's intrinsic preferred size given optional proposed
// width/height constraints (negative or NaN means unconstrained).
using MeasureChildFn =
    std::function<Size2D(size_t index, double constrained_width,
                         double constrained_height)>;

struct FlexChildInput {
  BoxSpec box{};
  // Minimum width/height required by native control (e.g. button hit target or
  // explicit axis min). Protects fixed sizes & control minima under §4 Rule 4.
  Size2D min_intrinsic{0.0, 0.0};
};

struct FlexLayoutResult {
  std::vector<Rect> frames;       // pixel-rounded frames in container coords
  std::vector<Rect> exact_frames; // unrounded logical-point frames
  Size2D content_size{0.0, 0.0};  // total outer content size including insets
  bool overflows_main_axis = false;
};

// Solves §4 Rules 2-6 for a horizontal Row (`is_column == false`) or vertical
// Column (`is_column == true`).
// - `available`: container outer size (width, height). If `unbounded_main` is
//   true (e.g. vertical Scroll content), Fill on the main axis resolves to
//   Intrinsic (§4 Rule 6).
// - `is_rtl`: flips leading/trailing horizontal placement for Row and cross-axis
//   start/end for Column.
// - `display_scale`: > 0 rounds cumulative edges at 1/display_scale to prevent
//   seams (§4 Rule 3). Pass 0 to skip rounding.
FlexLayoutResult layout_flex(const BoxSpec& container_box,
                             bool is_column,
                             Size2D available,
                             bool unbounded_main,
                             bool is_rtl,
                             double display_scale,
                             const std::vector<FlexChildInput>& children,
                             const MeasureChildFn& measure_child);

// Computes intrinsic outer size of a Row or Column when measured at an
// optional proposed width (`constrained_width >= 0` for width-before-height).
Size2D measure_flex(const BoxSpec& container_box,
                    bool is_column,
                    double constrained_width,
                    double constrained_height,
                    const std::vector<FlexChildInput>& children,
                    const MeasureChildFn& measure_child);

// Solves §4 Rule 5 for a Stack container (superimposes children in source order).
FlexLayoutResult layout_stack(const BoxSpec& container_box,
                              Align stack_anchor,
                              Size2D available,
                              bool is_rtl,
                              double display_scale,
                              const std::vector<FlexChildInput>& children,
                              const MeasureChildFn& measure_child);

Size2D measure_stack(const BoxSpec& container_box,
                     double constrained_width,
                     double constrained_height,
                     const std::vector<FlexChildInput>& children,
                     const MeasureChildFn& measure_child);

// Utility: clamps `v` to `[min_opt, max_opt]` and nonnegative.
double clamp_axis(double v, const AxisSpec& ax);

// Utility: rounds coordinate to nearest physical pixel (1 / scale).
double round_pixel(double v, double scale);

}  // namespace shrine::widgets
