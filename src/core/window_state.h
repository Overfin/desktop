// The window as it was left: its size, where it was (where the desktop lets
// an app place itself), maximised, full screen. It opens the same way.
#pragma once

#include <string>

namespace overfin {

struct WindowState {
    // The smallest the window goes: the site's phone layout fits.
    static constexpr int kMinWidth = 360;
    static constexpr int kMinHeight = 360;

    int width = 1280;
    int height = 800;
    // Where it was, when the desktop says (not on Wayland): -1, unknown.
    int x = -1;
    int y = -1;
    bool maximized = false;
    bool fullscreen = false;

    std::string encode() const;
    // decode reads what encode wrote; anything else is the default window.
    static WindowState decode(const std::string *text);

    bool operator==(const WindowState &) const = default;
};

} // namespace overfin
