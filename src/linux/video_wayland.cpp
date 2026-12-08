// The picture's own Wayland surface, under the window (video.h).
//
// GTK draws a window in the colours the desktop prefers for it, which on
// KDE with HDR on is still SDR (BT.2020 with gamma 2.2): an HDR picture
// handed to GTK is clipped at white. A surface of our own, placed under the
// window (a subsurface, as GTK's graphics offload does) and declared BT.2100
// PQ through the colour-management protocol, reaches the screen as HDR.
//
// The desktop says what it prefers for the surface (its preferred image
// description): with luminances whose peak is above the reference white,
// the screen shows HDR. libmpv then draws in PQ up to the peak the screen
// reaches for a video's white at 203 nits (the desktop puts that white at
// its own: peak × 203 / reference), and the surface says so (its mastering
// luminance), so the desktop has nothing left to squeeze. Otherwise libmpv
// draws in SDR and the surface says nothing (sRGB).
//
// The widget in the window only holds the place: where it lies, the surface
// lies. Drawing happens on the main thread with an EGL context of our own,
// GTK's own GL context released first.
#include "video.h"

#ifdef OVERFIN_COLOR_MANAGEMENT

#define GDK_DISABLE_DEPRECATION_WARNINGS
#include <epoxy/egl.h>
#include <epoxy/gl.h>
#include <gdk/wayland/gdkwayland.h>
#include <mpv/render_gl.h>
#include <wayland-client.h>
#include <wayland-egl.h>

#include <unistd.h>

#include <cmath>
#include <cstdint>
#include <cstring>

#include "../core/player.h"
#include "color-management-v1-client-protocol.h"
#include "viewporter-client-protocol.h"

namespace overfin::gtk {

namespace {

constexpr double kVideoWhite = 203; // a video's white, BT.2100's reference (nits)

void *proc_address(void *, const char *name) { return reinterpret_cast<void *>(eglGetProcAddress(name)); }

// ---- The place in the window --------------------------------------------------

// A widget that draws nothing and tells its owner where it went.
struct VideoPlace {
    GtkWidget parent;
};
struct VideoPlaceClass {
    GtkWidgetClass parent_class;
};
G_DEFINE_TYPE(VideoPlace, video_place, GTK_TYPE_WIDGET)

constexpr const char *kOwner = "overfin-video";
void placed(GtkWidget *widget);

void video_place_size_allocate(GtkWidget *widget, int width, int height, int baseline) {
    GTK_WIDGET_CLASS(video_place_parent_class)->size_allocate(widget, width, height, baseline);
    placed(widget);
}
void video_place_class_init(VideoPlaceClass *klass) { GTK_WIDGET_CLASS(klass)->size_allocate = video_place_size_allocate; }
void video_place_init(VideoPlace *) {}

// ---- What the desktop offers ---------------------------------------------------

struct Globals {
    wl_display *display = nullptr;
    wl_compositor *compositor = nullptr;
    wl_subcompositor *subcompositor = nullptr;
    wp_viewporter *viewporter = nullptr;
    wp_color_manager_v1 *color = nullptr;
    bool parametric = false, luminances = false, mastering = false, pq = false, bt2020 = false, perceptual = false;
};

void global(void *data, wl_registry *registry, uint32_t name, const char *interface, uint32_t version) {
    auto *g = static_cast<Globals *>(data);
    if (std::strcmp(interface, wl_compositor_interface.name) == 0) {
        g->compositor = static_cast<wl_compositor *>(wl_registry_bind(registry, name, &wl_compositor_interface, std::min(version, 4u)));
    } else if (std::strcmp(interface, wl_subcompositor_interface.name) == 0) {
        g->subcompositor = static_cast<wl_subcompositor *>(wl_registry_bind(registry, name, &wl_subcompositor_interface, 1));
    } else if (std::strcmp(interface, wp_viewporter_interface.name) == 0) {
        g->viewporter = static_cast<wp_viewporter *>(wl_registry_bind(registry, name, &wp_viewporter_interface, 1));
    } else if (std::strcmp(interface, wp_color_manager_v1_interface.name) == 0) {
        g->color = static_cast<wp_color_manager_v1 *>(wl_registry_bind(registry, name, &wp_color_manager_v1_interface, 1));
    }
}
void global_remove(void *, wl_registry *, uint32_t) {}
const wl_registry_listener registry_listener = {global, global_remove};

void cm_intent(void *data, wp_color_manager_v1 *, uint32_t intent) {
    if (intent == WP_COLOR_MANAGER_V1_RENDER_INTENT_PERCEPTUAL) static_cast<Globals *>(data)->perceptual = true;
}
void cm_feature(void *data, wp_color_manager_v1 *, uint32_t feature) {
    auto *g = static_cast<Globals *>(data);
    if (feature == WP_COLOR_MANAGER_V1_FEATURE_PARAMETRIC) g->parametric = true;
    if (feature == WP_COLOR_MANAGER_V1_FEATURE_SET_LUMINANCES) g->luminances = true;
    if (feature == WP_COLOR_MANAGER_V1_FEATURE_SET_MASTERING_DISPLAY_PRIMARIES) g->mastering = true;
}
void cm_tf(void *data, wp_color_manager_v1 *, uint32_t tf) {
    if (tf == WP_COLOR_MANAGER_V1_TRANSFER_FUNCTION_ST2084_PQ) static_cast<Globals *>(data)->pq = true;
}
void cm_primaries(void *data, wp_color_manager_v1 *, uint32_t primaries) {
    if (primaries == WP_COLOR_MANAGER_V1_PRIMARIES_BT2020) static_cast<Globals *>(data)->bt2020 = true;
}
void cm_done(void *, wp_color_manager_v1 *) {}
const wp_color_manager_v1_listener color_listener = {cm_intent, cm_feature, cm_tf, cm_primaries, cm_done};

// globals asks the desktop what it offers, on a queue of our own (GTK's
// own events stay GTK's); what's kept then moves to the main queue.
Globals *globals(wl_display *display) {
    static Globals *known = nullptr;
    if (known) return known;
    known = new Globals;
    known->display = display;
    wl_event_queue *queue = wl_display_create_queue(display);
    auto *wrapped = static_cast<wl_display *>(wl_proxy_create_wrapper(display));
    wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(wrapped), queue);
    wl_registry *registry = wl_display_get_registry(wrapped);
    wl_registry_add_listener(registry, &registry_listener, known);
    wl_display_roundtrip_queue(display, queue);
    if (known->color) {
        wp_color_manager_v1_add_listener(known->color, &color_listener, known);
        wl_display_roundtrip_queue(display, queue);
    }
    for (void *p : {static_cast<void *>(known->compositor), static_cast<void *>(known->subcompositor), static_cast<void *>(known->viewporter),
                    static_cast<void *>(known->color)}) {
        if (p) wl_proxy_set_queue(static_cast<wl_proxy *>(p), nullptr);
    }
    wl_registry_destroy(registry);
    wl_proxy_wrapper_destroy(wrapped);
    wl_event_queue_destroy(queue);
    return known;
}

bool usable(const Globals &g) {
    return g.compositor && g.subcompositor && g.viewporter && g.color && g.parametric && g.luminances && g.mastering && g.pq && g.bt2020 && g.perceptual;
}

// ---- The surface ---------------------------------------------------------------

class SurfaceVideo final : public Video {
public:
    SurfaceVideo(Player &player, Globals &g);
    ~SurfaceVideo() override;
    GtkWidget *widget() const override { return place_; }
    void redraw() override;
    void shown(bool shown) override;

    void place();

private:
    static void on_realize(GtkWidget *, gpointer self);
    static void on_unrealize(GtkWidget *, gpointer self);
    static void on_scale(GObject *, GParamSpec *, gpointer self);

    bool make_surface();
    void free_surface();
    void draw();
    // begin_gl makes our context current (GTK's released, its EGL API kept
    // aside); end_gl releases ours and gives GTK's API back.
    bool begin_gl();
    void end_gl();

    // The desktop's preferred description for the surface, read as its
    // information arrives.
    void ask_preferred();
    static void preferred_changed(void *self, wp_color_management_surface_feedback_v1 *, uint32_t identity);
    static void preferred_failed(void *self, wp_image_description_v1 *, uint32_t cause, const char *msg);
    static void preferred_ready(void *self, wp_image_description_v1 *, uint32_t identity);
    static void info_done(void *self, wp_image_description_info_v1 *);
    static void info_luminances(void *self, wp_image_description_info_v1 *, uint32_t min, uint32_t max, uint32_t reference);
    void use(bool hdr, double peak);
    static void declared_failed(void *self, wp_image_description_v1 *, uint32_t cause, const char *msg);
    static void declared_ready(void *self, wp_image_description_v1 *, uint32_t identity);

    Player &player_;
    Globals &g_;
    GtkWidget *place_ = nullptr;
    GdkSurface *window_ = nullptr;
    gulong scale_handler_ = 0;

    wl_surface *surface_ = nullptr;
    wl_subsurface *subsurface_ = nullptr;
    wp_viewport *viewport_ = nullptr;
    wp_color_management_surface_v1 *colors_ = nullptr;
    wp_color_management_surface_feedback_v1 *feedback_ = nullptr;
    wp_image_description_v1 *preferred_ = nullptr;
    wp_image_description_info_v1 *info_ = nullptr;
    wp_image_description_v1 *declared_ = nullptr;
    double max_ = 0, reference_ = 0;
    bool hdr_ = false;
    double peak_ = 0;

    EGLDisplay egl_ = EGL_NO_DISPLAY;
    EGLContext context_ = EGL_NO_CONTEXT;
    EGLSurface target_ = EGL_NO_SURFACE;
    wl_egl_window *egl_window_ = nullptr;
    int format_ = 0; // the framebuffer's (GL_RGB10_A2 when 10 bits)
    EGLenum gtk_api_ = EGL_OPENGL_ES_API;
    bool rendering_ = false;

    int x_ = 0, y_ = 0, width_ = 0, height_ = 0; // in the window's surface, logical pixels
    int buffer_w_ = 0, buffer_h_ = 0;
    bool draw_asked_ = false;
    bool shown_ = false; // a video plays: the surface holds its picture
};

void placed(GtkWidget *widget) {
    if (auto *v = static_cast<SurfaceVideo *>(g_object_get_data(G_OBJECT(widget), kOwner))) v->place();
}

SurfaceVideo::SurfaceVideo(Player &player, Globals &g) : player_(player), g_(g) {
    place_ = GTK_WIDGET(g_object_new(video_place_get_type(), nullptr));
    g_object_ref_sink(place_);
    // No style: the window's own black would hide the surface under it.
    gtk_widget_set_hexpand(place_, TRUE);
    gtk_widget_set_vexpand(place_, TRUE);
    gtk_widget_set_can_target(place_, FALSE);
    gtk_widget_set_can_focus(place_, FALSE);
    g_object_set_data(G_OBJECT(place_), kOwner, this);
    g_signal_connect(place_, "realize", G_CALLBACK(on_realize), this);
    g_signal_connect(place_, "unrealize", G_CALLBACK(on_unrealize), this);
}

SurfaceVideo::~SurfaceVideo() {
    g_object_set_data(G_OBJECT(place_), kOwner, nullptr);
    g_signal_handlers_disconnect_by_data(place_, this);
    free_surface();
    g_object_unref(place_);
}

void SurfaceVideo::on_realize(GtkWidget *, gpointer self) {
    auto *v = static_cast<SurfaceVideo *>(self);
    if (!v->make_surface()) {
        g_warning("overfin: the player can't draw (its own surface)");
        v->free_surface();
    }
}

void SurfaceVideo::on_unrealize(GtkWidget *, gpointer self) { static_cast<SurfaceVideo *>(self)->free_surface(); }

void SurfaceVideo::on_scale(GObject *, GParamSpec *, gpointer self) { static_cast<SurfaceVideo *>(self)->place(); }

bool SurfaceVideo::make_surface() {
    window_ = gtk_native_get_surface(gtk_widget_get_native(place_));
    wl_surface *parent = window_ ? gdk_wayland_surface_get_wl_surface(window_) : nullptr;
    if (parent == nullptr) return false;
    scale_handler_ = g_signal_connect(window_, "notify::scale", G_CALLBACK(on_scale), this);

    surface_ = wl_compositor_create_surface(g_.compositor);
    subsurface_ = wl_subcompositor_get_subsurface(g_.subcompositor, surface_, parent);
    wl_subsurface_place_below(subsurface_, parent);
    wl_subsurface_set_desync(subsurface_);
    wl_region *none = wl_compositor_create_region(g_.compositor);
    wl_surface_set_input_region(surface_, none);
    wl_region_destroy(none);
    viewport_ = wp_viewporter_get_viewport(g_.viewporter, surface_);
    colors_ = wp_color_manager_v1_get_surface(g_.color, surface_);
    feedback_ = wp_color_manager_v1_get_surface_feedback(g_.color, surface_);
    static const wp_color_management_surface_feedback_v1_listener feedback_listener = {preferred_changed};
    wp_color_management_surface_feedback_v1_add_listener(feedback_, &feedback_listener, this);

    // EGL on the same Wayland connection, desktop OpenGL, 10 bits a colour
    // when the driver has them (PQ needs them), else 8; without alpha when
    // it can (the picture is opaque: draw() makes it so either way).
    egl_ = eglGetPlatformDisplay(EGL_PLATFORM_WAYLAND_KHR, g_.display, nullptr);
    if (egl_ == EGL_NO_DISPLAY || !eglInitialize(egl_, nullptr, nullptr)) return false;
    EGLConfig config = nullptr;
    for (int bits : {10, 8}) {
        const EGLint want[] = {EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT,
                               EGL_RED_SIZE, bits, EGL_GREEN_SIZE, bits, EGL_BLUE_SIZE, bits, EGL_NONE};
        EGLConfig configs[64];
        EGLint count = 0;
        if (!eglChooseConfig(egl_, want, configs, 64, &count)) continue;
        for (EGLint most_alpha : {0, 8}) {
            for (EGLint i = 0; i < count && config == nullptr; i++) {
                EGLint red = 0, alpha = 0;
                eglGetConfigAttrib(egl_, configs[i], EGL_RED_SIZE, &red);
                eglGetConfigAttrib(egl_, configs[i], EGL_ALPHA_SIZE, &alpha);
                if (red == bits && alpha <= most_alpha) config = configs[i];
            }
        }
        if (config) {
            format_ = bits == 10 ? GL_RGB10_A2 : GL_RGBA8;
            break;
        }
    }
    if (config == nullptr) return false;
    EGLenum api = eglQueryAPI();
    eglBindAPI(EGL_OPENGL_API);
    context_ = eglCreateContext(egl_, config, EGL_NO_CONTEXT, nullptr);
    eglBindAPI(api);
    if (context_ == EGL_NO_CONTEXT) return false;
    width_ = std::max(1, gtk_widget_get_width(place_));
    height_ = std::max(1, gtk_widget_get_height(place_));
    egl_window_ = wl_egl_window_create(surface_, width_, height_);
    buffer_w_ = width_;
    buffer_h_ = height_;
    target_ = eglCreateWindowSurface(egl_, config, reinterpret_cast<EGLNativeWindowType>(egl_window_), nullptr);
    if (target_ == EGL_NO_SURFACE) return false;
    wl_region *all = wl_compositor_create_region(g_.compositor);
    wl_region_add(all, 0, 0, INT32_MAX, INT32_MAX);
    wl_surface_set_opaque_region(surface_, all);
    wl_region_destroy(all);

    if (!begin_gl()) return false;
    eglSwapInterval(egl_, 0); // libmpv times the pictures; the window's thread never waits
    rendering_ = player_.init_render(proc_address, nullptr, MPV_RENDER_PARAM_WL_DISPLAY, g_.display);
    end_gl();
    if (!rendering_) return false;
    ask_preferred();
    place();
    return true;
}

void SurfaceVideo::free_surface() {
    if (rendering_ && begin_gl()) {
        player_.free_render();
        end_gl();
    }
    rendering_ = false;
    if (egl_ != EGL_NO_DISPLAY) {
        if (target_ != EGL_NO_SURFACE) eglDestroySurface(egl_, target_);
        if (context_ != EGL_NO_CONTEXT) eglDestroyContext(egl_, context_);
    }
    target_ = EGL_NO_SURFACE;
    context_ = EGL_NO_CONTEXT;
    egl_ = EGL_NO_DISPLAY; // GTK shares the display: never terminated
    g_clear_pointer(&egl_window_, wl_egl_window_destroy);
    g_clear_pointer(&info_, wp_image_description_info_v1_destroy);
    g_clear_pointer(&preferred_, wp_image_description_v1_destroy);
    g_clear_pointer(&declared_, wp_image_description_v1_destroy);
    g_clear_pointer(&feedback_, wp_color_management_surface_feedback_v1_destroy);
    g_clear_pointer(&colors_, wp_color_management_surface_v1_destroy);
    g_clear_pointer(&viewport_, wp_viewport_destroy);
    g_clear_pointer(&subsurface_, wl_subsurface_destroy);
    g_clear_pointer(&surface_, wl_surface_destroy);
    if (window_ && scale_handler_) g_signal_handler_disconnect(window_, scale_handler_);
    scale_handler_ = 0;
    window_ = nullptr;
    if (hdr_) player_.output_sdr();
    hdr_ = false;
}

void SurfaceVideo::place() {
    if (surface_ == nullptr) return;
    GtkNative *native = gtk_widget_get_native(place_);
    graphene_point_t origin = GRAPHENE_POINT_INIT(0, 0), at;
    if (!gtk_widget_compute_point(place_, GTK_WIDGET(native), &origin, &at)) return;
    double sx = 0, sy = 0;
    gtk_native_get_surface_transform(native, &sx, &sy);
    int x = static_cast<int>(std::lround(at.x + sx)), y = static_cast<int>(std::lround(at.y + sy));
    int w = std::max(1, gtk_widget_get_width(place_)), h = std::max(1, gtk_widget_get_height(place_));
    double scale = gdk_surface_get_scale(window_);
    int bw = std::max(1, static_cast<int>(std::lround(w * scale))), bh = std::max(1, static_cast<int>(std::lround(h * scale)));
    if (x != x_ || y != y_) {
        x_ = x;
        y_ = y;
        // Applied with the window's next picture: GTK draws it as the window moves things.
        wl_subsurface_set_position(subsurface_, x, y);
        gtk_widget_queue_draw(place_);
    }
    if (w != width_ || h != height_ || bw != buffer_w_ || bh != buffer_h_) {
        width_ = w;
        height_ = h;
        buffer_w_ = bw;
        buffer_h_ = bh;
        redraw();
    }
}

void SurfaceVideo::redraw() {
    // From libmpv's thread too: the main thread draws, once for all asks.
    if (__atomic_exchange_n(&draw_asked_, true, __ATOMIC_ACQ_REL)) return;
    g_object_ref(place_);
    g_idle_add_full(G_PRIORITY_HIGH_IDLE, [](gpointer place) -> gboolean {
        if (auto *v = static_cast<SurfaceVideo *>(g_object_get_data(G_OBJECT(place), kOwner))) {
            __atomic_store_n(&v->draw_asked_, false, __ATOMIC_RELEASE);
            v->draw();
        }
        return G_SOURCE_REMOVE;
    }, place_, g_object_unref);
}

bool SurfaceVideo::begin_gl() {
    if (egl_ == EGL_NO_DISPLAY || context_ == EGL_NO_CONTEXT || target_ == EGL_NO_SURFACE) return false;
    gdk_gl_context_clear_current();
    gtk_api_ = eglQueryAPI();
    eglBindAPI(EGL_OPENGL_API);
    if (eglMakeCurrent(egl_, target_, target_, context_)) return true;
    eglBindAPI(gtk_api_);
    return false;
}

void SurfaceVideo::end_gl() {
    eglMakeCurrent(egl_, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglBindAPI(gtk_api_);
}

void SurfaceVideo::shown(bool shown) {
    shown_ = shown;
    if (shown) {
        redraw();
    } else if (surface_) {
        wl_surface_attach(surface_, nullptr, 0, 0);
        wl_surface_commit(surface_);
    }
}

void SurfaceVideo::draw() {
    if (!shown_ || !rendering_ || !begin_gl()) return;
    int w = 0, h = 0;
    wl_egl_window_get_attached_size(egl_window_, &w, &h);
    if (w != buffer_w_ || h != buffer_h_) {
        wl_egl_window_resize(egl_window_, buffer_w_, buffer_h_, 0, 0);
        wp_viewport_set_destination(viewport_, width_, height_);
    }
    // From black: libmpv may leave a new buffer as it is (no picture yet).
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    player_.render(0, buffer_w_, buffer_h_, format_);
    // libmpv leaves alpha as it finds it: made opaque, or the desktop shows
    // nothing where alpha is 0.
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_TRUE);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    eglSwapBuffers(egl_, target_);
    end_gl();
}

// ---- Colours -----------------------------------------------------------------------

void SurfaceVideo::ask_preferred() {
    g_clear_pointer(&info_, wp_image_description_info_v1_destroy);
    g_clear_pointer(&preferred_, wp_image_description_v1_destroy);
    max_ = reference_ = 0;
    preferred_ = wp_color_management_surface_feedback_v1_get_preferred_parametric(feedback_);
    static const wp_image_description_v1_listener listener = {preferred_failed, preferred_ready};
    wp_image_description_v1_add_listener(preferred_, &listener, this);
}

void SurfaceVideo::preferred_changed(void *self, wp_color_management_surface_feedback_v1 *, uint32_t) {
    static_cast<SurfaceVideo *>(self)->ask_preferred();
}

void SurfaceVideo::preferred_failed(void *self, wp_image_description_v1 *, uint32_t, const char *msg) {
    auto *v = static_cast<SurfaceVideo *>(self);
    g_message("overfin: no preferred colours for the video (%s): SDR", msg);
    g_clear_pointer(&v->preferred_, wp_image_description_v1_destroy);
    v->use(false, 0);
}

void SurfaceVideo::preferred_ready(void *self, wp_image_description_v1 *description, uint32_t) {
    auto *v = static_cast<SurfaceVideo *>(self);
    v->info_ = wp_image_description_v1_get_information(description);
    static const wp_image_description_info_v1_listener listener = {
        info_done,
        [](void *, wp_image_description_info_v1 *, int32_t icc, uint32_t) { close(icc); },
        [](void *, wp_image_description_info_v1 *, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t) {},
        [](void *, wp_image_description_info_v1 *, uint32_t) {},
        [](void *, wp_image_description_info_v1 *, uint32_t) {},
        [](void *, wp_image_description_info_v1 *, uint32_t) {},
        info_luminances,
        [](void *, wp_image_description_info_v1 *, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t) {},
        [](void *, wp_image_description_info_v1 *, uint32_t, uint32_t) {},
        [](void *, wp_image_description_info_v1 *, uint32_t) {},
        [](void *, wp_image_description_info_v1 *, uint32_t) {},
    };
    wp_image_description_info_v1_add_listener(v->info_, &listener, v);
}

void SurfaceVideo::info_luminances(void *self, wp_image_description_info_v1 *, uint32_t, uint32_t max, uint32_t reference) {
    auto *v = static_cast<SurfaceVideo *>(self);
    v->max_ = max;
    v->reference_ = reference;
}

void SurfaceVideo::info_done(void *self, wp_image_description_info_v1 *) {
    auto *v = static_cast<SurfaceVideo *>(self);
    g_clear_pointer(&v->info_, wp_image_description_info_v1_destroy);
    g_clear_pointer(&v->preferred_, wp_image_description_v1_destroy);
    // HDR when the screen goes above its white: up to the peak a video's
    // white at 203 nits leaves, once the desktop puts it at its own.
    bool hdr = v->reference_ > 0 && v->max_ > v->reference_ * 1.05;
    v->use(hdr, hdr ? v->max_ * kVideoWhite / v->reference_ : 0);
}

void SurfaceVideo::use(bool hdr, double peak) {
    peak = std::round(peak);
    if (hdr == hdr_ && peak == peak_) return;
    hdr_ = hdr;
    peak_ = peak;
    g_clear_pointer(&declared_, wp_image_description_v1_destroy);
    if (!hdr) {
        g_message("overfin: the screen shows SDR: the video in SDR");
        wp_color_management_surface_v1_unset_image_description(colors_);
        player_.output_sdr();
        redraw();
        return;
    }
    g_message("overfin: the screen shows HDR: the video in PQ up to %.0f nits (screen %.0f, its white %.0f)", peak, max_, reference_);
    wp_image_description_creator_params_v1 *c = wp_color_manager_v1_create_parametric_creator(g_.color);
    wp_image_description_creator_params_v1_set_tf_named(c, WP_COLOR_MANAGER_V1_TRANSFER_FUNCTION_ST2084_PQ);
    wp_image_description_creator_params_v1_set_primaries_named(c, WP_COLOR_MANAGER_V1_PRIMARIES_BT2020);
    // min 0.005 nits (in 0.0001s), PQ's 10000, a video's white.
    wp_image_description_creator_params_v1_set_luminances(c, 50, 10000, static_cast<uint32_t>(kVideoWhite));
    wp_image_description_creator_params_v1_set_mastering_luminance(c, 50, static_cast<uint32_t>(peak));
    declared_ = wp_image_description_creator_params_v1_create(c);
    static const wp_image_description_v1_listener listener = {declared_failed, declared_ready};
    wp_image_description_v1_add_listener(declared_, &listener, this);
    player_.output_hdr(peak);
}

void SurfaceVideo::declared_failed(void *self, wp_image_description_v1 *, uint32_t, const char *msg) {
    auto *v = static_cast<SurfaceVideo *>(self);
    g_warning("overfin: the desktop refused the video's HDR colours (%s): SDR", msg);
    g_clear_pointer(&v->declared_, wp_image_description_v1_destroy);
    v->hdr_ = false;
    v->peak_ = 0;
    v->player_.output_sdr();
    v->redraw();
}

void SurfaceVideo::declared_ready(void *self, wp_image_description_v1 *description, uint32_t) {
    auto *v = static_cast<SurfaceVideo *>(self);
    // With the next picture, drawn in PQ.
    wp_color_management_surface_v1_set_image_description(v->colors_, description, WP_COLOR_MANAGER_V1_RENDER_INTENT_PERCEPTUAL);
    v->redraw();
}

} // namespace

std::unique_ptr<Video> wayland_video(Player &player) {
    GdkDisplay *display = gdk_display_get_default();
    if (!GDK_IS_WAYLAND_DISPLAY(display)) return nullptr;
    Globals *g = globals(gdk_wayland_display_get_wl_display(display));
    if (!usable(*g)) return nullptr;
    return std::make_unique<SurfaceVideo>(player, *g);
}

} // namespace overfin::gtk

#else

namespace overfin::gtk {

std::unique_ptr<Video> wayland_video(Player &) { return nullptr; }

} // namespace overfin::gtk

#endif
