#pragma once
#include "plan.hpp"
#include <nlohmann/json.hpp>
#include <cmath>
#include <string>
#include <string_view>
#include <stdexcept>

namespace goo_plan {
using Json = nlohmann::json;
using std::string;

inline void require(bool ok, std::string_view detail) {
    if (!ok) throw std::runtime_error(string(detail));
}
inline string hex(const unsigned char *data, size_t n) {
    string result;
    const char *digits = "0123456789abcdef";
    for (size_t i = 0; i < n; i++) {
        result += digits[data[i] >> 4];
        result += digits[data[i] & 15];
    }
    return result;
}
inline unsigned integer(const Json &j) {
    require(j.is_number_integer() && j >= 0 && j <= 0x7fffffff, "Invalid workspace integer");
    return j.get<unsigned>();
}

// The stdlib/json constructors are PLAN values. There is no text codec here.
enum { Array, Boolean, Null, Number, Object, Real, String };
inline string text(Value v) {
    string out(goo_text(v, nullptr), '\0');
    if (!out.empty()) goo_text(v, out.data());
    return out;
}
inline double decimal(Value v) {
    const string literal = text(v);
    size_t n;
    double value = std::stod(literal, &n);
    require(n == literal.size() && std::isfinite(value), "Non-finite Foil number");
    return value;
}
// Only interfaces with a document contract need a materialized tree.
inline Json project(Value v, unsigned depth = 0) {
    require(depth < 64, "Invalid command depth");
    Value x = goo_at(v, 0);
    unsigned tag = goo_tag(v);
    switch (tag) {
    case Null:
        return nullptr;
    case Boolean:
        return bool(x);
    case String:
        return text(x);
    case Number:
        if (x) return -int64_t(goo_at(v, 1));
        return goo_at(v, 1);
    case Real:
        return decimal(x);
    case Array:
    case Object:
        break;
    default:
        throw std::runtime_error("Invalid Foil host command");
    }
    Json out = tag == Object ? Json::object() : Json::array();
    for (unsigned i = 0; i < goo_count(x); i++) {
        Value p = goo_at(x, i);
        if (tag == Object)
            out[text(goo_at(p, 0))] = project(goo_at(p, 1), depth + 1);
        else
            out.push_back(project(p, depth + 1));
    }
    return out;
}
} // namespace goo_plan
