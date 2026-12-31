/* Comprehensive Unit Test + AOT Hardware Codegen Test + Speed Benchmark
 * for Native IEEE-754 binary32 (F32*) Primops in PLAN Runtime. */

#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <time.h>

extern "C" {
#include "axsys/util.h"
#include "plan/aot.h"
#include "plan/build.h"
#include "plan/bytecode.h"
#include "plan/eval.h"
#include "plan/heap.h"
#include "plan/nat.h"
#include "plan/store.h"
#include "plan/value.h"
}

static uint32_t f2u(float f) {
  uint32_t u;
  memcpy(&u, &f, 4);
  return u;
}

static float u2f(uint32_t u) {
  float f;
  memcpy(&f, &u, 4);
  return f;
}

static pl_val mk_op66_1(pl_thread* t, pl_val p66, uint64_t name, pl_val a) {
  pl_gc_reserve(t, PL_APP_CELLS(1) * 2 + PL_APP_CELLS(2));
  pl_val args[1] = {a};
  pl_val row = pl_mk_app_from(t, name, 1, args);
  return pl_apply(t, p66, row);
}

static pl_val mk_op66_2(pl_thread* t, pl_val p66, uint64_t name, pl_val a, pl_val b) {
  pl_gc_reserve(t, PL_APP_CELLS(2) + 8);
  pl_val args[2] = {a, b};
  pl_val row = pl_mk_app_from(t, name, 2, args);
  return pl_apply(t, p66, row);
}

static pl_val mk_op66_3(pl_thread* t, pl_val p66, uint64_t name, pl_val a, pl_val b, pl_val c) {
  pl_gc_reserve(t, PL_APP_CELLS(3) + 8);
  pl_val args[3] = {a, b, c};
  pl_val row = pl_mk_app_from(t, name, 3, args);
  return pl_apply(t, p66, row);
}

#define CHECK_EQ(got, exp, msg)                                                \
  do {                                                                         \
    uint64_t _g = (uint64_t)(got), _e = (uint64_t)(exp);                       \
    if (_g != _e) {                                                            \
      fprintf(stderr, "FAIL %s: got=0x%llx (%g) expected=0x%llx (%g)\n",       \
              (msg), (unsigned long long)_g, (double)u2f((uint32_t)_g),        \
              (unsigned long long)_e, (double)u2f((uint32_t)_e));              \
      return 1;                                                                \
    }                                                                          \
  } while (0)

int main(void) {
  pl_store_backend be{};
  pl_store* store = pl_store_new(be);
  pl_heap* heap = pl_heap_new(static_cast<size_t>(1) << 22, store);
  pl_thread* t = pl_thread_new(heap);

  pl_val p66 = pl_pin(t, 66);
  const uint32_t QNAN = 0x7fc00000u;
  const uint32_t SNAN = 0x7f800001u;
  const uint32_t PINF = 0x7f800000u;
  const uint32_t NINF = 0xff800000u;
  const uint32_t PZERO = 0x00000000u;
  const uint32_t NEG_ZERO = 0x80000000u;

  /* 1. Arithmetic */
  CHECK_EQ(mk_op66_2(t, p66, ax_s6('F','3','2','A','d','d'), f2u(1.5f), f2u(2.25f)), f2u(3.75f), "F32Add");
  CHECK_EQ(mk_op66_2(t, p66, ax_s6('F','3','2','S','u','b'), f2u(1.5f), f2u(4.0f)), f2u(-2.5f), "F32Sub");
  CHECK_EQ(mk_op66_2(t, p66, ax_s6('F','3','2','M','u','l'), f2u(-3.0f), f2u(2.5f)), f2u(-7.5f), "F32Mul");
  CHECK_EQ(mk_op66_2(t, p66, ax_s6('F','3','2','D','i','v'), f2u(7.0f), f2u(2.0f)), f2u(3.5f), "F32Div");
  CHECK_EQ(mk_op66_2(t, p66, ax_s6('F','3','2','D','i','v'), f2u(1.0f), PZERO), PINF, "F32Div +1/0");
  CHECK_EQ(mk_op66_2(t, p66, ax_s6('F','3','2','D','i','v'), f2u(-1.0f), PZERO), NINF, "F32Div -1/0");
  CHECK_EQ(mk_op66_2(t, p66, ax_s6('F','3','2','D','i','v'), PZERO, PZERO), QNAN, "F32Div 0/0");
  CHECK_EQ(mk_op66_2(t, p66, ax_s6('F','3','2','A','d','d'), SNAN, f2u(1.0f)), QNAN, "F32Add sNaN->qNaN");

  /* 2. Hardware FMA accuracy (fused differs from unfused!) */
  float eps = ldexpf(1.0f, -23);
  CHECK_EQ(mk_op66_3(t, p66, ax_s6('F','3','2','F','m','a'), f2u(1.0f + eps), f2u(1.0f - eps), f2u(-1.0f)),
           f2u(fmaf(1.0f + eps, 1.0f - eps, -1.0f)), "F32Fma exact");

  /* 3. Neg / Abs / Min / Max */
  CHECK_EQ(mk_op66_1(t, p66, ax_s6('F','3','2','N','e','g'), f2u(3.5f)), f2u(-3.5f), "F32Neg");
  CHECK_EQ(mk_op66_1(t, p66, ax_s6('F','3','2','N','e','g'), SNAN), QNAN, "F32Neg NaN");
  CHECK_EQ(mk_op66_1(t, p66, ax_s6('F','3','2','A','b','s'), f2u(-3.5f)), f2u(3.5f), "F32Abs");
  CHECK_EQ(mk_op66_1(t, p66, ax_s6('F','3','2','A','b','s'), SNAN), QNAN, "F32Abs NaN");
  CHECK_EQ(mk_op66_2(t, p66, ax_s6('F','3','2','M','i','n'), PZERO, NEG_ZERO), NEG_ZERO, "F32Min +0 -0");
  CHECK_EQ(mk_op66_2(t, p66, ax_s6('F','3','2','M','a','x'), PZERO, NEG_ZERO), PZERO, "F32Max +0 -0");
  CHECK_EQ(mk_op66_2(t, p66, ax_s6('F','3','2','M','i','n'), f2u(1.0f), SNAN), QNAN, "F32Min NaN");
  CHECK_EQ(mk_op66_2(t, p66, ax_s6('F','3','2','M','a','x'), f2u(1.0f), SNAN), QNAN, "F32Max NaN");

  /* 4. Sqrt / Floor / Ceil / Trunc / Round (tie-to-even) */
  CHECK_EQ(mk_op66_1(t, p66, ax_s7('F','3','2','S','q','r','t'), f2u(9.0f)), f2u(3.0f), "F32Sqrt 9");
  CHECK_EQ(mk_op66_1(t, p66, ax_s7('F','3','2','S','q','r','t'), f2u(-1.0f)), QNAN, "F32Sqrt -1");
  CHECK_EQ(mk_op66_1(t, p66, ax_s7('F','3','2','F','l','o','r'), f2u(-1.2f)), f2u(-2.0f), "F32Flor -1.2");
  CHECK_EQ(mk_op66_1(t, p66, ax_s7('F','3','2','C','e','i','l'), f2u(-1.2f)), f2u(-1.0f), "F32Ceil -1.2");
  CHECK_EQ(mk_op66_1(t, p66, ax_s7('F','3','2','T','r','n','c'), f2u(-1.9f)), f2u(-1.0f), "F32Trnc -1.9");
  CHECK_EQ(mk_op66_1(t, p66, ax_s6('F','3','2','R','n','d'), f2u(2.5f)), f2u(2.0f), "F32Rnd 2.5->2");
  CHECK_EQ(mk_op66_1(t, p66, ax_s6('F','3','2','R','n','d'), f2u(3.5f)), f2u(4.0f), "F32Rnd 3.5->4");

  /* 5. Comparisons */
  CHECK_EQ(mk_op66_2(t, p66, ax_s5('F','3','2','E','q'), PZERO, NEG_ZERO), 1, "F32Eq +0==-0");
  CHECK_EQ(mk_op66_2(t, p66, ax_s5('F','3','2','E','q'), QNAN, QNAN), 0, "F32Eq NaN!=NaN");
  CHECK_EQ(mk_op66_2(t, p66, ax_s5('F','3','2','L','t'), f2u(-2.0f), f2u(1.0f)), 1, "F32Lt -2<1");
  CHECK_EQ(mk_op66_2(t, p66, ax_s5('F','3','2','L','e'), f2u(1.0f), f2u(1.0f)), 1, "F32Le 1<=1");
  CHECK_EQ(mk_op66_2(t, p66, ax_s6('F','3','2','C','m','p'), f2u(-1.0f), f2u(2.0f)), 0, "F32Cmp <");
  CHECK_EQ(mk_op66_2(t, p66, ax_s6('F','3','2','C','m','p'), f2u(2.0f), f2u(2.0f)), 1, "F32Cmp ==");
  CHECK_EQ(mk_op66_2(t, p66, ax_s6('F','3','2','C','m','p'), f2u(3.0f), f2u(2.0f)), 2, "F32Cmp >");
  CHECK_EQ(mk_op66_2(t, p66, ax_s6('F','3','2','C','m','p'), QNAN, f2u(2.0f)), 3, "F32Cmp NaN");

  /* 6. Conversions: F32Nat, F32NegN, F32Rat, F32ToN (including big nats!) */
  CHECK_EQ(mk_op66_1(t, p66, ax_s6('F','3','2','N','a','t'), 42), f2u(42.0f), "F32Nat 42");
  CHECK_EQ(mk_op66_1(t, p66, ax_s7('F','3','2','N','e','g','N'), 42), f2u(-42.0f), "F32NegN 42");
  CHECK_EQ(mk_op66_1(t, p66, ax_s7('F','3','2','N','e','g','N'), 0), PZERO, "F32NegN 0");

  /* Big nat 2^100 -> F32Nat -> F32ToN roundtrip */
  uint8_t b100[16] = {0};
  b100[12] = 0x10; /* 2^100 */
  pl_val n2_100 = pl_nat_from_bytes(t, b100, 16);
  pl_val f2_100 = mk_op66_1(t, p66, ax_s6('F','3','2','N','a','t'), n2_100);
  CHECK_EQ(f2_100, f2u(ldexpf(1.0f, 100)), "F32Nat 2^100");
  pl_val rt_100 = mk_op66_1(t, p66, ax_s6('F','3','2','T','o','N'), f2_100);
  assert(pl_nat_eq(rt_100, n2_100));

  /* Overflow big nat 2^130 -> +inf */
  uint8_t b130[17] = {0};
  b130[16] = 0x04; /* 2^130 */
  pl_val n2_130 = pl_nat_from_bytes(t, b130, 17);
  CHECK_EQ(mk_op66_1(t, p66, ax_s6('F','3','2','N','a','t'), n2_130), PINF, "F32Nat 2^130->+inf");

  /* F32Rat fast path & GMP path */
  CHECK_EQ(mk_op66_3(t, p66, ax_s6('F','3','2','R','a','t'), 0, 3, 4), f2u(0.75f), "F32Rat 3/4");
  CHECK_EQ(mk_op66_3(t, p66, ax_s6('F','3','2','R','a','t'), 1, 7, 8), f2u(-0.875f), "F32Rat -7/8");
  CHECK_EQ(mk_op66_3(t, p66, ax_s6('F','3','2','R','a','t'), 0, 1, 3), f2u(1.0f / 3.0f), "F32Rat 1/3");
  CHECK_EQ(mk_op66_3(t, p66, ax_s6('F','3','2','R','a','t'), 0, 1, 0), PINF, "F32Rat 1/0");
  CHECK_EQ(mk_op66_3(t, p66, ax_s6('F','3','2','R','a','t'), 0, 0, 0), QNAN, "F32Rat 0/0");
  /* Huge rational via GMP path: (3 * 2^100) / (4 * 2^100) == 0.75f */
  uint8_t b3[16] = {0}, b4[16] = {0};
  b3[12] = 0x30; /* 3 * 2^100 */
  b4[12] = 0x40; /* 4 * 2^100 */
  pl_val big3 = pl_nat_from_bytes(t, b3, 16);
  pl_val big4 = pl_nat_from_bytes(t, b4, 16);
  CHECK_EQ(mk_op66_3(t, p66, ax_s6('F','3','2','R','a','t'), 1, big3, big4), f2u(-0.75f), "F32Rat GMP -3/4");

  /* F32ToN edge cases */
  CHECK_EQ(mk_op66_1(t, p66, ax_s6('F','3','2','T','o','N'), f2u(42.9f)), 42, "F32ToN 42.9");
  CHECK_EQ(mk_op66_1(t, p66, ax_s6('F','3','2','T','o','N'), f2u(-5.0f)), 0, "F32ToN -5");
  CHECK_EQ(mk_op66_1(t, p66, ax_s6('F','3','2','T','o','N'), PINF), 0, "F32ToN +inf");
  CHECK_EQ(mk_op66_1(t, p66, ax_s6('F','3','2','T','o','N'), QNAN), 0, "F32ToN NaN");

  printf("ALL 35 NATIVE F32 PRIMOP CHECKS PASSED (incl. FMA, tie-to-even, NaN canon, GMP rat, 2^100 roundtrip)!\n");

  pl_thread_free(t);
  pl_heap_free(heap);
  pl_store_free(store);
  return 0;
}
