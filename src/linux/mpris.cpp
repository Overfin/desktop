#include "mpris.h"

#include "app.h"
#include "site.h"

namespace overfin::gtk {

namespace {

constexpr const char *kPath = "/org/mpris/MediaPlayer2";
constexpr const char *kTrack = "/io/github/overfin/desktop/track";

constexpr const char *kIntrospection = R"XML(
<node>
  <interface name="org.mpris.MediaPlayer2">
    <method name="Raise"/>
    <method name="Quit"/>
    <property name="CanQuit" type="b" access="read"/>
    <property name="CanRaise" type="b" access="read"/>
    <property name="HasTrackList" type="b" access="read"/>
    <property name="Identity" type="s" access="read"/>
    <property name="DesktopEntry" type="s" access="read"/>
    <property name="SupportedUriSchemes" type="as" access="read"/>
    <property name="SupportedMimeTypes" type="as" access="read"/>
  </interface>
  <interface name="org.mpris.MediaPlayer2.Player">
    <method name="Next"/>
    <method name="Previous"/>
    <method name="Pause"/>
    <method name="PlayPause"/>
    <method name="Stop"/>
    <method name="Play"/>
    <method name="Seek"><arg direction="in" name="Offset" type="x"/></method>
    <method name="SetPosition"><arg direction="in" name="TrackId" type="o"/><arg direction="in" name="Position" type="x"/></method>
    <method name="OpenUri"><arg direction="in" name="Uri" type="s"/></method>
    <signal name="Seeked"><arg name="Position" type="x"/></signal>
    <property name="PlaybackStatus" type="s" access="read"/>
    <property name="Rate" type="d" access="readwrite"/>
    <property name="Metadata" type="a{sv}" access="read"/>
    <property name="Volume" type="d" access="readwrite"/>
    <property name="Position" type="x" access="read"/>
    <property name="MinimumRate" type="d" access="read"/>
    <property name="MaximumRate" type="d" access="read"/>
    <property name="CanGoNext" type="b" access="read"/>
    <property name="CanGoPrevious" type="b" access="read"/>
    <property name="CanPlay" type="b" access="read"/>
    <property name="CanPause" type="b" access="read"/>
    <property name="CanSeek" type="b" access="read"/>
    <property name="CanControl" type="b" access="read"/>
  </interface>
</node>)XML";

GDBusNodeInfo *node() {
    static GDBusNodeInfo *n = g_dbus_node_info_new_for_xml(kIntrospection, nullptr);
    return n;
}

} // namespace

Mpris::Mpris(App &app) : app_(app) {
    owner_ = g_bus_own_name(G_BUS_TYPE_SESSION, "org.mpris.MediaPlayer2.overfin", G_BUS_NAME_OWNER_FLAGS_ALLOW_REPLACEMENT,
                            on_bus, nullptr, nullptr, this, nullptr);
}

Mpris::~Mpris() {
    if (bus_) {
        if (root_id_) g_dbus_connection_unregister_object(bus_, root_id_);
        if (player_id_) g_dbus_connection_unregister_object(bus_, player_id_);
        g_object_unref(bus_);
    }
    if (owner_) g_bus_unown_name(owner_);
}

void Mpris::on_bus(GDBusConnection *bus, const char *, gpointer self) {
    auto *m = static_cast<Mpris *>(self);
    m->bus_ = G_DBUS_CONNECTION(g_object_ref(bus));
    static const GDBusInterfaceVTable vtable = {on_method, on_get, nullptr, {}};
    m->root_id_ = g_dbus_connection_register_object(bus, kPath, node()->interfaces[0], &vtable, m, nullptr, nullptr);
    m->player_id_ = g_dbus_connection_register_object(bus, kPath, node()->interfaces[1], &vtable, m, nullptr, nullptr);
}

void Mpris::update(Site *site, const NowPlaying *now) {
    if (now == nullptr) {
        // Only the player that plays says it stopped.
        if (site != site_) return;
        site_ = nullptr;
        active_ = false;
        now_ = {};
    } else {
        bool moved = now->position_ms + 1500 < now_.position_ms || now->position_ms > now_.position_ms + 3500;
        site_ = site;
        active_ = true;
        now_ = *now;
        if (moved && bus_) {
            g_dbus_connection_emit_signal(bus_, nullptr, kPath, "org.mpris.MediaPlayer2.Player", "Seeked",
                                          g_variant_new("(x)", static_cast<gint64>(now_.position_ms) * 1000), nullptr);
        }
    }
    changed(nullptr);
}

GVariant *Mpris::metadata() const {
    GVariantBuilder b;
    g_variant_builder_init(&b, G_VARIANT_TYPE("a{sv}"));
    if (active_) {
        g_variant_builder_add(&b, "{sv}", "mpris:trackid", g_variant_new_object_path(kTrack));
        if (now_.duration_ms > 0) g_variant_builder_add(&b, "{sv}", "mpris:length", g_variant_new_int64(now_.duration_ms * 1000));
        if (!now_.title.empty()) g_variant_builder_add(&b, "{sv}", "xesam:title", g_variant_new_string(now_.title.c_str()));
        if (!now_.artist.empty()) {
            const char *artists[] = {now_.artist.c_str(), nullptr};
            g_variant_builder_add(&b, "{sv}", "xesam:artist", g_variant_new_strv(artists, 1));
        }
        if (!now_.album.empty()) g_variant_builder_add(&b, "{sv}", "xesam:album", g_variant_new_string(now_.album.c_str()));
        if (now_.artwork.rfind("https://", 0) == 0 || now_.artwork.rfind("http://", 0) == 0)
            g_variant_builder_add(&b, "{sv}", "mpris:artUrl", g_variant_new_string(now_.artwork.c_str()));
    }
    return g_variant_builder_end(&b);
}

void Mpris::changed(const char *) {
    if (!bus_) return;
    GVariantBuilder props;
    g_variant_builder_init(&props, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&props, "{sv}", "PlaybackStatus",
                          g_variant_new_string(!active_ ? "Stopped" : now_.playing ? "Playing" : "Paused"));
    g_variant_builder_add(&props, "{sv}", "Metadata", metadata());
    g_variant_builder_add(&props, "{sv}", "CanPlay", g_variant_new_boolean(active_));
    g_variant_builder_add(&props, "{sv}", "CanPause", g_variant_new_boolean(active_));
    g_variant_builder_add(&props, "{sv}", "CanSeek", g_variant_new_boolean(active_ && now_.duration_ms > 0));
    g_dbus_connection_emit_signal(bus_, nullptr, kPath, "org.freedesktop.DBus.Properties", "PropertiesChanged",
                                  g_variant_new("(sa{sv}as)", "org.mpris.MediaPlayer2.Player", &props, nullptr), nullptr);
}

void Mpris::on_method(GDBusConnection *, const char *, const char *, const char *iface, const char *method, GVariant *params,
                      GDBusMethodInvocation *call, gpointer self) {
    auto *m = static_cast<Mpris *>(self);
    std::string name = method;
    if (std::string(iface) == "org.mpris.MediaPlayer2") {
        if (name == "Raise") {
            if (m->site_) m->site_->present();
            else m->app_.open_launcher();
        } else if (name == "Quit") {
            g_application_quit(G_APPLICATION(m->app_.gapp()));
        }
        g_dbus_method_invocation_return_value(call, nullptr);
        return;
    }
    Site *site = m->site_;
    if (site) {
        if (name == "Play") site->command("play", 0);
        else if (name == "Pause" || name == "Stop") site->command("pause", 0);
        else if (name == "PlayPause") site->command("toggle", 0);
        else if (name == "Seek") {
            gint64 offset = 0;
            g_variant_get(params, "(x)", &offset);
            site->command("jump", offset / 1000);
        } else if (name == "SetPosition") {
            const char *track = nullptr;
            gint64 position = 0;
            g_variant_get(params, "(&ox)", &track, &position);
            if (track && std::string(track) == kTrack) site->command("seek", position / 1000);
        }
    }
    g_dbus_method_invocation_return_value(call, nullptr);
}

GVariant *Mpris::on_get(GDBusConnection *, const char *, const char *, const char *, const char *property, GError **, gpointer self) {
    auto *m = static_cast<Mpris *>(self);
    std::string p = property;
    if (p == "CanQuit") return g_variant_new_boolean(TRUE);
    if (p == "CanRaise") return g_variant_new_boolean(TRUE);
    if (p == "HasTrackList") return g_variant_new_boolean(FALSE);
    if (p == "Identity") return g_variant_new_string("Overfin");
    if (p == "DesktopEntry") return g_variant_new_string(kAppId);
    if (p == "SupportedUriSchemes" || p == "SupportedMimeTypes") return g_variant_new_strv(nullptr, 0);
    if (p == "PlaybackStatus") return g_variant_new_string(!m->active_ ? "Stopped" : m->now_.playing ? "Playing" : "Paused");
    if (p == "Rate" || p == "MinimumRate" || p == "MaximumRate") return g_variant_new_double(1.0);
    if (p == "Metadata") return m->metadata();
    if (p == "Volume") return g_variant_new_double(1.0);
    if (p == "Position") {
        long long ms = m->site_ ? m->site_->player().position_ms() : 0;
        return g_variant_new_int64(ms * 1000);
    }
    if (p == "CanGoNext" || p == "CanGoPrevious") return g_variant_new_boolean(FALSE);
    if (p == "CanPlay" || p == "CanPause" || p == "CanControl") return g_variant_new_boolean(m->active_ || p == "CanControl");
    if (p == "CanSeek") return g_variant_new_boolean(m->active_ && m->now_.duration_ms > 0);
    return nullptr;
}

} // namespace overfin::gtk
