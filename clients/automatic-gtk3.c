#include "menu-bus.h"
#include <gtk/gtk.h>
#include <gdk/gdkwayland.h>

#define KEY "omarchy-automatic-menu"

typedef struct {
  MenuBus bus;
  GtkWidget *window, *bar;
  GdkWindow *surface;
  GtkWidget *items[64];
  guint mnemonics[64], pending;
  gboolean hidden, no_show_all;
} Menu;

static void presented(gpointer data, gboolean complete) {
  Menu *menu = data;
  if (!menu->bar || menu->hidden == complete)
    return;
  menu->hidden = complete;
  if (complete)
    menu->no_show_all = gtk_widget_get_no_show_all(menu->bar);
  gtk_widget_set_no_show_all(menu->bar, complete || menu->no_show_all);
  gtk_widget_set_visible(menu->bar, !complete);
}

static void open_menu(Menu *menu, int index, int x, int y, const GdkEvent *key) {
  GtkWidget *item = menu->items[index];
  if (!item || menu->pending || !gtk_widget_is_sensitive(item) || !gtk_widget_get_visible(item))
    return;
  GtkWidget *submenu = gtk_menu_item_get_submenu(GTK_MENU_ITEM(item));
  if (!GTK_IS_MENU(submenu))
    return;
  GdkRectangle rect = {x, y, 1, 1};
  if (key) {
    gtk_menu_popup_at_rect(GTK_MENU(submenu), menu->surface, &rect, GDK_GRAVITY_SOUTH_WEST, GDK_GRAVITY_NORTH_WEST, key);
    gtk_menu_shell_select_first(GTK_MENU_SHELL(submenu), TRUE);
    return;
  }
  // A compositor click arrives over D-Bus without a current GTK event.
  // Supply the seat and anchor to GTK, which owns the grab and popup.
  GdkSeat *seat = gdk_display_get_default_seat(gtk_widget_get_display(menu->window));
  if (!seat || !gdk_seat_get_pointer(seat))
    return;
  GdkEvent *event = gdk_event_new(GDK_BUTTON_PRESS);
  event->button.window = g_object_ref(menu->surface);
  event->button.button = 1;
  gdk_event_set_device(event, gdk_seat_get_pointer(seat));
  gtk_menu_popup_at_rect(GTK_MENU(submenu), menu->surface, &rect, GDK_GRAVITY_SOUTH_WEST, GDK_GRAVITY_NORTH_WEST, event);
  gdk_event_free(event);
}

static void popup(gpointer data, int index, int x, int y) {
  open_menu(data, index, x, y, NULL);
}

// GTK checks each menu item's ancestors before running an accelerator.
// While the row lives in the titlebar, its parent is the visible ancestor.
static gboolean can_activate(GtkWidget *bar, guint signal_id, Menu *menu) {
  if (!menu->hidden)
    return FALSE;
  g_signal_stop_emission_by_name(bar, "can-activate-accel");
  GtkWidget *parent = gtk_widget_get_parent(bar);
  return parent && gtk_widget_is_sensitive(bar) && gtk_widget_can_activate_accel(parent, signal_id);
}

static gboolean key_pressed(GtkWidget *window, GdkEventKey *event, Menu *menu) {
  if (!menu->hidden || (event->state & gtk_accelerator_get_default_mod_mask()) != GDK_MOD1_MASK)
    return FALSE;
  for (int i = 0; i < 64; ++i) {
    if (menu->mnemonics[i] && menu->mnemonics[i] == gdk_keyval_to_lower(event->keyval)) {
      open_menu(menu, i, 0, 0, (GdkEvent *)event);
      return TRUE;
    }
  }
  return FALSE;
}

static gboolean refresh(gpointer data) {
  Menu *menu = data;
  menu->pending = 0;
  menu_bus_publish(&menu->bus);
  return G_SOURCE_REMOVE;
}

static void changed(GtkWidget *item, GParamSpec *pspec, Menu *menu) {
  if (!menu->pending)
    menu->pending = g_idle_add(refresh, menu);
}

static void watch_item(GtkWidget *bar, GtkWidget *item, int position, Menu *menu) {
  g_signal_connect(item, "notify::label", G_CALLBACK(changed), menu);
  g_signal_connect(item, "notify::visible", G_CALLBACK(changed), menu);
  g_signal_connect(item, "notify::sensitive", G_CALLBACK(changed), menu);
  g_signal_connect(item, "notify::submenu", G_CALLBACK(changed), menu);
  changed(bar, NULL, menu);
}

static void removed(GtkWidget *bar, GtkWidget *item, Menu *menu) {
  // The item can be destroyed before the idle refresh runs.
  for (int i = 0; i < 64; ++i)
    if (menu->items[i] == item)
      menu->items[i] = NULL;
  g_signal_handlers_disconnect_by_data(item, menu);
  changed(bar, NULL, menu);
}

static void fill(gpointer data, GVariantBuilder *items, int first_id) {
  Menu *menu = data;
  memset(menu->items, 0, sizeof menu->items);
  memset(menu->mnemonics, 0, sizeof menu->mnemonics);
  g_autoptr(GList) children = gtk_container_get_children(GTK_CONTAINER(menu->bar));
  int i = 0;
  for (GList *p = children; p; p = p->next) {
    GtkWidget *item = p->data;
    if (!gtk_widget_get_visible(item) || GTK_IS_SEPARATOR_MENU_ITEM(item))
      continue;
    GtkWidget *label = gtk_bin_get_child(GTK_BIN(item));
    if (i >= 64 || !GTK_IS_LABEL(label) || !GTK_IS_MENU(gtk_menu_item_get_submenu(GTK_MENU_ITEM(item))) ||
        !*gtk_label_get_text(GTK_LABEL(label)) || strpbrk(gtk_label_get_text(GTK_LABEL(label)), "\r\n\t")) {
      g_variant_builder_clear(items);
      g_variant_builder_init(items, G_VARIANT_TYPE("a(isb)"));
      return;
    }
    menu->items[i] = item;
    menu->mnemonics[i] = gtk_label_get_mnemonic_keyval(GTK_LABEL(label));
    g_variant_builder_add(items, "(isb)", first_id + i, gtk_label_get_text(GTK_LABEL(label)), gtk_widget_is_sensitive(item));
    ++i;
  }
}

static void detach(GtkWidget *widget, Menu *menu) {
  g_signal_handlers_disconnect_by_data(menu->window, menu);
  g_signal_handlers_disconnect_by_data(menu->bar, menu);
  g_autoptr(GList) children = gtk_container_get_children(GTK_CONTAINER(menu->bar));
  for (GList *p = children; p; p = p->next)
    g_signal_handlers_disconnect_by_data(p->data, menu);
  if (menu->pending)
    g_source_remove(menu->pending);
  if (gtk_widget_in_destruction(menu->bar))
    menu->bar = NULL;
  menu_bus_stop(&menu->bus);
  if (!gdk_window_is_destroyed(menu->surface))
    gdk_wayland_window_unexport_handle(menu->surface);
  g_object_set_data(G_OBJECT(menu->window), KEY, NULL);
  g_object_unref(menu->surface);
  g_free(menu);
}

static void hierarchy_changed(GtkWidget *bar, GtkWidget *old_window, Menu *menu) {
  if (gtk_widget_get_toplevel(bar) != menu->window)
    detach(bar, menu);
}

static void exported(GdkWindow *surface, const char *handle, gpointer data) {
  GtkWidget *window = data;
  Menu *menu = g_object_get_data(G_OBJECT(window), KEY);
  if (menu && menu->surface == surface && !menu->bus.handle)
    menu_bus_start(&menu->bus, handle);
}

static gboolean attach(gpointer data) {
  GtkWidget *bar = data;
  GtkWidget *window = gtk_widget_get_toplevel(bar);
  if (!gtk_widget_get_mapped(bar) || !gtk_widget_get_mapped(window))
    return G_SOURCE_REMOVE;
  if (!GTK_IS_WINDOW(window) || gtk_window_get_window_type(GTK_WINDOW(window)) != GTK_WINDOW_TOPLEVEL ||
      g_object_get_data(G_OBJECT(window), KEY))
    return G_SOURCE_REMOVE;
  GdkWindow *surface = gtk_widget_get_window(window);
  if (!GDK_IS_WAYLAND_WINDOW(surface))
    return G_SOURCE_REMOVE;
  Menu *menu = g_new0(Menu, 1);
  menu->window = window;
  menu->bar = bar;
  menu->surface = g_object_ref(surface);
  menu->bus = (MenuBus){.data = menu, .fill = fill, .activate = popup, .presented = presented};
  g_object_set_data(G_OBJECT(window), KEY, menu);
  if (!gdk_wayland_window_export_handle(surface, exported, g_object_ref(window), g_object_unref)) {
    g_object_set_data(G_OBJECT(window), KEY, NULL);
    g_object_unref(window);
    g_object_unref(menu->surface);
    g_free(menu);
    return G_SOURCE_REMOVE;
  }
  g_signal_connect(window, "unmap", G_CALLBACK(detach), menu);
  g_signal_connect(window, "key-press-event", G_CALLBACK(key_pressed), menu);
  g_signal_connect(bar, "destroy", G_CALLBACK(detach), menu);
  g_signal_connect(bar, "hierarchy-changed", G_CALLBACK(hierarchy_changed), menu);
  g_signal_connect(bar, "insert", G_CALLBACK(watch_item), menu);
  g_signal_connect(bar, "can-activate-accel", G_CALLBACK(can_activate), menu);
  g_signal_connect(bar, "remove", G_CALLBACK(removed), menu);
  g_autoptr(GList) children = gtk_container_get_children(GTK_CONTAINER(bar));
  for (GList *p = children; p; p = p->next)
    watch_item(bar, p->data, 0, menu);
  return G_SOURCE_REMOVE;
}

// The child maps before GDK gives the parent its xdg_toplevel role. An
// xdg-foreign export before then would be a Wayland protocol error.
static gboolean mapped(GSignalInvocationHint *hint, guint count, const GValue *values, gpointer data) {
  GtkWidget *bar = g_value_get_object(values);
  if (GTK_IS_MENU_BAR(bar))
    g_idle_add_full(G_PRIORITY_DEFAULT_IDLE, attach, g_object_ref(bar), g_object_unref);
  return TRUE;
}

G_MODULE_EXPORT void gtk_module_init(int *argc, char ***argv) {
  if (g_getenv("OMARCHY_MENUS_DISABLE"))
    return;
  // GTK loads modules before the first widget class has registered its signals.
  gpointer widget_class = g_type_class_ref(GTK_TYPE_WIDGET);
  g_signal_add_emission_hook(g_signal_lookup("map", GTK_TYPE_WIDGET), 0, mapped, NULL, NULL);
  g_type_class_unref(widget_class);
}
