// A server's launcher in the desktop's applications menu, opening that
// server, as Overfin for Android's home screen icons (ServerIcon): one with
// its own branding offers it, with its name and logo, when it's added; the
// server list gives any server one. Each launcher has its server's own app
// id, as every window showing that server, so the taskbar shows the
// server's logo (from a hidden entry when it's not in the menu).
#pragma once

#include <string>

#include "../core/servers.h"

namespace overfin::gtk {
class Window;
}

namespace overfin::shortcuts {

// app_id is the app id of a server's launcher and window.
std::string app_id(const std::string &origin);

// offer proposes the launcher of a server just added, if it has its own
// branding and wasn't offered yet; the window asks first.
void offer(gtk::Window &window, const std::string &origin);

// add makes the launcher of a server someone asked for one: without
// branding, its name and Overfin's icon.
void add(const ServerEntry &entry);

// hidden makes the server's entry, hidden from the menu, for a window
// showing the server: the taskbar finds its name and logo by its app id.
// One already in the menu stays as it is.
void hidden(const ServerEntry &entry);

// remove deletes the launcher of a server removed.
void remove(const std::string &origin);

} // namespace overfin::shortcuts
