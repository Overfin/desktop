// The player's picture, under the page. Two ways, one chosen per display:
//
// - On Wayland with colour management (video_wayland.cpp): the picture has
//   its own surface under the window, which libmpv draws into through EGL,
//   and which tells the desktop its colours: in HDR (BT.2100 PQ) on a screen
//   that shows more than its white, so HDR videos keep their highlights.
// - Elsewhere (X11, older Wayland desktops): an OpenGL area in the window,
//   libmpv drawing into it (its render API), in SDR: libmpv maps HDR videos
//   onto it itself.
//
// Either way the window system's display is passed on, so the graphics card
// decodes (VA-API).
#pragma once

#include <gtk/gtk.h>

#include <memory>

namespace overfin {
class Player;
}

namespace overfin::gtk {

class Video {
public:
    // make chooses the way for the display the app runs on.
    static std::unique_ptr<Video> make(Player &player);
    virtual ~Video() = default;

    // widget is what the window lays out under the page.
    virtual GtkWidget *widget() const = 0;
    // redraw asks for the next picture to be drawn (from any thread).
    virtual void redraw() = 0;
    // shown says a video started or stopped: with none, the picture's own
    // surface holds nothing (else its last picture, at its last size, would
    // stick out of a window made smaller).
    virtual void shown(bool) {}
};

// wayland_video is the picture's own surface, or nullptr when the display
// isn't Wayland or lacks what it needs (video_wayland.cpp).
std::unique_ptr<Video> wayland_video(Player &player);

} // namespace overfin::gtk
