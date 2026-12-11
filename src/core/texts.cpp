#include "texts.h"

namespace overfin {

namespace {

bool french = false;

struct Pair {
    const char *en;
    const char *fr;
};

Pair pair(Text t) {
    switch (t) {
    case Text::AppName: return {"Overfin", "Overfin"};
    case Text::ServerAddress: return {"Server address", "Adresse du serveur"};
    case Text::AddressHint: return {"example.org", "exemple.org"};
    case Text::Connect: return {"Connect", "Se connecter"};
    case Text::ErrorAddress:
        return {"Enter the server's address. It must use https, but for a private network's address (as 192.168.1.10).",
                "Saisir l'adresse du serveur. Elle doit utiliser https, sauf une adresse de réseau privé (comme 192.168.1.10)."};
    case Text::ErrorUnreachable:
        return {"This server can't be reached. Check the address and your connection.",
                "Ce serveur est injoignable. Vérifier l'adresse et la connexion."};
    case Text::ErrorNotOverfin: return {"This address isn't an Overfin server.", "Cette adresse n'est pas celle d'un serveur Overfin."};
    case Text::Servers: return {"Servers", "Serveurs"};
    case Text::AddServer: return {"Add a server", "Ajouter un serveur"};
    case Text::AddIcon: return {"Add to the applications menu", "Ajouter au menu des applications"};
    case Text::Remove: return {"Remove", "Retirer"};
    case Text::Cancel: return {"Cancel", "Annuler"};
    case Text::RemoveQuestion: return {"Remove %s?", "Retirer %s ?"};
    case Text::RemoveDetails:
        return {"This server's sign-in and data will be erased from this computer. The account itself stays.",
                "La session et les données de ce serveur seront effacées de cet ordinateur. Le compte reste intact."};
    case Text::Licenses: return {"Licenses", "Licences"};
    case Text::Back: return {"Back", "Retour"};
    case Text::Menu: return {"Menu", "Menu"};
    case Text::Minimize: return {"Minimise", "Réduire"};
    case Text::Maximize: return {"Maximise", "Agrandir"};
    case Text::Close: return {"Close", "Fermer"};
    case Text::FullScreen: return {"Full screen", "Plein écran"};
    case Text::OfferIcon: return {"Add %s to the applications menu?", "Ajouter %s au menu des applications ?"};
    case Text::Add: return {"Add", "Ajouter"};
    case Text::LicensesIntro:
        return {"Overfin for desktop\nGNU Affero General Public License, version 3. Source: https://github.com/Overfin/desktop\n\n"
                "It uses, as your system installed them:\n\n"
                "GTK 4 (the window and the app's screens)\nLicensed under the GNU Lesser General Public License, version 2.1 or later. https://gtk.org\n\n"
                "WebKitGTK (the server's site)\nLicensed under the GNU Lesser General Public License, version 2.1, and BSD licenses. https://webkitgtk.org\n\n"
                "libmpv (the video player), with FFmpeg\nLicensed under the GNU Lesser General Public License, version 2.1 or later, or the GPL, as your system built them. https://mpv.io, https://ffmpeg.org\n\n"
                "libsoup (the server check)\nLicensed under the GNU Lesser General Public License, version 2 or later. https://libsoup.gnome.org",
                "Overfin pour ordinateur\nLicence publique générale GNU Affero, version 3. Source : https://github.com/Overfin/desktop\n\n"
                "Il utilise, tels que votre système les a installés :\n\n"
                "GTK 4 (la fenêtre et les écrans de l'application)\nSous licence GNU Lesser General Public License, version 2.1 ou ultérieure. https://gtk.org\n\n"
                "WebKitGTK (le site du serveur)\nSous licence GNU Lesser General Public License, version 2.1, et licences BSD. https://webkitgtk.org\n\n"
                "libmpv (le lecteur vidéo), avec FFmpeg\nSous licence GNU Lesser General Public License, version 2.1 ou ultérieure, ou GPL, selon la compilation de votre système. https://mpv.io, https://ffmpeg.org\n\n"
                "libsoup (la vérification du serveur)\nSous licence GNU Lesser General Public License, version 2 ou ultérieure. https://libsoup.gnome.org"};
    }
    return {"", ""};
}

} // namespace

void set_language(const std::string &locale) { french = locale.rfind("fr", 0) == 0; }

const char *text(Text t) {
    Pair p = pair(t);
    return french ? p.fr : p.en;
}

std::string text_with(Text t, const std::string &value) {
    std::string s = text(t);
    size_t at = s.find("%s");
    if (at != std::string::npos) s.replace(at, 2, value);
    return s;
}

} // namespace overfin
