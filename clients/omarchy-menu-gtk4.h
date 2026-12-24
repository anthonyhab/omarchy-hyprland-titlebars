#pragma once
#include <gtk/gtk.h>

G_BEGIN_DECLS
// Pass a menubar whose top-level items link to submenus, or NULL to detach.
void omarchy_window_set_menubar(GtkWindow *window, GMenuModel *model);
G_END_DECLS
