// The app's own texts, in English and French: the same as Overfin for
// Android's (res/values/strings.xml), and those only a desktop has.
#pragma once

#include <string>

namespace overfin {

enum class Text {
    AppName,
    ServerAddress,
    AddressHint,
    Connect,
    ErrorAddress,
    ErrorUnreachable,
    ErrorNotOverfin,
    Servers,
    AddServer,
    AddIcon,
    Remove,
    Cancel,
    RemoveQuestion, // %s: the server's name
    RemoveDetails,
    Licenses,
    // The desktop's own.
    Back,
    Menu,
    FullScreen,
    Minimize,
    Maximize,
    Close,
    OfferIcon, // %s: the server's name
    Add,
    LicensesIntro,
};

// set_language picks the texts by a locale name (fr_FR.UTF-8, en_US…).
void set_language(const std::string &locale);

const char *text(Text t);

// text_with puts value in place of the text's %s.
std::string text_with(Text t, const std::string &value);

} // namespace overfin
