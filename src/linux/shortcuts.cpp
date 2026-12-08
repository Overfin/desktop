#include "shortcuts.h"

#include <cairo.h>
#include <glib/gstdio.h>
#include <gtk/gtk.h>

#include <cstdint>
#include <cstdio>
#include <vector>

#include "../core/json.h"
#include "../core/texts.h"
#include "app.h"
#include "brand.h"
#include "files.h"
#include "http.h"

namespace overfin::shortcuts {

namespace {

// The icon's size, and the part the logo takes (as Android's adaptive icon:
// 264 of 432), on the page's colour.
constexpr int kIconSize = 256;
constexpr double kLogoPart = 264.0 / 432.0;

std::string offered_path() { return files::config_dir() + "/offered.json"; }

json::Value offered() {
    auto text = files::read(offered_path());
    auto v = text ? json::parse(*text) : std::nullopt;
    return v && v->is_object() ? *v : json::Value::object();
}

void mark_offered(const std::string &origin, bool on) {
    json::Value all = offered();
    json::Value next = json::Value::object();
    for (const auto &[k, v] : all.members()) if (k != origin) next.set(k, v);
    if (on) next.set(origin, true);
    files::write(offered_path(), next.dump());
}

std::string desktop_path(const std::string &origin) { return files::applications_dir() + "/" + app_id(origin) + ".desktop"; }
std::string icon_path(const std::string &origin) { return files::data_dir() + "/icons/" + app_id(origin) + ".png"; }

// The program to start: this one, where it is.
std::string program() {
    char *path = g_file_read_link("/proc/self/exe", nullptr);
    std::string p = path ? path : "overfin-desktop";
    g_free(path);
    return p;
}

// A value of a desktop entry's key: no line breaks.
std::string entry_value(std::string s) {
    for (auto &c : s) if (c == '\n' || c == '\r') c = ' ';
    return s;
}

// An Exec argument, quoted as the desktop entry spec says.
std::string exec_arg(const std::string &s) {
    std::string q = "\"";
    for (char c : s) {
        if (c == '"' || c == '`' || c == '$' || c == '\\') q += '\\';
        q += c;
    }
    q += '"';
    return q;
}

// write_icon draws the logo centred on the page's colour, as a PNG.
bool write_icon(GdkTexture *logo, const std::string &path) {
    int w = gdk_texture_get_width(logo), h = gdk_texture_get_height(logo);
    if (w <= 0 || h <= 0) return false;
    int stride = cairo_format_stride_for_width(CAIRO_FORMAT_ARGB32, w);
    std::vector<unsigned char> pixels(static_cast<size_t>(stride) * h);
    gdk_texture_download(logo, pixels.data(), stride);
    cairo_surface_t *src = cairo_image_surface_create_for_data(pixels.data(), CAIRO_FORMAT_ARGB32, w, h, stride);
    cairo_surface_t *icon = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, kIconSize, kIconSize);
    cairo_t *cr = cairo_create(icon);
    cairo_set_source_rgb(cr, 12 / 255.0, 13 / 255.0, 17 / 255.0);
    cairo_paint(cr);
    double scale = kIconSize * kLogoPart / std::max(w, h);
    cairo_translate(cr, (kIconSize - w * scale) / 2, (kIconSize - h * scale) / 2);
    cairo_scale(cr, scale, scale);
    cairo_set_source_surface(cr, src, 0, 0);
    cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
    cairo_paint(cr);
    cairo_destroy(cr);
    char *dir = g_path_get_dirname(path.c_str());
    g_mkdir_with_parents(dir, 0700);
    g_free(dir);
    bool ok = cairo_surface_write_to_png(icon, path.c_str()) == CAIRO_STATUS_SUCCESS;
    cairo_surface_destroy(icon);
    cairo_surface_destroy(src);
    return ok;
}

// in_menu: the server's entry is in the applications menu (not hidden).
bool in_menu(const std::string &origin) {
    auto text = files::read(desktop_path(origin));
    return text && text->find("\nNoDisplay=true\n") == std::string::npos;
}

// write_launcher writes the server's entry: in the menu (shown), or hidden,
// there for the taskbar's name and logo only; a hidden one never replaces
// one in the menu.
void write_launcher(const std::string &origin, const std::string &name, const std::string &icon, bool shown) {
    if (!shown && in_menu(origin)) return;
    std::string id = app_id(origin);
    std::string entry = "[Desktop Entry]\n"
                        "Type=Application\n"
                        "Name=" + entry_value(name) + "\n"
                        "Comment=" + entry_value(shown_address(origin)) + "\n"
                        "Exec=" + exec_arg(program()) + " --server " + exec_arg(origin) + "\n"
                        "Icon=" + icon + "\n"
                        "Terminal=false\n"
                        "Categories=AudioVideo;Video;Player;\n"
                        "StartupNotify=true\n"
                        "StartupWMClass=" + id + "\n" +
                        (shown ? "" : "NoDisplay=true\n");
    files::write(desktop_path(origin), entry);
    // The menu shows it at once: the folder's change tells the desktop.
    g_chmod(desktop_path(origin).c_str(), 0700);
}

// make writes the launcher, in the menu or hidden: the branding's name and
// logo, or (without branding) fallback_name and Overfin's icon; nothing
// without a name.
void make(const std::string &origin, const std::string &fallback_name, bool shown) {
    brand::branding(origin, [origin, fallback_name, shown](std::optional<brand::Branding> b) {
        std::string name = b && !b->name.empty() ? b->name : fallback_name;
        if (name.empty()) return;
        brand::logo(origin, [origin, name, shown](GdkTexture *logo) {
            std::string icon = gtk::kAppId;
            if (logo && write_icon(logo, icon_path(origin))) icon = icon_path(origin);
            write_launcher(origin, name, icon, shown);
        });
    });
}

} // namespace

std::string app_id(const std::string &origin) {
    // FNV-1a: the same id for the same server, every time.
    uint64_t h = 1469598103934665603ULL;
    for (unsigned char c : origin) {
        h ^= c;
        h *= 1099511628211ULL;
    }
    char buf[24];
    std::snprintf(buf, sizeof buf, "%016llx", static_cast<unsigned long long>(h));
    return std::string(gtk::kAppId) + ".s" + buf;
}

void offer(gtk::Window &window, const std::string &origin) {
    if (offered().has(origin)) return;
    std::weak_ptr<bool> alive = window.alive();
    brand::branding(origin, [&window, alive, origin](std::optional<brand::Branding> b) {
        if (alive.expired() || !b || b->name.empty()) return;
        mark_offered(origin, true);
        window.ask(text_with(Text::OfferIcon, b->name), shown_address(origin), text(Text::Add), false, [origin] { make(origin, "", true); });
    });
}

void add(const ServerEntry &entry) { make(entry.origin, entry.name, true); }

void hidden(const ServerEntry &entry) {
    // At once, for the window about to take the id; the branding's after.
    if (!files::read(desktop_path(entry.origin))) write_launcher(entry.origin, entry.name, gtk::kAppId, false);
    make(entry.origin, entry.name, false);
}

void remove(const std::string &origin) {
    mark_offered(origin, false);
    files::remove(desktop_path(origin));
    files::remove(icon_path(origin));
}

} // namespace overfin::shortcuts
