#include "screens.h"

#include <algorithm>
#include <memory>

#include "../core/servers.h"
#include "../core/texts.h"
#include "app.h"
#include "brand.h"
#include "shortcuts.h"

namespace overfin::gtk {

namespace {

// Overfin's dark look (overfin-ui's theme.css), as Overfin for Android's
// styles.xml and drawables: the page, panels, borders, the accent.
constexpr const char *kStyle = R"CSS(
window.overfin, window.overfin > * { background: #0C0D11; color: #ECECF0; }
.overfin .screen { background: #0C0D11; }
.overfin .column { padding: 72px 20px 24px 20px; }
.overfin .banner-name { font-size: 30px; font-weight: bold; letter-spacing: 0.01em; color: #ECECF0; }
.overfin .heading { font-size: 15px; font-weight: bold; color: #A1A4AD; margin-bottom: 12px; }
.overfin .error { color: #FF6B6B; margin-bottom: 12px; }
.overfin .card { background: #16181E; border: 1px solid #2B2F39; border-radius: 14px; }
.overfin .row { margin-bottom: 12px; padding: 4px; }
.overfin .server-name { font-size: 18px; font-weight: bold; color: #ECECF0; }
.overfin .server-address { font-size: 14px; color: #A1A4AD; }
.overfin .rule { background: #2B2F39; min-height: 1px; margin: 0 12px; }
.overfin .label-strong { font-size: 15px; font-weight: bold; color: #ECECF0; margin-bottom: 8px; }
.overfin button { box-shadow: none; text-shadow: none; -gtk-icon-shadow: none; outline: none; }
.overfin button.primary { background: #6AA8FF; color: #0B1020; font-size: 16px; font-weight: bold; border-radius: 8px; min-height: 52px; border: none; }
.overfin button.primary:hover, .overfin button.primary:active { background: #8DBCFF; }
.overfin button.primary:focus-visible { background: #8DBCFF; outline: 2px solid #ECECF0; outline-offset: -2px; }
.overfin button.primary:disabled { background: rgba(106, 168, 255, 0.14); color: #0B1020; }
.overfin button.quiet { background: transparent; border: none; border-radius: 8px; min-height: 48px; padding: 0 14px; color: #A1A4AD; font-size: 14px; }
.overfin button.quiet:hover, .overfin button.quiet:active { background: rgba(106, 168, 255, 0.14); }
.overfin button.quiet:focus-visible { background: rgba(106, 168, 255, 0.14); outline: 2px solid #6AA8FF; outline-offset: -2px; }
.overfin button.open { padding: 12px; min-height: 64px; color: #ECECF0; }
.overfin button.accent { color: #6AA8FF; }
.overfin button.danger { color: #FF6B6B; }
.overfin entry.field { background: #0C0D11; color: #ECECF0; border: 1px solid #636C81; border-radius: 8px; min-height: 52px; padding: 0 14px; font-size: 16px; box-shadow: none; outline: none; }
.overfin entry.field:focus-within { border: 2px solid #6AA8FF; padding: 0 13px; }
.overfin entry.field text placeholder { color: #848896; }
.overfin .notices { color: #ECECF0; font-size: 14px; }
.overfin .modal-shade { background: rgba(0, 0, 0, 0.6); }
.overfin .modal { padding: 20px; margin: 20px; }
.overfin .modal-title { font-size: 18px; font-weight: bold; color: #ECECF0; margin-bottom: 8px; }
.overfin .modal-message { color: #A1A4AD; font-size: 15px; margin-bottom: 16px; }
.overfin .titlebar { min-height: 40px; background: transparent; }
.overfin .titlebar.solid { background: #0C0D11; }
.overfin .titlebar.faded { opacity: 0; }
.overfin .titlebar { transition: opacity 200ms ease-out; }
.overfin .titlebar button.bar { background: rgba(12, 13, 17, 0.55); color: #ECECF0; border: none; border-radius: 999px; min-width: 32px; min-height: 32px; padding: 0; margin: 4px; }
.overfin .titlebar button.bar:hover { background: rgba(106, 168, 255, 0.28); }
.overfin .titlebar windowcontrols button { background: rgba(12, 13, 17, 0.55); color: #ECECF0; border-radius: 999px; min-width: 28px; min-height: 28px; margin: 0 3px; padding: 2px; }
.overfin .titlebar windowcontrols button:hover { background: rgba(106, 168, 255, 0.28); }
.overfin .titlebar windowcontrols button.close:hover { background: #FF6B6B; color: #0B1020; }
.overfin popover.menu contents { background: #16181E; color: #ECECF0; border: 1px solid #2B2F39; border-radius: 10px; }
.overfin popover.menu modelbutton:hover { background: rgba(106, 168, 255, 0.14); }
.overfin .site { background: transparent; }
.overfin .video { background: #000000; }
)CSS";

// The column's widest: 560 px and its padding, as Overfin for Android's on
// a tablet or a TV; narrower, the window's width.
constexpr int kColumnMost = 600;

void clamp_measure(GtkWidget *widget, GtkOrientation orientation, int for_size, int *minimum, int *natural, int *, int *) {
    GtkWidget *child = gtk_widget_get_first_child(widget);
    *minimum = *natural = 0;
    if (!child) return;
    if (orientation == GTK_ORIENTATION_HORIZONTAL) {
        gtk_widget_measure(child, orientation, for_size, minimum, natural, nullptr, nullptr);
        *natural = std::max(*minimum, std::min(*natural, kColumnMost));
    } else {
        int width = for_size < 0 ? -1 : std::min(for_size, kColumnMost);
        gtk_widget_measure(child, orientation, width, minimum, natural, nullptr, nullptr);
    }
}

void clamp_allocate(GtkWidget *widget, int width, int height, int) {
    GtkWidget *child = gtk_widget_get_first_child(widget);
    if (!child) return;
    int least = 0;
    gtk_widget_measure(child, GTK_ORIENTATION_HORIZONTAL, -1, &least, nullptr, nullptr, nullptr);
    int w = std::max(least, std::min(width, kColumnMost));
    graphene_point_t at = GRAPHENE_POINT_INIT(static_cast<float>(std::max(0, (width - w) / 2)), 0.f);
    gtk_widget_allocate(child, w, height, -1, gsk_transform_translate(nullptr, &at));
}

// A screen: a column in the middle, scrolled.
GtkWidget *column_in_scroll(GtkWidget **column_out) {
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_add_css_class(scroll, "screen");
    GtkWidget *clamp = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_layout_manager(clamp, gtk_custom_layout_new(
        [](GtkWidget *) { return GTK_SIZE_REQUEST_HEIGHT_FOR_WIDTH; }, clamp_measure, clamp_allocate));
    GtkWidget *column = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(column, "column");
    gtk_widget_set_parent(column, clamp);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), clamp);
    *column_out = column;
    return scroll;
}

GtkWidget *label(const std::string &text, const char *css, float xalign = 0) {
    GtkWidget *l = gtk_label_new(text.c_str());
    gtk_label_set_xalign(GTK_LABEL(l), xalign);
    gtk_label_set_wrap(GTK_LABEL(l), TRUE);
    gtk_label_set_wrap_mode(GTK_LABEL(l), PANGO_WRAP_WORD_CHAR);
    if (css) gtk_widget_add_css_class(l, css);
    return l;
}

GtkWidget *button(const std::string &text, std::initializer_list<const char *> css) {
    GtkWidget *b = gtk_button_new_with_label(text.c_str());
    for (const char *c : css) gtk_widget_add_css_class(b, c);
    gtk_widget_set_focus_on_click(b, FALSE);
    return b;
}

// Overfin's banner: its logo and its name, as on the site. On top of the
// servers screen and the add-a-server screen.
GtkWidget *banner() {
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_widget_set_halign(box, GTK_ALIGN_CENTER);
    gtk_widget_set_margin_bottom(box, 32);
    GtkWidget *logo = gtk_picture_new_for_paintable(GDK_PAINTABLE(brand::overfin_logo()));
    gtk_picture_set_content_fit(GTK_PICTURE(logo), GTK_CONTENT_FIT_CONTAIN);
    gtk_widget_set_size_request(logo, 44, 44);
    gtk_widget_set_valign(logo, GTK_ALIGN_CENTER);
    gtk_box_append(GTK_BOX(box), logo);
    GtkWidget *name = label(text(Text::AppName), "banner-name");
    gtk_label_set_wrap(GTK_LABEL(name), FALSE);
    gtk_box_append(GTK_BOX(box), name);
    gtk_accessible_update_property(GTK_ACCESSIBLE(box), GTK_ACCESSIBLE_PROPERTY_LABEL, text(Text::AppName), -1);
    return box;
}

void clear_box(GtkWidget *box) {
    while (GtkWidget *child = gtk_widget_get_first_child(box)) gtk_box_remove(GTK_BOX(box), child);
}

} // namespace

void Screens::load_style() {
    static bool loaded = false;
    if (loaded) return;
    loaded = true;
    GtkCssProvider *css = gtk_css_provider_new();
    gtk_css_provider_load_from_string(css, kStyle);
    gtk_style_context_add_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(css),
                                               GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(css);
}

Screens::Screens(Window &window) : window_(window) {
    load_style();

    // The servers screen: open one, add one, remove one, or give one its launcher.
    GtkWidget *column;
    servers_ = column_in_scroll(&column);
    gtk_box_append(GTK_BOX(column), banner());
    GtkWidget *heading = label(text(Text::Servers), "heading");
    gtk_accessible_update_property(GTK_ACCESSIBLE(heading), GTK_ACCESSIBLE_PROPERTY_LEVEL, 1, -1);
    gtk_box_append(GTK_BOX(column), heading);
    servers_error_ = label("", "error");
    gtk_widget_set_visible(servers_error_, FALSE);
    gtk_box_append(GTK_BOX(column), servers_error_);
    rows_ = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_box_append(GTK_BOX(column), rows_);
    GtkWidget *add = button(text(Text::AddServer), {"primary"});
    gtk_widget_set_margin_top(add, 8);
    g_signal_connect(add, "clicked", G_CALLBACK((+[](GtkButton *, gpointer self) { static_cast<Screens *>(self)->window_.show_connect(); })), this);
    gtk_box_append(GTK_BOX(column), add);
    GtkWidget *licenses = button(text(Text::Licenses), {"quiet"});
    gtk_widget_set_halign(licenses, GTK_ALIGN_CENTER);
    gtk_widget_set_margin_top(licenses, 32);
    g_signal_connect(licenses, "clicked", G_CALLBACK((+[](GtkButton *, gpointer self) { static_cast<Screens *>(self)->window_.show_licenses(); })), this);
    gtk_box_append(GTK_BOX(column), licenses);

    // Adding a server: as the servers screen, Overfin's banner on top, then
    // the address in a card.
    connect_ = column_in_scroll(&column);
    gtk_box_append(GTK_BOX(column), banner());
    heading = label(text(Text::AddServer), "heading");
    gtk_accessible_update_property(GTK_ACCESSIBLE(heading), GTK_ACCESSIBLE_PROPERTY_LEVEL, 1, -1);
    gtk_box_append(GTK_BOX(column), heading);
    GtkWidget *card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(card, "card");
    gtk_widget_set_margin_start(card, 0);
    GtkWidget *inner = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_margin_start(inner, 20);
    gtk_widget_set_margin_end(inner, 20);
    gtk_widget_set_margin_top(inner, 20);
    gtk_widget_set_margin_bottom(inner, 20);
    gtk_box_append(GTK_BOX(card), inner);
    GtkWidget *address_label = label(text(Text::ServerAddress), "label-strong");
    gtk_box_append(GTK_BOX(inner), address_label);
    address_ = gtk_entry_new();
    gtk_widget_add_css_class(address_, "field");
    gtk_entry_set_placeholder_text(GTK_ENTRY(address_), text(Text::AddressHint));
    gtk_entry_set_input_purpose(GTK_ENTRY(address_), GTK_INPUT_PURPOSE_URL);
    gtk_entry_set_input_hints(GTK_ENTRY(address_), static_cast<GtkInputHints>(GTK_INPUT_HINT_NO_SPELLCHECK | GTK_INPUT_HINT_LOWERCASE));
    gtk_accessible_update_relation(GTK_ACCESSIBLE(address_), GTK_ACCESSIBLE_RELATION_LABELLED_BY, address_label, nullptr, -1);
    g_signal_connect(address_, "activate", G_CALLBACK((+[](GtkEntry *, gpointer self) { static_cast<Screens *>(self)->check(); })), this);
    gtk_box_append(GTK_BOX(inner), address_);
    connect_error_ = label("", "error");
    gtk_widget_set_margin_top(connect_error_, 12);
    gtk_widget_set_visible(connect_error_, FALSE);
    gtk_box_append(GTK_BOX(inner), connect_error_);
    connect_button_ = button(text(Text::Connect), {"primary"});
    gtk_widget_set_margin_top(connect_button_, 16);
    g_signal_connect(connect_button_, "clicked", G_CALLBACK((+[](GtkButton *, gpointer self) { static_cast<Screens *>(self)->check(); })), this);
    gtk_box_append(GTK_BOX(inner), connect_button_);
    gtk_box_append(GTK_BOX(column), card);

    // What the app uses and under which licenses.
    licenses_ = column_in_scroll(&column);
    heading = label(text(Text::Licenses), "heading");
    gtk_accessible_update_property(GTK_ACCESSIBLE(heading), GTK_ACCESSIBLE_PROPERTY_LEVEL, 1, -1);
    gtk_box_append(GTK_BOX(column), heading);
    GtkWidget *notices = label(text(Text::LicensesIntro), "notices");
    gtk_label_set_selectable(GTK_LABEL(notices), TRUE);
    gtk_box_append(GTK_BOX(column), notices);

    refresh_servers("");
}

void Screens::refresh_servers(const std::string &error) {
    gtk_label_set_text(GTK_LABEL(servers_error_), error.c_str());
    gtk_widget_set_visible(servers_error_, !error.empty());
    clear_box(rows_);
    for (const auto &e : window_.app().servers().entries()) add_row(e.origin, e.name);
}

// A server's card: its logo, name and address (a click opens it), and what
// can be done with it below.
void Screens::add_row(const std::string &origin, const std::string &name) {
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(row, "card");
    gtk_widget_add_css_class(row, "row");

    GtkWidget *open = gtk_button_new();
    gtk_widget_add_css_class(open, "quiet");
    gtk_widget_add_css_class(open, "open");
    GtkWidget *line = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 14);
    GtkWidget *logo = gtk_picture_new_for_paintable(GDK_PAINTABLE(brand::overfin_logo()));
    gtk_picture_set_content_fit(GTK_PICTURE(logo), GTK_CONTENT_FIT_CONTAIN);
    gtk_widget_set_size_request(logo, 44, 44);
    gtk_widget_set_valign(logo, GTK_ALIGN_CENTER);
    gtk_box_append(GTK_BOX(line), logo);
    GtkWidget *texts = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_hexpand(texts, TRUE);
    gtk_widget_set_valign(texts, GTK_ALIGN_CENTER);
    GtkWidget *name_label = label(name, "server-name");
    gtk_label_set_wrap(GTK_LABEL(name_label), FALSE);
    gtk_label_set_ellipsize(GTK_LABEL(name_label), PANGO_ELLIPSIZE_END);
    GtkWidget *address_label = label(shown_address(origin), "server-address");
    gtk_label_set_wrap(GTK_LABEL(address_label), FALSE);
    gtk_label_set_ellipsize(GTK_LABEL(address_label), PANGO_ELLIPSIZE_MIDDLE);
    gtk_box_append(GTK_BOX(texts), name_label);
    gtk_box_append(GTK_BOX(texts), address_label);
    gtk_box_append(GTK_BOX(line), texts);
    gtk_button_set_child(GTK_BUTTON(open), line);
    g_object_set_data_full(G_OBJECT(open), "origin", g_strdup(origin.c_str()), g_free);
    g_signal_connect(open, "clicked", G_CALLBACK((+[](GtkButton *b, gpointer self) {
        std::string o = static_cast<const char *>(g_object_get_data(G_OBJECT(b), "origin"));
        static_cast<Screens *>(self)->window_.open_site(o);
    })), this);
    gtk_box_append(GTK_BOX(row), open);

    // A server with its own branding shows its logo; another, Overfin's.
    g_object_ref(logo);
    brand::logo(origin, [logo](GdkTexture *t) {
        if (t && gtk_widget_get_parent(logo)) gtk_picture_set_paintable(GTK_PICTURE(logo), GDK_PAINTABLE(t));
        g_object_unref(logo);
    });

    GtkWidget *rule = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(rule, "rule");
    gtk_box_append(GTK_BOX(row), rule);

    GtkWidget *actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_widget_set_halign(actions, GTK_ALIGN_END);
    gtk_widget_set_margin_top(actions, 4);
    gtk_widget_set_margin_bottom(actions, 4);
    gtk_widget_set_margin_start(actions, 4);
    gtk_widget_set_margin_end(actions, 4);
    GtkWidget *icon = button(text(Text::AddIcon), {"quiet", "accent"});
    g_object_set_data_full(G_OBJECT(icon), "origin", g_strdup(origin.c_str()), g_free);
    g_object_set_data_full(G_OBJECT(icon), "name", g_strdup(name.c_str()), g_free);
    g_signal_connect(icon, "clicked", G_CALLBACK((+[](GtkButton *b, gpointer) {
        ServerEntry e{static_cast<const char *>(g_object_get_data(G_OBJECT(b), "origin")),
                      static_cast<const char *>(g_object_get_data(G_OBJECT(b), "name"))};
        shortcuts::add(e);
    })), this);
    gtk_box_append(GTK_BOX(actions), icon);
    GtkWidget *remove = button(text(Text::Remove), {"quiet", "danger"});
    g_object_set_data_full(G_OBJECT(remove), "origin", g_strdup(origin.c_str()), g_free);
    g_object_set_data_full(G_OBJECT(remove), "name", g_strdup(name.c_str()), g_free);
    g_signal_connect(remove, "clicked", G_CALLBACK((+[](GtkButton *b, gpointer self) {
        auto *screens = static_cast<Screens *>(self);
        std::string o = static_cast<const char *>(g_object_get_data(G_OBJECT(b), "origin"));
        std::string n = static_cast<const char *>(g_object_get_data(G_OBJECT(b), "name"));
        Window &w = screens->window_;
        w.ask(text_with(Text::RemoveQuestion, n), text(Text::RemoveDetails), text(Text::Remove), true, [&w, o] {
            w.app().store(w.app().servers().removed(o));
            w.app().server_removed(o);
        });
    })), this);
    gtk_box_append(GTK_BOX(actions), remove);
    gtk_box_append(GTK_BOX(row), actions);

    gtk_box_append(GTK_BOX(rows_), row);
}

void Screens::reset_connect() {
    gtk_editable_set_text(GTK_EDITABLE(address_), "");
    gtk_widget_set_visible(connect_error_, FALSE);
    gtk_widget_set_sensitive(connect_button_, TRUE);
    gtk_widget_grab_focus(address_);
}

// check asks the server typed whether it's an Overfin one; added, its site opens.
void Screens::check() {
    auto origin = origin_of(gtk_editable_get_text(GTK_EDITABLE(address_)));
    auto show = [this](Text t) {
        gtk_label_set_text(GTK_LABEL(connect_error_), text(t));
        gtk_widget_set_visible(connect_error_, TRUE);
    };
    if (!origin) return show(Text::ErrorAddress);
    gtk_widget_set_sensitive(connect_button_, FALSE);
    gtk_widget_set_visible(connect_error_, FALSE);
    unsigned id = ++checking_;
    std::weak_ptr<bool> alive = alive_;
    brand::ask_info(*origin, [this, alive, id, o = *origin, show](brand::Info info) {
        if (alive.expired() || id != checking_) return;
        gtk_widget_set_sensitive(connect_button_, TRUE);
        if (!info.name) return show(info.unreachable ? Text::ErrorUnreachable : Text::ErrorNotOverfin);
        window_.app().store(window_.app().servers().added({o, *info.name}));
        window_.open_site(o, true);
    });
}

} // namespace overfin::gtk
