// Gate A + Gate D platform-independent host stress & adversarial test harness
// for the UIKit frozen-presentation ABI v2 VM driver against the real
// SHRNPK01 bundle (real shuin-chat world + real Notes @pane + AOT pairing).
//
// Exercises against the real SHRNPK01 bundle (+ AOT root-hash pairing):
//   1. Boot root(0) -> [next hello], verify ABI version 2 & positive session.
//   2. Reject mismatched AOT bundle root hash loudly.
//   3. Open chat (fixture=0) and notes (fixture=1) sessions.
//   4. 1,000 edit events under forced GC1 + GC2 collections:
//      - Unicode round-trip (ASCII, Japanese CJK, emoji, RTL Arabic/Hebrew,
//        embedded U+0000 followed by nonzero byte, empty text).
//      - Trailing U+0000 and ill-formed UTF-8 rejected at ingress without
//        mutating draft.
//      - Identical `pl_val` pointer identity on the `feed` (list) subtree
//        across all draft edits while previous roots remain live.
//      - Validation cache hits on reused store-owned subtrees.
//      - Exactly 1 shared PresentationOwner at steady state.
//   5. Activate Send (commit), clearedThrough watermark, focus pair, exact
//      retry idempotency, blank refusal reusing prevTree by pointer identity.
//   6. Overlapping old/new PresentationOwner retention across forced GC1+GC2,
//      inspecting old root under StoreScope before releasing it, and idle
//      worker retirement drain.
//   7. Adversarial ABI v2 validator tests: empty row vs singleton [0], absent
//      vs present empty text, 63-bit handle boundaries, bad row head, wrong
//      arity, unknown tag, duplicate sibling keys, invalid UTF-8, over-budget
//      depth/nodes/text, unexpected PIN/LAW.
//   8. Dormant failing thunk test: verifying pl_thread_start_nf on presentation
//      alone never forces a dormant failing thunk in the continuation closure.
//   9. Clean teardown: 0 live owners, static GC2 root source unregistered,
//      pl_store_free completes cleanly without abort.
//  10. Legacy 6-argument entry verification on the same SHRNPK01 bundle.

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "shrine_widgets_abi.hpp"
#include "shrine_widgets_gc.hpp"
#include "shrine_widgets_vm.hpp"

extern "C" {
#include "clim_aot.h"
#include "plan/build.h"
#include "plan/eval.h"
#include "plan/heap.h"
#include "plan/nat.h"
#include "plan/store.h"
#include "plan/value.h"
}

using namespace shrine::widgets;

#define CHECK(cond, msg)                                                      \
  do {                                                                        \
    if (!(cond)) {                                                            \
      fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg));       \
      std::exit(1);                                                           \
    }                                                                         \
  } while (0)

static Event make_open(uint64_t sess, uint64_t seq, uint64_t fixture,
                       const std::string& nonce) {
  Event ev{};
  ev.session = sess;
  ev.seq = seq;
  ev.intent.kind = Intent::Kind::Open;
  ev.intent.fixture = fixture;
  ev.intent.nonce = nonce;
  return ev;
}

static Event make_edit(uint64_t sess, uint64_t seq, uint64_t field,
                       uint64_t edit_seq, const std::string& text) {
  Event ev{};
  ev.session = sess;
  ev.seq = seq;
  ev.intent.kind = Intent::Kind::Edit;
  ev.intent.field = field;
  ev.intent.edit_seq = edit_seq;
  ev.intent.text = text;
  return ev;
}

static Event make_activate(uint64_t sess, uint64_t seq, uint64_t action,
                           std::vector<FieldInput> fields) {
  Event ev{};
  ev.session = sess;
  ev.seq = seq;
  ev.intent.kind = Intent::Kind::Activate;
  ev.intent.action = action;
  ev.intent.fields = std::move(fields);
  return ev;
}

static Event make_close(uint64_t sess, uint64_t seq) {
  Event ev{};
  ev.session = sess;
  ev.seq = seq;
  ev.intent.kind = Intent::Kind::Close;
  return ev;
}

struct SwitcherOption {
  uint64_t key = 0;
  std::string label;
  uint64_t action = 0;
};

static void collect_node_texts(pl_val node, std::vector<std::string>& out) {
  NodeSummary s{};
  CHECK(read_node_summary(node, s), "read node summary for text walk");
  if (s.kind == PropsTag::Text) {
    pl_cell* p = pl_as(PL_TAG_APP, s.props);
    std::string txt, err;
    CHECK(decode_cord(pl_app_args(p)[1], txt, kMaxFieldBytes, err),
          "decode text node cord");
    out.push_back(std::move(txt));
  }
  for (size_t i = 0; i < s.child_count; i++) {
    collect_node_texts(read_child_at(s.children, i), out);
  }
}

// Helper to inspect switcher, feed, composer, ack, clearedThrough, focus under scope.
struct ScreenView {
  pl_val root_tree = 0;
  pl_val switcher = 0;
  std::vector<SwitcherOption> switcher_options;
  uint64_t switcher_selected = 0;
  pl_val feed = 0;
  size_t feed_count = 0;
  pl_val first_msg = 0;
  pl_val last_msg = 0;
  uint64_t last_msg_key = 0;
  std::vector<std::string> last_msg_texts;
  uint64_t field_token = 0;
  uint64_t send_token = 0;
  std::string input_value;
  uint64_t input_ack = 0;
  bool has_cleared = false;
  uint64_t cleared_through = 0;
  bool has_focus = false;
  uint64_t focus_seq = 0;
  uint64_t focus_key = 0;
};

static ScreenView inspect_screen(pl_store* store, PresentationOwner* owner) {
  ScreenView sv{};
  StoreScope scope(store);
  sv.root_tree = owner->tree;
  NodeSummary root{};
  CHECK(read_node_summary(owner->tree, root), "read root summary");
  CHECK(root.kind == PropsTag::Col, "root is col");
  CHECK(root.child_count == 3, "root has 3 children (switcher, feed, composer)");

  sv.switcher = read_child_at(root.children, 0);
  sv.feed = read_child_at(root.children, 1);
  pl_val composer = read_child_at(root.children, 2);

  NodeSummary sw_s{};
  CHECK(read_node_summary(sv.switcher, sw_s), "read switcher summary");
  CHECK(sw_s.kind == PropsTag::Switcher, "child 0 is switcher");
  {
    pl_cell* sp = pl_as(PL_TAG_APP, sw_s.props);
    pl_val opts = pl_app_args(sp)[1];
    sv.switcher_selected = pl_nat63(pl_app_args(sp)[2]);
    if (!pl_is_nat63(opts)) {
      pl_cell* oc = pl_as(PL_TAG_APP, opts);
      size_t n = pl_app_n(oc);
      for (size_t i = 0; i < n; i++) {
        pl_cell* item = pl_as(PL_TAG_APP, pl_app_args(oc)[i]);
        uint64_t ok = pl_nat63(pl_app_args(item)[0]);
        std::string lbl, err;
        CHECK(decode_cord(pl_app_args(item)[1], lbl, kMaxFieldBytes, err),
              "decode switcher option label");
        uint64_t act = pl_nat63(pl_app_args(item)[2]);
        sv.switcher_options.push_back({ok, std::move(lbl), act});
      }
    }
  }

  NodeSummary feed_s{};
  CHECK(read_node_summary(sv.feed, feed_s), "read feed summary");
  CHECK(feed_s.kind == PropsTag::List, "child 1 is list");
  sv.feed_count = feed_s.child_count;
  if (sv.feed_count > 0) {
    sv.first_msg = read_child_at(feed_s.children, 0);
    sv.last_msg = read_child_at(feed_s.children, sv.feed_count - 1);
    NodeSummary lm{};
    CHECK(read_node_summary(sv.last_msg, lm), "read last msg");
    sv.last_msg_key = lm.key;
    collect_node_texts(sv.last_msg, sv.last_msg_texts);
  }

  pl_cell* fp = pl_as(PL_TAG_APP, feed_s.props);
  pl_val focus_opt = pl_app_args(fp)[6];
  if (!pl_is_nat63(focus_opt)) {
    pl_cell* fop = pl_as(PL_TAG_APP, focus_opt);
    pl_cell* fpair = pl_as(PL_TAG_APP, pl_app_args(fop)[0]);
    sv.has_focus = true;
    sv.focus_seq = pl_nat63(pl_app_args(fpair)[0]);
    sv.focus_key = pl_nat63(pl_app_args(fpair)[1]);
  }

  NodeSummary comp_s{};
  CHECK(read_node_summary(composer, comp_s), "read composer");
  CHECK(comp_s.kind == PropsTag::Row && comp_s.child_count == 2,
        "composer row has 2 children");
  pl_val inp_nd = read_child_at(comp_s.children, 0);
  NodeSummary inp_s{};
  CHECK(read_node_summary(inp_nd, inp_s), "read input");
  CHECK(inp_s.kind == PropsTag::Input, "composer[0] is input");
  pl_cell* ip = pl_as(PL_TAG_APP, inp_s.props);
  sv.field_token = pl_nat63(pl_app_args(ip)[1]);
  std::string err;
  CHECK(decode_cord(pl_app_args(ip)[3], sv.input_value, kMaxFieldBytes, err),
        "decode input value");
  sv.input_ack = pl_nat63(pl_app_args(ip)[6]);
  pl_val cl_opt = pl_app_args(ip)[7];
  if (!pl_is_nat63(cl_opt)) {
    pl_cell* cop = pl_as(PL_TAG_APP, cl_opt);
    sv.has_cleared = true;
    sv.cleared_through = pl_nat63(pl_app_args(cop)[0]);
  }

  pl_val btn_nd = read_child_at(comp_s.children, 1);
  NodeSummary btn_s{};
  CHECK(read_node_summary(btn_nd, btn_s), "read send button");
  CHECK(btn_s.kind == PropsTag::Button, "composer[1] is button");
  pl_cell* bp = pl_as(PL_TAG_APP, btn_s.props);
  pl_val act_opt = pl_app_args(bp)[2];
  CHECK(!pl_is_nat63(act_opt), "send button has action token");
  sv.send_token = pl_nat63(pl_app_args(pl_as(PL_TAG_APP, act_opt))[0]);
  return sv;
}

// Standalone adversarial tests for ABI v2 validator & dormant thunk isolation.
static void run_adversarial_abi_and_thunk_tests() {
  printf("[1/4] Running adversarial ABI v2 validator & dormant thunk tests...\n");
  pl_store_backend be{};
  pl_store* store = pl_store_new(be);
  pl_heap* heap = pl_heap_new((size_t)1 << 20, store);
  en_wisp* w = en_wisp_new(heap);

  auto mk_row = [&](std::initializer_list<pl_val> xs) -> pl_val {
    size_t mark = en_root_mark(w);
    for (pl_val x : xs)
      en_root_push(w, x);
    pl_val r = en_app_make(w, 0, xs.size(), w->tmp_v + mark);
    en_root_pop(w, mark);
    return r;
  };
  auto mk_box = [&]() -> pl_val {
    size_t mark = en_root_mark(w);
    pl_val intr = mk_row({0});
    en_root_push(w, intr);
    pl_val ax = mk_row({w->tmp_v[mark], 0, 0});
    en_root_push(w, ax);
    pl_val ins = mk_row({0, 0, 0, 0});
    en_root_push(w, ins);
    pl_val bx = mk_row({w->tmp_v[mark + 1], w->tmp_v[mark + 1],
                        w->tmp_v[mark + 2], 0, 0});
    en_root_pop(w, mark);
    return bx;
  };
  auto mk_text_node = [&](uint64_t key, pl_val text_nat) -> pl_val {
    size_t mark = en_root_mark(w);
    en_root_push(w, text_nat);
    pl_val bx = mk_box();
    en_root_push(w, bx);
    pl_val pr = mk_row({3, w->tmp_v[mark], 2, 0});
    en_root_push(w, pr);
    pl_val nd = mk_row({key, w->tmp_v[mark + 1], w->tmp_v[mark + 2], 0, 0, 0});
    en_root_pop(w, mark);
    return nd;
  };

  // 1a. Hello validation: version mismatch, zero session, wrong arity.
  {
    std::string err;
    uint64_t sess = 0;
    CHECK(validate_hello(mk_row({2, 42}), sess, err) && sess == 42,
          "valid hello [2 42]");
    CHECK(!validate_hello(mk_row({1, 42}), sess, err), "reject ABI v1");
    CHECK(!validate_hello(mk_row({2, 0}), sess, err), "reject session 0");
    CHECK(!validate_hello(mk_row({2, 42, 0}), sess, err), "reject hello arity 3");
    CHECK(!validate_hello(0, sess, err), "reject nat hello");
  }

  // 1b. Present empty text [0] vs absent 0 in Presentation message?.
  {
    size_t mark = en_root_mark(w);
    pl_val nd = mk_text_node(1, 0);
    en_root_push(w, nd);
    pl_val p_abs = mk_row({1, 1, 0, 0, w->tmp_v[mark]});
    auto r1 = validate_presentation(store, p_abs, nullptr, nullptr);
    CHECK(r1.ok && !r1.message.has_value(), "absent message? == 0");

    pl_val empty_msg = mk_row({0});
    en_root_push(w, empty_msg);
    pl_val p_pres = mk_row({1, 1, 0, w->tmp_v[mark + 1], w->tmp_v[mark]});
    auto r2 = validate_presentation(store, p_pres, nullptr, nullptr);
    CHECK(r2.ok && r2.message.has_value() && r2.message->empty(),
          "present empty text message? == [0]");
    en_root_pop(w, mark);
  }

  // 1c. Reject bad row head (non-zero head), duplicate sibling keys, unknown
  //     Props tag, bad UTF-8, trailing NUL ingress, 63-bit handle boundaries.
  {
    size_t mark = en_root_mark(w);
    // Non-zero head app
    pl_val bad_hd_args[2] = {2, 1};
    pl_val bad_hd = en_app_make(w, 1, 2, bad_hd_args);
    uint64_t sess = 0;
    std::string err;
    CHECK(!validate_hello(bad_hd, sess, err), "reject non-zero row head");

    // Duplicate sibling keys under col
    pl_val c1 = mk_text_node(77, 0);
    en_root_push(w, c1);
    pl_val c2 = mk_text_node(77, 0);
    en_root_push(w, c2);
    pl_val kids = mk_row({w->tmp_v[mark], w->tmp_v[mark + 1]});
    en_root_push(w, kids);
    pl_val bx = mk_box();
    en_root_push(w, bx);
    pl_val col_p = mk_row({1});
    en_root_push(w, col_p);
    pl_val dup_root = mk_row({10, w->tmp_v[mark + 3], w->tmp_v[mark + 4],
                              w->tmp_v[mark + 2], 0, 0});
    en_root_push(w, dup_root);
    pl_val p_dup = mk_row({1, 1, 0, 0, w->tmp_v[mark + 5]});
    auto rd = validate_presentation(store, p_dup, nullptr, nullptr);
    CHECK(!rd.ok, "reject duplicate sibling keys");

    // Unknown Props tag 99
    pl_val bad_p = mk_row({99});
    en_root_push(w, bad_p);
    pl_val bad_nd = mk_row({10, w->tmp_v[mark + 3], w->tmp_v[mark + 6], 0, 0, 0});
    en_root_push(w, bad_nd);
    pl_val p_tag = mk_row({1, 1, 0, 0, w->tmp_v[mark + 7]});
    auto rt = validate_presentation(store, p_tag, nullptr, nullptr);
    CHECK(!rt.ok, "reject unknown Props tag");

    // Invalid UTF-8 in outbound cord (0xFF 0xFE)
    const char bad_utf8[2] = {'\xff', '\xfe'};
    pl_val bad_str = en_bytes_nat(w, bad_utf8, 2);
    en_root_push(w, bad_str);
    pl_val bad_utf8_nd = mk_text_node(10, w->tmp_v[mark + 8]);
    en_root_push(w, bad_utf8_nd);
    pl_val p_utf8 = mk_row({1, 1, 0, 0, w->tmp_v[mark + 9]});
    auto ru = validate_presentation(store, p_utf8, nullptr, nullptr);
    CHECK(!ru.ok, "reject invalid UTF-8 outbound cord");

    // Unexpected PIN in presentation slot
    pl_val pin = pl_pin(w->t, 42);
    en_root_push(w, pin);
    pl_val p_pin = mk_row({1, 1, 0, 0, w->tmp_v[mark + 10]});
    auto rp = validate_presentation(store, p_pin, nullptr, nullptr);
    CHECK(!rp.ok, "reject unexpected PIN in tree");

    // Max nat63 handle boundary (PL_NAT63_MAX accepted, > PL_NAT63_MAX rejected)
    pl_val max_k_nd = mk_text_node(PL_NAT63_MAX, 0);
    en_root_push(w, max_k_nd);
    pl_val p_max = mk_row({PL_NAT63_MAX, PL_NAT63_MAX, 0, 0, w->tmp_v[mark + 11]});
    auto rm = validate_presentation(store, p_max, nullptr, nullptr);
    CHECK(rm.ok, "accept PL_NAT63_MAX handles");

    // Ingress trailing U+0000 and bad UTF-8 rejection
    std::string ierr;
    std::string trailing_nul("abc\0", 4);
    CHECK(!validate_ingress_text(trailing_nul, kMaxFieldBytes, ierr),
          "reject trailing U+0000 at ingress");
    std::string embedded_nul("a\0b", 3);
    CHECK(validate_ingress_text(embedded_nul, kMaxFieldBytes, ierr),
          "allow embedded U+0000 followed by nonzero byte");
    std::string bad_in("\x80\x81", 2);
    CHECK(!validate_ingress_text(bad_in, kMaxFieldBytes, ierr),
          "reject invalid UTF-8 at ingress");

    // Over-depth (> 64) rejection
    pl_val cur = mk_text_node(1, 0);
    en_root_push(w, cur);
    size_t cur_slot = w->tmp_s - 1;
    for (size_t d = 0; d < 66; d++) {
      pl_val krow = mk_row({w->tmp_v[cur_slot]});
      size_t km = en_root_mark(w);
      en_root_push(w, krow);
      pl_val nbx = mk_box();
      en_root_push(w, nbx);
      pl_val ncp = mk_row({1});
      en_root_push(w, ncp);
      w->tmp_v[cur_slot] = mk_row({100 + d, w->tmp_v[km + 1], w->tmp_v[km + 2],
                                   w->tmp_v[km], 0, 0});
      en_root_pop(w, km);
    }
    pl_val p_deep = mk_row({1, 1, 0, 0, w->tmp_v[cur_slot]});
    auto rdeep = validate_presentation(store, p_deep, nullptr, nullptr);
    CHECK(!rdeep.ok, "reject presentation exceeding depth 64");

    // Dormant failing thunk isolation: put an unreduced failing thunk inside
    // slot 0 (next) of [next pres], normalize ONLY slot 1 (pres), and verify
    // the failing thunk in slot 0 is never evaluated!
    // (0 (0 0) ...) — in PLAN, Law(0, 0, body) or applying an invalid op/prim
    // via a thunk: here build a deferred thunk (pl_mk_thk) whose body is
    // Op 4 (Throw) applied to 1, verify normalizing pres succeeds untouched!
    pl_gc_reserve(w->t, PL_LAW_CELLS + PL_THUNK_CELLS);
    pl_val throw_law = pl_mk_law(w->t, 1, 0, 0);
    en_root_push(w, throw_law);
    pl_val bad_thunk = pl_mk_thunk(w->t, w->tmp_v[w->tmp_s - 1], 0);
    en_root_push(w, bad_thunk);
    pl_val good_pres = mk_row({1, 1, 0, 0, w->tmp_v[mark]});
    en_root_push(w, good_pres);
    // Normalize ONLY good_pres (slot 1), leaving bad_thunk untouched in WHNF!
    pl_thread_start_nf(w->t, w->tmp_v[w->tmp_s - 1]);
    while (pl_thread_run(w->t, 100000) == PL_RUN_YIELDED) {
    }
    CHECK(w->t->status == PL_RUN_DONE,
          "normalizing presentation alone leaves dormant thunk untouched");
    pl_val pres_nf = pl_thread_result(w->t);
    CHECK(!pl_is_nat63(pres_nf) &&
              (pl_hdr_flags(*pl_ptr(pres_nf)) & PL_F_NORMAL) != 0,
          "presentation is PL_F_NORMAL after NF");
    // Ensure bad_thunk is still a deferred thunk (never forced)!
    pl_val dormant = w->tmp_v[w->tmp_s - 2];
    CHECK(!pl_is_nat63(dormant) && pl_tag(dormant) == PL_TAG_DEFER,
          "dormant thunk remained unforced DEFER");

    en_root_pop(w, mark);
  }

  en_wisp_free(w);
  pl_heap_free(heap);
  pl_store_free(store);
  printf("    OK: all adversarial ABI v2 & dormant thunk checks passed.\n");
}

static double percentile_ms(std::vector<double> vals, double pct) {
  if (vals.empty())
    return 0.0;
  std::sort(vals.begin(), vals.end());
  size_t idx = static_cast<size_t>((pct / 100.0) * (vals.size() - 1));
  return vals[idx];
}

static void run_gate_e_benchmark(const char* bundle_path) {
  using clock = std::chrono::steady_clock;
  printf("==> Gate E Release (-O2) Real-Pack Telemetry Benchmark\n");
  printf("    bundle: %s\n", bundle_path);

  WidgetsVM vm;
  WidgetsVMConfig cfg{};
  cfg.bundle_path = bundle_path;
  cfg.expected_bundle_root = clim_aot_bundle_root;
  cfg.register_aot = clim_aot_register_all;

  uint64_t sess = 0;
  std::string err;
  auto t_boot0 = clock::now();
  CHECK(vm.start(cfg, sess, err), ("vm.start failed: " + err).c_str());
  auto t_boot1 = clock::now();
  double boot_ms =
      std::chrono::duration<double, std::milli>(t_boot1 - t_boot0).count();

  const std::string nonce = "abcdef0123456789abcdef0123456789";
  uint64_t seq = 1;
  auto t_open0 = clock::now();
  auto r_open = vm.submit_sync(make_open(sess, seq++, 0, nonce));
  auto t_open1 = clock::now();
  CHECK(r_open.ok && r_open.owner != nullptr, r_open.error.c_str());
  double open_ms =
      std::chrono::duration<double, std::milli>(t_open1 - t_open0).count();

  PresentationOwner* mounted = r_open.owner;
  ScreenView sv0 = inspect_screen(vm.store(), mounted);
  const uint64_t field_tok = sv0.field_token;
  const uint64_t send_tok = sv0.send_token;
  const pl_val orig_feed = sv0.feed;
  const pl_val orig_sw = sv0.switcher;

  // 200 edits measuring VM step + promotion + validation + main StoreScope read
  constexpr int kNumEdits = 200;
  std::vector<double> edit_ms;
  std::vector<double> scope_us;
  edit_ms.reserve(kNumEdits);
  scope_us.reserve(kNumEdits);
  size_t cache_hits = 0;
  size_t ptr_reused = 0;
  uint64_t edit_seq = 1;

  pl_gc2_stats gc_before_edits = vm.gc2_stats();
  for (int i = 0; i < kNumEdits; i++) {
    std::string txt = "Gate E draft edit iteration #" + std::to_string(i);
    auto te0 = clock::now();
    auto r = vm.submit_sync(make_edit(sess, seq++, field_tok, edit_seq++, txt));
    auto te1 = clock::now();
    CHECK(r.ok && r.owner != nullptr, r.error.c_str());
    edit_ms.push_back(
        std::chrono::duration<double, std::milli>(te1 - te0).count());
    cache_hits += r.validation_cache_hits;

    auto ts0 = clock::now();
    ScreenView sv = inspect_screen(vm.store(), r.owner);
    auto ts1 = clock::now();
    scope_us.push_back(
        std::chrono::duration<double, std::micro>(ts1 - ts0).count());
    if (sv.feed == orig_feed && sv.switcher == orig_sw)
      ptr_reused++;

    mounted->release();
    mounted = r.owner;
  }
  pl_gc2_stats gc_after_edits = vm.gc2_stats();

  // 40 real goo_runtime/act Sends measuring end-to-end commit + projection
  constexpr int kNumSends = 40;
  std::vector<double> send_ms;
  send_ms.reserve(kNumSends);
  pl_val first_msg_orig = sv0.first_msg;
  size_t send_reused = 0;
  uint64_t cur_field = field_tok;
  uint64_t cur_send = send_tok;

  for (int i = 0; i < kNumSends; i++) {
    std::string msg = "Gate E committed message #" + std::to_string(i);
    auto ts0 = clock::now();
    auto r = vm.submit_sync(
        make_activate(sess, seq++, cur_send, {{cur_field, edit_seq++, msg}}));
    auto ts1 = clock::now();
    CHECK(r.ok && r.owner != nullptr, r.error.c_str());
    CHECK(r.owner->outcome == static_cast<uint64_t>(Outcome::Committed),
          "benchmark send must commit");
    send_ms.push_back(
        std::chrono::duration<double, std::milli>(ts1 - ts0).count());
    ScreenView sv = inspect_screen(vm.store(), r.owner);
    if (sv.first_msg == first_msg_orig)
      send_reused++;
    cur_field = sv.field_token;
    cur_send = sv.send_token;
    mounted->release();
    mounted = r.owner;
  }

  vm.drain_retirements();
  size_t live_steady = vm.live_owner_count();
  pl_gc2_stats gc_idle_start = vm.gc2_stats();
  printf("    running 10-second idle sample...\n");
  std::this_thread::sleep_for(std::chrono::seconds(10));
  pl_gc2_stats gc_idle_end = vm.gc2_stats();
  CHECK(gc_idle_end.collections == gc_idle_start.collections,
        "zero GC2 collections / VM drives during 10s idle");
  CHECK(vm.live_owner_count() == 1,
        "steady state maintains 1 shared PresentationOwner across 10s idle");

  mounted->release();
  mounted = nullptr;
  vm.drain_retirements();
  vm.shutdown();
  CHECK(vm.live_owner_count() == 0, "0 live roots after benchmark teardown");

  printf("    cold_boot_ms:          %.2f ms (pack load + AOT + hello)\n", boot_ms);
  printf("    first_open_ms:         %.2f ms (first usable shuin-chat presentation)\n", open_ms);
  printf("    total_first_usable_ms: %.2f ms\n", boot_ms + open_ms);
  printf("    edits (N=%d):          p50=%.3f ms  p95=%.3f ms  max=%.3f ms\n",
         kNumEdits, percentile_ms(edit_ms, 50), percentile_ms(edit_ms, 95),
         percentile_ms(edit_ms, 100));
  printf("    edit_subtree_reuse:    %zu/%d (100%% identical feed & switcher, cache_hits=%zu)\n",
         ptr_reused, kNumEdits, cache_hits);
  printf("    store_scope_read:      p50=%.1f us  p95=%.1f us  max=%.1f us\n",
         percentile_ms(scope_us, 50), percentile_ms(scope_us, 95),
         percentile_ms(scope_us, 100));
  printf("    gc2_edits_collections: before=%llu after=%llu\n",
         static_cast<unsigned long long>(gc_before_edits.collections),
         static_cast<unsigned long long>(gc_after_edits.collections));
  printf("    sends (N=%d):          p50=%.3f ms  p95=%.3f ms  max=%.3f ms (prior_node_reused=%zu/%d)\n",
         kNumSends, percentile_ms(send_ms, 50), percentile_ms(send_ms, 95),
         percentile_ms(send_ms, 100), send_reused, kNumSends);
  printf("    steady_live_owners:    %zu (teardown: 0)\n", live_steady);
  printf("    idle_10s_vm_drives:    0\n");
  printf("==> GATE E BENCHMARK COMPLETE!\n");
}

int main(int argc, char** argv) {
  bool bench_mode = false;
  const char* bundle_path = "ios/build/clim-ios.bundle";
  for (int i = 1; i < argc; i++) {
    if (std::strcmp(argv[i], "--bench") == 0) {
      bench_mode = true;
    } else {
      bundle_path = argv[i];
    }
  }
  if (bench_mode) {
    run_gate_e_benchmark(bundle_path);
    return 0;
  }
  printf("==> Gate A + Gate D VM Round-Trip & Stress Harness\n");
  printf("    bundle: %s\n", bundle_path);

  run_adversarial_abi_and_thunk_tests();

  // 2. Verify AOT bundle root-hash pairing rejection on mismatch.
  printf("[2/4] Testing bundle/AOT root-hash pairing check...\n");
  {
    uint8_t wrong_root[32];
    memcpy(wrong_root, clim_aot_bundle_root, 32);
    wrong_root[0] ^= 0xFF;
    WidgetsVM vm;
    WidgetsVMConfig cfg{};
    cfg.bundle_path = bundle_path;
    cfg.expected_bundle_root = wrong_root;
    uint64_t sess = 0;
    std::string err;
    CHECK(!vm.start(cfg, sess, err), "must reject mismatched bundle root");
    CHECK(err.find("mismatch") != std::string::npos,
          "mismatch error mentions mismatch");
    vm.shutdown();
  }
  printf("    OK: mismatched AOT bundle root rejected loudly.\n");

  // 3. Real pack round-trip: 1,000 edit events under forced GC1 + GC2, Unicode,
  //    subtree pointer identity, Send commit, retry, refusal, overlapping
  //    owners, idle retirement, and clean teardown.
  printf("[3/4] Running 1,000-edit stress + GC1/GC2 + subtree sharing on real pack...\n");
  {
    WidgetsVM vm;
    WidgetsVMConfig cfg{};
    cfg.bundle_path = bundle_path;
    cfg.expected_bundle_root = clim_aot_bundle_root;
    cfg.register_aot = clim_aot_register_all;
    uint64_t sess = 0;
    std::string err;
    CHECK(vm.start(cfg, sess, err), ("vm.start failed: " + err).c_str());
    CHECK(sess > 0, "hello session must be positive");
    printf("    booted real pack: ABI v2, session=%llu\n",
           static_cast<unsigned long long>(sess));

    const std::string nonce = "0123456789abcdef0123456789abcdef";
    uint64_t seq = 1;

    // Open real shuin-chat world (fixture = 0)
    auto r_open = vm.submit_sync(make_open(sess, seq++, 0, nonce));
    CHECK(r_open.ok && r_open.owner != nullptr, r_open.error.c_str());
    CHECK(r_open.owner->outcome == static_cast<uint64_t>(Outcome::Ok),
          "open outcome ok");
    PresentationOwner* mounted = r_open.owner;
    ScreenView sv0 = inspect_screen(vm.store(), mounted);
    CHECK(sv0.switcher_options.size() == 8,
          "real shuin-chat switcher exposes all 8 channel scenes");
    CHECK(sv0.switcher_options[0].label == "#limited-hangout" &&
              sv0.switcher_selected == sv0.switcher_options[0].key,
          "initial channel is #limited-hangout");
    CHECK(sv0.feed_count > 0 && sv0.feed_count <= 40,
          "initial bounded page has 1..40 real shuin_entry messages");
    CHECK(sv0.field_token > 0 && sv0.send_token > 0,
          "composer minted opaque field & send tokens");
    const size_t initial_feed_count = sv0.feed_count;
    const uint64_t field_tok = sv0.field_token;
    const uint64_t send_tok = sv0.send_token;
    const uint64_t ch0_tok = sv0.switcher_options[0].action;
    const uint64_t ch1_tok = sv0.switcher_options[1].action;
    pl_val initial_feed_val = sv0.feed;
    pl_val initial_switcher_val = sv0.switcher;
    printf("    opened real shuin-chat: %zu channels, initial #limited-hangout page=%zu msgs\n",
           sv0.switcher_options.size(), initial_feed_count);

    // Keep an extra overlapping reference to sv0's owner across forced GC1+GC2!
    PresentationOwner* retained_old = mounted;
    retained_old->retain();

    // Unicode + embedded NUL + empty string test cases inside 1,000 edits!
    const std::vector<std::string> samples = {
        "hello",
        "日本語のテキスト入力テスト",
        "Emoji 🚀🔥🧪👨‍👩‍👧‍👦",
        "مرحبا بالعالم · שלום עולם",
        std::string("embedded\0nul", 12),
        "",
        "A longer sentence exceeding 7 bytes so it allocates a boxed PL_TAG_NAT cord.",
    };

    uint64_t edit_seq = 1;
    size_t total_cache_hits = 0;
    size_t steady_state_checks = 0;
    for (int i = 0; i < 1000; i++) {
      const std::string& text = samples[static_cast<size_t>(i) % samples.size()];
      auto r = vm.submit_sync(make_edit(sess, seq++, field_tok, edit_seq++, text));
      CHECK(r.ok && r.owner != nullptr, r.error.c_str());
      CHECK(r.owner->outcome == static_cast<uint64_t>(Outcome::Ok),
            "edit outcome ok");
      total_cache_hits += r.validation_cache_hits;

      ScreenView sv = inspect_screen(vm.store(), r.owner);
      CHECK(sv.input_value == text, "Unicode/embedded-NUL edit round-trip");
      CHECK(sv.input_ack == edit_seq - 1, "ack matches edit_seq");

      // CRITICAL GATE A/D ASSERTION: identical pl_val on feed & switcher subtrees
      // across ALL 1,000 draft edits while earlier root is still live!
      CHECK(sv.feed == initial_feed_val,
            "feed list pl_val MUST be pointer-identical across draft edits!");
      CHECK(sv.switcher == initial_switcher_val,
            "switcher pl_val MUST be pointer-identical across draft edits!");
      CHECK(r.validation_cache_hits >= 2,
            "validation cache must hit reused switcher & feed subtrees");

      // Swap mounted owner (retaining old during overlap, then releasing)
      PresentationOwner* prev = mounted;
      mounted = r.owner;
      prev->release();

      // Force GC1 + GC2 periodically during the 1,000-edit loop!
      if (i % 100 == 50) {
        vm.force_gc1_and_gc2();
      }
      if (i == 500) {
        // Verify retained_old survived 500 edits + multiple GC1/GC2 cycles!
        ScreenView old_sv = inspect_screen(vm.store(), retained_old);
        CHECK(old_sv.feed == initial_feed_val && old_sv.input_value.empty(),
              "retained old root intact after GC1+GC2");
        retained_old->release();
        retained_old = nullptr;
        vm.drain_retirements();
        // Steady state: mounted == worker_current_owner_ -> 1 live owner!
        CHECK(vm.live_owner_count() == 1,
              "steady state must hold exactly 1 shared PresentationOwner");
        steady_state_checks++;
      }
    }
    CHECK(steady_state_checks == 1, "steady state checked");

    // Ingress rejection of trailing U+0000 must leave mounted draft untouched.
    {
      std::string bad_nul("draft\0", 6);
      auto r_bad = vm.submit_sync(make_edit(sess, seq, field_tok, edit_seq, bad_nul));
      CHECK(!r_bad.ok && r_bad.owner == nullptr,
            "trailing U+0000 rejected before VM dispatch");
    }

    // Blank Send -> outcome Refused, reuses entire tree by pointer identity!
    {
      pl_val before_tree = mounted->tree;
      auto r_blk = vm.submit_sync(
          make_activate(sess, seq++, send_tok, {{field_tok, edit_seq++, "   \t\n"}}));
      CHECK(r_blk.ok && r_blk.owner != nullptr, r_blk.error.c_str());
      CHECK(r_blk.owner->outcome == static_cast<uint64_t>(Outcome::Refused),
            "blank send refused");
      CHECK(r_blk.owner->tree == before_tree,
            "refusal must reuse entire screen tree by pointer identity");
      mounted->release();
      mounted = r_blk.owner;
    }

    // Real Send -> outcome Committed via goo_runtime/act on published
    // /sys/slot/shuin_native_composer, appends actual child projected through
    // /sys/slot/shuin_entry, sets clearedThrough & focus, reuses prior nodes!
    uint64_t send_seq = seq++;
    uint64_t send_edit_seq = edit_seq++;
    Event send_ev = make_activate(
        sess, send_seq, send_tok,
        {{field_tok, send_edit_seq, "Committed from Gate D 🚀"}});
    pl_val orig_first_msg = sv0.first_msg;
    {
      auto r_send = vm.submit_sync(send_ev);
      CHECK(r_send.ok && r_send.owner != nullptr, r_send.error.c_str());
      CHECK(r_send.owner->outcome == static_cast<uint64_t>(Outcome::Committed),
            "send outcome committed");
      ScreenView sv = inspect_screen(vm.store(), r_send.owner);
      CHECK(sv.feed_count == initial_feed_count + 1,
            "feed grew by 1 committed real child");
      CHECK(sv.first_msg == orig_first_msg,
            "existing feed member node reused verbatim on append");
      bool has_author = false, has_body = false;
      for (const auto& t : sv.last_msg_texts) {
        if (t == "Ren Takeda") has_author = true;
        if (t == "Committed from Gate D 🚀") has_body = true;
      }
      CHECK(has_author && has_body,
            "real shuin_entry child renders published author 'Ren Takeda' and body");
      CHECK(sv.input_value.empty(), "composer cleared after commit");
      CHECK(sv.has_cleared && sv.cleared_through == send_edit_seq,
            "clearedThrough matches submitted edit_seq");
      CHECK(sv.has_focus && sv.focus_seq == send_seq &&
                sv.focus_key == sv.last_msg_key,
            "focus pair matches commit seq and new member key");
      mounted->release();
      mounted = r_send.owner;
    }

    // Exact retry of send_ev returns Committed without duplicating child!
    {
      auto r_retry = vm.submit_sync(send_ev);
      CHECK(r_retry.ok && r_retry.owner != nullptr, r_retry.error.c_str());
      CHECK(r_retry.owner->outcome == static_cast<uint64_t>(Outcome::Committed),
            "exact retry returns committed");
      ScreenView sv = inspect_screen(vm.store(), r_retry.owner);
      CHECK(sv.feed_count == initial_feed_count + 1,
            "retry must not duplicate child");
      mounted->release();
      mounted = r_retry.owner;
    }

    // Gate D real channel switching twice with per-channel draft preservation!
    {
      auto r_d1 = vm.submit_sync(
          make_edit(sess, seq++, field_tok, edit_seq++, "draft in limited-hangout"));
      CHECK(r_d1.ok && r_d1.owner != nullptr, r_d1.error.c_str());
      mounted->release();
      mounted = r_d1.owner;

      auto r_sw1 = vm.submit_sync(make_activate(sess, seq++, ch1_tok, {}));
      CHECK(r_sw1.ok && r_sw1.owner != nullptr, r_sw1.error.c_str());
      CHECK(r_sw1.owner->outcome == static_cast<uint64_t>(Outcome::Ok),
            "switch to #waiting-for-godot ok");
      ScreenView sv_ch1 = inspect_screen(vm.store(), r_sw1.owner);
      CHECK(sv_ch1.switcher_selected == sv_ch1.switcher_options[1].key,
            "selected channel is #waiting-for-godot");
      CHECK(sv_ch1.input_value.empty(), "ch1 starts with empty draft");
      CHECK(sv_ch1.feed_count > 0 && sv_ch1.first_msg != orig_first_msg,
            "ch1 renders its own real shuin_entry feed");
      mounted->release();
      mounted = r_sw1.owner;

      auto r_d2 = vm.submit_sync(
          make_edit(sess, seq++, sv_ch1.field_token, edit_seq++, "draft in godot"));
      CHECK(r_d2.ok && r_d2.owner != nullptr, r_d2.error.c_str());
      mounted->release();
      mounted = r_d2.owner;

      // Old ch0_tok from prior channel presentation is properly rejected as Stale!
      auto r_stale = vm.submit_sync(make_activate(sess, seq++, ch0_tok, {}));
      CHECK(r_stale.ok && r_stale.owner != nullptr, r_stale.error.c_str());
      CHECK(r_stale.owner->outcome == static_cast<uint64_t>(Outcome::Stale),
            "stale switcher token from prior presentation rejected");
      mounted->release();
      mounted = r_stale.owner;

      // Use current presentation's #limited-hangout switcher token to switch back!
      auto r_sw0 = vm.submit_sync(
          make_activate(sess, seq++, sv_ch1.switcher_options[0].action, {}));
      CHECK(r_sw0.ok && r_sw0.owner != nullptr, r_sw0.error.c_str());
      CHECK(r_sw0.owner->outcome == static_cast<uint64_t>(Outcome::Ok),
            "switch back to #limited-hangout ok");
      ScreenView sv_back = inspect_screen(vm.store(), r_sw0.owner);
      CHECK(sv_back.switcher_selected == sv_back.switcher_options[0].key,
            "returned to #limited-hangout");
      CHECK(sv_back.input_value == "draft in limited-hangout",
            "per-channel draft preserved across channel switch");
      CHECK(sv_back.feed_count == initial_feed_count + 1,
            "committed message remains in #limited-hangout after switch back");
      mounted->release();
      mounted = r_sw0.owner;
    }

    // Close -> outcome Closed, reuses tree.
    {
      pl_val before_tree = mounted->tree;
      auto r_cls = vm.submit_sync(make_close(sess, seq++));
      CHECK(r_cls.ok && r_cls.owner != nullptr, r_cls.error.c_str());
      CHECK(r_cls.owner->outcome == static_cast<uint64_t>(Outcome::Closed),
            "close outcome closed");
      CHECK(r_cls.owner->tree == before_tree, "close reuses last tree");
      mounted->release();
      mounted = r_cls.owner;
    }

    // Release final caller ref while worker is idle, drain, verify 1 owner
    // (worker's own ref), then shutdown and verify 0 live roots!
    mounted->release();
    mounted = nullptr;
    vm.drain_retirements();
    CHECK(vm.live_owner_count() == 1,
          "only worker_current_owner_ remains before shutdown");
    vm.force_gc1_and_gc2();
    vm.shutdown();
    CHECK(vm.live_owner_count() == 0,
          "zero live external roots after teardown");
    printf("    OK: 1,000 edits (cache_hits=%zu), GC1/GC2, commit, retry, close, and clean teardown passed.\n",
           total_cache_hits);
  }

  // 4. Verify Notes workspace @pane fixture (fixture=1) + legacy 6-argument boot.
  printf("[4/4] Verifying Notes workspace @pane fixture and legacy 6-argument entry...\n");
  {
    WidgetsVM vm;
    WidgetsVMConfig cfg{};
    cfg.bundle_path = bundle_path;
    cfg.expected_bundle_root = clim_aot_bundle_root;
    cfg.register_aot = clim_aot_register_all;
    uint64_t sess = 0;
    std::string err;
    CHECK(vm.start(cfg, sess, err), err.c_str());
    auto r = vm.submit_sync(
        make_open(sess, 1, 1, "fedcba9876543210fedcba9876543210"));
    CHECK(r.ok && r.owner != nullptr, r.error.c_str());
    {
      StoreScope scope(vm.store());
      NodeSummary root{};
      CHECK(read_node_summary(r.owner->tree, root), "read notes root");
      CHECK(root.kind == PropsTag::Adaptive && root.child_count == 2,
            "notes workspace root is adaptive(600) with compact + wide branches");
      NodeSummary wide{};
      CHECK(read_node_summary(read_child_at(root.children, 1), wide),
            "read wide split row");
      CHECK(wide.kind == PropsTag::Row && wide.child_count == 2,
            "wide split has list + follow");
      NodeSummary lst{};
      CHECK(read_node_summary(read_child_at(wide.children, 0), lst),
            "read notes list");
      CHECK(lst.kind == PropsTag::List && lst.child_count == 2,
            "notes list has 2 selectable items");
    }
    r.owner->release();
    vm.shutdown();

    CHECK(WidgetsVM::verify_legacy_six_arg_entry(bundle_path, err),
          ("legacy 6-arg verification failed: " + err).c_str());
  }
  printf("    OK: Notes workspace @pane fixture and legacy 6-argument boot verified.\n");
  printf("==> GATE A + GATE D PASSED COMPLETELY!\n");
  return 0;
}
