#include "titlebar.h"

#include "../core/texts.h"
#include "app.h"

namespace overfin::gtk {

namespace {

GtkWidget *bar_button(const char *icon, const char *label) {
    GtkWidget *b = gtk_button_new_from_icon_name(icon);
    gtk_widget_add_css_class(b, "bar");
    gtk_widget_set_tooltip_text(b, label);
    gtk_accessible_update_property(GTK_ACCESSIBLE(b), GTK_ACCESSIBLE_PROPERTY_LABEL, label, -1);
    gtk_widget_set_focus_on_click(b, FALSE);
    gtk_widget_set_valign(b, GTK_ALIGN_CENTER);
    return b;
}

} // namespace

Titlebar::Titlebar(Window &window) : window_(window) {
    GtkWidget *center = gtk_center_box_new();
    gtk_widget_add_css_class(center, "titlebar");
    gtk_widget_set_size_request(center, -1, kTitlebarHeight);

    GtkWidget *start = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_margin_start(start, 6);
    // The window's buttons on the left, when the desktop puts them there.
    GtkWidget *start_controls = gtk_window_controls_new(GTK_PACK_START);
    gtk_box_append(GTK_BOX(start), start_controls);
    back_ = bar_button("go-previous-symbolic", text(Text::Back));
    g_signal_connect(back_, "clicked", G_CALLBACK((+[](GtkButton *, gpointer self) { static_cast<Titlebar *>(self)->window_.back(); })), this);
    gtk_box_append(GTK_BOX(start), back_);
    gtk_center_box_set_start_widget(GTK_CENTER_BOX(center), start);

    GtkWidget *end = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_margin_end(end, 6);
    // The menu: the servers, full screen.
    actions_ = g_simple_action_group_new();
    GSimpleAction *servers = g_simple_action_new("servers", nullptr);
    g_signal_connect(servers, "activate", G_CALLBACK((+[](GSimpleAction *, GVariant *, gpointer self) {
        static_cast<Titlebar *>(self)->window_.open_servers();
    })), this);
    g_action_map_add_action(G_ACTION_MAP(actions_), G_ACTION(servers));
    g_object_unref(servers);
    GSimpleAction *full = g_simple_action_new_stateful("fullscreen", nullptr, g_variant_new_boolean(FALSE));
    g_signal_connect(full, "activate", G_CALLBACK((+[](GSimpleAction *, GVariant *, gpointer self) {
        static_cast<Titlebar *>(self)->window_.toggle_fullscreen();
    })), this);
    g_action_map_add_action(G_ACTION_MAP(actions_), G_ACTION(full));
    g_object_unref(full);
    GMenu *menu = g_menu_new();
    g_menu_append(menu, text(Text::Servers), "bar.servers");
    GMenuItem *item = g_menu_item_new(text(Text::FullScreen), "bar.fullscreen");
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
    // Styled as the bar's other buttons.
    if (GtkWidget *inner = gtk_widget_get_first_child(menu_button)) gtk_widget_add_css_class(inner, "bar");
    gtk_box_append(GTK_BOX(end), menu_button);
    GtkWidget *end_controls = gtk_window_controls_new(GTK_PACK_END);
    gtk_box_append(GTK_BOX(end), end_controls);
    gtk_center_box_set_end_widget(GTK_CENTER_BOX(center), end);

    // The bar's empty parts move the window, and a double click maximises it.
    bar_ = gtk_window_handle_new();
    gtk_window_handle_set_child(GTK_WINDOW_HANDLE(bar_), center);
    gtk_widget_set_valign(bar_, GTK_ALIGN_START);
    gtk_widget_insert_action_group(bar_, "bar", G_ACTION_GROUP(actions_));
    // The class on the handle: CSS reaches the bar's parts through it.
    gtk_widget_add_css_class(bar_, "titlebar");
    gtk_widget_remove_css_class(center, "titlebar");
    gtk_widget_set_size_request(bar_, -1, kTitlebarHeight);
}

void Titlebar::set_back_visible(bool visible) { gtk_widget_set_visible(back_, visible); }

void Titlebar::set_solid(bool solid) {
    if (solid) gtk_widget_add_css_class(bar_, "solid");
    else gtk_widget_remove_css_class(bar_, "solid");
}

void Titlebar::set_shown(bool shown) {
    shown_ = shown;
    if (shown) gtk_widget_remove_css_class(bar_, "faded");
    else gtk_widget_add_css_class(bar_, "faded");
    // Faded, it lets the pointer through to the page (the player's own controls wake it).
    gtk_widget_set_can_target(bar_, shown);
}

void Titlebar::set_fullscreen(bool on) {
    fullscreen_ = on;
    gtk_widget_set_visible(bar_, !on);
    set_fullscreen_checked(on);
}

void Titlebar::set_fullscreen_checked(bool on) {
    GAction *a = g_action_map_lookup_action(G_ACTION_MAP(actions_), "fullscreen");
    if (a) g_simple_action_set_state(G_SIMPLE_ACTION(a), g_variant_new_boolean(on));
}

} // namespace overfin::gtk
