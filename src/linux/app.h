// The app and its windows. A window shows the app's own screens (the server
// list, adding a server, licenses) or a server's site, under the app's own
// title bar. One process for every window: a window opened from a server's
// launcher takes that server's app id, so the taskbar shows its logo.
#pragma once

#include <gtk/gtk.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "../core/servers.h"
#include "../core/window_state.h"

namespace overfin::gtk {

class Window;
class Screens;
class Site;
class Controls;
class Mpris;

// The controls' height (controls.h): sites that make room for them in their
// header are told it.
inline constexpr int kControlsHeight = 40;

// The app's id, and its launcher's.
inline constexpr const char *kAppId = "io.github.overfin.desktop";

class App {
public:
    App();
    ~App();

    // run starts the app; argv as main's. Returns the exit status.
    int run(int argc, char **argv);

    GtkApplication *gapp() const { return gapp_; }

    // The servers added, kept on this computer.
    const ServerList &servers() const { return servers_; }
    void store(const ServerList &list);

    // open_launcher: the app's own launcher, as Android's: the server list
    // (or adding one while the list is empty), over a site if one is open.
    void open_launcher();
    // open_server: a server's launcher. Only a server in the list opens.
    void open_server(const std::string &origin);

    // A server just removed: its windows go back to the list, its data goes.
    void server_removed(const std::string &origin);

    void window_closed(Window *w);
    Mpris *mpris() const { return mpris_.get(); }

    // The window state last left, and keeping it.
    WindowState window_state() const;
    void keep_window_state(const WindowState &s);

    // The smoke test's page: opened directly, no list (tests/smoke.py).
    std::string smoke_url;

private:
    static void on_activate(GApplication *, gpointer self);
    static int on_command_line(GApplication *, GApplicationCommandLine *, gpointer self);
    void handle(const std::vector<std::string> &args);

    GtkApplication *gapp_ = nullptr;
    ServerList servers_;
    std::vector<Window *> windows_;
    std::unique_ptr<Mpris> mpris_;
};

class Window {
public:
    // server: the app id's server, for a window opened from its launcher
    // ("": the app's own window).
    Window(App &app, const std::string &server);
    ~Window();

    GtkWindow *gtk() const { return window_; }
    App &app() { return app_; }
    const std::string &launcher_server() const { return server_; }

    // The app's screens, and the site.
    void show_servers(const std::string &error = "");
    void show_connect();
    void open_servers();
    void show_licenses();
    void open_site(const std::string &origin, bool just_added = false);
    // The smoke test's page, no checks (App::smoke_url).
    void open_smoke(const std::string &url);
    const std::string &site_origin() const;
    // A server was removed: its site closes here, the list shows.
    void server_gone(const std::string &origin);
    bool on_site() const;

    // back: the site's history first, then the app's screens.
    void back();
    void update_back();

    void toggle_fullscreen();
    void set_fullscreen(bool on);
    bool fullscreen() const;

    // A modal over the window (never the system's own dialogs): its title,
    // message, and one action besides Cancel; danger colours the action red.
    void ask(const std::string &title, const std::string &message, const std::string &action, bool danger,
             std::function<void()> confirmed);

    void present();
    Site *site() const { return site_.get(); }
    // Gone with the window: answers that come after are dropped.
    std::weak_ptr<bool> alive() const { return alive_; }
    Controls *controls() const { return controls_.get(); }

private:
    enum class Page { Servers, Connect, Licenses, Site };
    void show(Page page, bool remember);
    void apply_app_id();
    void restore_state();
    WindowState current_state() const;
    static gboolean on_close(GtkWindow *, gpointer self);
    static void on_fullscreened(GObject *, GParamSpec *, gpointer self);
    static void on_maximized(GObject *, GParamSpec *, gpointer self);

    App &app_;
    std::string server_;
    std::string app_id_; // the one the window has, once realized
    GtkWindow *window_ = nullptr;
    GtkWidget *stack_ = nullptr;
    GtkWidget *modal_ = nullptr;
    std::unique_ptr<Screens> screens_;
    std::unique_ptr<Site> site_;
    std::unique_ptr<Controls> controls_;
    Page page_ = Page::Servers;
    // The screens gone through, for back (the site counts as one).
    std::vector<Page> history_;
    std::string title_;
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

} // namespace overfin::gtk
