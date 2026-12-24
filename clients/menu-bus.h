#pragma once
#include <gio/gio.h>

typedef struct {
  char *handle;
  GDBusConnection *bus;
  guint watch, subscription;
  int first_id;
  gpointer data;
  void (*fill)(gpointer data, GVariantBuilder *items, int first_id);
  void (*activate)(gpointer data, int index, int x, int y);
  void (*presented)(gpointer data, gboolean complete);
} MenuBus;

void menu_bus_start(MenuBus *menu, const char *handle);
void menu_bus_publish(MenuBus *menu);
void menu_bus_stop(MenuBus *menu);
char *menu_plain_label(char *label, guint *mnemonic);
