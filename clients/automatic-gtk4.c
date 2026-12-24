#include "omarchy-menu-gtk4.h"
#include <gdk/wayland/gdkwayland.h>
#include <gmodule.h>

static void sync_model(GtkWindow *window) {
  if (!gtk_widget_get_mapped(GTK_WIDGET(window)))
    return;
  GtkApplication *app = gtk_window_get_application(window);
  if (app)
    omarchy_window_set_menubar(window, gtk_application_get_menubar(app));
}

static void row_changed(GtkPopoverMenuBar *row, GParamSpec *spec, GtkWindow *window) {
  if (gtk_widget_get_root(GTK_WIDGET(row)) != GTK_ROOT(window)) {
    g_signal_handlers_disconnect_by_func(row, row_changed, window);
    omarchy_window_set_menubar(window, NULL);
    return;
  }
  omarchy_window_set_menubar(window, gtk_popover_menu_bar_get_menu_model(row));
}

static void mapped(GtkWindow *window) {
  if (!GDK_IS_WAYLAND_DISPLAY(gtk_widget_get_display(GTK_WIDGET(window))))
    return;
  if (g_object_get_data(G_OBJECT(window), "omarchy-watching-app")) {
    sync_model(window);
    return;
  }
  // Explicit integrations take priority over automatic discovery.
  if (g_object_get_data(G_OBJECT(window), "omarchy-titlebar-menu"))
    return;
  GtkApplication *app = gtk_window_get_application(window);
  if (app && GTK_IS_APPLICATION_WINDOW(window) && gtk_application_window_get_show_menubar(GTK_APPLICATION_WINDOW(window))) {
    g_signal_connect_object(app, "notify::menubar", G_CALLBACK(sync_model), window, G_CONNECT_SWAPPED);
    g_object_set_data(G_OBJECT(window), "omarchy-watching-app", GINT_TO_POINTER(1));
    sync_model(window);
    return;
  }

  // Also recognize a conventional embedded row at the top of a vertical
  // box. Leave contextual menus, header buttons and nested panes alone.
  GtkWidget *content = gtk_window_get_child(window);
  if (!GTK_IS_BOX(content) || gtk_orientable_get_orientation(GTK_ORIENTABLE(content)) != GTK_ORIENTATION_VERTICAL)
    return;
  GtkWidget *row = gtk_widget_get_first_child(content);
  if (GTK_IS_POPOVER_MENU_BAR(row) && gtk_widget_get_visible(row)) {
    g_signal_connect_object(row, "notify::menu-model", G_CALLBACK(row_changed), window, 0);
    g_signal_connect_object(row, "notify::root", G_CALLBACK(row_changed), window, 0);
    row_changed(GTK_POPOVER_MENU_BAR(row), NULL, window);
  }
}

static void windows_changed(GListModel *windows, guint position, guint removed, guint added, gpointer data) {
  for (guint i = 0; i < added; ++i) {
    g_autoptr(GtkWindow) window = g_list_model_get_item(windows, position + i);
    if (!GTK_IS_WINDOW(window) || g_object_get_data(G_OBJECT(window), "omarchy-watching-window"))
      continue;
    g_object_set_data(G_OBJECT(window), "omarchy-watching-window", GINT_TO_POINTER(1));
    g_signal_connect(window, "map", G_CALLBACK(mapped), NULL);
    if (gtk_widget_get_mapped(GTK_WIDGET(window)))
      mapped(window);
  }
}

static gboolean observe(gpointer data) {
  GListModel *windows = gtk_window_get_toplevels();
  g_signal_connect(windows, "items-changed", G_CALLBACK(windows_changed), NULL);
  windows_changed(windows, 0, 0, g_list_model_get_n_items(windows), NULL);
  return G_SOURCE_REMOVE;
}

// GTK 4 scans versioned GIO module directories. The observer doesn't
// register or replace an input method. Keep callbacks valid after the scan.
G_MODULE_EXPORT const char *g_module_check_init(GModule *module) {
  g_module_make_resident(module);
  return NULL;
}

G_MODULE_EXPORT void g_io_module_load(GIOModule *module) {
  static gboolean started;
  if (started || g_getenv("OMARCHY_MENUS_DISABLE"))
    return;
  started = TRUE;
  g_idle_add(observe, NULL);
}

G_MODULE_EXPORT void g_io_module_unload(GIOModule *module) {}
