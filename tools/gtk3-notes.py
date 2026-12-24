"""A plain GTK 3 menubar with no titlebar API calls, for tools/menus.py."""
import gi

gi.require_version('Gtk', '3.0')
from gi.repository import Gtk

window = Gtk.Window(title='Notes')
window.set_default_size(700, 400)
window.connect('destroy', Gtk.main_quit)
box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
window.add(box)
bar = Gtk.MenuBar()
box.pack_start(bar, False, False, 0)
file = Gtk.MenuItem.new_with_mnemonic('_File')
bar.append(file)
menu = Gtk.Menu()
file.set_submenu(menu)
accels = Gtk.AccelGroup()
window.add_accel_group(accels)
for label, shortcut, action in [('_New Note', '<Control>n', lambda *_: print('new note', flush=True)),
                                ('_Close', '<Control>w', lambda *_: window.destroy())]:
  item = Gtk.MenuItem.new_with_mnemonic(label)
  item.connect('activate', action)
  item.add_accelerator('activate', accels, *Gtk.accelerator_parse(shortcut), Gtk.AccelFlags.VISIBLE)
  menu.append(item)
box.pack_start(Gtk.TextView(), True, True, 0)
window.show_all()
Gtk.main()
