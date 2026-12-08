#define GDK_DISABLE_DEPRECATION_WARNINGS
#include "app.h"

#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <gdk/wayland/gdkwayland.h>
#include <gdk/x11/gdkx.h>
#include <webkit/webkit.h>

#include <algorithm>

#include "../core/texts.h"
#include "brand.h"
#include "files.h"
#include "mpris.h"
#include "screens.h"
#include "shortcuts.h"
#include "site.h"
#include "controls.h"

namespace overfin::gtk {

namespace {

std::string servers_path() { return files::config_dir() + "/servers.json"; }
std::string window_path() { return files::config_dir() + "/window.json"; }

std::string host_of(const std::string &origin) {
    auto url = parse_url(origin);
    if (!url) return "";
    std::string h = url->host;
    if (h.size() > 2 && h.front() == '[') h = h.substr(1, h.size() - 2);
    return h;
}

// forget_data deletes what the server at origin left on this computer: its
// sign-in and site data.
void forget_data(const std::string &origin) {
    std::string host = host_of(origin);
    if (host.empty()) return;
    // The sites' own session (site.cpp).
    WebKitWebsiteDataManager *manager = webkit_network_session_get_website_data_manager(web_session());
    auto *wanted = new std::string(host);
    webkit_website_data_manager_fetch(manager, WEBKIT_WEBSITE_DATA_ALL, nullptr, [](GObject *source, GAsyncResult *result, gpointer data) {
        std::unique_ptr<std::string> host(static_cast<std::string *>(data));
        auto *manager = WEBKIT_WEBSITE_DATA_MANAGER(source);
        GList *all = webkit_website_data_manager_fetch_finish(manager, result, nullptr);
        GList *mine = nullptr;
        for (GList *l = all; l; l = l->next) {
            auto *item = static_cast<WebKitWebsiteData *>(l->data);
            std::string name = webkit_website_data_get_name(item);
            // The server's own host, or the domain its cookies were set for.
            bool same = name == *host || (host->size() > name.size() && host->compare(host->size() - name.size() - 1, std::string::npos, "." + name) == 0);
            if (same) mine = g_list_prepend(mine, webkit_website_data_ref(item));
        }
        if (mine) {
            webkit_website_data_manager_remove(manager, WEBKIT_WEBSITE_DATA_ALL, mine, nullptr, [](GObject *source, GAsyncResult *r, gpointer) {
                webkit_website_data_manager_remove_finish(WEBKIT_WEBSITE_DATA_MANAGER(source), r, nullptr);
            }, nullptr);
            g_list_free_full(mine, reinterpret_cast<GDestroyNotify>(webkit_website_data_unref));
        }
        g_list_free_full(all, reinterpret_cast<GDestroyNotify>(webkit_website_data_unref));
    }, wanted);
}

} // namespace

// ---- The app ----------------------------------------------------------------

App::App() {
    auto text = files::read(servers_path());
    servers_ = ServerList::decode(text ? &*text : nullptr);
}

App::~App() {
    if (gapp_) g_object_unref(gapp_);
}

int App::run(int argc, char **argv) {
    gapp_ = gtk_application_new(kAppId, G_APPLICATION_HANDLES_COMMAND_LINE);
    g_signal_connect(gapp_, "command-line", G_CALLBACK(on_command_line), this);
    g_signal_connect(gapp_, "activate", G_CALLBACK(on_activate), this);
    return g_application_run(G_APPLICATION(gapp_), argc, argv);
}

void App::on_activate(GApplication *, gpointer self) { static_cast<App *>(self)->handle({}); }

// The app started, or started again (a launcher while it runs): the
// arguments come here, in the app that runs.
int App::on_command_line(GApplication *, GApplicationCommandLine *line, gpointer self) {
    int argc = 0;
    char **argv = g_application_command_line_get_arguments(line, &argc);
    std::vector<std::string> args;
    for (int i = 1; i < argc; i++) args.emplace_back(argv[i]);
    g_strfreev(argv);
    static_cast<App *>(self)->handle(args);
    return 0;
}

void App::handle(const std::vector<std::string> &args) {
    Screens::load_style();
    if (!mpris_) mpris_ = std::make_unique<Mpris>(*this);
    for (size_t i = 0; i + 1 < args.size(); i++) {
        if (args[i] == "--server") return open_server(args[i + 1]);
        if (args[i] == "--smoke") {
            smoke_url = args[i + 1];
            auto *w = new Window(*this, "");
            windows_.push_back(w);
            w->open_smoke(smoke_url);
            w->present();
            return;
        }
    }
    open_launcher();
}

void App::store(const ServerList &list) {
    servers_ = list;
    files::write(servers_path(), list.encode());
}

void App::open_launcher() {
    for (Window *w : windows_) {
        if (!w->launcher_server().empty()) continue;
        // Over a site, the server list (back returns to it); as Android's launcher.
        if (w->on_site() || servers_.empty()) {
            if (servers_.empty()) w->show_connect();
            else w->show_servers();
        }
        w->present();
        return;
    }
    auto *w = new Window(*this, "");
    windows_.push_back(w);
    if (servers_.empty()) w->show_connect();
    else w->show_servers();
    w->present();
}

void App::open_server(const std::string &origin) {
    if (!servers_.contains(origin)) return open_launcher();
    for (Window *w : windows_) {
        if (w->launcher_server() == origin) {
            w->present();
            return;
        }
    }
    auto *w = new Window(*this, origin);
    windows_.push_back(w);
    w->open_site(origin);
    w->present();
}

void App::server_removed(const std::string &origin) {
    shortcuts::remove(origin);
    brand::forget_logo(origin);
    std::vector<Window *> all = windows_;
    for (Window *w : all) {
        if (w->launcher_server() == origin) {
            gtk_window_close(w->gtk());
            continue;
        }
        w->server_gone(origin);
    }
    forget_data(origin);
}

void App::window_closed(Window *w) {
    windows_.erase(std::remove(windows_.begin(), windows_.end(), w), windows_.end());
    delete w;
}

WindowState App::window_state() const {
    auto text = files::read(window_path());
    return WindowState::decode(text ? &*text : nullptr);
}

void App::keep_window_state(const WindowState &s) { files::write(window_path(), s.encode()); }

// ---- A window ---------------------------------------------------------------

Window::Window(App &app, const std::string &server) : app_(app), server_(server) {
    window_ = GTK_WINDOW(gtk_application_window_new(app.gapp()));
    gtk_widget_add_css_class(GTK_WIDGET(window_), "overfin");
    gtk_window_set_title(window_, text(Text::AppName));
    gtk_window_set_icon_name(window_, kAppId);
    gtk_widget_set_size_request(GTK_WIDGET(window_), WindowState::kMinWidth, WindowState::kMinHeight);
    // No title bar: the system's is replaced by nothing (the window keeps its
    // edges, shadow and resizing); the app's controls float over the page.
    GtkWidget *none = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_visible(none, FALSE);
    gtk_window_set_titlebar(window_, none);

    screens_ = std::make_unique<Screens>(*this);
    site_ = std::make_unique<Site>(*this);
    controls_ = std::make_unique<Controls>(*this);

    stack_ = gtk_stack_new();
    gtk_stack_set_transition_type(GTK_STACK(stack_), GTK_STACK_TRANSITION_TYPE_NONE);
    gtk_stack_add_named(GTK_STACK(stack_), screens_->servers(), "servers");
    gtk_stack_add_named(GTK_STACK(stack_), screens_->connect(), "connect");
    gtk_stack_add_named(GTK_STACK(stack_), screens_->licenses(), "licenses");
    gtk_stack_add_named(GTK_STACK(stack_), site_->widget(), "site");

    GtkWidget *root = gtk_overlay_new();
    gtk_overlay_set_child(GTK_OVERLAY(root), stack_);
    controls_->attach(GTK_OVERLAY(root));
    modal_ = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_visible(modal_, FALSE);
    gtk_overlay_add_overlay(GTK_OVERLAY(root), modal_);
    gtk_window_set_child(window_, root);

    // Keys and the mouse's back button: back, and full screen (F11, Esc).
    GtkEventController *keys = gtk_shortcut_controller_new();
    gtk_event_controller_set_propagation_phase(keys, GTK_PHASE_CAPTURE);
    auto add_shortcut = [&](const char *accel, GtkShortcutFunc fn) {
        GtkShortcut *s = gtk_shortcut_new(gtk_shortcut_trigger_parse_string(accel), gtk_callback_action_new(fn, this, nullptr));
        gtk_shortcut_controller_add_shortcut(GTK_SHORTCUT_CONTROLLER(keys), s);
    };
    add_shortcut("F11", [](GtkWidget *, GVariant *, gpointer self) -> gboolean {
        static_cast<Window *>(self)->toggle_fullscreen();
        return TRUE;
    });
    add_shortcut("<Alt>Left", [](GtkWidget *, GVariant *, gpointer self) -> gboolean {
        static_cast<Window *>(self)->back();
        return TRUE;
    });
    add_shortcut("Escape", [](GtkWidget *, GVariant *, gpointer self) -> gboolean {
        auto *w = static_cast<Window *>(self);
        // A modal closes; on the app's screens, full screen ends; on a
        // site, the key is the page's first (its script ends full screen
        // when the page leaves the key alone).
        if (gtk_widget_get_visible(w->modal_)) {
            gtk_widget_set_visible(w->modal_, FALSE);
            return TRUE;
        }
        if (w->on_site() || !w->fullscreen()) return FALSE;
        w->set_fullscreen(false);
        return TRUE;
    });
    gtk_widget_add_controller(GTK_WIDGET(window_), keys);
    GtkGesture *mouse_back = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(mouse_back), 8);
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(mouse_back), GTK_PHASE_CAPTURE);
    g_signal_connect(mouse_back, "pressed", G_CALLBACK((+[](GtkGestureClick *g, int, double, double, gpointer self) {
        gtk_gesture_set_state(GTK_GESTURE(g), GTK_EVENT_SEQUENCE_CLAIMED);
        static_cast<Window *>(self)->back();
    })), this);
    gtk_widget_add_controller(GTK_WIDGET(window_), GTK_EVENT_CONTROLLER(mouse_back));

    g_signal_connect(window_, "close-request", G_CALLBACK(on_close), this);
    g_signal_connect(window_, "notify::fullscreened", G_CALLBACK(on_fullscreened), this);
    g_signal_connect(window_, "notify::maximized", G_CALLBACK(on_maximized), this);
    g_signal_connect(window_, "realize", G_CALLBACK((+[](GtkWidget *, gpointer self) { static_cast<Window *>(self)->apply_app_id(); })), this);
    g_signal_connect(window_, "destroy", G_CALLBACK((+[](GtkWidget *, gpointer self) {
        auto *w = static_cast<Window *>(self);
        w->app_.window_closed(w);
    })), this);
    restore_state();
}

Window::~Window() {
    *alive_ = false;
    site_.reset();
}

// A window showing a server takes the server's app id, the app's screens
// Overfin's: the taskbar shows the server's logo and name, from its entry
// (in the menu, or hidden: shortcuts::hidden).
void Window::apply_app_id() {
    std::string id = kAppId;
    const ServerEntry *entry = page_ == Page::Site ? app_.servers().find(site_->origin()) : nullptr;
    if (entry) id = shortcuts::app_id(entry->origin);
    if (id == app_id_) return;
    GdkSurface *surface = gtk_native_get_surface(GTK_NATIVE(window_));
    if (surface == nullptr || !gtk_widget_get_realized(GTK_WIDGET(window_))) return;
    if (entry) shortcuts::hidden(*entry);
    app_id_ = id;
    if (GDK_IS_WAYLAND_TOPLEVEL(surface)) {
        gdk_wayland_toplevel_set_application_id(GDK_TOPLEVEL(surface), id.c_str());
    } else if (GDK_IS_X11_SURFACE(surface)) {
        Display *x = gdk_x11_display_get_xdisplay(gdk_surface_get_display(surface));
        XClassHint hint;
        hint.res_name = const_cast<char *>(id.c_str());
        hint.res_class = const_cast<char *>(id.c_str());
        XSetClassHint(x, gdk_x11_surface_get_xid(surface), &hint);
    }
}

void Window::restore_state() {
    WindowState s = app_.window_state();
    gtk_window_set_default_size(window_, s.width, s.height);
    if (s.maximized) gtk_window_maximize(window_);
    if (s.fullscreen) gtk_window_fullscreen(window_);
    // Where it was: only where the desktop lets an app place itself (X11).
    if (s.x >= 0 && s.y >= 0) {
        int x = s.x, y = s.y;
        g_signal_connect_data(window_, "map", G_CALLBACK((+[](GtkWidget *widget, gpointer at) {
            auto *p = static_cast<std::pair<int, int> *>(at);
            GdkSurface *surface = gtk_native_get_surface(GTK_NATIVE(widget));
            if (surface && GDK_IS_X11_SURFACE(surface)) {
                Display *xd = gdk_x11_display_get_xdisplay(gdk_surface_get_display(surface));
                XMoveWindow(xd, gdk_x11_surface_get_xid(surface), p->first, p->second);
            }
        })), new std::pair<int, int>(x, y), [](gpointer at, GClosure *) { delete static_cast<std::pair<int, int> *>(at); }, G_CONNECT_DEFAULT);
    }
}

WindowState Window::current_state() const {
    WindowState s;
    gtk_window_get_default_size(window_, &s.width, &s.height);
    s.width = std::max(s.width, WindowState::kMinWidth);
    s.height = std::max(s.height, WindowState::kMinHeight);
    s.maximized = gtk_window_is_maximized(window_);
    s.fullscreen = gtk_window_is_fullscreen(window_);
    GdkSurface *surface = gtk_native_get_surface(GTK_NATIVE(window_));
    if (surface && GDK_IS_X11_SURFACE(surface)) {
        Display *xd = gdk_x11_display_get_xdisplay(gdk_surface_get_display(surface));
        ::Window child;
        int x = 0, y = 0;
        XTranslateCoordinates(xd, gdk_x11_surface_get_xid(surface), DefaultRootWindow(xd), 0, 0, &x, &y, &child);
        s.x = std::max(0, x);
        s.y = std::max(0, y);
    }
    return s;
}

gboolean Window::on_close(GtkWindow *, gpointer self) {
    auto *w = static_cast<Window *>(self);
    w->app_.keep_window_state(w->current_state());
    return FALSE;
}

void Window::on_fullscreened(GObject *, GParamSpec *, gpointer self) {
    auto *w = static_cast<Window *>(self);
    bool on = w->fullscreen();
    w->controls_->set_fullscreen(on);
    w->site_->fullscreen_changed(on);
}

void Window::on_maximized(GObject *, GParamSpec *, gpointer self) {
    auto *w = static_cast<Window *>(self);
    w->controls_->set_maximized(gtk_window_is_maximized(w->window_));
}

void Window::show(Page page, bool remember) {
    if (remember && page != page_) history_.push_back(page_);
    page_ = page;
    const char *names[] = {"servers", "connect", "licenses", "site"};
    gtk_stack_set_visible_child_name(GTK_STACK(stack_), names[static_cast<int>(page)]);
    if (page != Page::Site) {
        gtk_window_set_title(window_, text(Text::AppName));
        // Over the app's own screens, the bar is see-through, always there.
        // Over the app's own screens, the controls are always there, and the
        // space between them moves the window.
        controls_->set_draggable(true);
        controls_->set_shown(true);
    } else {
        gtk_window_set_title(window_, site_->brand_name().c_str());
    }
    update_back();
    apply_app_id();
}

void Window::show_servers(const std::string &error) {
    screens_->refresh_servers(error);
    if (!error.empty()) {
        // The site couldn't be reached: the list, with nothing to go back to.
        site_->close();
        history_.clear();
        show(Page::Servers, false);
        return;
    }
    if (page_ == Page::Servers) return update_back();
    show(Page::Servers, page_ == Page::Site);
}

// The menu's Servers: the list in this window (back returns to the site),
// or adding one while there's none.
void Window::open_servers() {
    if (app_.servers().empty()) return show_connect();
    show_servers();
}

void Window::show_connect() {
    screens_->reset_connect();
    show(Page::Connect, !app_.servers().empty());
}

void Window::show_licenses() { show(Page::Licenses, true); }

void Window::open_site(const std::string &origin, bool just_added) {
    history_.clear();
    // From the app's own window, back from the site's start leads to the list.
    if (server_.empty()) history_.push_back(Page::Servers);
    screens_->refresh_servers("");
    site_->open(origin);
    page_ = Page::Site;
    show(Page::Site, false);
    if (just_added) shortcuts::offer(*this, origin);
}

void Window::open_smoke(const std::string &url) {
    auto parsed = parse_url(url);
    if (!parsed) return;
    std::string origin = parsed->scheme + "://" + parsed->host + (parsed->port > 0 ? ":" + std::to_string(parsed->port) : "");
    history_.clear();
    site_->open_url(origin, url);
    show(Page::Site, false);
}

const std::string &Window::site_origin() const { return site_->origin(); }

void Window::server_gone(const std::string &origin) {
    screens_->refresh_servers("");
    if (site_->origin() != origin) return;
    site_->close();
    history_.clear();
    if (app_.servers().empty()) return show_connect();
    show(Page::Servers, false);
}

bool Window::on_site() const { return page_ == Page::Site; }

void Window::back() {
    if (gtk_widget_get_visible(modal_)) {
        gtk_widget_set_visible(modal_, FALSE);
        return;
    }
    if (fullscreen() && page_ == Page::Site && site_->on_player()) {
        // Back from a full-screen player leaves full screen first, as on Android.
        set_fullscreen(false);
        return;
    }
    if (page_ == Page::Site && site_->can_go_back()) {
        site_->go_back();
        return;
    }
    if (history_.empty()) return;
    Page p = history_.back();
    history_.pop_back();
    if (page_ == Page::Site && p != Page::Site) site_->close();
    show(p, false);
    if (p == Page::Servers) screens_->refresh_servers("");
}

// The back button shows when there's somewhere to go back to, never on the
// player page (the site's player has its own).
void Window::update_back() {
    bool somewhere = !history_.empty() || (page_ == Page::Site && site_->can_go_back());
    bool player = page_ == Page::Site && site_->on_player();
    controls_->set_back_visible(somewhere && !player);
}

void Window::toggle_fullscreen() { set_fullscreen(!fullscreen()); }

void Window::set_fullscreen(bool on) {
    if (on) gtk_window_fullscreen(window_);
    else gtk_window_unfullscreen(window_);
}

bool Window::fullscreen() const { return gtk_window_is_fullscreen(window_); }

void Window::ask(const std::string &title, const std::string &message, const std::string &action, bool danger,
                 std::function<void()> confirmed) {
    while (GtkWidget *child = gtk_widget_get_first_child(modal_)) gtk_box_remove(GTK_BOX(modal_), child);
    gtk_widget_add_css_class(modal_, "modal-shade");
    gtk_widget_set_hexpand(modal_, TRUE);
    gtk_widget_set_vexpand(modal_, TRUE);
    GtkWidget *card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(card, "card");
    gtk_widget_add_css_class(card, "modal");
    gtk_widget_set_halign(card, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(card, GTK_ALIGN_CENTER);
    gtk_widget_set_vexpand(card, TRUE);
    gtk_widget_set_size_request(card, std::min(420, std::max(0, gtk_widget_get_width(GTK_WIDGET(window_)) - 40)), -1);
    GtkWidget *t = gtk_label_new(title.c_str());
    gtk_widget_add_css_class(t, "modal-title");
    gtk_label_set_wrap(GTK_LABEL(t), TRUE);
    gtk_label_set_xalign(GTK_LABEL(t), 0);
    gtk_box_append(GTK_BOX(card), t);
    GtkWidget *m = gtk_label_new(message.c_str());
    gtk_widget_add_css_class(m, "modal-message");
    gtk_label_set_wrap(GTK_LABEL(m), TRUE);
    gtk_label_set_xalign(GTK_LABEL(m), 0);
    gtk_box_append(GTK_BOX(card), m);
    GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_widget_set_halign(buttons, GTK_ALIGN_END);
    GtkWidget *cancel = gtk_button_new_with_label(text(Text::Cancel));
    gtk_widget_add_css_class(cancel, "quiet");
    g_signal_connect(cancel, "clicked", G_CALLBACK((+[](GtkButton *, gpointer modal) { gtk_widget_set_visible(GTK_WIDGET(modal), FALSE); })), modal_);
    GtkWidget *act = gtk_button_new_with_label(action.c_str());
    gtk_widget_add_css_class(act, "quiet");
    gtk_widget_add_css_class(act, danger ? "danger" : "accent");
    auto *fn = new std::function<void()>(std::move(confirmed));
    g_object_set_data(G_OBJECT(act), "modal", modal_);
    g_signal_connect_data(act, "clicked", G_CALLBACK((+[](GtkButton *b, gpointer data) {
        gtk_widget_set_visible(GTK_WIDGET(g_object_get_data(G_OBJECT(b), "modal")), FALSE);
        (*static_cast<std::function<void()> *>(data))();
    })), fn, [](gpointer data, GClosure *) { delete static_cast<std::function<void()> *>(data); }, G_CONNECT_DEFAULT);
    gtk_box_append(GTK_BOX(buttons), cancel);
    gtk_box_append(GTK_BOX(buttons), act);
    gtk_box_append(GTK_BOX(card), buttons);
    gtk_box_append(GTK_BOX(modal_), card);
    gtk_widget_set_visible(modal_, TRUE);
    gtk_widget_grab_focus(cancel);
}

void Window::present() { gtk_window_present(window_); }

} // namespace overfin::gtk
