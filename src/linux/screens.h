// The app's own screens, native GTK, as Overfin for Android's (its
// ServersActivity, ConnectActivity and LicensesActivity): Overfin's banner on
// top, then a column of cards, in the site's dark look.
#pragma once

#include <gtk/gtk.h>

#include <memory>
#include <string>

namespace overfin::gtk {

class Window;

class Screens {
public:
    explicit Screens(Window &window);

    GtkWidget *servers() const { return servers_; }
    GtkWidget *connect() const { return connect_; }
    GtkWidget *licenses() const { return licenses_; }

    // refresh_servers shows the list as it is now, with an error above it ("": none).
    void refresh_servers(const std::string &error);
    // reset_connect empties the address and its error, and focuses it.
    void reset_connect();

    // The app's look, loaded once for the display.
    static void load_style();

private:
    void check();
    void add_row(const std::string &origin, const std::string &name);

    Window &window_;
    GtkWidget *servers_ = nullptr;
    GtkWidget *rows_ = nullptr;
    GtkWidget *servers_error_ = nullptr;
    GtkWidget *connect_ = nullptr;
    GtkWidget *address_ = nullptr;
    GtkWidget *connect_error_ = nullptr;
    GtkWidget *connect_button_ = nullptr;
    GtkWidget *licenses_ = nullptr;
    // The address being checked (a later check replaces it).
    unsigned checking_ = 0;
    // Gone with the screens: answers that come after are dropped.
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

} // namespace overfin::gtk
