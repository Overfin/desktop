#include "window_state.h"

#include <algorithm>

#include "json.h"

namespace overfin {

namespace {
// What a screen can be: beyond, it's no size read right.
constexpr int kMost = 32768;
} // namespace

std::string WindowState::encode() const {
    json::Value v = json::Value::object();
    v.set("width", width);
    v.set("height", height);
    v.set("x", x);
    v.set("y", y);
    v.set("maximized", maximized);
    v.set("fullscreen", fullscreen);
    return v.dump();
}

WindowState WindowState::decode(const std::string *text) {
    WindowState s;
    if (text == nullptr) return s;
    auto v = json::parse(*text);
    if (!v || !v->is_object()) return s;
    auto number = [&](const char *key, int fallback, int least) {
        const auto &n = v->get(key);
        if (!n.is_number()) return fallback;
        double d = n.as_number();
        if (d < least || d > kMost) return fallback;
        return static_cast<int>(d);
    };
    s.width = std::max(kMinWidth, number("width", s.width, 1));
    s.height = std::max(kMinHeight, number("height", s.height, 1));
    s.x = number("x", -1, -kMost);
    s.y = number("y", -1, -kMost);
    s.maximized = v->get("maximized").as_bool();
    s.fullscreen = v->get("fullscreen").as_bool();
    return s;
}

} // namespace overfin
