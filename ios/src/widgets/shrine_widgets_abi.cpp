#include "shrine_widgets_abi.hpp"

#include <cstring>
#include <unordered_set>

namespace shrine::widgets {

namespace {

bool is_head_zero_app(pl_val v, pl_cell** out_p, size_t* out_n) {
  if (pl_is_nat63(v))
    return false;
  pl_cell* p = pl_as(PL_TAG_APP, v);
  if (!p)
    return false;
  pl_val hd = pl_app_head(p);
  if (!pl_is_nat63(hd) || pl_nat63(hd) != 0)
    return false;
  *out_p = p;
  *out_n = pl_app_n(p);
  return true;
}

bool read_nat63_val(pl_val v, uint64_t& out) {
  if (!pl_is_nat63(v))
    return false;
  out = pl_nat63(v);
  return true;
}

bool read_pos_handle(pl_val v, uint64_t& out) {
  if (!read_nat63_val(v, out))
    return false;
  return out > 0;
}

bool read_bool_val(pl_val v, bool& out) {
  uint64_t n = 0;
  if (!read_nat63_val(v, n) || n > 1)
    return false;
  out = (n == 1);
  return true;
}

// Optional slot: 0 = absent, [x] = present (1-element head-0 row).
bool read_opt_slot(pl_val v, bool& present, pl_val& inner) {
  if (pl_is_nat63(v)) {
    if (pl_nat63(v) != 0)
      return false;
    present = false;
    inner = 0;
    return true;
  }
  pl_cell* p = nullptr;
  size_t n = 0;
  if (!is_head_zero_app(v, &p, &n) || n != 1)
    return false;
  present = true;
  inner = pl_app_args(p)[0];
  return true;
}

bool read_opt_nat63(pl_val v, std::optional<uint64_t>& out, size_t& slots) {
  bool present = false;
  pl_val inner = 0;
  if (!read_opt_slot(v, present, inner))
    return false;
  if (!present) {
    out.reset();
    return true;
  }
  slots += 1;
  uint64_t n = 0;
  if (!read_nat63_val(inner, n))
    return false;
  out = n;
  return true;
}

bool read_opt_pos_handle(pl_val v, std::optional<uint64_t>& out,
                         size_t& slots) {
  if (!read_opt_nat63(v, out, slots))
    return false;
  if (out.has_value() && *out == 0)
    return false;
  return true;
}

bool read_opt_bool(pl_val v, std::optional<bool>& out, size_t& slots) {
  bool present = false;
  pl_val inner = 0;
  if (!read_opt_slot(v, present, inner))
    return false;
  if (!present) {
    out.reset();
    return true;
  }
  slots += 1;
  bool b = false;
  if (!read_bool_val(inner, b))
    return false;
  out = b;
  return true;
}

bool validate_cord_val(pl_val v, size_t max_bytes, size_t& out_bytes,
                       std::string* out_str, std::string& err) {
  if (!pl_is_nat(v)) {
    err = "expected cord nat";
    return false;
  }
  size_t len = pl_nat_byte_len(v);
  if (len > max_bytes) {
    err = "cord exceeds byte budget";
    return false;
  }
  std::string tmp;
  tmp.resize(len);
  for (size_t i = 0; i < len; i++) {
    tmp[i] = static_cast<char>(pl_nat_byte_at(v, i));
  }
  if (!is_valid_utf8(reinterpret_cast<const uint8_t*>(tmp.data()), len)) {
    err = "invalid UTF-8 in cord";
    return false;
  }
  out_bytes = len;
  if (out_str)
    *out_str = std::move(tmp);
  return true;
}

bool validate_axis(pl_val v, size_t& slots, std::string& err) {
  pl_cell* p = nullptr;
  size_t n = 0;
  if (!is_head_zero_app(v, &p, &n) || n != 3) {
    err = "Axis must be [size min? max?]";
    return false;
  }
  slots += 3;
  const pl_val* args = pl_app_args(p);

  // Size = [0] intrinsic | [1 points] fixed | [2 weight] fill
  pl_cell* sp = nullptr;
  size_t sn = 0;
  if (!is_head_zero_app(args[0], &sp, &sn) || sn < 1) {
    err = "Size must be a tagged row";
    return false;
  }
  slots += sn;
  const pl_val* sargs = pl_app_args(sp);
  uint64_t stag = 0;
  if (!read_nat63_val(sargs[0], stag)) {
    err = "Size tag must be nat63";
    return false;
  }
  std::optional<uint64_t> fixed_pts;
  if (stag == 0) {
    if (sn != 1) {
      err = "intrinsic Size expects arity 1";
      return false;
    }
  } else if (stag == 1) {
    uint64_t pts = 0;
    if (sn != 2 || !read_nat63_val(sargs[1], pts)) {
      err = "fixed Size expects [1 points]";
      return false;
    }
    fixed_pts = pts;
  } else if (stag == 2) {
    uint64_t w = 0;
    if (sn != 2 || !read_pos_handle(sargs[1], w)) {
      err = "fill Size expects [2 positiveWeight]";
      return false;
    }
  } else {
    err = "unknown Size tag";
    return false;
  }

  std::optional<uint64_t> min_v, max_v;
  if (!read_opt_nat63(args[1], min_v, slots) ||
      !read_opt_nat63(args[2], max_v, slots)) {
    err = "invalid Axis min?/max?";
    return false;
  }
  if (min_v && max_v && *min_v > *max_v) {
    err = "Axis min > max";
    return false;
  }
  if (fixed_pts) {
    if ((min_v && *fixed_pts < *min_v) || (max_v && *fixed_pts > *max_v)) {
      err = "contradictory fixed Axis bounds";
      return false;
    }
  }
  return true;
}

bool validate_box(pl_val v, size_t& slots, std::string& err) {
  pl_cell* p = nullptr;
  size_t n = 0;
  if (!is_head_zero_app(v, &p, &n) || n != 5) {
    err = "Box must be [xAxis yAxis insets gap align]";
    return false;
  }
  slots += 5;
  const pl_val* args = pl_app_args(p);
  if (!validate_axis(args[0], slots, err) ||
      !validate_axis(args[1], slots, err))
    return false;

  pl_cell* ip = nullptr;
  size_t in = 0;
  if (!is_head_zero_app(args[2], &ip, &in) || in != 4) {
    err = "Box insets must be [top leading bottom trailing]";
    return false;
  }
  slots += 4;
  for (size_t i = 0; i < 4; i++) {
    uint64_t iv = 0;
    if (!read_nat63_val(pl_app_args(ip)[i], iv)) {
      err = "Box inset must be nat63";
      return false;
    }
  }
  uint64_t gap = 0, align = 0;
  if (!read_nat63_val(args[3], gap) || !read_nat63_val(args[4], align) ||
      align > 3) {
    err = "invalid Box gap or align";
    return false;
  }
  return true;
}

struct PropsValidationInfo {
  PropsTag tag = PropsTag::Diagnostic;
  std::optional<uint64_t> focus_key;
};

bool validate_props(pl_val v, size_t& slots, size_t& text_bytes,
                    PropsValidationInfo& info, std::string& err) {
  pl_cell* p = nullptr;
  size_t n = 0;
  if (!is_head_zero_app(v, &p, &n) || n < 1) {
    err = "Props must be a tagged row";
    return false;
  }
  slots += n;
  const pl_val* args = pl_app_args(p);
  uint64_t tag = 0;
  if (!read_nat63_val(args[0], tag) || tag > 11) {
    err = "unknown Props tag";
    return false;
  }
  info.tag = static_cast<PropsTag>(tag);

  switch (info.tag) {
    case PropsTag::Row:
    case PropsTag::Col:
    case PropsTag::Scroll:
      if (n != 1) {
        err = "row/col/scroll Props expects arity 1";
        return false;
      }
      return true;
    case PropsTag::Stack: {
      uint64_t anchor = 0;
      if (n != 2 || !read_nat63_val(args[1], anchor) || anchor > 2) {
        err = "stack Props expects [2 anchor(0..2)]";
        return false;
      }
      return true;
    }
    case PropsTag::Text: {
      size_t tb = 0;
      uint64_t role = 0;
      std::optional<uint64_t> lines;
      if (n != 4 ||
          !validate_cord_val(args[1], kMaxPresentationBytes, tb, nullptr, err) ||
          !read_nat63_val(args[2], role) || role > 4 ||
          !read_opt_nat63(args[3], lines, slots)) {
        if (err.empty())
          err = "text Props expects [3 text role(0..4) lines?]";
        return false;
      }
      text_bytes += tb;
      return true;
    }
    case PropsTag::Button: {
      size_t tb = 0;
      std::optional<uint64_t> act;
      bool enabled = false;
      uint64_t role = 0;
      if (n != 5 ||
          !validate_cord_val(args[1], kMaxFieldBytes, tb, nullptr, err) ||
          !read_opt_pos_handle(args[2], act, slots) ||
          !read_bool_val(args[3], enabled) || !read_nat63_val(args[4], role) ||
          role > 1) {
        if (err.empty())
          err = "button Props expects [4 label action? enabled role(0..1)]";
        return false;
      }
      text_bytes += tb;
      return true;
    }
    case PropsTag::Input: {
      uint64_t field = 0, ack = 0;
      size_t lb = 0, vb = 0;
      bool multiline = false;
      std::optional<uint64_t> submit, cleared;
      if (n != 8 || !read_pos_handle(args[1], field) ||
          !validate_cord_val(args[2], kMaxFieldBytes, lb, nullptr, err) ||
          !validate_cord_val(args[3], kMaxFieldBytes, vb, nullptr, err) ||
          !read_bool_val(args[4], multiline) ||
          !read_opt_pos_handle(args[5], submit, slots) ||
          !read_nat63_val(args[6], ack) ||
          !read_opt_nat63(args[7], cleared, slots)) {
        if (err.empty())
          err = "invalid input Props";
        return false;
      }
      text_bytes += lb + vb;
      return true;
    }
    case PropsTag::List: {
      uint64_t lid = 0, gen = 0, anchor = 0;
      std::optional<uint64_t> before, after;
      if (n != 7 || !read_pos_handle(args[1], lid) ||
          !read_nat63_val(args[2], gen) || !read_nat63_val(args[3], anchor) ||
          anchor > 1 || !read_opt_pos_handle(args[4], before, slots) ||
          !read_opt_pos_handle(args[5], after, slots)) {
        err = "invalid list Props";
        return false;
      }
      bool has_focus = false;
      pl_val focus_inner = 0;
      if (!read_opt_slot(args[6], has_focus, focus_inner)) {
        err = "invalid list focus?";
        return false;
      }
      if (has_focus) {
        slots += 1;
        pl_cell* fp = nullptr;
        size_t fn = 0;
        uint64_t fseq = 0, fkey = 0;
        if (!is_head_zero_app(focus_inner, &fp, &fn) || fn != 2 ||
            !read_pos_handle(pl_app_args(fp)[0], fseq) ||
            !read_pos_handle(pl_app_args(fp)[1], fkey)) {
          err = "list focus must be [seq key]";
          return false;
        }
        slots += 2;
        info.focus_key = fkey;
      }
      return true;
    }
    case PropsTag::Switcher: {
      uint64_t selected = 0;
      if (n != 3 || !read_pos_handle(args[2], selected)) {
        err = "switcher Props expects [8 options selectedKey]";
        return false;
      }
      if (pl_is_nat63(args[1])) {
        if (pl_nat63(args[1]) != 0) {
          err = "switcher options must be 0 or row";
          return false;
        }
        return true;
      }
      pl_cell* op = nullptr;
      size_t on = 0;
      if (!is_head_zero_app(args[1], &op, &on)) {
        err = "switcher options must be head-zero row";
        return false;
      }
      slots += on;
      std::unordered_set<uint64_t> opt_keys;
      opt_keys.reserve(on);
      for (size_t i = 0; i < on; i++) {
        pl_cell* item = nullptr;
        size_t in = 0;
        uint64_t ok = 0, oa = 0;
        size_t lb = 0;
        if (!is_head_zero_app(pl_app_args(op)[i], &item, &in) || in != 3 ||
            !read_pos_handle(pl_app_args(item)[0], ok) ||
            !validate_cord_val(pl_app_args(item)[1], kMaxFieldBytes, lb,
                               nullptr, err) ||
            !read_pos_handle(pl_app_args(item)[2], oa)) {
          if (err.empty())
            err = "switcher option must be [key label action]";
          return false;
        }
        if (!opt_keys.insert(ok).second) {
          err = "duplicate switcher option key";
          return false;
        }
        slots += 3;
        text_bytes += lb;
      }
      return true;
    }
    case PropsTag::Adaptive: {
      uint64_t bp = 0;
      if (n != 2 || !read_nat63_val(args[1], bp)) {
        err = "adaptive Props expects [9 breakpoint]";
        return false;
      }
      return true;
    }
    case PropsTag::Navigation: {
      size_t tb = 0;
      std::optional<uint64_t> back;
      if (n != 3 ||
          !validate_cord_val(args[1], kMaxFieldBytes, tb, nullptr, err) ||
          !read_opt_pos_handle(args[2], back, slots)) {
        if (err.empty())
          err = "navigation Props expects [10 title back?]";
        return false;
      }
      text_bytes += tb;
      return true;
    }
    case PropsTag::Diagnostic: {
      size_t tb = 0;
      if (n != 2 ||
          !validate_cord_val(args[1], kMaxFieldBytes, tb, nullptr, err)) {
        if (err.empty())
          err = "diagnostic Props expects [11 message]";
        return false;
      }
      text_bytes += tb;
      return true;
    }
  }
  err = "unknown Props tag";
  return false;
}

struct NodeValidator {
  pl_store* store = nullptr;
  const ValidationCache* prev_cache = nullptr;
  ValidationCache* next_store_metrics = nullptr;
  std::unordered_set<pl_val> active_stack;  // Cycle guard
  SubtreeMetrics total{};
  size_t cache_hits = 0;
  std::string err;

  bool charge(const SubtreeMetrics& add, size_t cur_depth) {
    if (cur_depth + add.height > kMaxDepth) {
      err = "presentation exceeds max depth 64";
      return false;
    }
    if (total.nodes + add.nodes > kMaxNodes) {
      err = "presentation exceeds max nodes 4096";
      return false;
    }
    if (total.slots + add.slots > kMaxSlots) {
      err = "presentation exceeds max slots 131072";
      return false;
    }
    if (total.text_bytes + add.text_bytes > kMaxPresentationBytes) {
      err = "presentation exceeds 1 MiB text budget";
      return false;
    }
    total.nodes += add.nodes;
    total.slots += add.slots;
    total.text_bytes += add.text_bytes;
    if (cur_depth + add.height > total.height)
      total.height = cur_depth + add.height;
    return true;
  }

  bool validate_node(pl_val v, size_t depth, uint64_t& out_key,
                     SubtreeMetrics& out_m) {
    if (depth >= kMaxDepth) {
      err = "presentation exceeds max depth 64";
      return false;
    }
    // Check live-owner validation cache ONLY for already store-owned nodes!
    if (prev_cache && !pl_is_nat63(v) && pl_store_owns(store, v)) {
      SubtreeMetrics cached{};
      if (prev_cache->find(v, cached)) {
        pl_cell* p = pl_as(PL_TAG_APP, v);
        if (p && pl_app_n(p) == 6 && read_pos_handle(pl_app_args(p)[0], out_key)) {
          if (!charge(cached, depth))
            return false;
          cache_hits++;
          out_m = cached;
          if (next_store_metrics)
            next_store_metrics->insert(v, cached);
          return true;
        }
      }
    }

    if (!active_stack.insert(v).second) {
      err = "cycle detected in presentation tree";
      return false;
    }
    struct PopGuard {
      std::unordered_set<pl_val>& s;
      pl_val key;
      ~PopGuard() { s.erase(key); }
    } pop{active_stack, v};

    pl_cell* p = nullptr;
    size_t n = 0;
    if (!is_head_zero_app(v, &p, &n) || n != 6) {
      err = "Node must be [key box props children activate? selected?]";
      return false;
    }
    const pl_val* args = pl_app_args(p);

    SubtreeMetrics own{};
    own.nodes = 1;
    own.slots = 6;
    own.height = 1;

    if (!read_pos_handle(args[0], out_key)) {
      err = "Node key must be positive nat63";
      return false;
    }
    if (!validate_box(args[1], own.slots, err))
      return false;

    PropsValidationInfo pinfo{};
    if (!validate_props(args[2], own.slots, own.text_bytes, pinfo, err))
      return false;

    std::optional<uint64_t> activate;
    std::optional<bool> selected;
    if (!read_opt_pos_handle(args[4], activate, own.slots) ||
        !read_opt_bool(args[5], selected, own.slots)) {
      err = "invalid Node activate? or selected?";
      return false;
    }

    // Charge this node's own footprint before recursing.
    if (!charge(own, depth))
      return false;

    // Children = 0 (empty) or head-0 row of Node.
    size_t child_n = 0;
    const pl_val* child_args = nullptr;
    if (pl_is_nat63(args[3])) {
      if (pl_nat63(args[3]) != 0) {
        err = "Node children must be 0 or head-zero row";
        return false;
      }
    } else {
      pl_cell* cp = nullptr;
      if (!is_head_zero_app(args[3], &cp, &child_n)) {
        err = "Node children must be 0 or head-zero row";
        return false;
      }
      child_args = pl_app_args(cp);
      SubtreeMetrics crow{};
      crow.slots = child_n;
      if (!charge(crow, depth))
        return false;
      own.slots += child_n;
    }

    // Structural child-arity constraints per PropsTag (§3).
    if (pinfo.tag == PropsTag::Scroll && child_n != 1) {
      err = "scroll node must have exactly 1 child";
      return false;
    }
    if (pinfo.tag == PropsTag::Adaptive && child_n != 2) {
      err = "adaptive node must have exactly 2 children";
      return false;
    }

    std::unordered_set<uint64_t> sibling_keys;
    sibling_keys.reserve(child_n);
    bool found_focus = !pinfo.focus_key.has_value();
    size_t max_child_h = 0;

    for (size_t i = 0; i < child_n; i++) {
      uint64_t ck = 0;
      SubtreeMetrics cm{};
      if (!validate_node(child_args[i], depth + 1, ck, cm))
        return false;
      if (!sibling_keys.insert(ck).second) {
        err = "duplicate sibling key in container";
        return false;
      }
      if (pinfo.focus_key && ck == *pinfo.focus_key)
        found_focus = true;
      own.nodes += cm.nodes;
      own.slots += cm.slots;
      own.text_bytes += cm.text_bytes;
      if (cm.height > max_child_h)
        max_child_h = cm.height;
    }

    if (!found_focus) {
      err = "list focus key not present in children";
      return false;
    }

    own.height = 1 + max_child_h;
    out_m = own;
    if (next_store_metrics && !pl_is_nat63(v) && pl_store_owns(store, v))
      next_store_metrics->insert(v, own);
    return true;
  }
};

}  // namespace

bool is_valid_utf8(const uint8_t* s, size_t len) {
  size_t i = 0;
  while (i < len) {
    uint8_t c = s[i];
    if (c < 0x80) {
      i += 1;
    } else if ((c & 0xE0) == 0xC0) {
      if (i + 1 >= len)
        return false;
      uint8_t c1 = s[i + 1];
      if ((c1 & 0xC0) != 0x80)
        return false;
      uint32_t cp = ((uint32_t)(c & 0x1F) << 6) | (c1 & 0x3F);
      if (cp < 0x80)
        return false;
      i += 2;
    } else if ((c & 0xF0) == 0xE0) {
      if (i + 2 >= len)
        return false;
      uint8_t c1 = s[i + 1], c2 = s[i + 2];
      if ((c1 & 0xC0) != 0x80 || (c2 & 0xC0) != 0x80)
        return false;
      uint32_t cp = ((uint32_t)(c & 0x0F) << 12) | ((uint32_t)(c1 & 0x3F) << 6) |
                    (c2 & 0x3F);
      if (cp < 0x800 || (cp >= 0xD800 && cp <= 0xDFFF))
        return false;
      i += 3;
    } else if ((c & 0xF8) == 0xF0) {
      if (i + 3 >= len)
        return false;
      uint8_t c1 = s[i + 1], c2 = s[i + 2], c3 = s[i + 3];
      if ((c1 & 0xC0) != 0x80 || (c2 & 0xC0) != 0x80 || (c3 & 0xC0) != 0x80)
        return false;
      uint32_t cp = ((uint32_t)(c & 0x07) << 18) |
                    ((uint32_t)(c1 & 0x3F) << 12) |
                    ((uint32_t)(c2 & 0x3F) << 6) | (c3 & 0x3F);
      if (cp < 0x10000 || cp > 0x10FFFF)
        return false;
      i += 4;
    } else {
      return false;
    }
  }
  return true;
}

bool validate_ingress_text(const std::string& text, size_t max_bytes,
                           std::string& err) {
  if (text.size() > max_bytes) {
    err = "text exceeds byte budget";
    return false;
  }
  if (!text.empty() && text.back() == '\0') {
    err = "trailing U+0000 is not permitted in PLAN text cord";
    return false;
  }
  if (!is_valid_utf8(reinterpret_cast<const uint8_t*>(text.data()),
                     text.size())) {
    err = "ill-formed UTF-8 at text ingress";
    return false;
  }
  return true;
}

bool decode_cord(pl_val v, std::string& out, size_t max_bytes,
                 std::string& err) {
  size_t bytes = 0;
  return validate_cord_val(v, max_bytes, bytes, &out, err);
}

bool validate_hello(pl_val hello, uint64_t& out_session, std::string& err) {
  pl_cell* p = nullptr;
  size_t n = 0;
  if (!is_head_zero_app(hello, &p, &n) || n != 2) {
    err = "Hello must be [version session]";
    return false;
  }
  const pl_val* args = pl_app_args(p);
  uint64_t ver = 0, sess = 0;
  if (!read_nat63_val(args[0], ver)) {
    err = "Hello version must be nat63";
    return false;
  }
  if (ver != kAbiVersion) {
    err = "unsupported ABI version";
    return false;
  }
  if (!read_pos_handle(args[1], sess)) {
    err = "Hello session must be positive nat63";
    return false;
  }
  out_session = sess;
  return true;
}

ValidationResult validate_presentation(pl_store* store, pl_val pres,
                                       const ValidationCache* prev_cache,
                                       ValidationCache* next_store_metrics) {
  ValidationResult res{};
  pl_cell* p = nullptr;
  size_t n = 0;
  if (!is_head_zero_app(pres, &p, &n) || n != 5) {
    res.error = "Presentation must be [session seq outcome message? tree]";
    return res;
  }
  const pl_val* args = pl_app_args(p);
  uint64_t sess = 0, seq = 0, outcome = 0;
  if (!read_pos_handle(args[0], sess)) {
    res.error = "Presentation session must be positive nat63";
    return res;
  }
  if (!read_nat63_val(args[1], seq)) {
    res.error = "Presentation seq must be nat63";
    return res;
  }
  if (!read_nat63_val(args[2], outcome) || outcome > 5) {
    res.error = "Presentation outcome out of range (0..5)";
    return res;
  }

  bool has_msg = false;
  pl_val msg_inner = 0;
  if (!read_opt_slot(args[3], has_msg, msg_inner)) {
    res.error = "Presentation message? must be 0 or [cord]";
    return res;
  }
  size_t msg_bytes = 0;
  if (has_msg) {
    std::string msg;
    if (!validate_cord_val(msg_inner, kMaxFieldBytes, msg_bytes, &msg,
                           res.error)) {
      return res;
    }
    res.message = std::move(msg);
  }

  NodeValidator nv{};
  nv.store = store;
  nv.prev_cache = prev_cache;
  nv.next_store_metrics = next_store_metrics;
  nv.total.slots = 5 + (has_msg ? 1u : 0u);
  nv.total.text_bytes = msg_bytes;

  uint64_t root_key = 0;
  SubtreeMetrics root_m{};
  if (!nv.validate_node(args[4], 0, root_key, root_m)) {
    res.error = nv.err;
    return res;
  }

  res.ok = true;
  res.session = sess;
  res.seq = seq;
  res.outcome = static_cast<Outcome>(outcome);
  res.tree = args[4];
  res.metrics = nv.total;
  res.cache_hits = nv.cache_hits;
  return res;
}

bool build_event_plan(en_wisp* w, const Event& ev, pl_val& out_event,
                      std::string& err) {
  if (ev.session == 0 || ev.session > PL_NAT63_MAX) {
    err = "event session out of nat63 handle range";
    return false;
  }
  if (ev.seq == 0 || ev.seq > PL_NAT63_MAX) {
    err = "event seq out of nat63 handle range";
    return false;
  }

  size_t total_text = 0;
  size_t mark = en_root_mark(w);
  auto push_tmp = [&](pl_val v) -> size_t {
    en_root_push(w, v);
    return w->tmp_s - 1;
  };
  struct RestoreTmp {
    en_wisp* w;
    size_t mark;
    ~RestoreTmp() { en_root_pop(w, mark); }
  } restore{w, mark};

  pl_val intent_val = 0;
  const Intent& in = ev.intent;
  switch (in.kind) {
    case Intent::Kind::Open: {
      if (in.fixture > PL_NAT63_MAX) {
        err = "open fixture out of range";
        return false;
      }
      if (!validate_ingress_text(in.nonce, kMaxFieldBytes, err))
        return false;
      total_text += in.nonce.size();
      if (total_text > kMaxEventBytes) {
        err = "event text exceeds 256 KiB budget";
        return false;
      }
      size_t n_ix = push_tmp(en_bytes_nat(w, in.nonce.data(), in.nonce.size()));
      pl_val args[3] = {0, in.fixture, w->tmp_v[n_ix]};
      intent_val = en_app_make(w, 0, 3, args);
      break;
    }
    case Intent::Kind::Edit: {
      if (in.field == 0 || in.field > PL_NAT63_MAX ||
          in.edit_seq > PL_NAT63_MAX) {
        err = "edit handles out of range";
        return false;
      }
      if (!validate_ingress_text(in.text, kMaxFieldBytes, err))
        return false;
      total_text += in.text.size();
      if (total_text > kMaxEventBytes) {
        err = "event text exceeds 256 KiB budget";
        return false;
      }
      size_t t_ix = push_tmp(en_bytes_nat(w, in.text.data(), in.text.size()));
      pl_val args[4] = {1, in.field, in.edit_seq, w->tmp_v[t_ix]};
      intent_val = en_app_make(w, 0, 4, args);
      break;
    }
    case Intent::Kind::Activate: {
      if (in.action == 0 || in.action > PL_NAT63_MAX) {
        err = "activate action out of range";
        return false;
      }
      size_t fields_base = w->tmp_s;
      for (const FieldInput& fv : in.fields) {
        if (fv.field == 0 || fv.field > PL_NAT63_MAX ||
            fv.edit_seq > PL_NAT63_MAX) {
          err = "activate field handle out of range";
          return false;
        }
        if (!validate_ingress_text(fv.text, kMaxFieldBytes, err))
          return false;
        total_text += fv.text.size();
        if (total_text > kMaxEventBytes) {
          err = "event text exceeds 256 KiB budget";
          return false;
        }
        size_t t_ix = push_tmp(en_bytes_nat(w, fv.text.data(), fv.text.size()));
        pl_val fargs[3] = {fv.field, fv.edit_seq, w->tmp_v[t_ix]};
        pl_val frow = en_app_make(w, 0, 3, fargs);
        w->tmp_v[t_ix] = frow;  // replace text slot with rooted [field seq text]
      }
      pl_val fields_row = 0;
      if (!in.fields.empty()) {
        fields_row = en_app_make(w, 0, in.fields.size(), w->tmp_v + fields_base);
      }
      size_t fr_ix = push_tmp(fields_row);
      pl_val args[3] = {2, in.action, w->tmp_v[fr_ix]};
      intent_val = en_app_make(w, 0, 3, args);
      break;
    }
    case Intent::Kind::Demand: {
      if (in.list_id == 0 || in.list_id > PL_NAT63_MAX ||
          in.generation > PL_NAT63_MAX || in.edge > 1 ||
          in.cursor > PL_NAT63_MAX) {
        err = "demand parameters out of range";
        return false;
      }
      size_t vk_base = w->tmp_s;
      for (uint64_t k : in.visible_keys) {
        if (k == 0 || k > PL_NAT63_MAX) {
          err = "demand visible key out of range";
          return false;
        }
        push_tmp(k);
      }
      pl_val vk_row = 0;
      if (!in.visible_keys.empty()) {
        vk_row = en_app_make(w, 0, in.visible_keys.size(), w->tmp_v + vk_base);
      }
      size_t vk_ix = push_tmp(vk_row);
      pl_val args[6] = {3,          in.list_id, in.generation,
                        in.edge,    in.cursor,  w->tmp_v[vk_ix]};
      intent_val = en_app_make(w, 0, 6, args);
      break;
    }
    case Intent::Kind::Back: {
      if (in.action == 0 || in.action > PL_NAT63_MAX) {
        err = "back action out of range";
        return false;
      }
      pl_val args[2] = {4, in.action};
      intent_val = en_app_make(w, 0, 2, args);
      break;
    }
    case Intent::Kind::Close: {
      pl_val args[1] = {5};
      intent_val = en_app_make(w, 0, 1, args);
      break;
    }
  }

  size_t i_ix = push_tmp(intent_val);
  pl_val ev_args[3] = {ev.session, ev.seq, w->tmp_v[i_ix]};
  out_event = en_app_make(w, 0, 3, ev_args);
  return true;
}

pl_val build_step_arg(en_wisp* w, pl_val prev_tree, pl_val event_val) {
  size_t mark = en_root_mark(w);
  en_root_push(w, event_val);
  en_root_push(w, prev_tree);
  pl_val prev_opt = 0;
  if (w->tmp_v[mark + 1] != 0) {
    pl_val one[1] = {w->tmp_v[mark + 1]};
    prev_opt = en_app_make(w, 0, 1, one);
  }
  w->tmp_v[mark + 1] = prev_opt;
  pl_val pair[2] = {w->tmp_v[mark + 1], w->tmp_v[mark]};
  pl_val result = en_app_make(w, 0, 2, pair);
  en_root_pop(w, mark);
  return result;
}

bool read_node_summary(pl_val node, NodeSummary& out) {
  pl_cell* p = nullptr;
  size_t n = 0;
  if (!is_head_zero_app(node, &p, &n) || n != 6)
    return false;
  const pl_val* args = pl_app_args(p);
  if (!read_pos_handle(args[0], out.key))
    return false;
  out.box = args[1];
  out.props = args[2];
  pl_cell* pp = nullptr;
  size_t pn = 0;
  uint64_t ptag = 0;
  if (!is_head_zero_app(out.props, &pp, &pn) || pn < 1 ||
      !read_nat63_val(pl_app_args(pp)[0], ptag) || ptag > 11)
    return false;
  out.kind = static_cast<PropsTag>(ptag);
  out.children = args[3];
  if (pl_is_nat63(out.children)) {
    out.child_count = 0;
  } else {
    pl_cell* cp = nullptr;
    if (!is_head_zero_app(out.children, &cp, &out.child_count))
      return false;
  }
  size_t dummy_slots = 0;
  if (!read_opt_pos_handle(args[4], out.activate, dummy_slots) ||
      !read_opt_bool(args[5], out.selected, dummy_slots))
    return false;
  return true;
}

pl_val read_child_at(pl_val children_row, size_t idx) {
  if (pl_is_nat63(children_row))
    return 0;
  pl_cell* cp = pl_as(PL_TAG_APP, children_row);
  if (!cp || idx >= pl_app_n(cp))
    return 0;
  return pl_app_args(cp)[idx];
}

}  // namespace shrine::widgets
