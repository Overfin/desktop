// The desktop's own media controls (MPRIS on D-Bus): the media keys, and
// KDE's or GNOME's media widget, show what plays and act on it, as Android's
// notification and lock screen do. What they show is the page's Media
// Session (the title, series and episode, picture), passed on by the player.
#pragma once

#include <gio/gio.h>

#include <string>

#include "../core/player.h"

namespace overfin::gtk {

class Site;
class App;

class Mpris {
public:
    explicit Mpris(App &app);
    ~Mpris();

    // update: what a site's player plays now (nullptr: nothing any more).
    void update(Site *site, const NowPlaying *now);

private:
    static void on_bus(GDBusConnection *, const char *, gpointer self);
    static void on_method(GDBusConnection *, const char *, const char *, const char *, const char *, GVariant *, GDBusMethodInvocation *, gpointer self);
    static GVariant *on_get(GDBusConnection *, const char *, const char *, const char *, const char *, GError **, gpointer self);
    GVariant *metadata() const;
    void changed(const char *property);

    App &app_;
    guint owner_ = 0;
    GDBusConnection *bus_ = nullptr;
    guint root_id_ = 0;
    guint player_id_ = 0;
    Site *site_ = nullptr;
    NowPlaying now_;
    bool active_ = false;
};

} // namespace overfin::gtk
