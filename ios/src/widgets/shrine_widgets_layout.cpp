#include "shrine_widgets_layout.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace shrine::widgets {

namespace {

bool read_opt_double(pl_val v, std::optional<double>& out) {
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
  pl_val inner = pl_app_args(p)[0];
  if (!pl_is_nat63(inner))
    return false;
  out = static_cast<double>(pl_nat63(inner));
  return true;
}

bool read_axis_spec(pl_val v, AxisSpec& out) {
  pl_cell* p = pl_is_nat63(v) ? nullptr : pl_as(PL_TAG_APP, v);
  if (!p || !pl_is_nat63(pl_app_head(p)) || pl_nat63(pl_app_head(p)) != 0 ||
      pl_app_n(p) != 3)
    return false;
  const pl_val* a = pl_app_args(p);

  pl_cell* sp = pl_is_nat63(a[0]) ? nullptr : pl_as(PL_TAG_APP, a[0]);
  if (!sp || !pl_is_nat63(pl_app_head(sp)) || pl_nat63(pl_app_head(sp)) != 0)
    return false;
  uint32_t sn = pl_app_n(sp);
  if (sn < 1 || !pl_is_nat63(pl_app_args(sp)[0]))
    return false;
  uint64_t stag = pl_nat63(pl_app_args(sp)[0]);
  if (stag == 0 && sn == 1) {
    out.size = {SizeTag::Intrinsic, 0.0};
  } else if (stag == 1 && sn == 2 && pl_is_nat63(pl_app_args(sp)[1])) {
    out.size = {SizeTag::Fixed, static_cast<double>(pl_nat63(pl_app_args(sp)[1]))};
  } else if (stag == 2 && sn == 2 && pl_is_nat63(pl_app_args(sp)[1])) {
    out.size = {SizeTag::Fill, static_cast<double>(pl_nat63(pl_app_args(sp)[1]))};
  } else {
    return false;
  }

  if (!read_opt_double(a[1], out.min) || !read_opt_double(a[2], out.max))
    return false;
  return true;
}

double resolve_cross_extent(const AxisSpec& cross_ax,
                            Align container_align,
                            double inner_cross,
                            double measured_cross) {
  double val = measured_cross;
  switch (cross_ax.size.kind) {
    case SizeTag::Fixed:
      val = cross_ax.size.value;
      break;
    case SizeTag::Fill:
      val = std::max(0.0, inner_cross);
      break;
    case SizeTag::Intrinsic:
      if (container_align == Align::Stretch) {
        val = std::max(0.0, inner_cross);
      } else {
        val = measured_cross;
      }
      break;
  }
  val = clamp_axis(val, cross_ax);
  return std::max(0.0, val);
}

double resolve_cross_offset(Align align, double inner_cross, double child_cross,
                            bool flip_rtl) {
  Align effective = align;
  if (flip_rtl) {
    if (align == Align::Start)
      effective = Align::End;
    else if (align == Align::End)
      effective = Align::Start;
  }
  switch (effective) {
    case Align::Start:
    case Align::Stretch:
      return 0.0;
    case Align::Center:
      return std::max(0.0, (inner_cross - child_cross) * 0.5);
    case Align::End:
      return std::max(0.0, inner_cross - child_cross);
  }
  return 0.0;
}

}  // namespace

double clamp_axis(double v, const AxisSpec& ax) {
  if (!std::isfinite(v) || v < 0.0)
    v = 0.0;
  if (ax.min.has_value() && v < *ax.min)
    v = *ax.min;
  if (ax.max.has_value() && v > *ax.max)
    v = *ax.max;
  return std::max(0.0, v);
}

double round_pixel(double v, double scale) {
  if (!(scale > 0.0) || !std::isfinite(scale))
    return v;
  return std::round(v * scale) / scale;
}

bool read_box_spec(pl_val box_val, BoxSpec& out) {
  pl_cell* p = pl_is_nat63(box_val) ? nullptr : pl_as(PL_TAG_APP, box_val);
  if (!p || !pl_is_nat63(pl_app_head(p)) || pl_nat63(pl_app_head(p)) != 0 ||
      pl_app_n(p) != 5)
    return false;
  const pl_val* a = pl_app_args(p);
  if (!read_axis_spec(a[0], out.x) || !read_axis_spec(a[1], out.y))
    return false;

  pl_cell* ip = pl_is_nat63(a[2]) ? nullptr : pl_as(PL_TAG_APP, a[2]);
  if (!ip || !pl_is_nat63(pl_app_head(ip)) || pl_nat63(pl_app_head(ip)) != 0 ||
      pl_app_n(ip) != 4)
    return false;
  const pl_val* ia = pl_app_args(ip);
  for (int i = 0; i < 4; i++) {
    if (!pl_is_nat63(ia[i]))
      return false;
  }
  out.inset.top = static_cast<double>(pl_nat63(ia[0]));
  out.inset.leading = static_cast<double>(pl_nat63(ia[1]));
  out.inset.bottom = static_cast<double>(pl_nat63(ia[2]));
  out.inset.trailing = static_cast<double>(pl_nat63(ia[3]));

  if (!pl_is_nat63(a[3]) || !pl_is_nat63(a[4]) || pl_nat63(a[4]) > 3)
    return false;
  out.gap = static_cast<double>(pl_nat63(a[3]));
  out.align = static_cast<Align>(pl_nat63(a[4]));
  return true;
}

Rect compute_usable_viewport(Size2D bounds, Insets safe_area,
                             double keyboard_bottom_overlap) {
  double left = std::max(0.0, safe_area.leading);
  double right = std::max(0.0, safe_area.trailing);
  double top = std::max(0.0, safe_area.top);
  // §4 Rule 1: count safe-area bottom and docked keyboard overlap ONCE.
  double bottom = std::max(std::max(0.0, safe_area.bottom),
                           std::max(0.0, keyboard_bottom_overlap));
  double w = std::max(0.0, bounds.width - left - right);
  double h = std::max(0.0, bounds.height - top - bottom);
  return Rect{left, top, w, h};
}

FlexLayoutResult layout_flex(const BoxSpec& container_box,
                             bool is_column,
                             Size2D available,
                             bool unbounded_main,
                             bool is_rtl,
                             double display_scale,
                             const std::vector<FlexChildInput>& children,
                             const MeasureChildFn& measure_child) {
  FlexLayoutResult res{};
  const size_t n = children.size();
  res.frames.resize(n);
  res.exact_frames.resize(n);

  const double pad_left =
      is_rtl ? container_box.inset.trailing : container_box.inset.leading;
  const double pad_right =
      is_rtl ? container_box.inset.leading : container_box.inset.trailing;
  const double pad_top = container_box.inset.top;
  const double pad_bottom = container_box.inset.bottom;

  const double total_gap =
      (n > 1) ? container_box.gap * static_cast<double>(n - 1) : 0.0;
  const double inner_w = std::max(0.0, available.width - pad_left - pad_right);
  const double inner_h = std::max(0.0, available.height - pad_top - pad_bottom);
  const double inner_main = is_column ? inner_h : inner_w;
  const double inner_cross = is_column ? inner_w : inner_h;

  if (n == 0) {
    res.content_size = {pad_left + pad_right, pad_top + pad_bottom};
    return res;
  }

  struct Slot {
    SizeTag eff_kind = SizeTag::Intrinsic;
    double weight = 0.0;
    double min_main = 0.0;
    double max_main = std::numeric_limits<double>::infinity();
    double pref_main = 0.0;
    double main_size = 0.0;
    double cross_size = 0.0;
    bool frozen = false;
  };
  std::vector<Slot> slots(n);

  // Step 1: Reserve fixed sizes, intrinsic preferred sizes clamped to bounds,
  // and fill minima (§4 Rules 3 & 6).
  double reserved_main = total_gap;
  for (size_t i = 0; i < n; i++) {
    const FlexChildInput& ch = children[i];
    const AxisSpec& main_ax = is_column ? ch.box.y : ch.box.x;
    const AxisSpec& cross_ax = is_column ? ch.box.x : ch.box.y;
    Slot& sl = slots[i];

    sl.eff_kind = main_ax.size.kind;
    if (unbounded_main && sl.eff_kind == SizeTag::Fill) {
      // §4 Rule 6: Fill on an unbounded axis resolves to intrinsic.
      sl.eff_kind = SizeTag::Intrinsic;
    }

    double ctrl_min_main = is_column ? ch.min_intrinsic.height : ch.min_intrinsic.width;
    sl.min_main = std::max(ctrl_min_main, main_ax.min.value_or(0.0));
    if (main_ax.max.has_value()) {
      sl.max_main = std::max(sl.min_main, *main_ax.max);
    }

    if (sl.eff_kind == SizeTag::Fixed) {
      double fixed_v = clamp_axis(main_ax.size.value, main_ax);
      sl.min_main = fixed_v;
      sl.max_main = fixed_v;
      sl.pref_main = fixed_v;
      sl.main_size = fixed_v;
      sl.frozen = true;
      reserved_main += fixed_v;
    } else if (sl.eff_kind == SizeTag::Intrinsic) {
      Size2D m{};
      if (is_column) {
        // §4 Rule 6: For a column, pass down available cross width first so
        // wrapping text / multiline inputs measure at their actual width!
        double cw = inner_cross;
        if (cross_ax.size.kind == SizeTag::Fixed) {
          cw = clamp_axis(cross_ax.size.value, cross_ax);
        } else if (cross_ax.max.has_value()) {
          cw = std::min(cw, *cross_ax.max);
        }
        m = measure_child ? measure_child(i, cw, -1.0) : Size2D{};
        sl.pref_main = std::max(sl.min_main, clamp_axis(m.height, main_ax));
        sl.cross_size = resolve_cross_extent(cross_ax, container_box.align,
                                             inner_cross, m.width);
      } else {
        // Row: measure unconstrained width first; height will be refitted at
        // resolved width in Step 4 (§4 Rule 6).
        m = measure_child ? measure_child(i, -1.0, -1.0) : Size2D{};
        sl.pref_main = std::max(sl.min_main, clamp_axis(m.width, main_ax));
        sl.cross_size = resolve_cross_extent(cross_ax, container_box.align,
                                             inner_cross, m.height);
      }
      sl.main_size = sl.pref_main;
      sl.frozen = true;
      reserved_main += sl.main_size;
    } else {
      // Fill
      sl.weight = std::max(1.0, main_ax.size.value);
      sl.main_size = sl.min_main;
      sl.frozen = false;
      reserved_main += sl.min_main;
    }
  }

  // Step 2: If finite main axis has surplus, distribute among Fill children by
  // weight, freezing any child that hits its max and redistributing surplus
  // (§4 Rule 3).
  if (!unbounded_main) {
    double remaining = inner_main - reserved_main;
    if (remaining > 0.0) {
      // Reserve fill minima already counted in reserved_main; we distribute
      // total fill budget iteratively so weights reflect total allocation
      // subject to [min_main, max_main].
      double non_fill_used = total_gap;
      for (size_t i = 0; i < n; i++) {
        if (slots[i].eff_kind != SizeTag::Fill)
          non_fill_used += slots[i].main_size;
      }
      double pool = std::max(0.0, inner_main - non_fill_used);

      // Iterative water-filling against min/max bounds.
      for (size_t iter = 0; iter < n + 1; iter++) {
        double active_weight = 0.0;
        double fixed_fill = 0.0;
        for (size_t i = 0; i < n; i++) {
          if (slots[i].eff_kind != SizeTag::Fill)
            continue;
          if (slots[i].frozen)
            fixed_fill += slots[i].main_size;
          else
            active_weight += slots[i].weight;
        }
        if (active_weight <= 0.0)
          break;

        double distributable = std::max(0.0, pool - fixed_fill);
        bool clamped_any = false;
        for (size_t i = 0; i < n; i++) {
          if (slots[i].eff_kind != SizeTag::Fill || slots[i].frozen)
            continue;
          double share = distributable * (slots[i].weight / active_weight);
          if (share < slots[i].min_main) {
            slots[i].main_size = slots[i].min_main;
            slots[i].frozen = true;
            clamped_any = true;
          } else if (share > slots[i].max_main) {
            slots[i].main_size = slots[i].max_main;
            slots[i].frozen = true;
            clamped_any = true;
          } else {
            slots[i].main_size = share;
          }
        }
        if (!clamped_any)
          break;
      }
    }

    // Step 3: When short of space, shrink compressible intrinsic children
    // toward minima in REVERSE sibling order (§4 Rule 4). Protect fixed sizes
    // and control minima.
    double total_main = total_gap;
    for (size_t i = 0; i < n; i++)
      total_main += slots[i].main_size;

    if (total_main > inner_main + 1e-6) {
      double deficit = total_main - inner_main;
      for (size_t rev = n; rev-- > 0 && deficit > 1e-6;) {
        if (slots[rev].eff_kind != SizeTag::Intrinsic)
          continue;
        double slack = std::max(0.0, slots[rev].main_size - slots[rev].min_main);
        if (slack <= 0.0)
          continue;
        double take = std::min(slack, deficit);
        slots[rev].main_size -= take;
        deficit -= take;
      }
      total_main = total_gap;
      for (size_t i = 0; i < n; i++)
        total_main += slots[i].main_size;
      if (total_main > inner_main + 1e-6) {
        res.overflows_main_axis = true;
      }
    }
  }

  // Step 4: Measure/refit cross extents at actual resolved main sizes (§4 Rule 6).
  double max_child_cross = 0.0;
  for (size_t i = 0; i < n; i++) {
    const FlexChildInput& ch = children[i];
    const AxisSpec& cross_ax = is_column ? ch.box.x : ch.box.y;
    if (!is_column) {
      // Row: width is now final (slots[i].main_size). Refit height at that width.
      double measured_h = slots[i].cross_size;
      if (cross_ax.size.kind == SizeTag::Intrinsic && measure_child) {
        Size2D m = measure_child(i, slots[i].main_size, -1.0);
        measured_h = m.height;
      }
      slots[i].cross_size = resolve_cross_extent(
          cross_ax, container_box.align, inner_cross, measured_h);
    } else {
      // Column: for fixed/fill children we haven't measured cross width yet.
      if (slots[i].eff_kind != SizeTag::Intrinsic) {
        double measured_w = 0.0;
        if (cross_ax.size.kind == SizeTag::Intrinsic &&
            container_box.align != Align::Stretch && measure_child) {
          Size2D m = measure_child(i, inner_cross, slots[i].main_size);
          measured_w = m.width;
        }
        slots[i].cross_size = resolve_cross_extent(
            cross_ax, container_box.align, inner_cross, measured_w);
      }
    }
    max_child_cross = std::max(max_child_cross, slots[i].cross_size);
  }

  // Step 5: Place children with cumulative edge rounding at display_scale
  // (§4 Rule 3) and RTL leading/trailing resolution (§4 Rule 2).
  double cursor = 0.0;
  double total_main_placed = 0.0;
  const double effective_cross =
      (inner_cross > 0.0) ? inner_cross : max_child_cross;
  const double total_main_span = [&]() {
    double s = total_gap;
    for (size_t i = 0; i < n; i++)
      s += slots[i].main_size;
    return s;
  }();
  // In RTL Row, leading edge starts at right side of container (or content width
  // when overflowing).
  const double rtl_row_right =
      std::max(available.width, total_main_span + pad_left + pad_right) -
      container_box.inset.leading;

  for (size_t i = 0; i < n; i++) {
    const double m_start = cursor;
    const double m_end = cursor + slots[i].main_size;
    cursor = m_end + ((i + 1 < n) ? container_box.gap : 0.0);
    total_main_placed = m_end;

    Rect exact{};
    if (!is_column) {
      double x0 = is_rtl ? (rtl_row_right - m_end)
                         : (container_box.inset.leading + m_start);
      double x1 = is_rtl ? (rtl_row_right - m_start)
                         : (container_box.inset.leading + m_end);
      double y_off = resolve_cross_offset(container_box.align, effective_cross,
                                          slots[i].cross_size, false);
      double y0 = pad_top + y_off;
      double y1 = y0 + slots[i].cross_size;
      exact = Rect{x0, y0, std::max(0.0, x1 - x0), std::max(0.0, y1 - y0)};

      double rx0 = round_pixel(x0, display_scale);
      double rx1 = round_pixel(x1, display_scale);
      double ry0 = round_pixel(y0, display_scale);
      double ry1 = round_pixel(y1, display_scale);
      res.frames[i] =
          Rect{rx0, ry0, std::max(0.0, rx1 - rx0), std::max(0.0, ry1 - ry0)};
    } else {
      double y0 = pad_top + m_start;
      double y1 = pad_top + m_end;
      double x_off = resolve_cross_offset(container_box.align, effective_cross,
                                          slots[i].cross_size, is_rtl);
      double x0 = pad_left + x_off;
      double x1 = x0 + slots[i].cross_size;
      exact = Rect{x0, y0, std::max(0.0, x1 - x0), std::max(0.0, y1 - y0)};

      double rx0 = round_pixel(x0, display_scale);
      double rx1 = round_pixel(x1, display_scale);
      double ry0 = round_pixel(y0, display_scale);
      double ry1 = round_pixel(y1, display_scale);
      res.frames[i] =
          Rect{rx0, ry0, std::max(0.0, rx1 - rx0), std::max(0.0, ry1 - ry0)};
    }
    res.exact_frames[i] = exact;
  }

  if (!is_column) {
    res.content_size = {
        total_main_placed + container_box.inset.leading +
            container_box.inset.trailing,
        max_child_cross + pad_top + pad_bottom,
    };
  } else {
    res.content_size = {
        max_child_cross + pad_left + pad_right,
        total_main_placed + pad_top + pad_bottom,
    };
  }
  return res;
}

Size2D measure_flex(const BoxSpec& container_box,
                    bool is_column,
                    double constrained_width,
                    double constrained_height,
                    const std::vector<FlexChildInput>& children,
                    const MeasureChildFn& measure_child) {
  const double pad_h =
      container_box.inset.leading + container_box.inset.trailing;
  const double pad_v = container_box.inset.top + container_box.inset.bottom;

  double prop_w =
      (constrained_width >= 0.0) ? constrained_width : 0.0;
  if (container_box.x.size.kind == SizeTag::Fixed)
    prop_w = clamp_axis(container_box.x.size.value, container_box.x);
  else if (container_box.x.max.has_value() && constrained_width >= 0.0)
    prop_w = std::min(prop_w, *container_box.x.max);

  double prop_h =
      (constrained_height >= 0.0) ? constrained_height : 0.0;
  if (container_box.y.size.kind == SizeTag::Fixed)
    prop_h = clamp_axis(container_box.y.size.value, container_box.y);

  if (is_column) {
    // Pass constrained width down, measure vertical content unbounded.
    double avail_w = (constrained_width >= 0.0 ||
                      container_box.x.size.kind == SizeTag::Fixed)
                         ? prop_w
                         : 0.0;
    auto lr = layout_flex(container_box, /*is_column=*/true,
                          Size2D{avail_w, prop_h},
                          /*unbounded_main=*/true,
                          /*is_rtl=*/false, /*display_scale=*/0.0,
                          children, measure_child);
    double w = lr.content_size.width;
    if (container_box.x.size.kind == SizeTag::Fixed)
      w = container_box.x.size.value;
    else if (constrained_width >= 0.0 &&
             container_box.x.size.kind == SizeTag::Fill)
      w = constrained_width;
    w = clamp_axis(w, container_box.x);

    double h = lr.content_size.height;
    if (container_box.y.size.kind == SizeTag::Fixed)
      h = container_box.y.size.value;
    h = clamp_axis(h, container_box.y);
    return Size2D{std::max(pad_h, w), std::max(pad_v, h)};
  } else {
    // Row: if width is constrained, solve horizontal widths first then derive
    // max wrapped child height (§4 Rule 6).
    bool unbounded = (constrained_width < 0.0 &&
                      container_box.x.size.kind != SizeTag::Fixed);
    auto lr = layout_flex(container_box, /*is_column=*/false,
                          Size2D{prop_w, prop_h},
                          /*unbounded_main=*/unbounded,
                          /*is_rtl=*/false, /*display_scale=*/0.0,
                          children, measure_child);
    double w = lr.content_size.width;
    if (container_box.x.size.kind == SizeTag::Fixed)
      w = container_box.x.size.value;
    else if (constrained_width >= 0.0 &&
             container_box.x.size.kind == SizeTag::Fill)
      w = constrained_width;
    w = clamp_axis(w, container_box.x);

    double h = lr.content_size.height;
    if (container_box.y.size.kind == SizeTag::Fixed)
      h = container_box.y.size.value;
    h = clamp_axis(h, container_box.y);
    return Size2D{std::max(pad_h, w), std::max(pad_v, h)};
  }
}

FlexLayoutResult layout_stack(const BoxSpec& container_box,
                              Align stack_anchor,
                              Size2D available,
                              bool is_rtl,
                              double display_scale,
                              const std::vector<FlexChildInput>& children,
                              const MeasureChildFn& measure_child) {
  FlexLayoutResult res{};
  const size_t n = children.size();
  res.frames.resize(n);
  res.exact_frames.resize(n);

  const double pad_left =
      is_rtl ? container_box.inset.trailing : container_box.inset.leading;
  const double pad_right =
      is_rtl ? container_box.inset.leading : container_box.inset.trailing;
  const double pad_top = container_box.inset.top;
  const double pad_bottom = container_box.inset.bottom;
  const double inner_w = std::max(0.0, available.width - pad_left - pad_right);
  const double inner_h = std::max(0.0, available.height - pad_top - pad_bottom);

  double max_w = 0.0;
  double max_h = 0.0;
  for (size_t i = 0; i < n; i++) {
    const FlexChildInput& ch = children[i];
    Size2D m = measure_child ? measure_child(i, inner_w, inner_h) : Size2D{};
    double cw = resolve_cross_extent(ch.box.x, container_box.align, inner_w, m.width);
    double ch_h = resolve_cross_extent(ch.box.y, container_box.align, inner_h, m.height);
    if (ch.box.x.size.kind == SizeTag::Intrinsic &&
        ch.box.y.size.kind == SizeTag::Intrinsic && measure_child) {
      Size2D m2 = measure_child(i, cw, -1.0);
      ch_h = clamp_axis(m2.height, ch.box.y);
    }
    double x0 = pad_left + resolve_cross_offset(stack_anchor, inner_w, cw, is_rtl);
    double y0 = pad_top + resolve_cross_offset(stack_anchor, inner_h, ch_h, false);
    double x1 = x0 + cw;
    double y1 = y0 + ch_h;

    res.exact_frames[i] = Rect{x0, y0, cw, ch_h};
    double rx0 = round_pixel(x0, display_scale);
    double rx1 = round_pixel(x1, display_scale);
    double ry0 = round_pixel(y0, display_scale);
    double ry1 = round_pixel(y1, display_scale);
    res.frames[i] =
        Rect{rx0, ry0, std::max(0.0, rx1 - rx0), std::max(0.0, ry1 - ry0)};
    max_w = std::max(max_w, cw);
    max_h = std::max(max_h, ch_h);
  }
  res.content_size = {max_w + pad_left + pad_right,
                      max_h + pad_top + pad_bottom};
  return res;
}

Size2D measure_stack(const BoxSpec& container_box,
                     double constrained_width,
                     double constrained_height,
                     const std::vector<FlexChildInput>& children,
                     const MeasureChildFn& measure_child) {
  const double pad_h =
      container_box.inset.leading + container_box.inset.trailing;
  const double pad_v = container_box.inset.top + container_box.inset.bottom;
  double avail_w = (constrained_width >= 0.0)
                       ? std::max(0.0, constrained_width - pad_h)
                       : -1.0;
  double avail_h = (constrained_height >= 0.0)
                       ? std::max(0.0, constrained_height - pad_v)
                       : -1.0;
  double max_w = 0.0;
  double max_h = 0.0;
  for (size_t i = 0; i < children.size(); i++) {
    const FlexChildInput& ch = children[i];
    Size2D m = measure_child ? measure_child(i, avail_w, avail_h) : Size2D{};
    double cw = (ch.box.x.size.kind == SizeTag::Fixed)
                    ? clamp_axis(ch.box.x.size.value, ch.box.x)
                    : clamp_axis(m.width, ch.box.x);
    double ch_h = (ch.box.y.size.kind == SizeTag::Fixed)
                      ? clamp_axis(ch.box.y.size.value, ch.box.y)
                      : clamp_axis(m.height, ch.box.y);
    max_w = std::max(max_w, cw);
    max_h = std::max(max_h, ch_h);
  }
  return Size2D{clamp_axis(max_w + pad_h, container_box.x),
                clamp_axis(max_h + pad_v, container_box.y)};
}

}  // namespace shrine::widgets
