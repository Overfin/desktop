#include "video.h"

#define GDK_DISABLE_DEPRECATION_WARNINGS
#include <epoxy/egl.h>
#include <epoxy/gl.h>
#include <gdk/wayland/gdkwayland.h>
#include <gdk/x11/gdkx.h>
#include <mpv/render_gl.h>

#include "../core/player.h"

namespace overfin::gtk {

namespace {

void *proc_address(void *, const char *name) { return reinterpret_cast<void *>(eglGetProcAddress(name)); }

// The window's OpenGL area (X11, older Wayland desktops): SDR only.
class AreaVideo final : public Video {
public:
    explicit AreaVideo(Player &player);
    GtkWidget *widget() const override { return area_; }
    void redraw() override;

private:
    static void on_realize(GtkGLArea *, gpointer self);
    static void on_unrealize(GtkGLArea *, gpointer self);
    static gboolean on_render(GtkGLArea *, GdkGLContext *, gpointer self);

    Player &player_;
    GtkWidget *area_ = nullptr;
};

AreaVideo::AreaVideo(Player &player) : player_(player) {
    area_ = gtk_gl_area_new();
    gtk_widget_add_css_class(area_, "video");
    gtk_gl_area_set_auto_render(GTK_GL_AREA(area_), FALSE);
    gtk_gl_area_set_has_depth_buffer(GTK_GL_AREA(area_), FALSE);
    gtk_gl_area_set_has_stencil_buffer(GTK_GL_AREA(area_), FALSE);
    gtk_widget_set_hexpand(area_, TRUE);
    gtk_widget_set_vexpand(area_, TRUE);
    gtk_widget_set_can_target(area_, FALSE);
    gtk_widget_set_can_focus(area_, FALSE);
    g_signal_connect(area_, "realize", G_CALLBACK(on_realize), this);
    g_signal_connect(area_, "unrealize", G_CALLBACK(on_unrealize), this);
    g_signal_connect(area_, "render", G_CALLBACK(on_render), this);
}

void AreaVideo::on_realize(GtkGLArea *area, gpointer self) {
    auto *v = static_cast<AreaVideo *>(self);
    gtk_gl_area_make_current(area);
    if (gtk_gl_area_get_error(area) != nullptr) return;
    GdkDisplay *display = gtk_widget_get_display(GTK_WIDGET(area));
    int type = 0;
    void *native = nullptr;
    if (GDK_IS_WAYLAND_DISPLAY(display)) {
        type = MPV_RENDER_PARAM_WL_DISPLAY;
        native = gdk_wayland_display_get_wl_display(display);
    } else if (GDK_IS_X11_DISPLAY(display)) {
        type = MPV_RENDER_PARAM_X11_DISPLAY;
        native = gdk_x11_display_get_xdisplay(display);
    }
    if (!v->player_.init_render(proc_address, nullptr, type, native)) g_warning("overfin: the player can't draw (libmpv's OpenGL)");
}

void AreaVideo::on_unrealize(GtkGLArea *area, gpointer self) {
    gtk_gl_area_make_current(area);
    static_cast<AreaVideo *>(self)->player_.free_render();
}

gboolean AreaVideo::on_render(GtkGLArea *area, GdkGLContext *, gpointer self) {
    auto *v = static_cast<AreaVideo *>(self);
    GLint fbo = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fbo);
    int scale = gtk_widget_get_scale_factor(GTK_WIDGET(area));
    int w = gtk_widget_get_width(GTK_WIDGET(area)) * scale;
    int h = gtk_widget_get_height(GTK_WIDGET(area)) * scale;
    v->player_.render(fbo, w, h);
    return TRUE;
}

void AreaVideo::redraw() {
    // From libmpv's thread: the main thread draws.
    g_object_ref(area_);
    g_idle_add_full(G_PRIORITY_HIGH_IDLE, [](gpointer area) -> gboolean {
        if (gtk_widget_get_realized(GTK_WIDGET(area))) gtk_gl_area_queue_render(GTK_GL_AREA(area));
        return G_SOURCE_REMOVE;
    }, area_, g_object_unref);
}

} // namespace

std::unique_ptr<Video> Video::make(Player &player) {
    if (auto own = wayland_video(player)) return own;
    return std::make_unique<AreaVideo>(player);
}

} // namespace overfin::gtk
