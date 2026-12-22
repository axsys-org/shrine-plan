// A read-only view of Foil's stdlib/json constructors. No object, row or
// member is copied into a DOM. Finish all reads before the next Enki call.
namespace emitted {
#include "../wasm/paint-source.h"
#include "../wasm/icon-path.h"
}
struct Borrow {
    Value raw;
    uint64_t keys = UINT64_MAX;
    Value colors = 0;
    unsigned tag() const { return goo_tag(raw); }
    bool is_array() const { return tag() == Array; }
    bool is_boolean() const { return tag() == Boolean; }
    bool is_null() const { return tag() == Null; }
    bool is_object() const { return tag() == Object; }
    bool is_number_integer() const { return tag() == Number; }
    bool is_number() const { return is_number_integer() || tag() == Real; }
    bool is_string() const { return tag() == String; }
    Value payload() const { return goo_at(raw, 0); }
    unsigned size() const { return goo_count(payload()); }
    bool empty() const { return !size(); }
    Borrow at(unsigned i) const {
        if (!is_array() || i >= size()) throw std::runtime_error("Invalid Foil row index");
        return {goo_at(payload(), i)};
    }
    Value lookup(const char *key) const {
        auto v = is_object() ? goo_lookup(payload(), key, keys) : 0;
        return colors && v ? emitted::goo_color({payload(), keys, colors}, key, v) : v;
    }
    bool contains(const char *key) const { return lookup(key) != 0; }
    bool paint(Item &out) const {
        const auto p = emitted::goo_emit({payload(), keys, colors});
        out.x=p.x; out.y=p.y; out.w=p.w; out.h=p.h; out.size=p.size;
        out.radius=p.radius; out.border=p.border; out.spacing=p.letterSpacing;
        out.fill_opacity=p.fillOpacity; out.fill=p.fill; out.stroke=p.stroke;
        out.ink=p.ink; out.focus_stroke=p.focusStroke;
        out.paint_op=p.op; out.paint_brush=p.brush;
        for (float value : {p.x,p.y,p.w,p.h,p.size,p.radius,p.border,p.letterSpacing})
            if (!std::isfinite(value) || std::abs(value)>1000000) return false;
        return contains("x") && contains("y") && contains("w") && contains("h") &&
               p.fillOpacity>=0 && p.fillOpacity<=1 && p.fill>=-1 && p.stroke>=-1 && p.ink>=-1 && p.focusStroke>=-1;
    }
    Borrow operator[](const char *key) const {
        auto v = lookup(key);
        if (!v) throw std::runtime_error(string("Missing Foil property ") + key);
        return {v};
    }
    unsigned natural() const {
        Value n = goo_at(raw, 1);
        if (!is_number_integer() || payload() || n > INT32_MAX) throw std::runtime_error("Invalid Foil index");
        return unsigned(n);
    }
    template <class T> T get() const {
        if constexpr (std::is_same_v<T, string>) {
            if (!is_string()) throw std::runtime_error("Expected Foil string");
            return text(payload());
        } else if constexpr (std::is_same_v<T, bool>) {
            if (!is_boolean() || payload() > 1) throw std::runtime_error("Expected Foil boolean");
            return bool(payload());
        } else if constexpr (std::is_arithmetic_v<T>) {
            if (tag() == Real) {
                if constexpr (std::is_floating_point_v<T>) return T(decimal(payload()));
            }
            Value n = goo_at(raw, 1);
            if (!is_number_integer() || n > 9007199254740991ULL) throw std::runtime_error("Invalid Foil number");
            int64_t v = payload() ? -int64_t(n) : int64_t(n);
            if constexpr (std::is_integral_v<T>)
                if (!std::in_range<T>(v)) throw std::runtime_error("Foil integer out of range");
            return T(v);
        } else {
            T result;
            if (!is_array()) throw std::runtime_error("Expected Foil row");
            result.reserve(size());
            for (unsigned i = 0; i < size(); ++i)
                result.push_back(at(i).get<typename T::value_type>());
            return result;
        }
    }
    bool operator==(const char *s) const { return is_string() && text(payload()) == s; }
    bool operator<(int n) const { return get<int64_t>() < n; }
    bool operator>(int n) const { return get<int64_t>() > n; }
    template <class T> T value(const char *key, T fallback) const {
        auto v = lookup(key);
        return v ? Borrow{v}.get<T>() : fallback;
    }
    string value(const char *key, const char *fallback) const { return value<string>(key, fallback); }
    struct Cursor;
    Cursor find(const char *key) const;
    Cursor begin() const;
    Cursor end() const;
};

struct Borrow::Cursor {
    Borrow item;
    Value row = 0;
    unsigned index = 0;
    bool operator==(const Cursor &other) const { return item.raw == other.item.raw && index == other.index; }
    const Borrow *operator->() const { return &item; }
    Borrow operator*() const { return item; }
    void operator++() {
        item.raw = goo_at(row, ++index);
        if (!item.raw) index = 0;
    }
};
Borrow::Cursor Borrow::find(const char *key) const {
    return {{lookup(key)}};
}
Borrow::Cursor Borrow::begin() const {
    if (!is_array()) throw std::runtime_error("Expected Foil row");
    return {{goo_at(payload(), 0)}, payload()};
}
Borrow::Cursor Borrow::end() const {
    return {{0}};
}
