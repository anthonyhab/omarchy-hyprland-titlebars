"""Exercise SetMenu directly inside the private session started by menus.py."""
import subprocess
import sys

import gi

gi.require_version('Gtk', '4.0')
gi.require_version('GdkWayland', '4.0')
from gi.repository import GdkWayland, Gio, GLib, Gtk

NAME = 'org.omarchy.Titlebars'
PATH = '/org/omarchy/Titlebars'
INTERFACE = NAME + '.AppMenu1'

bus = Gio.bus_get_sync(Gio.BusType.SESSION)
events = []
bus.signal_subscribe(NAME, INTERFACE, None, PATH, None, Gio.DBusSignalFlags.NONE,
                     lambda bus, sender, path, interface, signal, args: events.append((signal, *args.unpack())))


def wait_for(predicate):
  # Dispatch both Wayland and D-Bus while awaiting an observable change.
  expired = []
  timer = GLib.timeout_add(3000, lambda: expired.append(True))
  while not predicate():
    assert not expired, events
    GLib.MainContext.default().iteration(True)
  GLib.source_remove(timer)


def set_menu(items, error=None):
  try:
    bus.call_sync(NAME, PATH, INTERFACE, 'SetMenu', GLib.Variant('(sa(isb))', (handle, items)), None,
                  Gio.DBusCallFlags.NONE, 2000)
  except GLib.Error as exc:
    assert error and Gio.DBusError.get_remote_error(exc) == 'org.freedesktop.DBus.Error.' + error, exc
  else:
    assert not error, f'expected {error}'


window = Gtk.Window(title='Notes')
window.present()
surface = window.get_surface()
handles = []
assert GdkWayland.WaylandToplevel.export_handle(surface, lambda surface, handle, *_: handles.append(handle), None)
wait_for(lambda: handles)
handle = handles[0]
set_menu([(3, 'File', True), (7, 'Edit', False)])
wait_for(lambda: ('Presented', handle, True) in events)

# A process that knows the handle still cannot replace the owning app's menu.
result = subprocess.run(['gdbus', 'call', '--session', '--dest', NAME, '--object-path', PATH,
                         '--method', INTERFACE + '.SetMenu', handle, '[]'], text=True, capture_output=True, timeout=4)
assert result.returncode and 'AccessDenied' in result.stderr, result
for invalid in [[(0, 'First', True), (0, 'Duplicate', True)], [(-1, 'Negative', True)], [(1, '', True)],
                [(1, 'two\nlines', True)], [(i, 'item', True) for i in range(65)]]:
  set_menu(invalid, 'InvalidArgs')

# The last valid declaration survives a rejected update.
def click(x):
  subprocess.run([sys.argv[1], '1280', '800'], input=f'move {x} 185\nwait 60\ndown\nwait 40\nup\n',
                 text=True, check=True, timeout=4)


click(391)  # disabled Edit
click(354)  # File
wait_for(lambda: any(e[0] == 'Activate' for e in events))
assert [e[1:3] for e in events if e[0] == 'Activate'] == [(handle, 3)], events
assert events[-1][-2] > 0 and events[-1][-1] == 0
set_menu([(8, '界' * 64, True), (9, 'W' * 128, True)])
wait_for(lambda: events[-1] == ('Presented', handle, False))
set_menu([(8, 'A_B', True)])
wait_for(lambda: events[-1] == ('Presented', handle, True))
click(354)
wait_for(lambda: events[-1][:3] == ('Activate', handle, 8))
set_menu([])
wait_for(lambda: events[-1] == ('Presented', handle, False))
window.destroy()
print('PASS: declarations, owner checks, invalid updates, enabled states, replacement and removal', flush=True)
