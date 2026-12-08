#include "brand.h"

#include <map>
#include <memory>
#include <vector>

#include "../core/json.h"
#include "../core/servers.h"
#include "http.h"

namespace overfin::brand {

namespace {

// An Overfin server's info is small: what's beyond this isn't read.
constexpr size_t kInfoMost = 64 * 1024;
constexpr size_t kBrandingMost = 64 * 1024;
constexpr size_t kLogoMost = 8 * 1024 * 1024;

// Overfin's mark: a cinema ticket, the O of Overfin punched through (the
// same as the other apps' and the site's).
constexpr const char *kMark =
    R"SVG(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64" width="128" height="128"><defs><linearGradient id="g" x1="0" y1="0" x2="64" y2="64" gradientUnits="userSpaceOnUse"><stop offset="0" stop-color="#E0313F"/><stop offset="1" stop-color="#FF9A3D"/></linearGradient></defs><path fill="url(#g)" fill-rule="evenodd" d="M11 9H53A5 5 0 0 1 58 14V24.5A7.5 7.5 0 0 0 58 39.5V50A5 5 0 0 1 53 55H11A5 5 0 0 1 6 50V39.5A7.5 7.5 0 0 0 6 24.5V14A5 5 0 0 1 11 9ZM14.5 32A11.5 11.5 0 1 0 37.5 32A11.5 11.5 0 1 0 14.5 32ZM20.5 32A5.5 5.5 0 1 0 31.5 32A5.5 5.5 0 1 0 20.5 32ZM45.5 12.5H48.5V16.7H45.5ZM45.5 21.2H48.5V25.4H45.5ZM45.5 29.9H48.5V34.1H45.5ZM45.5 38.6H48.5V42.8H45.5ZM45.5 47.3H48.5V51.5H45.5Z"/></svg>)SVG";

// The logos read while the app runs: nullptr, the server has none; and
// those waiting for one being read.
struct Logos {
    std::map<std::string, GdkTexture *> known;
    std::map<std::string, std::vector<std::function<void(GdkTexture *)>>> waiting;
};

Logos &logos() {
    static Logos l;
    return l;
}

GdkTexture *texture_of(const std::string &bytes) {
    GBytes *b = g_bytes_new(bytes.data(), bytes.size());
    GdkTexture *t = gdk_texture_new_from_bytes(b, nullptr);
    g_bytes_unref(b);
    return t;
}

void logo_read(const std::string &origin, GdkTexture *t) {
    auto &l = logos();
    l.known[origin] = t;
    auto callbacks = std::move(l.waiting[origin]);
    l.waiting.erase(origin);
    for (auto &cb : callbacks) cb(t);
}

} // namespace

void ask_info(const std::string &origin, std::function<void(Info)> done) {
    http::get(origin + "/api/v1/info", kInfoMost, [done = std::move(done)](http::Answer a) {
        Info info;
        if (a.status == 0) {
            info.unreachable = true;
            return done(info);
        }
        if (a.status != 200) return done(info);
        auto v = json::parse(a.body);
        // An Overfin server says its API's version, its features and its name.
        if (!v || !v->get("apiVersion").is_string() || !v->get("features").is_array() || !v->get("name").is_string()) return done(info);
        info.name = v->get("name").as_string();
        done(info);
    });
}

void branding(const std::string &origin, std::function<void(std::optional<Branding>)> done) {
    http::get(origin + "/api/v1/branding", kBrandingMost, [origin, done = std::move(done)](http::Answer a) {
        if (a.status != 200) return done(std::nullopt);
        auto v = json::parse(a.body);
        if (!v || !v->get("custom").as_bool()) return done(std::nullopt);
        Branding b;
        b.name = v->get("name").string_or("");
        if (auto address = logo_address(origin, v->get("logo").string_or(""))) b.logo = *address;
        done(b);
    });
}

void logo(const std::string &origin, std::function<void(GdkTexture *)> done) {
    auto &l = logos();
    if (auto it = l.known.find(origin); it != l.known.end()) return done(it->second);
    bool asking = l.waiting.count(origin) > 0;
    l.waiting[origin].push_back(std::move(done));
    if (asking) return;
    branding(origin, [origin](std::optional<Branding> b) {
        if (!b || !b->logo) return logo_read(origin, nullptr);
        http::get(*b->logo, kLogoMost, [origin](http::Answer a) {
            logo_read(origin, a.status == 200 ? texture_of(a.body) : nullptr);
        });
    });
}

void forget_logo(const std::string &origin) {
    auto &l = logos();
    if (auto it = l.known.find(origin); it != l.known.end()) {
        if (it->second) g_object_unref(it->second);
        l.known.erase(it);
    }
}

GdkTexture *overfin_logo() {
    static GdkTexture *t = texture_of(kMark);
    return t;
}

} // namespace overfin::brand
