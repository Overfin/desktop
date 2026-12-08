#include "controls.h"

#include <string>

#include "../core/texts.h"
#include "app.h"

namespace overfin::gtk {

namespace {

GtkWidget *control(const char *icon, const char *label) {
    GtkWidget *b = gtk_button_new_from_icon_name(icon);
    gtk_widget_add_css_class(b, "control");
    gtk_widget_set_tooltip_text(b, label);
    gtk_accessible_update_property(GTK_ACCESSIBLE(b), GTK_ACCESSIBLE_PROPERTY_LABEL, label, -1);
    gtk_widget_set_focus_on_click(b, FALSE);
    gtk_widget_set_valign(b, GTK_ALIGN_CENTER);
    return b;
}

GtkWidget *group(GtkAlign side) {
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(box, "controls");
    gtk_widget_set_halign(box, side);
    gtk_widget_set_valign(box, GTK_ALIGN_START);
    gtk_widget_set_size_request(box, -1, kControlsHeight);
    gtk_widget_set_margin_start(box, 6);
    gtk_widget_set_margin_end(box, 6);
    return box;
}

// The window's buttons are on the left when the desktop's layout puts them
// before its ':' (gtk-decoration-layout), on the right otherwise.
bool buttons_on_left() {
    char *layout = nullptr;
    g_object_get(gtk_settings_get_default(), "gtk-decoration-layout", &layout, nullptr);
    std::string l = layout ? layout : "";
    g_free(layout);
    size_t colon = l.find(':');
    std::string left = colon == std::string::npos ? "" : l.substr(0, colon);
    return left.find("close") != std::string::npos;
}

} // namespace

Controls::Controls(Window &window) : window_(window) {
    // Behind the buttons, the space that moves the window (a double click maximises it).
    handle_ = gtk_window_handle_new();
    gtk_widget_set_valign(handle_, GTK_ALIGN_START);
    gtk_widget_set_size_request(handle_, -1, kControlsHeight);

    start_ = group(GTK_ALIGN_START);
    end_ = group(GTK_ALIGN_END);

    back_ = control("go-previous-symbolic", text(Text::Back));
    g_signal_connect(back_, "clicked", G_CALLBACK((+[](GtkButton *, gpointer self) { static_cast<Controls *>(self)->window_.back(); })), this);

    // The menu: the servers, full screen.
    actions_ = g_simple_action_group_new();
    GSimpleAction *servers = g_simple_action_new("servers", nullptr);
    g_signal_connect(servers, "activate", G_CALLBACK((+[](GSimpleAction *, GVariant *, gpointer self) {
        static_cast<Controls *>(self)->window_.open_servers();
    })), this);
    g_action_map_add_action(G_ACTION_MAP(actions_), G_ACTION(servers));
    g_object_unref(servers);
    GSimpleAction *full = g_simple_action_new_stateful("fullscreen", nullptr, g_variant_new_boolean(FALSE));
    g_signal_connect(full, "activate", G_CALLBACK((+[](GSimpleAction *, GVariant *, gpointer self) {
        static_cast<Controls *>(self)->window_.toggle_fullscreen();
    })), this);
    g_action_map_add_action(G_ACTION_MAP(actions_), G_ACTION(full));
    g_object_unref(full);
    GMenu *menu = g_menu_new();
    g_menu_append(menu, text(Text::Servers), "controls.servers");
    GMenuItem *item = g_menu_item_new(text(Text::FullScreen), "controls.fullscreen");
    g_menu_item_set_attribute(item, "accel", "s", "F11");
    g_menu_append_item(menu, item);
    g_object_unref(item);
    GtkWidget *menu_button = gtk_menu_button_new();
    gtk_menu_button_set_icon_name(GTK_MENU_BUTTON(menu_button), "open-menu-symbolic");
    gtk_menu_button_set_menu_model(GTK_MENU_BUTTON(menu_button), G_MENU_MODEL(menu));
    g_object_unref(menu);
    gtk_widget_set_tooltip_text(menu_button, text(Text::Menu));
    gtk_accessible_update_property(GTK_ACCESSIBLE(menu_button), GTK_ACCESSIBLE_PROPERTY_LABEL, text(Text::Menu), -1);
    gtk_widget_set_valign(menu_button, GTK_ALIGN_CENTER);
    if (GtkWidget *inner = gtk_widget_get_first_child(menu_button)) gtk_widget_add_css_class(inner, "control");

    // The window's own buttons, drawn by the app (the desktop's theme may
    // draw them dark over a dark page).
    GtkWidget *minimize = control("window-minimize-symbolic", text(Text::Minimize));
    g_signal_connect(minimize, "clicked", G_CALLBACK((+[](GtkButton *, gpointer self) {
        gtk_window_minimize(static_cast<Controls *>(self)->window_.gtk());
    })), this);
    maximize_ = control("window-maximize-symbolic", text(Text::Maximize));
    g_signal_connect(maximize_, "clicked", G_CALLBACK((+[](GtkButton *, gpointer self) {
        auto *c = static_cast<Controls *>(self);
        // In full screen it leaves full screen; otherwise it maximises, or restores.
        if (c->fullscreen_) return c->window_.set_fullscreen(false);
        if (c->maximized_) gtk_window_unmaximize(c->window_.gtk());
        else gtk_window_maximize(c->window_.gtk());
    })), this);
    GtkWidget *close = control("window-close-symbolic", text(Text::Close));
    gtk_widget_add_css_class(close, "close");
    g_signal_connect(close, "clicked", G_CALLBACK((+[](GtkButton *, gpointer self) {
        gtk_window_close(static_cast<Controls *>(self)->window_.gtk());
    })), this);

    bool left = buttons_on_left();
    if (left) {
        gtk_box_append(GTK_BOX(start_), close);
        gtk_box_append(GTK_BOX(start_), maximize_);
        gtk_box_append(GTK_BOX(start_), minimize);
    }
    gtk_box_append(GTK_BOX(start_), back_);
    gtk_box_append(GTK_BOX(end_), menu_button);
    if (!left) {
        gtk_box_append(GTK_BOX(end_), minimize);
        gtk_box_append(GTK_BOX(end_), maximize_);
        gtk_box_append(GTK_BOX(end_), close);
    }
    for (GtkWidget *w : {start_, end_}) gtk_widget_insert_action_group(w, "controls", G_ACTION_GROUP(actions_));
}

void Controls::attach(GtkOverlay *over) {
    gtk_overlay_add_overlay(over, handle_);
    gtk_overlay_add_overlay(over, start_);
    gtk_overlay_add_overlay(over, end_);
}

void Controls::set_back_visible(bool visible) { gtk_widget_set_visible(back_, visible); }

void Controls::set_draggable(bool draggable) {
    draggable_ = draggable;
    update_handle();
}

// The space between the controls takes the pointer only where it moves the
// window; elsewhere the page under it does.
void Controls::update_handle() { gtk_widget_set_can_target(handle_, draggable_ && shown_); }

void Controls::set_shown(bool shown) {
    shown_ = shown;
    for (GtkWidget *w : {start_, end_}) {
        if (shown) gtk_widget_remove_css_class(w, "faded");
        else gtk_widget_add_css_class(w, "faded");
        // Faded, they let the pointer through to the page (the player's own controls wake them).
        gtk_widget_set_can_target(w, shown);
    }
    update_handle();
}

void Controls::set_fullscreen(bool on) {
    fullscreen_ = on;
    GAction *a = g_action_map_lookup_action(G_ACTION_MAP(actions_), "fullscreen");
    if (a) g_simple_action_set_state(G_SIMPLE_ACTION(a), g_variant_new_boolean(on));
    gtk_button_set_icon_name(GTK_BUTTON(maximize_), on || maximized_ ? "window-restore-symbolic" : "window-maximize-symbolic");
}

void Controls::set_maximized(bool on) {
    maximized_ = on;
    set_fullscreen(fullscreen_);
}

} // namespace overfin::gtk
