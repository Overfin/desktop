#include "files.h"

#include <glib.h>
#include <glib/gstdio.h>

#include <cstdio>

namespace overfin::files {

namespace {
std::string under(const char *base, const char *name) {
    char *path = g_build_filename(base, name, nullptr);
    std::string s = path;
    g_free(path);
    return s;
}
} // namespace

std::string config_dir() { return under(g_get_user_config_dir(), "overfin-desktop"); }
std::string data_dir() { return under(g_get_user_data_dir(), "overfin-desktop"); }
std::string cache_dir() { return under(g_get_user_cache_dir(), "overfin-desktop"); }
std::string applications_dir() { return under(g_get_user_data_dir(), "applications"); }

std::optional<std::string> read(const std::string &path) {
    char *content = nullptr;
    gsize length = 0;
    if (!g_file_get_contents(path.c_str(), &content, &length, nullptr)) return std::nullopt;
    std::string s(content, length);
    g_free(content);
    return s;
}

bool write(const std::string &path, const std::string &content) {
    char *dir = g_path_get_dirname(path.c_str());
    g_mkdir_with_parents(dir, 0700);
    g_free(dir);
    return g_file_set_contents_full(path.c_str(), content.data(), static_cast<gssize>(content.size()),
                                   G_FILE_SET_CONTENTS_CONSISTENT, 0600, nullptr);
}

bool remove(const std::string &path) { return std::remove(path.c_str()) == 0; }

} // namespace overfin::files
