"""Synthetic scaling benchmark generators and real-corpus registry for Foil.

Every synthetic generator produces valid, standalone Foil source text parameterized
by a scaling variable `n` (declaration count, instantiation breadth, nesting depth,
variant count, etc.) so compiler phase costs can be fitted against feature growth.
"""
from __future__ import annotations

from dataclasses import dataclass, field
from typing import Callable


@dataclass(frozen=True)
class ScalingSpec:
    name: str
    category: str
    description: str
    param_name: str
    sizes: tuple[int, ...]
    quick_sizes: tuple[int, ...]
    generator: Callable[[int], str]
    imports: tuple[str, ...] = ()
    expected_growth: str = "linear"  # hint for reporting: linear, superlinear, exponential, constant
    extra_modules: Callable[[int], dict[str, str]] | None = None


@dataclass(frozen=True)
class CorpusSpec:
    name: str
    module: str
    description: str
    tier: str = "standard"  # quick, standard, heavy


# ---------------------------------------------------------------------------
# 1. Baseline: Monomorphic function count
# ---------------------------------------------------------------------------

def gen_monomorphic(n: int) -> str:
    lines = [
        "' Synthetic baseline: N chained monomorphic functions.",
        "+  f_0",
        "  \\  x=nat",
        "  ^  nat",
        "  (add x 1)",
    ]
    for i in range(1, n):
        lines.extend([
            f"+  f_{i}",
            "  \\  x=nat",
            "  ^  nat",
            f"  (add (f_{i - 1} x) 1)",
        ])
    return "\n".join(lines) + "\n"


# ---------------------------------------------------------------------------
# 2. Parametric polymorphism: distinct ground instantiations (breadth)
# ---------------------------------------------------------------------------

def gen_poly_instantiations(n: int) -> str:
    lines = [
        "' Parametric polymorphism breadth: N distinct nominal types instantiated",
        "' across generic records, sums, and generic functions.",
        "+  box",
        "  (@@ v)",
        "  :  val=v",
        "+  pair",
        "  (@@ a b)",
        "  :  fst=a snd=b",
        "+  outcome",
        "  (@@ v)",
        "  &  outcome/ok[v]",
        "     outcome/err",
        "  +  ok",
        "    :  v=v",
        "  +  err",
        "    :  code=nat",
        "+  id",
        "  (@ a)",
        "  \\  x=a",
        "  ^  a",
        "  x",
        "+  wrap",
        "  (@ a)",
        "  \\  x=a",
        "  ^  box[a]",
        "  (box[a] x)",
        "+  swap",
        "  (@ a b)",
        "  \\  p=pair[a b]",
        "  ^  pair[b a]",
        "  (pair[b a] p.snd p.fst)",
    ]
    for i in range(n):
        lines.extend([
            f"+  t_{i}",
            f"  :  k=nat",
            f"+  use_{i}",
            f"  \\  x=nat",
            f"  ^  nat",
            f"  =  v   (t_{i} x)",
            f"     b   (wrap[t_{i}] (id[t_{i}] v))",
            f"     p   (swap[t_{i} nat] (pair[t_{i} nat] b.val x))",
            f"     c   ^ outcome[t_{i}] (./ok p.snd)",
            f"  ?  c",
            f"   > (./ok w)    w.k",
            f"   > (./err n)   n",
        ])
    return "\n".join(lines) + "\n"


# ---------------------------------------------------------------------------
# 3. Parametric polymorphism: generic type nesting depth
# ---------------------------------------------------------------------------

def _nested_type(base: str, depth: int) -> str:
    t = base
    for _ in range(depth):
        t = f"box[{t}]"
    return t


def gen_poly_nesting_depth(depth: int) -> str:
    lines = [
        "' Parametric polymorphism depth: box[box[...box[nat]...]] of depth D.",
        "+  box",
        "  (@@ v)",
        "  :  val=v",
        "+  wrap_one",
        "  (@ a)",
        "  \\  x=a",
        "  ^  box[a]",
        "  (box[a] x)",
        "+  unwrap_one",
        "  (@ a)",
        "  \\  b=box[a]",
        "  ^  a",
        "  b.val",
    ]
    # Build tower of wrapping and unwrapping functions up to `depth`.
    for d in range(1, depth + 1):
        inner = _nested_type("nat", d - 1)
        outer = _nested_type("nat", d)
        if d == 1:
            lines.extend([
                "+  mk_1",
                "  \\  x=nat",
                f"  ^  {outer}",
                f"  (wrap_one[{inner}] x)",
                "+  un_1",
                f"  \\  b={outer}",
                "  ^  nat",
                f"  (unwrap_one[{inner}] b)",
            ])
        else:
            lines.extend([
                f"+  mk_{d}",
                "  \\  x=nat",
                f"  ^  {outer}",
                f"  (wrap_one[{inner}] (mk_{d - 1} x))",
                f"+  un_{d}",
                f"  \\  b={outer}",
                "  ^  nat",
                f"  (un_{d - 1} (unwrap_one[{inner}] b))",
            ])
    lines.extend([
        "+  roundtrip",
        "  \\  x=nat",
        "  ^  nat",
        f"  (un_{depth} (mk_{depth} x))",
    ])
    return "\n".join(lines) + "\n"


# ---------------------------------------------------------------------------
# 4. Polymorphic inference vs explicit specialization (flat calls)
# ---------------------------------------------------------------------------

def _gen_poly_flat(n: int, inferred: bool) -> str:
    lines = [
        f"' Flat polymorphic calls ({'inferred' if inferred else 'explicit'}): N call sites.",
        "+  box",
        "  (@@ v)",
        "  :  val=v",
        "+  id",
        "  (@ a)",
        "  \\  x=a",
        "  ^  a",
        "  x",
        "+  fst2",
        "  (@ a b)",
        "  \\  x=a y=b",
        "  ^  a",
        "  x",
        "+  wrap",
        "  (@ a)",
        "  \\  x=a",
        "  ^  box[a]",
        "  (box[a] x)",
    ]
    id_call = "id" if inferred else "id[nat]"
    fst_call = "fst2" if inferred else "fst2[nat nat]"
    wrap_call = "wrap" if inferred else "wrap[nat]"
    for i in range(n):
        lines.extend([
            f"+  c_{i}",
            "  \\  x=nat",
            "  ^  nat",
            f"  =  a  ({id_call} x)",
            f"     b  ({fst_call} a {i})",
            f"     w  ({wrap_call} b)",
            "  w.val",
        ])
    return "\n".join(lines) + "\n"


def gen_poly_infer_flat(n: int) -> str:
    return _gen_poly_flat(n, inferred=True)


def gen_poly_explicit_flat(n: int) -> str:
    return _gen_poly_flat(n, inferred=False)


# ---------------------------------------------------------------------------
# 5. Polymorphic inference: nested unannotated generic call depth (O(2^D) test)
# ---------------------------------------------------------------------------

def _gen_poly_nested_calls(depth: int, inferred: bool) -> str:
    head = "id" if inferred else "id[nat]"
    expr = "x"
    for _ in range(depth):
        expr = f"({head} {expr})"
    return "\n".join([
        f"' Nested polymorphic calls ({'inferred' if inferred else 'explicit'}) of depth {depth}.",
        "+  id",
        "  (@ a)",
        "  \\  x=a",
        "  ^  a",
        "  x",
        "+  nested",
        "  \\  x=nat",
        "  ^  nat",
        f"  {expr}",
        "",
    ])


def gen_poly_infer_nested(depth: int) -> str:
    return _gen_poly_nested_calls(depth, inferred=True)


def gen_poly_explicit_nested(depth: int) -> str:
    return _gen_poly_nested_calls(depth, inferred=False)


# ---------------------------------------------------------------------------
# 6. Const-generic polymorphism & materialization
# ---------------------------------------------------------------------------

def gen_poly_const_generics(n: int) -> str:
    lines = [
        "' Const-generic polymorphism: N distinct comparator instantiations",
        "' exercising materialize-consts and per-instantiation lowering.",
        "+  ctree",
        "  (@@ k lt={\\ k k}nat)",
        "  +  empty",
        "    :",
        "  +  node",
        "    :  key=k val=nat l=ctree[k lt] r=ctree[k lt]",
        "  &  ctree/empty",
        "     ctree/node[k lt]",
        "  +  insert",
        "    \\  key=k val=nat t=ctree[k lt]",
        "    ^  ctree[k lt]",
        "    ?  t",
        "     > ctree/empty  (ctree/node[k lt] key val (ctree/empty) (ctree/empty))",
        "     > n=ctree/node[k lt]",
        "       ?  (lt key n.key)",
        "          (ctree/node[k lt] n.key n.val (_ key val n.l) n.r)",
        "       ?  (lt n.key key)",
        "          (ctree/node[k lt] n.key n.val n.l (_ key val n.r))",
        "       (ctree/node[k lt] key val n.l n.r)",
        "  +  get",
        "    \\  key=k def=nat t=ctree[k lt]",
        "    ^  nat",
        "    ?  t",
        "     > ctree/empty  def",
        "     > n=ctree/node[k lt]",
        "       ?  (lt key n.key)",
        "          (_ key def n.l)",
        "       ?  (lt n.key key)",
        "          (_ key def n.r)",
        "       n.val",
    ]
    for i in range(n):
        lines.extend([
            f"+  cmp_{i}",
            "  \\  a=nat b=nat",
            "  ^  nat",
            f"  (lt (add a {i}) (add b {i}))",
            f"+  use_tree_{i}",
            "  \\  x=nat",
            "  ^  nat",
            "  =  t0  (ctree/empty)",
            f"     t1  (ctree/insert[nat cmp_{i}] x 10 t0)",
            f"     t2  (ctree/insert[nat cmp_{i}] (inc x) 20 t1)",
            f"  (ctree/get[nat cmp_{i}] x 0 t2)",
        ])
    return "\n".join(lines) + "\n"


# ---------------------------------------------------------------------------
# 7. Records: fields per record (generated accessors: get/set/over x N)
# ---------------------------------------------------------------------------

def gen_record_fields(n: int) -> str:
    fields = " ".join(f"f_{i}=nat" for i in range(n))
    args = " ".join(f"(add x {i})" for i in range(n))
    lines = [
        f"' Nominal record with {n} named fields (generates {3 * n + 1} derived entries).",
        "+  wide",
        f"  :  {fields}",
        "+  make_wide",
        "  \\  x=nat",
        "  ^  wide",
        f"  (wide {args})",
        "+  touch_wide",
        "  \\  w=wide",
        "  ^  nat",
        f"  =  w1  w.set_f_0(w.f_{n - 1}.inc)",
        f"     w2  w1.over_f_{n // 2}(inc)",
        f"  (add w2.f_0 w2.f_{n - 1})",
    ]
    return "\n".join(lines) + "\n"


# ---------------------------------------------------------------------------
# 8. Records: number of distinct nominal records
# ---------------------------------------------------------------------------

def gen_record_count(n: int) -> str:
    lines = [f"' {n} distinct 4-field nominal records with construction and accessor use."]
    for i in range(n):
        lines.extend([
            f"+  rec_{i}",
            "  :  a=nat b=nat c=nat d=nat",
            f"+  use_rec_{i}",
            "  \\  x=nat",
            "  ^  nat",
            f"  =  r  (rec_{i} x (inc x) (add x 2) (add x 3))",
            "     r2 r.set_a(r.b)",
            "  (add r2.a (add r2.c r2.d))",
        ])
    return "\n".join(lines) + "\n"


# ---------------------------------------------------------------------------
# 9. Sums & exhaustive pattern matching (variant count K)
# ---------------------------------------------------------------------------

def gen_sums_matching(n: int) -> str:
    lines = [
        f"' Sum type and nullary enum with {n} variants + exhaustive match.",
        "+  tagged",
        "  &  " + "\n     ".join(f"tagged/v_{i}" for i in range(n)),
    ]
    for i in range(n):
        lines.extend([
            f"  +  v_{i}",
            "    :  x=nat",
        ])
    lines.extend([
        "+  dispatch",
        "  \\  s=tagged",
        "  ^  nat",
        "  ?  s",
    ])
    for i in range(n):
        lines.append(f"   > (./v_{i} val)  (add val {i})")

    lines.extend([
        "+  kind",
        "  &  " + "\n     ".join(f"kind/k_{i}" for i in range(n)),
    ])
    for i in range(n):
        lines.extend([
            f"  +  k_{i}",
            "    :",
        ])
    lines.extend([
        "+  kind_id",
        "  \\  k=kind",
        "  ^  nat",
        "  ?  k",
    ])
    for i in range(n):
        lines.append(f"   > .k_{i}  {i}")
    return "\n".join(lines) + "\n"


# ---------------------------------------------------------------------------
# 10. UFCS method chains & alias unwrapping depth
# ---------------------------------------------------------------------------

def gen_ufcs_chains(n: int) -> str:
    lines = [
        f"' UFCS method chain of length {n} over a generic nominal container.",
        "+  box",
        "  (@@ v)",
        "  :  val=v",
        "  +  bump",
        "    \\  b=box[v]",
        "    ^  box[v]",
        "    (box[v] b.val)",
        "+  counter",
        "  :  n=nat",
        "  +  step",
        "    \\  c=counter",
        "    ^  counter",
        "    (counter c.n.inc)",
        "+  chain_mono",
        "  \\  x=nat",
        "  ^  nat",
        "  =  c0  (counter x)",
        "     c1  c0" + ".step" * n,
        "  c1.n",
        "+  chain_poly",
        "  \\  x=nat",
        "  ^  nat",
        "  =  b0  (box[nat] x)",
        "     b1  b0" + ".bump" * n,
        "  b1.val",
    ]
    return "\n".join(lines) + "\n"


def gen_alias_depth(depth: int) -> str:
    lines = [
        f"' Transparent alias chain of depth {depth} with UFCS method dispatch.",
        "+  a_0",
        "  :  n=nat",
        "  +  inc_val",
        "    \\  x=a_0",
        "    ^  nat",
        "    x.n.inc",
    ]
    for d in range(1, depth + 1):
        lines.extend([
            f"+  a_{d}",
            f"  a_{d - 1}",
        ])
    lines.extend([
        "+  use_deep",
        f"  \\  x=a_{depth}",
        "  ^  nat",
        "  =  u  x.inc_val",
        "     v  x.n",
        "  (add u v)",
    ])
    return "\n".join(lines) + "\n"


# ---------------------------------------------------------------------------
# 11. Subtyping, structural rows & unannotated branch joins
# ---------------------------------------------------------------------------

def gen_subtyping_joins(n: int) -> str:
    lines = [
        f"' Subtyping and unannotated branch joins across {n} distinct nominal types.",
    ]
    for i in range(n):
        lines.extend([
            f"+  r_{i}",
            "  :  x=nat y=nat",
        ])
    # Unannotated conditional chain joining r_0 | r_1 | ... | r_{n-1}
    lines.extend([
        "+  pick_unannotated",
        "  \\  k=nat",
    ])
    for i in range(n - 1):
        lines.append(f"  ?  (eq k {i})")
        lines.append(f"     (r_{i} k {i})")
    lines.append(f"  (r_{n - 1} k {n - 1})")

    # Subsumption into a declared union and into pail + higher-order function variance
    lines.extend([
        "+  all_r",
        "  &  " + "\n     ".join(f"r_{i}" for i in range(n)),
        "+  as_union",
        "  \\  k=nat",
        "  ^  all_r",
        "  (pick_unannotated k)",
        "+  to_pail",
        "  \\  v=r_0",
        "  ^  pail",
        "  v",
        "+  ho_check",
        "  \\  f={\\ all_r}nat k=nat",
        "  ^  nat",
        "  (f (pick_unannotated k))",
    ])
    return "\n".join(lines) + "\n"


# ---------------------------------------------------------------------------
# 12. Closures, local bindings (let chains), loops & bare-face lookup
# ---------------------------------------------------------------------------

def gen_closures_locals(n: int) -> str:
    lines = [
        f"' Deep sequential local binding chain ({n} bindings), inline lambdas, and loop.",
        "+  pair",
        "  :  x=nat y=nat",
        "+  apply",
        "  (@ a b)",
        "  \\  f={\\ a}b v=a",
        "  ^  b",
        "  (f v)",
        "+  let_chain",
        "  \\  p=pair",
        "  ^  nat",
        "  =  v_0  (add x y)",
    ]
    for i in range(1, n):
        lines.append(f"     v_{i}  (add v_{i - 1} {i})")
    lines.extend([
        f"  v_{n - 1}",
        "+  lam_chain",
        "  \\  x=nat",
        "  ^  nat",
        "  =  a_0  (apply[nat nat] (\\ t (add t 1)) x)",
    ])
    for i in range(1, n):
        lines.append(f"     a_{i}  (apply[nat nat] (\\ t (add t {i})) a_{i - 1})")
    lines.extend([
        f"  a_{n - 1}",
        "+  sum_loop",
        "  \\  limit=nat",
        "  ^  nat",
        "  %  i=nat limit  acc=nat 0",
        "  ?  (eq i 0)",
        "     acc",
        "  (_ (dec i) (add acc i))",
    ])
    return "\n".join(lines) + "\n"


# ---------------------------------------------------------------------------
# 13. Import surface scaling (fixed tiny leaf module vs growing import closure)
# ---------------------------------------------------------------------------

IMPORT_SURFACE_TIERS: tuple[tuple[int, str, tuple[str, ...]], ...] = (
    (0, "none", ()),
    (1, "sys_types", ("sys/types",)),
    (2, "types", ("types",)),
    (3, "stdlib_base", ("stdlib/base",)),
    (4, "namespace", ("namespace",)),
    (5, "vanes", ("vanes",)),
    (6, "stdlib_runtime", ("stdlib/runtime",)),
)


def gen_import_surface(tier: int) -> str:
    _, label, imps = IMPORT_SURFACE_TIERS[tier]
    lines = [f"-  {m}" for m in imps]
    lines.extend([
        f"' Tiny leaf module importing tier {tier} ({label}).",
        "+  leaf_pt",
        "  :  x=nat y=nat",
        "+  leaf_add",
        "  \\  p=leaf_pt",
        "  ^  nat",
        "  (add p.x p.y)",
        "+  leaf_val",
        "  ^  nat",
        "  (leaf_add (leaf_pt 3 4))",
    ])
    return "\n".join(lines) + "\n"


# ---------------------------------------------------------------------------
# 14. Syntax dialect comparison: Legacy Rex vs Foil 1.0 (`~~ next`)
# ---------------------------------------------------------------------------

def gen_syntax_legacy(n: int) -> str:
    lines = [f"' Standard syntax benchmark with {n} generic records and functions."]
    for i in range(n):
        lines.extend([
            f"+  box_{i}",
            "  (@@ v)",
            "  :  val=v tag=nat",
            f"+  use_{i}",
            "  (@ a)",
            f"  \\  b=box_{i}[a] f={{\\ a}}nat",
            "  ^  nat",
            "  =  y  (f b.val)",
            "  (add y b.tag)",
        ])
    return "\n".join(lines) + "\n"


def gen_syntax_next(n: int) -> str:
    lines = [
        "~~ next",
        f" ' Foil 1.0 (~~ next) syntax benchmark with {n} generic records and functions.",
    ]
    for i in range(n):
        lines.extend([
            f" + box_{i}",
            "  !! v",
            "   @ val=v tag=nat",
            f" + use_{i}",
            "   ! a",
            f"   \\ b=box_{i}[a] f={{\\ a ^ nat}}",
            "   ^ nat",
            "   = y",
            "       | f b.val",
            "   | add y b.tag",
        ])
    return "\n".join(lines) + "\n"


# ---------------------------------------------------------------------------
# Registry
# ---------------------------------------------------------------------------

SCALING_SUITES: tuple[ScalingSpec, ...] = (
    ScalingSpec(
        name="scale_monomorphic",
        category="baseline",
        description="N chained monomorphic nat->nat functions (baseline per-decl scaling)",
        param_name="decls",
        sizes=(10, 25, 50, 100, 200),
        quick_sizes=(10, 50, 100),
        generator=gen_monomorphic,
        expected_growth="linear",
    ),
    ScalingSpec(
        name="poly_instantiations",
        category="polymorphism",
        description="N distinct nominal types instantiated across generic box/pair/outcome + generic fns",
        param_name="instantiations",
        sizes=(5, 15, 30, 60),
        quick_sizes=(5, 15, 30),
        generator=gen_poly_instantiations,
        expected_growth="linear",
    ),
    ScalingSpec(
        name="poly_nesting_depth",
        category="polymorphism",
        description="Nested generic type applications box[box[...box[nat]...]] of depth D",
        param_name="depth",
        sizes=(1, 2, 4, 6, 8, 12),
        quick_sizes=(1, 4, 8),
        generator=gen_poly_nesting_depth,
        expected_growth="superlinear",
    ),
    ScalingSpec(
        name="poly_infer_flat",
        category="polymorphism",
        description="N flat calls to generic functions using type inference (no [...] brackets)",
        param_name="calls",
        sizes=(10, 25, 50, 100),
        quick_sizes=(10, 50),
        generator=gen_poly_infer_flat,
        expected_growth="linear",
    ),
    ScalingSpec(
        name="poly_explicit_flat",
        category="polymorphism",
        description="Control for poly_infer_flat: same N flat generic calls with explicit [T]",
        param_name="calls",
        sizes=(10, 25, 50, 100),
        quick_sizes=(10, 50),
        generator=gen_poly_explicit_flat,
        expected_growth="linear",
    ),
    ScalingSpec(
        name="poly_infer_nested",
        category="polymorphism",
        description="Nested inferred generic calls (id (id (... x))) of depth D (tests 2^D re-elaboration)",
        param_name="depth",
        sizes=(2, 4, 6, 8, 10, 12),
        quick_sizes=(2, 6, 10),
        generator=gen_poly_infer_nested,
        expected_growth="exponential",
    ),
    ScalingSpec(
        name="poly_explicit_nested",
        category="polymorphism",
        description="Control for poly_infer_nested: nested explicit (id[nat] ...) of depth D",
        param_name="depth",
        sizes=(2, 4, 6, 8, 10, 12),
        quick_sizes=(2, 6, 10),
        generator=gen_poly_explicit_nested,
        expected_growth="linear",
    ),
    ScalingSpec(
        name="poly_const_generics",
        category="polymorphism",
        description="N distinct const-generic instantiations ctree[nat cmp_i] (stresses materialize-consts)",
        param_name="instantiations",
        sizes=(2, 4, 8, 16, 24),
        quick_sizes=(2, 8, 16),
        generator=gen_poly_const_generics,
        expected_growth="superlinear",
    ),
    ScalingSpec(
        name="feature_record_fields",
        category="features",
        description="Single nominal record with N named fields (generates 3N+1 derived entries)",
        param_name="fields",
        sizes=(4, 8, 16, 32, 64),
        quick_sizes=(4, 16, 32),
        generator=gen_record_fields,
        expected_growth="linear",
    ),
    ScalingSpec(
        name="feature_record_count",
        category="features",
        description="N distinct 4-field nominal records with construction and field updates",
        param_name="records",
        sizes=(10, 25, 50, 100),
        quick_sizes=(10, 50),
        generator=gen_record_count,
        expected_growth="linear",
    ),
    ScalingSpec(
        name="feature_sums_matching",
        category="features",
        description="Payload sum + nullary enum with N variants and exhaustive pattern match",
        param_name="variants",
        sizes=(4, 8, 16, 32, 64),
        quick_sizes=(4, 16, 32),
        generator=gen_sums_matching,
        expected_growth="superlinear",
    ),
    ScalingSpec(
        name="feature_ufcs_chains",
        category="features",
        description="Monomorphic and generic UFCS method chains of length N",
        param_name="chain_len",
        sizes=(10, 25, 50, 100),
        quick_sizes=(10, 50),
        generator=gen_ufcs_chains,
        expected_growth="linear",
    ),
    ScalingSpec(
        name="feature_alias_depth",
        category="features",
        description="Transparent type alias chain of depth D with UFCS method resolution",
        param_name="depth",
        sizes=(1, 2, 4, 6),
        quick_sizes=(1, 4, 6),
        generator=gen_alias_depth,
        expected_growth="linear",
    ),
    ScalingSpec(
        name="feature_subtyping_joins",
        category="features",
        description="Unannotated branch joins + union/pail/HOF subtyping over N distinct row types",
        param_name="types",
        sizes=(4, 8, 16, 32),
        quick_sizes=(4, 16),
        generator=gen_subtyping_joins,
        expected_growth="superlinear",
    ),
    ScalingSpec(
        name="feature_closures_locals",
        category="features",
        description="N sequential local bindings, N inline lambdas, bare-face lookup, and % loop",
        param_name="bindings",
        sizes=(10, 25, 50, 100),
        quick_sizes=(10, 50),
        generator=gen_closures_locals,
        expected_growth="linear",
    ),
    ScalingSpec(
        name="feature_import_surface",
        category="imports",
        description="Fixed 3-decl leaf module compiled over progressively larger import closures",
        param_name="tier",
        sizes=(0, 1, 2, 3, 4, 5),
        quick_sizes=(0, 1, 3, 4),
        generator=gen_import_surface,
        expected_growth="linear",
    ),
    ScalingSpec(
        name="feature_syntax_legacy",
        category="frontend",
        description="Standard Foil syntax with N generic records + functions (baseline for ~~ next)",
        param_name="decls",
        sizes=(10, 25, 50, 100),
        quick_sizes=(10, 50),
        generator=gen_syntax_legacy,
        expected_growth="linear",
    ),
    ScalingSpec(
        name="feature_syntax_next",
        category="frontend",
        description="Equivalent Foil 1.0 (~~ next) syntax with N generic records + functions",
        param_name="decls",
        sizes=(10, 25, 50, 100),
        quick_sizes=(10, 50),
        generator=gen_syntax_next,
        expected_growth="linear",
    ),
)

SCALING_BY_NAME: dict[str, ScalingSpec] = {s.name: s for s in SCALING_SUITES}

# Real repository modules, listed in topological dependency order so each module
# can be measured with its imports pre-cached (exclusive module compile cost).
CORPUS_BENCHMARKS: tuple[CorpusSpec, ...] = (
    CorpusSpec("corpus_sys_types", "sys/types", "System types (1.9k LOC, src/foil/sys/types.foil)", tier="standard"),
    CorpusSpec("corpus_sys_shrine", "sys/shrine", "System Shrine core (src/foil/sys/shrine.foil)", tier="standard"),
    CorpusSpec("corpus_types", "types", "Core Foil data types (src/foil/types.foil)", tier="quick"),
    CorpusSpec("corpus_stdlib_json", "stdlib/json", "JSON codec (src/foil/stdlib/json.foil)", tier="quick"),
    CorpusSpec("corpus_stdlib_rex", "stdlib/rex", "Rex helpers (src/foil/stdlib/rex.foil)", tier="quick"),
    CorpusSpec("corpus_stdlib_lint", "stdlib/lint", "Foil linter (1.6k LOC, src/foil/stdlib/lint.foil)", tier="standard"),
    CorpusSpec("corpus_stdlib_base", "stdlib/base", "Standard library (5.1k LOC, src/foil/stdlib/base.foil)", tier="quick"),
    CorpusSpec("corpus_namespace", "namespace", "Namespace & Shrine engine (5.0k LOC, src/foil/namespace.foil)", tier="standard"),
    CorpusSpec("corpus_vanes", "vanes", "Vanes layer (1.2k LOC, src/foil/vanes.foil)", tier="standard"),
    CorpusSpec("corpus_perfbench", "test_fixtures/perfbench", "Perf microbench fixture", tier="quick"),
    CorpusSpec("corpus_bst", "test_fixtures/bst", "Polymorphic size-balanced BST fixture", tier="quick"),
    CorpusSpec("corpus_map", "test_fixtures/map", "Const-generic map fixture", tier="quick"),
    CorpusSpec("corpus_stdlib_runtime", "stdlib/runtime", "Full runtime root module (dependencies pre-cached)", tier="heavy"),
)

CORPUS_BY_NAME: dict[str, CorpusSpec] = {c.name: c for c in CORPUS_BENCHMARKS}
