#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

extern "C" {
#include "enki/wisp.h"
#include "plan/nat.h"
#include "plan/store.h"
#include "plan/value.h"
}

namespace shrine::widgets {

static constexpr uint64_t kAbiVersion = 2;
static constexpr size_t kMaxFieldBytes = 64u * 1024u;
static constexpr size_t kMaxEventBytes = 256u * 1024u;
static constexpr size_t kMaxPresentationBytes = 1024u * 1024u;
static constexpr size_t kMaxDepth = 64u;
static constexpr size_t kMaxNodes = 4096u;
static constexpr size_t kMaxSlots = 131072u;

enum class Outcome : uint64_t {
  Ok = 0,
  Committed = 1,
  Refused = 2,
  Stale = 3,
  Error = 4,
  Closed = 5,
};

enum class PropsTag : uint64_t {
  Row = 0,
  Col = 1,
  Stack = 2,
  Text = 3,
  Button = 4,
  Input = 5,
  List = 6,
  Scroll = 7,
  Switcher = 8,
  Adaptive = 9,
  Navigation = 10,
  Diagnostic = 11,
};

struct FieldInput {
  uint64_t field = 0;
  uint64_t edit_seq = 0;
  std::string text;
};

struct Intent {
  enum class Kind : uint64_t {
    Open = 0,
    Edit = 1,
    Activate = 2,
    Demand = 3,
    Back = 4,
    Close = 5,
  };
  Kind kind = Kind::Close;
  // Open
  uint64_t fixture = 0;
  std::string nonce;
  // Edit
  uint64_t field = 0;
  uint64_t edit_seq = 0;
  std::string text;
  // Activate
  uint64_t action = 0;
  std::vector<FieldInput> fields;
  // Demand
  uint64_t list_id = 0;
  uint64_t generation = 0;
  uint64_t edge = 0;
  uint64_t cursor = 0;
  std::vector<uint64_t> visible_keys;
};

struct Event {
  uint64_t session = 0;
  uint64_t seq = 0;
  Intent intent;
};

struct SubtreeMetrics {
  size_t nodes = 0;
  size_t slots = 0;
  size_t text_bytes = 0;
  size_t height = 0;  // 1 for leaf node, 1 + max(child height)
};

// Bounded validation cache for already-promoted frozen store-owned subtrees.
// MUST only contain entries reachable from currently live owners (clear or
// replace on root swap so bare store addresses are never memoised past their
// root's lifetime).
class ValidationCache {
 public:
  void clear() { entries_.clear(); }
  bool find(pl_val v, SubtreeMetrics& out) const {
    auto it = entries_.find(v);
    if (it == entries_.end())
      return false;
    out = it->second;
    return true;
  }
  void insert(pl_val v, const SubtreeMetrics& m) { entries_[v] = m; }
  size_t size() const { return entries_.size(); }

 private:
  std::unordered_map<pl_val, SubtreeMetrics> entries_;
};

struct ValidationResult {
  bool ok = false;
  std::string error;
  uint64_t session = 0;
  uint64_t seq = 0;
  Outcome outcome = Outcome::Error;
  std::optional<std::string> message;
  pl_val tree = 0;
  SubtreeMetrics metrics{};
  size_t cache_hits = 0;
};

// Strict UTF-8 validation and ingress text check (rejects ill-formed UTF-8 and
// trailing U+0000 which pl_nat_from_bytes would silently strip).
bool is_valid_utf8(const uint8_t* bytes, size_t len);
bool validate_ingress_text(const std::string& text, size_t max_bytes,
                           std::string& err);

// Decode a validated PLAN cord nat into UTF-8 std::string.
bool decode_cord(pl_val v, std::string& out, size_t max_bytes,
                 std::string& err);

// Validate Hello = [2 session].
bool validate_hello(pl_val hello, uint64_t& out_session, std::string& err);

// Validate complete normal Presentation = [session seq outcome message? tree]
// BEFORE calling pl_store_snapshot_normal. Enforces schema, budgets, UTF-8,
// positive handles, unique sibling keys, and rejects pins/laws/wormholes/cycles.
// `prev_cache` (optional) contains metrics only for frozen store-owned nodes
// reachable from a currently live owner; `next_cache` (optional) records metrics
// for the validated nodes after promotion (or keyed by pre-promotion store vals).
ValidationResult validate_presentation(pl_store* store, pl_val pres,
                                       const ValidationCache* prev_cache,
                                       ValidationCache* next_store_metrics);

// Build raw PLAN Event = [session seq intent] on the worker thread using
// en_app_make / en_bytes_nat, rooting every intermediate value in w->tmp_v.
// Returns false on ingress validation failure (trailing NUL, bad UTF-8, budget).
bool build_event_plan(en_wisp* w, const Event& ev, pl_val& out_event,
                      std::string& err);

// Build [previousTree? event] step argument (roots both in w->tmp_v).
// `prev_tree` == 0 encodes absent (0); non-zero encodes [prev_tree].
pl_val build_step_arg(en_wisp* w, pl_val prev_tree, pl_val event_val);

// Direct read helpers for validated frozen Presentation/Node values (must be
// called inside StoreScope while owning PresentationOwner is live).
struct NodeSummary {
  uint64_t key = 0;
  PropsTag kind = PropsTag::Diagnostic;
  pl_val box = 0;
  pl_val props = 0;
  pl_val children = 0;  // 0 (empty) or head-0 App row of Node
  size_t child_count = 0;
  std::optional<uint64_t> activate;
  std::optional<bool> selected;
};

bool read_node_summary(pl_val node, NodeSummary& out);
pl_val read_child_at(pl_val children_row, size_t idx);

}  // namespace shrine::widgets
