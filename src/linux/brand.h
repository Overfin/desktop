// What a server says of itself: its info (is it an Overfin server, its
// name) and its branding (the operator's name and logo), read as Overfin for
// Android reads them (ConnectActivity, ServerIcon).
#pragma once

#include <gdk/gdk.h>

#include <functional>
#include <optional>
#include <string>

namespace overfin::brand {

// The info's answer: the server's name, or what's wrong.
struct Info {
    std::optional<std::string> name;
    // When there's no name: unreachable (true) or not an Overfin server.
    bool unreachable = false;
};

// ask_info asks the server at origin whether it's an Overfin server.
void ask_info(const std::string &origin, std::function<void(Info)> done);

struct Branding {
    std::string name;
    // The logo's address on the server, when it has one.
    std::optional<std::string> logo;
};

// branding is what a server with its own branding says of it; nothing for
// one without, or unreachable.
void branding(const std::string &origin, std::function<void(std::optional<Branding>)> done);

// logo is the logo of a server with its own branding; nullptr for one
// without, or when it can't be read. Read once while the app runs.
void logo(const std::string &origin, std::function<void(GdkTexture *)> done);

// forget_logo drops what's kept of a server's logo (the server removed).
void forget_logo(const std::string &origin);

// overfin_logo is Overfin's own mark.
GdkTexture *overfin_logo();

} // namespace overfin::brand
