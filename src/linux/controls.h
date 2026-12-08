// The app's controls, over the top of the page: the window has no title bar
// (not even a see-through one). Back on the left; the menu, then the
// window's buttons (minimise, maximise, close) on the right, or the window's
// buttons on the left where the desktop puts them there. Light icons with a
// dark shadow, seen over any page. The empty space between them moves the
// window, without being seen, where nothing of the page is under it: a site
// that makes room for the controls in its header (its marker), and the
// app's screens. They stay in full screen; on the player page they come and
// go with the site's controls.
#pragma once

#include <gtk/gtk.h>

namespace overfin::gtk {

class Window;

class Controls {
public:
    explicit Controls(Window &window);

    // attach puts the controls over the window's content.
    void attach(GtkOverlay *over);

    void set_back_visible(bool visible);
    // set_draggable: the space between the controls moves the window.
    void set_draggable(bool draggable);
    // set_shown: false fades the controls out (the player's controls hidden).
    void set_shown(bool shown);
    // The window's state: full screen (the menu's check) and maximised (its button's icon).
    void set_fullscreen(bool on);
    void set_maximized(bool on);

private:
    void update_handle();

    Window &window_;
    GtkWidget *handle_ = nullptr;
    GtkWidget *start_ = nullptr;
    GtkWidget *end_ = nullptr;
    GtkWidget *back_ = nullptr;
    GtkWidget *maximize_ = nullptr;
    GSimpleActionGroup *actions_ = nullptr;
    bool shown_ = true;
    bool draggable_ = true;
    bool fullscreen_ = false;
    bool maximized_ = false;
};

} // namespace overfin::gtk
