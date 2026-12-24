#include "menu-bus.h"
#include <gdk/gdk.h>

#define NAME "org.omarchy.Titlebars"
#define PATH "/org/omarchy/Titlebars"
#define IFACE "org.omarchy.Titlebars.AppMenu1"

// A single underscore marks a mnemonic, a doubled one is literal.
char *menu_plain_label(char *label, guint *mnemonic) {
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

static void publish(MenuBus *menu, gboolean clear) {
  if (!menu->bus)
    return;
  GVariantBuilder items;
  g_variant_builder_init(&items, G_VARIANT_TYPE("a(isb)"));
  // A queued activation from an earlier model must never open its replacement.
  menu->first_id = menu->first_id > G_MAXINT - 128 ? 0 : menu->first_id + 64;
  if (!clear)
    menu->fill(menu->data, &items, menu->first_id);
  g_dbus_connection_call(menu->bus, NAME, PATH, IFACE, "SetMenu",
                         g_variant_new("(sa(isb))", menu->handle, &items), NULL,
                         G_DBUS_CALL_FLAGS_NO_AUTO_START, 2000, NULL, NULL, NULL);
}

void menu_bus_publish(MenuBus *menu) { publish(menu, FALSE); }

static void receive(GDBusConnection *bus, const char *sender, const char *path, const char *interface,
                    const char *signal, GVariant *args, gpointer data) {
  MenuBus *menu = data;
  const char *handle;
  if (g_str_equal(signal, "Activate") && g_variant_is_of_type(args, G_VARIANT_TYPE("(siii)"))) {
    int id, x, y;
    g_variant_get(args, "(&siii)", &handle, &id, &x, &y);
    if (g_strcmp0(handle, menu->handle) == 0 && id >= menu->first_id && id - menu->first_id < 64)
      menu->activate(menu->data, id - menu->first_id, x, y);
  } else if (g_str_equal(signal, "Presented") && g_variant_is_of_type(args, G_VARIANT_TYPE("(sb)"))) {
    gboolean complete;
    g_variant_get(args, "(&sb)", &handle, &complete);
    if (g_strcmp0(handle, menu->handle) == 0)
      menu->presented(menu->data, complete);
  }
}

static void appeared(GDBusConnection *bus, const char *name, const char *owner, gpointer data) {
  MenuBus *menu = data;
  g_set_object(&menu->bus, bus);
  menu->subscription = g_dbus_connection_signal_subscribe(bus, owner, IFACE, NULL, PATH, menu->handle,
                                                           G_DBUS_SIGNAL_FLAGS_NONE, receive, menu, NULL);
  menu_bus_publish(menu);
}

static void vanished(GDBusConnection *bus, const char *name, gpointer data) {
  MenuBus *menu = data;
  if (menu->subscription) {
    g_dbus_connection_signal_unsubscribe(menu->bus, menu->subscription);
    menu->subscription = 0;
  }
  g_clear_object(&menu->bus);
  menu->presented(menu->data, FALSE);
}

void menu_bus_start(MenuBus *menu, const char *handle) {
  menu->handle = g_strdup(handle);
  menu->watch = g_bus_watch_name(G_BUS_TYPE_SESSION, NAME, G_BUS_NAME_WATCHER_FLAGS_NONE, appeared, vanished, menu, NULL);
}

void menu_bus_stop(MenuBus *menu) {
  if (!menu->handle)
    return;
  publish(menu, TRUE);
  g_bus_unwatch_name(menu->watch);
  g_clear_pointer(&menu->handle, g_free);
  vanished(NULL, NAME, menu);
}
