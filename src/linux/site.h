// The server's own site, in a web view locked to that server, over the app's
// own player. Everything the site does comes from the server, so it updates
// with it; this only adds what a page can't do by itself in a web view (as
// Overfin for Android's MainActivity).
#pragma once

#include <gtk/gtk.h>
#include <webkit/webkit.h>

#include <memory>
#include <string>

#include "../core/player.h"

namespace overfin::gtk {

class Window;
class Video;

// The sites' session, shared by every window: their sign-ins and data.
WebKitNetworkSession *web_session();

class Site {
public:
    explicit Site(Window &window);
    ~Site();

    GtkWidget *widget() const { return overlay_; }

    // open shows the server's site, from its start; a new view each time, so
    // back never leads to the previous server.
    void open(const std::string &origin);
    // open_url: the smoke test's page (its origin taken as the server's).
    void open_url(const std::string &origin, const std::string &url);
    // close stops what plays and drops the page.
    void close();

    const std::string &origin() const { return origin_; }
    bool can_go_back() const;
    void go_back();
    // on_player: the page is the site's player (/play/…).
    bool on_player() const;
    // The site's own brand name (its branding, else Overfin's).
    const std::string &brand_name() const { return brand_name_; }

    // The window went full screen, or left it: the page is told.
    void fullscreen_changed(bool on);
    // The desktop's media controls act on the player.
    void command(const std::string &what, long long ms);
    Player &player() { return *player_; }
    // present brings the site's window to the front.
    void present();

private:
    void make_view(const std::string &origin);
    void drop_view();
    void receive(const std::string &message);
    void smoke_log(const char *what, const std::string &line);
    void run(const std::string &script);
    void load_video(const std::string &url, bool autoplay, long long start_ms);
    void video_shown(bool shown);
    void set_titlebar(bool opted_in);
    void titlebar_height();
    void uri_changed();

    static gboolean on_decide_policy(WebKitWebView *, WebKitPolicyDecision *, WebKitPolicyDecisionType, gpointer self);
    static void on_load_changed(WebKitWebView *, WebKitLoadEvent, gpointer self);
    static gboolean on_load_failed(WebKitWebView *, WebKitLoadEvent, char *uri, GError *, gpointer self);
    static void on_message(WebKitUserContentManager *, JSCValue *, gpointer self);
    static void on_terminated(WebKitWebView *, WebKitWebProcessTerminationReason, gpointer self);
    static void on_uri(GObject *, GParamSpec *, gpointer self);

    Window &window_;
    GtkWidget *overlay_ = nullptr;
    WebKitWebView *view_ = nullptr;
    WebKitUserContentManager *content_ = nullptr;
    std::shared_ptr<Player> player_;
    std::unique_ptr<Video> video_;
    std::string origin_;
    std::string allowed_; // the server's pages, as WebKit's patterns say it
    std::string brand_name_;
    // Whether a redirect took the view off the server: a sign-in at an
    // outside identity provider, which stays here until it comes back.
    bool away_ = false;
    // The site's marker: its header makes room for the title bar.
    bool opted_in_ = false;
    bool controls_shown_ = true;
    // The idle inhibition while on the player page (0: none).
    unsigned inhibit_ = 0;
    // Gone with the site: answers that come after are dropped.
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

} // namespace overfin::gtk
