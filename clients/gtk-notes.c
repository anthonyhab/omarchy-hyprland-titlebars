#include <gtk/gtk.h>
#ifndef STOCK_APP
#include "omarchy-menu-gtk4.h"
#endif

static void new_note(GSimpleAction *action, GVariant *parameter, gpointer data) {
  GtkTextView *editor = data;
  gtk_text_buffer_set_text(gtk_text_view_get_buffer(editor), "", -1);
  g_print("new note\n");
}

static void activate(GtkApplication *app, gpointer data) {
  GtkWidget *window = gtk_application_window_new(app);
  gtk_window_set_title(GTK_WINDOW(window), "Notes");
  gtk_window_set_default_size(GTK_WINDOW(window), 700, 400);
  GtkWidget *editor = gtk_text_view_new();
  gtk_text_view_set_left_margin(GTK_TEXT_VIEW(editor), 24);
  gtk_text_view_set_top_margin(GTK_TEXT_VIEW(editor), 20);
  gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(editor)), "Select File → New Note to clear this page.", -1);

  g_autoptr(GSimpleAction) action = g_simple_action_new("new", NULL);
  g_signal_connect(action, "activate", G_CALLBACK(new_note), editor);
  g_action_map_add_action(G_ACTION_MAP(window), G_ACTION(action));
  const char *keys[] = {"<Control>n", NULL};
  gtk_application_set_accels_for_action(app, "win.new", keys);
  const char *close_keys[] = {"<Control>w", NULL};
  gtk_application_set_accels_for_action(app, "window.close", close_keys);

  g_autoptr(GMenu) file = g_menu_new();
  g_menu_append(file, "_New Note", "win.new");
  g_menu_append(file, "_Close", "window.close");
  g_autoptr(GMenu) bar = g_menu_new();
  g_menu_append_submenu(bar, "_File", G_MENU_MODEL(file));
  if (g_getenv("NOTES_EMBEDDED_BAR")) {
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_box_append(GTK_BOX(box), gtk_popover_menu_bar_new_from_model(G_MENU_MODEL(bar)));
    gtk_widget_set_vexpand(editor, TRUE);
    gtk_box_append(GTK_BOX(box), editor);
    gtk_window_set_child(GTK_WINDOW(window), box);
  } else {
    gtk_window_set_child(GTK_WINDOW(window), editor);
    gtk_application_set_menubar(app, G_MENU_MODEL(bar));
    gtk_application_window_set_show_menubar(GTK_APPLICATION_WINDOW(window), TRUE);
  }
#ifndef STOCK_APP
  omarchy_window_set_menubar(GTK_WINDOW(window), G_MENU_MODEL(bar));
#endif
  gtk_window_present(GTK_WINDOW(window));
}

int main(int argc, char **argv) {
  g_autoptr(GtkApplication) app = gtk_application_new("org.example.GtkNotes", G_APPLICATION_DEFAULT_FLAGS);
  g_signal_connect(app, "activate", G_CALLBACK(activate), NULL);
  return g_application_run(G_APPLICATION(app), argc, argv);
}
