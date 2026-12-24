#include "omarchy-menu-gtk4.h"
#include <gdk/wayland/gdkwayland.h>

#define NAME "org.omarchy.Titlebars"
#define PATH "/org/omarchy/Titlebars"
#define IFACE "org.omarchy.Titlebars.AppMenu1"
#define KEY "omarchy-titlebar-menu"

typedef struct {
  GtkWindow *window;
  GMenuModel *model;
  GtkWidget *popup;
  GDBusConnection *bus;
  char *handle;
  guint watch, subscription;
  gboolean presented, restore_row;
  GtkEventController *keys;
  guint mnemonics[64];
  int first_id;
} Menu;

// A single underscore marks a mnemonic, a doubled one is literal.
static char *item_label(GMenuModel *model, int index, guint *mnemonic) {
  g_autoptr(GMenuModel) link = g_menu_model_get_item_link(model, index, G_MENU_LINK_SUBMENU);
  char *label = NULL;
  if (!link || !g_menu_model_get_item_attribute(model, index, G_MENU_ATTRIBUTE_LABEL, "s", &label))
    return NULL;
  char *out = label;
  for (char *p = label; *p; ++p) {
    if (*p == '_' && p[1] != '_') {
      if (p[1])
        *mnemonic = gdk_keyval_to_lower(gdk_unicode_to_keyval(g_utf8_get_char(p + 1)));
      continue;
    }
    if (*p == '_')
      ++p;
    *out++ = *p;
  }
  *out = 0;
  return label;
}

// The submenu models stay live in GTK. Only the top row crosses the bus.
static void publish(Menu *menu, gboolean clear) {
  if (!menu->handle || !menu->bus)
    return;
  GVariantBuilder items;
  g_variant_builder_init(&items, G_VARIANT_TYPE("a(isb)"));
  // A queued activation from an earlier model must never open its replacement.
  menu->first_id = menu->first_id > G_MAXINT - 128 ? 0 : menu->first_id + 64;
  int count = clear ? 0 : g_menu_model_get_n_items(menu->model);
  if (count > 64)
    count = 0;
  memset(menu->mnemonics, 0, sizeof menu->mnemonics);
  for (int i = 0; i < count; ++i) {
    g_autofree char *label = item_label(menu->model, i, &menu->mnemonics[i]);
    if (!label || !*label || strpbrk(label, "\r\n\t")) {
      // Keep the entire local row when this isn't a conventional menubar.
      g_variant_builder_clear(&items);
      g_variant_builder_init(&items, G_VARIANT_TYPE("a(isb)"));
      break;
    }
    g_variant_builder_add(&items, "(isb)", menu->first_id + i, label, TRUE);
  }
  g_dbus_connection_call(menu->bus, NAME, PATH, IFACE, "SetMenu",
                         g_variant_new("(sa(isb))", menu->handle, &items), NULL,
                         G_DBUS_CALL_FLAGS_NO_AUTO_START, 2000, NULL, NULL, NULL);
}

static void popup(Menu *menu, int index, int x, int y) {
  g_autoptr(GMenuModel) model = g_menu_model_get_item_link(menu->model, index, G_MENU_LINK_SUBMENU);
  if (!model)
    return;
  if (!menu->popup) {
    menu->popup = gtk_popover_menu_new_from_model(model);
    gtk_widget_set_parent(menu->popup, GTK_WIDGET(menu->window));
    gtk_widget_set_halign(menu->popup, GTK_ALIGN_START);
    gtk_popover_set_has_arrow(GTK_POPOVER(menu->popup), FALSE);
    gtk_popover_set_position(GTK_POPOVER(menu->popup), GTK_POS_BOTTOM);
  } else {
    gtk_popover_menu_set_menu_model(GTK_POPOVER_MENU(menu->popup), model);
  }
  GdkRectangle anchor = {x, y, 1, 1};
  gtk_popover_set_pointing_to(GTK_POPOVER(menu->popup), &anchor);
  gtk_popover_popup(GTK_POPOVER(menu->popup));
}

static gboolean key_pressed(GtkEventControllerKey *controller, guint key, guint code, GdkModifierType mods, Menu *menu) {
  if (!menu->presented || (mods & gtk_accelerator_get_default_mod_mask()) != GDK_ALT_MASK)
    return FALSE;
  for (int i = 0; i < 64; ++i) {
    if (menu->mnemonics[i] && menu->mnemonics[i] == gdk_keyval_to_lower(key)) {
      popup(menu, i, 0, 0);
      return TRUE;
    }
  }
  return FALSE;
}

static void presented(Menu *menu, gboolean complete) {
  if (menu->presented == complete)
    return;
  menu->presented = complete;
  if (!GTK_IS_APPLICATION_WINDOW(menu->window))
    return;
  GtkApplicationWindow *window = GTK_APPLICATION_WINDOW(menu->window);
  if (complete) {
    GtkApplication *app = gtk_window_get_application(menu->window);
    menu->restore_row = app && gtk_application_get_menubar(app) == menu->model &&
                        gtk_application_window_get_show_menubar(window);
    if (menu->restore_row)
      gtk_application_window_set_show_menubar(window, FALSE);
  } else if (menu->restore_row) {
    gtk_application_window_set_show_menubar(window, TRUE);
  }
}

static void receive(GDBusConnection *bus, const char *sender, const char *path, const char *interface,
                    const char *signal, GVariant *args, gpointer data) {
  Menu *menu = data;
  if (!menu->handle)
    return;
  const char *handle;
  if (g_str_equal(signal, "Activate") && g_variant_is_of_type(args, G_VARIANT_TYPE("(siii)"))) {
    int id, x, y;
    g_variant_get(args, "(&siii)", &handle, &id, &x, &y);
    if (g_str_equal(handle, menu->handle) && id >= menu->first_id && id - menu->first_id < g_menu_model_get_n_items(menu->model))
      popup(menu, id - menu->first_id, x, y);
  } else if (g_str_equal(signal, "Presented") && g_variant_is_of_type(args, G_VARIANT_TYPE("(sb)"))) {
    gboolean complete;
    g_variant_get(args, "(&sb)", &handle, &complete);
    if (g_str_equal(handle, menu->handle))
      presented(menu, complete);
  }
}

static void appeared(GDBusConnection *bus, const char *name, const char *owner, gpointer data) {
  Menu *menu = data;
  g_set_object(&menu->bus, bus);
  menu->subscription = g_dbus_connection_signal_subscribe(bus, owner, IFACE, NULL, PATH, menu->handle,
                                                           G_DBUS_SIGNAL_FLAGS_NONE, receive, menu, NULL);
  publish(menu, FALSE);
}

static void vanished(GDBusConnection *bus, const char *name, gpointer data) {
  Menu *menu = data;
  if (menu->subscription) {
    g_dbus_connection_signal_unsubscribe(menu->bus, menu->subscription);
    menu->subscription = 0;
  }
  g_clear_object(&menu->bus);
  presented(menu, FALSE);
}

// An export can finish after the window was hidden or the adapter replaced.
typedef struct { GWeakRef window; } Export;
static void free_export(gpointer data) {
  Export *request = data;
  g_weak_ref_clear(&request->window);
  g_free(request);
}

static void exported(GdkToplevel *surface, const char *handle, gpointer data) {
  Export *request = data;
  g_autoptr(GtkWindow) window = g_weak_ref_get(&request->window);
  Menu *menu = window ? g_object_get_data(G_OBJECT(window), KEY) : NULL;
  if (!menu || menu->handle || !gtk_widget_get_mapped(GTK_WIDGET(window)) ||
      gtk_native_get_surface(GTK_NATIVE(window)) != GDK_SURFACE(surface)) {
    gdk_wayland_toplevel_drop_exported_handle(surface, handle);
    return;
  }
  menu->handle = g_strdup(handle);
  menu->watch = g_bus_watch_name(G_BUS_TYPE_SESSION, NAME, G_BUS_NAME_WATCHER_FLAGS_NONE, appeared, vanished, menu, NULL);
}

static void mapped(GtkWindow *window, Menu *menu) {
  GdkSurface *surface = gtk_native_get_surface(GTK_NATIVE(window));
  if (!GDK_IS_WAYLAND_TOPLEVEL(surface) || menu->handle)
    return;
  Export *request = g_new0(Export, 1);
  g_weak_ref_init(&request->window, window);
  if (!gdk_wayland_toplevel_export_handle(GDK_TOPLEVEL(surface), exported, request, free_export))
    free_export(request);
}

static void unmapped(GtkWindow *window, Menu *menu) {
  if (menu->popup)
    g_clear_pointer(&menu->popup, gtk_widget_unparent);
  if (!menu->handle)
    return;
  publish(menu, TRUE);
  g_bus_unwatch_name(menu->watch);
  vanished(NULL, NAME, menu);
  GdkSurface *surface = gtk_native_get_surface(GTK_NATIVE(window));
  if (GDK_IS_WAYLAND_TOPLEVEL(surface))
    gdk_wayland_toplevel_drop_exported_handle(GDK_TOPLEVEL(surface), menu->handle);
  g_clear_pointer(&menu->handle, g_free);
}

static void changed(GMenuModel *model, int position, int removed, int added, Menu *menu) {
  publish(menu, FALSE);
}

static void free_menu(gpointer data) {
  Menu *menu = data;
  g_signal_handlers_disconnect_by_data(menu->model, menu);
  g_object_unref(menu->model);
  g_free(menu);
}

void omarchy_window_set_menubar(GtkWindow *window, GMenuModel *model) {
  Menu *menu = g_object_get_data(G_OBJECT(window), KEY);
  if (menu && menu->model == model)
    return;
  if (menu) {
    g_signal_handlers_disconnect_by_data(window, menu);
    gtk_widget_remove_controller(GTK_WIDGET(window), menu->keys);
    unmapped(window, menu);
    g_object_set_data(G_OBJECT(window), KEY, NULL);
  }
  if (!model)
    return;
  menu = g_new0(Menu, 1);
  menu->window = window;
  menu->keys = gtk_event_controller_key_new();
  g_signal_connect(menu->keys, "key-pressed", G_CALLBACK(key_pressed), menu);
  gtk_widget_add_controller(GTK_WIDGET(window), menu->keys);
  menu->model = g_object_ref(model);
  g_object_set_data_full(G_OBJECT(window), KEY, menu, free_menu);
  g_signal_connect(model, "items-changed", G_CALLBACK(changed), menu);
  g_signal_connect(window, "map", G_CALLBACK(mapped), menu);
  g_signal_connect(window, "unmap", G_CALLBACK(unmapped), menu);
  if (gtk_widget_get_mapped(GTK_WIDGET(window)))
    mapped(window, menu);
}
