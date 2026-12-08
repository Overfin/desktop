// Where the app keeps its things on this computer (XDG's places), and
// reading and writing them.
#pragma once

#include <optional>
#include <string>

namespace overfin::files {

// config_dir: ~/.config/overfin-desktop (the server list, the window).
std::string config_dir();
// data_dir: ~/.local/share/overfin-desktop (the sites' sign-ins and data, logos).
std::string data_dir();
// cache_dir: ~/.cache/overfin-desktop.
std::string cache_dir();
// applications_dir: ~/.local/share/applications (the servers' launchers).
std::string applications_dir();

std::optional<std::string> read(const std::string &path);
// write replaces the file whole (a new file renamed over it), its folder made.
bool write(const std::string &path, const std::string &content);
bool remove(const std::string &path);

} // namespace overfin::files
