// Overfin for desktop, on Linux: GTK 4, WebKitGTK and libmpv.
//
//   overfin-desktop                    the server list (or adding a server)
//   overfin-desktop --server ORIGIN    a server's site, from its launcher
#include <clocale>
#include <cstdlib>

#include <glib.h>

#include "../core/texts.h"
#include "app.h"

int main(int argc, char **argv) {
    std::setlocale(LC_ALL, "");
    // libmpv reads numbers the C way, whatever the person's language.
    std::setlocale(LC_NUMERIC, "C");
    const char *const *languages = g_get_language_names();
    overfin::set_language(languages && languages[0] ? languages[0] : "");
    overfin::gtk::App app;
    return app.run(argc, argv);
}
