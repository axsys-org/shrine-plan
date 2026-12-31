// Gate B host unit tests for the §4 deterministic layout solver
// (`ios/src/widgets/shrine_widgets_layout.{hpp,cpp}`).

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "shrine_widgets_layout.hpp"

using namespace shrine::widgets;

#define CHECK(cond, msg)                                                      \
  do {                                                                        \
    if (!(cond)) {                                                            \
      fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg));       \
      std::exit(1);                                                           \
    }                                                                         \
  } while (0)

static bool near(double a, double b, double eps = 1e-6) {
  return std::fabs(a - b) <= eps;
}

static BoxSpec make_box(SizeSpec x, SizeSpec y, Insets in = {}, double gap = 0.0,
                        Align align = Align::Start,
                        std::optional<double> min_x = std::nullopt,
                        std::optional<double> max_x = std::nullopt,
                        std::optional<double> min_y = std::nullopt,
                        std::optional<double> max_y = std::nullopt) {
  BoxSpec b{};
  b.x.size = x;
  b.x.min = min_x;
  b.x.max = max_x;
  b.y.size = y;
  b.y.min = min_y;
  b.y.max = max_y;
  b.inset = in;
  b.gap = gap;
  b.align = align;
  return b;
}

int main() {
  printf("==> Gate B §4 Layout Engine Unit Tests\n");

  // Fixture 1 (§4):
  // Row width 390, leading/trailing 16, two gaps of 8, fixed avatar 40,
  // fill title, intrinsic action 44 -> Title width 258. LTR origins 16, 64, 330.
  {
    BoxSpec row_box = make_box({SizeTag::Fill, 1}, {SizeTag::Intrinsic, 0},
                               Insets{0, 16, 0, 16}, 8.0, Align::Center);
    std::vector<FlexChildInput> kids = {
        {make_box({SizeTag::Fixed, 40}, {SizeTag::Fixed, 40}), {40, 40}},
        {make_box({SizeTag::Fill, 1}, {SizeTag::Intrinsic, 0}), {0, 0}},
        {make_box({SizeTag::Intrinsic, 0}, {SizeTag::Intrinsic, 0}), {44, 32}},
    };
    auto measure = [](size_t idx, double cw, double) -> Size2D {
      if (idx == 0)
        return {40, 40};
      if (idx == 1) {
        // Simulated wrapped text: 1 line if width >= 200, 2 lines otherwise.
        double h = (cw > 0.0 && cw < 200.0) ? 40.0 : 20.0;
        return {180.0, h};
      }
      return {44.0, 32.0};
    };

    auto ltr = layout_flex(row_box, false, {390, 44}, false, false, 3.0, kids,
                           measure);
    CHECK(!ltr.overflows_main_axis, "fixture 1 no overflow");
    CHECK(near(ltr.exact_frames[0].x, 16.0) &&
              near(ltr.exact_frames[0].width, 40.0),
          "fixture 1 avatar x=16 w=40");
    CHECK(near(ltr.exact_frames[1].x, 64.0) &&
              near(ltr.exact_frames[1].width, 258.0),
          "fixture 1 title x=64 w=258");
    CHECK(near(ltr.exact_frames[2].x, 330.0) &&
              near(ltr.exact_frames[2].width, 44.0),
          "fixture 1 action x=330 w=44");

    // RTL mirroring of Fixture 1:
    // Leading=16 from right edge (390 - 16 = 374):
    //   avatar: [334, 374] (w=40)
    //   title:  [68, 326]  (w=258)
    //   action: [16, 60]   (w=44)
    auto rtl = layout_flex(row_box, false, {390, 44}, false, true, 3.0, kids,
                           measure);
    CHECK(near(rtl.exact_frames[0].x, 334.0) &&
              near(rtl.exact_frames[0].width, 40.0),
          "fixture 1 RTL avatar x=334 w=40");
    CHECK(near(rtl.exact_frames[1].x, 68.0) &&
              near(rtl.exact_frames[1].width, 258.0),
          "fixture 1 RTL title x=68 w=258");
    CHECK(near(rtl.exact_frames[2].x, 16.0) &&
              near(rtl.exact_frames[2].width, 44.0),
          "fixture 1 RTL action x=16 w=44");
    printf("    OK: §4 Fixture 1 (Row 390 -> 16/64/330, title=258 + RTL)\n");
  }

  // Fixture 2 (§4):
  // Row width 300, no gaps, fill weights 1 and 2, first maximum 70 -> widths 70 and 230.
  {
    BoxSpec row_box = make_box({SizeTag::Fill, 1}, {SizeTag::Fixed, 40});
    std::vector<FlexChildInput> kids = {
        {make_box({SizeTag::Fill, 1}, {SizeTag::Fill, 1}, {}, 0, Align::Start,
                  std::nullopt, 70.0),
         {0, 0}},
        {make_box({SizeTag::Fill, 2}, {SizeTag::Fill, 1}), {0, 0}},
    };
    auto r = layout_flex(row_box, false, {300, 40}, false, false, 2.0, kids,
                         nullptr);
    CHECK(near(r.exact_frames[0].width, 70.0) && near(r.exact_frames[0].x, 0.0),
          "fixture 2 child 0 width=70");
    CHECK(near(r.exact_frames[1].width, 230.0) &&
              near(r.exact_frames[1].x, 70.0),
          "fixture 2 child 1 width=230");
    printf("    OK: §4 Fixture 2 (Row 300 weights 1:2 max 70 -> 70 / 230)\n");
  }

  // Fixture 3 (§4):
  // Column height 844, safe top 59, safe bottom 34, header 52, composer 56 ->
  //   feed height 643.
  //   With keyboard covering bottom 336 -> feed height 341.
  //   Growing composer to 96 -> feed height 301.
  {
    auto run_col = [](double kb_bottom, double composer_h) -> double {
      Rect vp = compute_usable_viewport({390, 844}, Insets{59, 0, 34, 0},
                                        kb_bottom);
      BoxSpec col_box = make_box({SizeTag::Fill, 1}, {SizeTag::Fill, 1}, {}, 0,
                                 Align::Stretch);
      std::vector<FlexChildInput> kids = {
          {make_box({SizeTag::Fill, 1}, {SizeTag::Fixed, 52}), {0, 52}},
          {make_box({SizeTag::Fill, 1}, {SizeTag::Fill, 1}), {0, 0}},
          {make_box({SizeTag::Fill, 1}, {SizeTag::Intrinsic, 0}), {0, 44}},
      };
      auto measure = [composer_h](size_t idx, double cw, double) -> Size2D {
        if (idx == 2)
          return {cw, composer_h};
        return {cw, 0.0};
      };
      auto lr = layout_flex(col_box, true, {vp.width, vp.height}, false, false,
                            3.0, kids, measure);
      return lr.exact_frames[1].height;
    };
    CHECK(near(run_col(0.0, 56.0), 643.0),
          "fixture 3 no keyboard -> feed 643");
    CHECK(near(run_col(336.0, 56.0), 341.0),
          "fixture 3 keyboard 336 -> feed 341");
    CHECK(near(run_col(336.0, 96.0), 301.0),
          "fixture 3 keyboard 336 + composer 96 -> feed 301");
    printf("    OK: §4 Fixture 3 (Col 844 safe/keyboard -> 643 / 341 / 301)\n");
  }

  // Fixture 4 (§4):
  // Width 320, two controls with minima 180 each -> neither shrinks below 180,
  // horizontal overflow signaled so container activates local scroll viewport.
  {
    BoxSpec row_box = make_box({SizeTag::Fill, 1}, {SizeTag::Intrinsic, 0});
    std::vector<FlexChildInput> kids = {
        {make_box({SizeTag::Intrinsic, 0}, {SizeTag::Intrinsic, 0}, {}, 0,
                  Align::Start, 180.0, std::nullopt),
         {180, 44}},
        {make_box({SizeTag::Intrinsic, 0}, {SizeTag::Intrinsic, 0}, {}, 0,
                  Align::Start, 180.0, std::nullopt),
         {180, 44}},
    };
    auto measure = [](size_t, double, double) -> Size2D { return {200, 44}; };
    auto r = layout_flex(row_box, false, {320, 44}, false, false, 3.0, kids,
                         measure);
    CHECK(r.overflows_main_axis, "fixture 4 must flag horizontal overflow");
    CHECK(r.exact_frames[0].width >= 180.0 && r.exact_frames[1].width >= 180.0,
          "fixture 4 neither control shrinks below 180");
    CHECK(near(r.exact_frames[0].width, 180.0) &&
              near(r.exact_frames[1].width, 180.0),
          "fixture 4 shrinks to 180 each before overflowing");
    CHECK(near(r.content_size.width, 360.0), "fixture 4 content width 360");
    printf("    OK: §4 Fixture 4 (Row 320, min 180+180 -> 180/180 + overflow)\n");
  }

  // Reverse sibling order shrink (§4 Rule 4) + width-before-height reflow (§4 Rule 6)
  {
    BoxSpec row_box = make_box({SizeTag::Fill, 1}, {SizeTag::Intrinsic, 0});
    std::vector<FlexChildInput> kids = {
        {make_box({SizeTag::Intrinsic, 0}, {SizeTag::Intrinsic, 0}, {}, 0,
                  Align::Start, 60.0),
         {60, 20}},
        {make_box({SizeTag::Intrinsic, 0}, {SizeTag::Intrinsic, 0}, {}, 0,
                  Align::Start, 60.0),
         {60, 20}},
    };
    // Both prefer 150px wide; container is 240px (deficit 60px).
    // Reverse order shrink MUST take all 60px from child 1 (150 -> 90),
    // leaving child 0 at its full 150px! And child 1 refits taller at 90px.
    auto measure = [](size_t, double cw, double) -> Size2D {
      if (cw > 0.0 && cw < 120.0)
        return {cw, 44.0};
      return {150.0, 22.0};
    };
    auto r = layout_flex(row_box, false, {240, 100}, false, false, 3.0, kids,
                         measure);
    CHECK(!r.overflows_main_axis, "reverse shrink resolves deficit");
    CHECK(near(r.exact_frames[0].width, 150.0) &&
              near(r.exact_frames[0].height, 22.0),
          "child 0 keeps 150x22");
    CHECK(near(r.exact_frames[1].width, 90.0) &&
              near(r.exact_frames[1].height, 44.0),
          "child 1 shrinks first to 90 and refits height to 44");
    printf("    OK: §4 Rule 4 reverse shrink & Rule 6 width-before-height reflow\n");
  }

  // Cumulative pixel rounding check (no seam between three equal 1/3 fills on 390pt @ 3x)
  {
    BoxSpec row_box = make_box({SizeTag::Fill, 1}, {SizeTag::Fixed, 40});
    std::vector<FlexChildInput> kids = {
        {make_box({SizeTag::Fill, 1}, {SizeTag::Fill, 1}), {}},
        {make_box({SizeTag::Fill, 1}, {SizeTag::Fill, 1}), {}},
        {make_box({SizeTag::Fill, 1}, {SizeTag::Fill, 1}), {}},
    };
    auto r = layout_flex(row_box, false, {391, 40}, false, false, 3.0, kids,
                         nullptr);
    // Exact edges are 0, 130.333, 260.666, 391.0 -> rounded edges meet with 0 gap!
    CHECK(near(r.frames[0].x + r.frames[0].width, r.frames[1].x, 1e-6),
          "no seam between 0 and 1");
    CHECK(near(r.frames[1].x + r.frames[1].width, r.frames[2].x, 1e-6),
          "no seam between 1 and 2");
    CHECK(near(r.frames[2].x + r.frames[2].width, 391.0, 1e-6),
          "reaches exact outer edge 391.0");
    printf("    OK: §4 Rule 3 cumulative display-scale pixel rounding (zero seams)\n");
  }

  printf("==> ALL §4 LAYOUT UNIT TESTS PASSED!\n");
  return 0;
}
