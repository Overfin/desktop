#include "site.h"

#include <libsoup/soup.h>

#include "../core/bridge.h"
#include "../core/servers.h"
#include "../core/texts.h"
#include "app.h"
#include "brand.h"
#include "files.h"
#include "mpris.h"
#include "titlebar.h"
#include "video.h"

namespace overfin::gtk {

namespace {

// The page's colour, under the site while it loads (as the site's own).
const GdkRGBA kPage = {12 / 255.f, 13 / 255.f, 17 / 255.f, 1.f};
const GdkRGBA kClear = {0, 0, 0, 0};

} // namespace

// One session for every window: the sites' sign-ins and data, kept on this
// computer (cookies in SQLite, as a browser keeps them).
WebKitNetworkSession *web_session() {
    static WebKitNetworkSession *s = [] {
        std::string data = files::data_dir() + "/web";
        std::string cache = files::cache_dir() + "/web";
        g_mkdir_with_parents(data.c_str(), 0700);
        WebKitNetworkSession *made = webkit_network_session_new(data.c_str(), cache.c_str());
        WebKitCookieManager *cookies = webkit_network_session_get_cookie_manager(made);
        std::string db = data + "/cookies.sqlite";
        webkit_cookie_manager_set_persistent_storage(cookies, db.c_str(), WEBKIT_COOKIE_PERSISTENT_STORAGE_SQLITE);
        webkit_cookie_manager_set_accept_policy(cookies, WEBKIT_COOKIE_POLICY_ACCEPT_NO_THIRD_PARTY);
        return made;
    }();
    return s;
}

namespace {

bool starts_with(const std::string &s, const char *prefix) { return s.rfind(prefix, 0) == 0; }

std::string scheme_of(const std::string &url) {
    size_t colon = url.find(':');
    if (colon == std::string::npos) return "";
    std::string s = url.substr(0, colon);
    for (auto &c : s) c = static_cast<char>(g_ascii_tolower(c));
    return s;
}

void open_outside(GtkWindow *parent, const std::string &url) {
    GtkUriLauncher *launcher = gtk_uri_launcher_new(url.c_str());
    gtk_uri_launcher_launch(launcher, parent, nullptr, nullptr, nullptr);
    g_object_unref(launcher);
}

// Runs fn on the main thread, if what it belongs to is still there.
void on_main(std::weak_ptr<bool> alive, std::function<void()> fn) {
    struct Call {
        std::weak_ptr<bool> alive;
        std::function<void()> fn;
    };
    g_idle_add_full(G_PRIORITY_DEFAULT, [](gpointer data) -> gboolean {
        auto *c = static_cast<Call *>(data);
        if (!c->alive.expired()) c->fn();
        return G_SOURCE_REMOVE;
    }, new Call{std::move(alive), std::move(fn)}, [](gpointer data) { delete static_cast<Call *>(data); });
}

} // namespace

Site::Site(Window &window) : window_(window) {
    overlay_ = gtk_overlay_new();
    gtk_widget_add_css_class(overlay_, "site");
    std::weak_ptr<bool> alive = alive_;
    Player::Hooks hooks;
    hooks.report = [this](const std::string &report) {
        smoke_log("report", report);
        run(report_script(report));
    };
    hooks.playing = [this](const NowPlaying *now) {
        if (Mpris *m = window_.app().mpris()) m->update(this, now);
    };
    hooks.wakeup = [this, alive] {
        on_main(alive, [this] { player_->process_events(); });
    };
    hooks.redraw = [this] {
        if (video_) video_->redraw();
    };
    hooks.shown = [this](bool shown) { video_shown(shown); };
    player_ = std::make_shared<Player>(std::move(hooks));
    if (!player_->start()) g_warning("overfin: libmpv's player didn't start");
    // The picture's area is there from the start, under the page: libmpv
    // finds where to draw before a video starts.
    video_ = std::make_unique<Video>(*player_);
    gtk_overlay_set_child(GTK_OVERLAY(overlay_), video_->widget());
}

Site::~Site() {
    *alive_ = false;
    alive_.reset();
    if (Mpris *m = window_.app().mpris()) m->update(this, nullptr);
    drop_view();
    if (inhibit_) gtk_application_uninhibit(window_.app().gapp(), inhibit_);
    // libmpv ends before the picture's area goes: nothing draws into it after.
    player_.reset();
}

void Site::make_view(const std::string &origin) {
    drop_view();
    origin_ = origin;
    away_ = false;
    controls_shown_ = true;

    content_ = webkit_user_content_manager_new();
    const char *allow[] = {nullptr, nullptr};
    // WebKit's patterns take no port: the host's, every port. The port holds
    // still: the app hears the server's own pages only (receive).
    std::string pattern = origin + "/*";
    if (auto url = parse_url(origin)) pattern = url->scheme + "://" + url->host + "/*";
    allow[0] = pattern.c_str();
    // The app's player and full screen, for the server's own pages only.
    std::string script = page_script();
    WebKitUserScript *user_script = webkit_user_script_new(script.c_str(), WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
                                                           WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, allow, nullptr);
    webkit_user_content_manager_add_script(content_, user_script);
    webkit_user_script_unref(user_script);
    allowed_ = pattern;
    titlebar_height();
    webkit_user_content_manager_register_script_message_handler(content_, kBridgeName, nullptr);
    g_signal_connect(content_, (std::string("script-message-received::") + kBridgeName).c_str(), G_CALLBACK(on_message), this);

    view_ = WEBKIT_WEB_VIEW(g_object_new(WEBKIT_TYPE_WEB_VIEW, "network-session", web_session(), "user-content-manager", content_, nullptr));
    g_object_ref_sink(view_);
    WebKitSettings *settings = webkit_web_view_get_settings(view_);
    webkit_settings_set_enable_javascript(settings, TRUE);
    // The next episode starts by itself.
    webkit_settings_set_media_playback_requires_user_gesture(settings, FALSE);
    webkit_settings_set_javascript_can_open_windows_automatically(settings, FALSE);
    webkit_settings_set_allow_file_access_from_file_urls(settings, FALSE);
    webkit_settings_set_allow_universal_access_from_file_urls(settings, FALSE);
    webkit_settings_set_enable_back_forward_navigation_gestures(settings, TRUE);
    webkit_settings_set_enable_developer_extras(settings, g_getenv("OVERFIN_DEVTOOLS") != nullptr);
    webkit_web_view_set_background_color(view_, &kPage);
    gtk_widget_set_hexpand(GTK_WIDGET(view_), TRUE);
    gtk_widget_set_vexpand(GTK_WIDGET(view_), TRUE);
    g_signal_connect(view_, "decide-policy", G_CALLBACK(on_decide_policy), this);
    g_signal_connect(view_, "load-changed", G_CALLBACK(on_load_changed), this);
    g_signal_connect(view_, "load-failed", G_CALLBACK(on_load_failed), this);
    g_signal_connect(view_, "web-process-terminated", G_CALLBACK(on_terminated), this);
    g_signal_connect(view_, "notify::uri", G_CALLBACK(on_uri), this);
    gtk_overlay_add_overlay(GTK_OVERLAY(overlay_), GTK_WIDGET(view_));
    // Until the page says it makes room for the bar, it starts below it.
    set_titlebar(false);

    // The window's title: the site's brand name.
    brand_name_ = text(Text::AppName);
    std::weak_ptr<bool> alive = alive_;
    brand::branding(origin, [this, alive, origin](std::optional<brand::Branding> b) {
        if (alive.expired() || origin != origin_) return;
        brand_name_ = b && !b->name.empty() ? b->name : text(Text::AppName);
        gtk_window_set_title(window_.gtk(), brand_name_.c_str());
    });
    gtk_window_set_title(window_.gtk(), brand_name_.c_str());
}

void Site::drop_view() {
    player_->stop();
    if (view_ == nullptr) return;
    g_signal_handlers_disconnect_by_data(view_, this);
    g_signal_handlers_disconnect_by_data(content_, this);
    webkit_user_content_manager_unregister_script_message_handler(content_, kBridgeName, nullptr);
    gtk_overlay_remove_overlay(GTK_OVERLAY(overlay_), GTK_WIDGET(view_));
    g_object_unref(view_);
    g_object_unref(content_);
    view_ = nullptr;
    content_ = nullptr;
    if (inhibit_) {
        gtk_application_uninhibit(window_.app().gapp(), inhibit_);
        inhibit_ = 0;
    }
}

void Site::open(const std::string &origin) {
    make_view(origin);
    webkit_web_view_load_uri(view_, origin.c_str());
}

void Site::open_url(const std::string &origin, const std::string &url) {
    make_view(origin);
    webkit_web_view_load_uri(view_, url.c_str());
}

void Site::close() {
    drop_view();
    origin_.clear();
}

bool Site::can_go_back() const { return view_ != nullptr && webkit_web_view_can_go_back(view_); }

void Site::go_back() {
    if (can_go_back()) webkit_web_view_go_back(view_);
}

bool Site::on_player() const {
    if (view_ == nullptr) return false;
    const char *uri = webkit_web_view_get_uri(view_);
    if (uri == nullptr || !same_origin(uri, origin_)) return false;
    auto url = parse_url(uri);
    return url && starts_with(url->path, "/play/");
}

void Site::fullscreen_changed(bool on) {
    titlebar_height();
    set_titlebar(opted_in_);
    run(fullscreen_script(on));
}

// The site's header makes room for the bar's height: none in full screen,
// where there's no bar.
void Site::titlebar_height() {
    if (content_ == nullptr) return;
    webkit_user_content_manager_remove_all_style_sheets(content_);
    const char *allow[] = {allowed_.c_str(), nullptr};
    std::string style = titlebar_style(window_.fullscreen() ? 0 : kTitlebarHeight);
    WebKitUserStyleSheet *sheet = webkit_user_style_sheet_new(style.c_str(), WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
                                                              WEBKIT_USER_STYLE_LEVEL_USER, allow, nullptr);
    webkit_user_content_manager_add_style_sheet(content_, sheet);
    webkit_user_style_sheet_unref(sheet);
}

void Site::command(const std::string &what, long long ms) { player_->command(what, ms); }

void Site::present() { window_.present(); }

void Site::run(const std::string &script) {
    if (view_ == nullptr) return;
    webkit_web_view_evaluate_javascript(view_, script.c_str(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
}

// The page's player plays here: only the server's own streams, asked by its
// own pages, with the person's sign-in (the site's cookies for the stream's
// address, as Overfin for Android passes them to its player).
void Site::load_video(const std::string &url, bool autoplay, long long start_ms) {
    const char *page = view_ ? webkit_web_view_get_uri(view_) : nullptr;
    if (!same_origin(url, origin_) || page == nullptr || !same_origin(page, origin_)) return;
    WebKitCookieManager *cookies = webkit_network_session_get_cookie_manager(web_session());
    struct Ask {
        Site *site;
        std::weak_ptr<bool> alive;
        std::string url;
        bool autoplay;
        long long start_ms;
    };
    auto *ask = new Ask{this, alive_, url, autoplay, start_ms};
    webkit_cookie_manager_get_cookies(cookies, url.c_str(), nullptr, [](GObject *source, GAsyncResult *result, gpointer data) {
        std::unique_ptr<Ask> ask(static_cast<Ask *>(data));
        GList *list = webkit_cookie_manager_get_cookies_finish(WEBKIT_COOKIE_MANAGER(source), result, nullptr);
        std::string header;
        for (GList *l = list; l; l = l->next) {
            auto *c = static_cast<SoupCookie *>(l->data);
            if (!header.empty()) header += "; ";
            header += std::string(soup_cookie_get_name(c)) + "=" + soup_cookie_get_value(c);
        }
        g_list_free_full(list, reinterpret_cast<GDestroyNotify>(soup_cookie_free));
        if (ask->alive.expired()) return;
        ask->site->player_->load(ask->url, ask->autoplay, ask->start_ms, header);
    }, ask);
}

// While a video plays, the page is see-through where the site leaves it so
// (its player page) and the picture shows under it; around it, black.
void Site::video_shown(bool shown) {
    if (view_) webkit_web_view_set_background_color(view_, shown ? &kClear : &kPage);
}

void Site::set_titlebar(bool opted_in) {
    opted_in_ = opted_in;
    Titlebar *bar = window_.titlebar();
    if (bar) bar->set_solid(!opted_in);
    // A site that doesn't make room starts below the bar; in full screen there's none.
    if (view_) gtk_widget_set_margin_top(GTK_WIDGET(view_), opted_in || window_.fullscreen() ? 0 : kTitlebarHeight);
}

void Site::receive(const std::string &message) {
    // Only the server's own pages speak to the app (an identity provider's don't).
    const char *page = view_ ? webkit_web_view_get_uri(view_) : nullptr;
    if (page == nullptr || !same_origin(page, origin_)) return;
    smoke_log("message", message);
    BridgeHooks hooks;
    hooks.load = [this](const std::string &url, bool autoplay, long long start) { load_video(url, autoplay, start); };
    hooks.play = [this] { player_->play(); };
    hooks.pause = [this] { player_->pause(); };
    hooks.seek = [this](long long ms) { player_->seek(ms); };
    hooks.volume = [this](double v) { player_->volume(v); };
    hooks.audio_track = [this](int i) { player_->audio_track(i); };
    hooks.stop = [this] { player_->stop(); };
    hooks.metadata = [this](const std::string &json) { player_->metadata(json); };
    hooks.controls = [this](bool shown) {
        controls_shown_ = shown;
        if (Titlebar *bar = window_.titlebar()) bar->set_shown(shown || !on_player());
    };
    hooks.fullscreen = [this](bool on) { window_.set_fullscreen(on); };
    hooks.back = [this] { window_.back(); };
    hooks.titlebar = [this](bool opted_in) { set_titlebar(opted_in); };
    overfin::receive(message, hooks);
}

// The smoke test reads what the page and the player said (tests/smoke.py).
void Site::smoke_log(const char *what, const std::string &line) {
    if (window_.app().smoke_url.empty()) return;
    g_print("smoke %s %s\n", what, line.c_str());
    fflush(stdout);
}

void Site::uri_changed() {
    bool player = on_player();
    // The bar comes and goes with the player's controls, there only.
    if (!player) controls_shown_ = true;
    if (Titlebar *bar = window_.titlebar()) bar->set_shown(controls_shown_ || !player);
    // On the player page, the screen stays on.
    if (player && !inhibit_) {
        inhibit_ = gtk_application_inhibit(window_.app().gapp(), window_.gtk(),
                                           static_cast<GtkApplicationInhibitFlags>(GTK_APPLICATION_INHIBIT_IDLE | GTK_APPLICATION_INHIBIT_SUSPEND),
                                           text(Text::AppName));
    } else if (!player && inhibit_) {
        gtk_application_uninhibit(window_.app().gapp(), inhibit_);
        inhibit_ = 0;
    }
    window_.update_back();
}

gboolean Site::on_decide_policy(WebKitWebView *view, WebKitPolicyDecision *decision, WebKitPolicyDecisionType type, gpointer self) {
    auto *s = static_cast<Site *>(self);
    if (type != WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION && type != WEBKIT_POLICY_DECISION_TYPE_NEW_WINDOW_ACTION) return FALSE;
    WebKitNavigationAction *action = webkit_navigation_policy_decision_get_navigation_action(WEBKIT_NAVIGATION_POLICY_DECISION(decision));
    WebKitURIRequest *request = webkit_navigation_action_get_request(action);
    std::string url = webkit_uri_request_get_uri(request);
    std::string scheme = scheme_of(url);
    if (type == WEBKIT_POLICY_DECISION_TYPE_NEW_WINDOW_ACTION) {
        // A link to open elsewhere: the server's own in this view, others outside.
        webkit_policy_decision_ignore(decision);
        if (same_origin(url, s->origin_)) webkit_web_view_load_uri(view, url.c_str());
        else if (scheme == "https" || scheme == "http" || scheme == "mailto") open_outside(s->window_.gtk(), url);
        return TRUE;
    }
    // Frames within the page are the page's business.
    if (webkit_navigation_action_get_frame_name(action) != nullptr) return FALSE;
    if (same_origin(url, s->origin_) || scheme == "about" || scheme == "blob" || scheme == "data") {
        if (same_origin(url, s->origin_)) s->away_ = false;
        webkit_policy_decision_use(decision);
        return TRUE;
    }
    if (webkit_navigation_action_is_redirect(action)) s->away_ = true;
    if (s->away_ && scheme == "https") {
        webkit_policy_decision_use(decision);
        return TRUE;
    }
    webkit_policy_decision_ignore(decision);
    if (scheme == "https" || scheme == "http" || scheme == "mailto") open_outside(s->window_.gtk(), url);
    return TRUE;
}

void Site::on_load_changed(WebKitWebView *view, WebKitLoadEvent event, gpointer self) {
    auto *s = static_cast<Site *>(self);
    if (event != WEBKIT_LOAD_FINISHED) return;
    const char *uri = webkit_web_view_get_uri(view);
    // Back on the server, however it came back (back, a script): the lock holds again.
    if (uri && same_origin(uri, s->origin_)) {
        s->away_ = false;
        s->run(fullscreen_script(s->window_.fullscreen()));
    }
    s->uri_changed();
}

gboolean Site::on_load_failed(WebKitWebView *, WebKitLoadEvent, char *, GError *error, gpointer self) {
    auto *s = static_cast<Site *>(self);
    // Stopped by the app (a link opened outside) or by another load: no trouble.
    if (g_error_matches(error, WEBKIT_NETWORK_ERROR, WEBKIT_NETWORK_ERROR_CANCELLED) ||
        g_error_matches(error, WEBKIT_POLICY_ERROR, WEBKIT_POLICY_ERROR_FRAME_LOAD_INTERRUPTED_BY_POLICY_CHANGE))
        return FALSE;
    // On an outside identity provider's pages, its own trouble isn't the
    // server's: the page says so, and back returns.
    if (s->away_) return FALSE;
    std::weak_ptr<bool> alive = s->alive_;
    Window &w = s->window_;
    on_main(alive, [&w] { w.show_servers(text(Text::ErrorUnreachable)); });
    return TRUE;
}

void Site::on_message(WebKitUserContentManager *, JSCValue *value, gpointer self) {
    if (!jsc_value_is_string(value)) return;
    char *s = jsc_value_to_string(value);
    static_cast<Site *>(self)->receive(s);
    g_free(s);
}

// The page's process died (memory, usually): start over, not crash.
void Site::on_terminated(WebKitWebView *view, WebKitWebProcessTerminationReason, gpointer self) {
    auto *s = static_cast<Site *>(self);
    s->player_->stop();
    webkit_web_view_reload(view);
}

void Site::on_uri(GObject *, GParamSpec *, gpointer self) { static_cast<Site *>(self)->uri_changed(); }

} // namespace overfin::gtk
