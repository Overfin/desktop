// The app's own title bar: back on the left, then the menu and the window's
// buttons on the right (on the side the desktop's setting puts them); the
// rest moves the window. Transparent over a site that makes room for it in its
// header (its marker), solid over one that doesn't (the page then starts
// below it). On the player page it comes and goes with the site's controls;
// in full screen it's gone.
#pragma once

#include <gtk/gtk.h>

namespace overfin::gtk {

class Window;

class Titlebar {
public:
    explicit Titlebar(Window &window);

    GtkWidget *widget() const { return bar_; }

    void set_back_visible(bool visible);
    // set_solid: a solid bar (a site without the marker, or no site).
    void set_solid(bool solid);
    // set_shown: false fades the bar out (the player's controls hidden).
    void set_shown(bool shown);
    // set_fullscreen hides the bar while the window is full screen.
    void set_fullscreen(bool on);
    void set_fullscreen_checked(bool on);

private:
    Window &window_;
    GtkWidget *bar_ = nullptr;
    GtkWidget *back_ = nullptr;
    GSimpleActionGroup *actions_ = nullptr;
    bool shown_ = true;
    bool fullscreen_ = false;
};

} // namespace overfin::gtk
