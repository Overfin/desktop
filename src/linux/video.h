// The player's picture, under the page: an OpenGL area libmpv draws into
// (its render API), with the window system's display passed on so the
// graphics card decodes (VA-API).
#pragma once

#include <gtk/gtk.h>

namespace overfin {
class Player;
}

namespace overfin::gtk {

class Video {
public:
    explicit Video(Player &player);

    GtkWidget *widget() const { return area_; }
    // redraw asks for the next picture to be drawn (from any thread).
    void redraw();

private:
    static void on_realize(GtkGLArea *, gpointer self);
    static void on_unrealize(GtkGLArea *, gpointer self);
    static gboolean on_render(GtkGLArea *, GdkGLContext *, gpointer self);

    Player &player_;
    GtkWidget *area_ = nullptr;
};

} // namespace overfin::gtk
