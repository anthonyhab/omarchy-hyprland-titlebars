"""Shortcut menus for Wayland windows without an exported menubar."""

import ctypes
import json
import re
import subprocess
import tomllib
from pathlib import Path

import gi

# Layer Shell must initialize its Wayland support before GTK.
ctypes.CDLL("libgtk4-layer-shell.so.0", mode=ctypes.RTLD_GLOBAL)
gi.require_version("Gtk4LayerShell", "1.0")
gi.require_version("Gtk", "4.0")
gi.require_version("Gdk", "4.0")
from gi.repository import Gdk, Gio, GLib, Gtk
from gi.repository import Gtk4LayerShell as Layer

NAME = "org.omarchy.Titlebars.Shortcuts"
PATH = "/org/omarchy/Titlebars"
INTERFACE = Gio.DBusNodeInfo.new_for_xml(f"""
<node><interface name="{NAME}">
  <method name="GetMenu">
    <arg type="i" direction="in"/><arg type="s" direction="in"/>
    <arg type="as" direction="out"/>
  </method>
  <method name="Popup">
    <arg type="s" direction="in"/><arg type="i" direction="in"/>
    <arg type="i" direction="in"/><arg type="i" direction="in"/>
    <arg type="ai" direction="in"/><arg type="i" direction="in"/>
  </method>
</interface></node>
""").interfaces[0]

EDIT = [("Cut", "Ctrl+X"), ("Copy", "Ctrl+C"), ("Paste", "Ctrl+V"), None, ("Select All", "Ctrl+A")]
EDIT_WITH_UNDO = [("Undo", "Ctrl+Z"), ("Redo", "Ctrl+Shift+Z"), None, *EDIT]
FOLIO = {
    "File": [("New Folder", "Ctrl+Shift+N"), ("New Window", "Ctrl+N"), None,
             ("Open", "Return"), ("Rename", "F2"), ("Preview", "Space")],
    "Edit": EDIT,
    "View": [("Columns", "Ctrl+1"), ("List", "Ctrl+2"), ("Grid", "Ctrl+3"), None,
             ("Split Window", "Ctrl+Alt+N")],
    "Go": [("Back", "Alt+Left"), ("Forward", "Alt+Right"), ("Up", "BackSpace"), None,
           ("Enter Location…", "Ctrl+L"), ("Search", "slash")],
}
ELECTRON = {
    "Edit": EDIT_WITH_UNDO,
    "View": [("Reload", "Ctrl+R"), ("Force Reload", "Ctrl+Shift+R"), None,
             ("Actual Size", "Ctrl+0"), ("Zoom In", "Ctrl+equal"), ("Zoom Out", "Ctrl+minus")],
}
T3 = {
    "File": [("Settings…", "Ctrl+comma")],
    "Edit": [*EDIT_WITH_UNDO[:-2], ("Paste as Text", "Ctrl+Shift+V"), None, ("Select All", "Ctrl+A")],
    "View": [*ELECTRON["View"], None, ("Toggle Developer Tools", "Ctrl+Shift+I")],
}


def firefox_menu(label, key):
    # Omafire can focus the heading without opening it. Down opens it
    # and Home returns to the first item if Firefox opened it already.
    return label, f"Alt+{key}", "Down", "Home"


# Firefox draws its menubar in XUL. Leave dynamic contents (including
# history and bookmarks) in the browser and reach them via its Alt menus.
FIREFOX = {
    "File": [("New Tab", "Ctrl+T"), ("New Window", "Ctrl+N"), ("New Private Window", "Ctrl+Shift+P"),
             None, ("Open File…", "Ctrl+O"), ("Save Page As…", "Ctrl+S"), ("Print…", "Ctrl+P"),
             None, ("Close Tab", "Ctrl+W"), ("Close Window", "Ctrl+Shift+W"),
             None, firefox_menu("More File Actions…", "F")],
    "Edit": [*EDIT_WITH_UNDO, None, ("Find in Page…", "Ctrl+F"), ("Find Next", "Ctrl+G"),
             ("Find Previous", "Ctrl+Shift+G"), None, firefox_menu("More Edit Actions…", "E")],
    "View": [("Reload", "Ctrl+R"), ("Reload Without Cache", "Ctrl+Shift+R"),
             None, ("Zoom In", "Ctrl+equal"), ("Zoom Out", "Ctrl+minus"), ("Actual Size", "Ctrl+0"),
             None, ("Reader View", "Ctrl+Alt+R"), ("Full Screen", "F11"), firefox_menu("More View Options…", "V")],
    "History": [("Back", "Alt+Left"), ("Forward", "Alt+Right"), None,
                ("Reopen Closed Tab", "Ctrl+Shift+T"), ("Reopen Closed Window", "Ctrl+Shift+N"), None,
                ("History Sidebar", "Ctrl+H"), ("Show All History", "Ctrl+Shift+H"),
                firefox_menu("Recent History…", "S")],
    "Bookmarks": [("Bookmark Current Tab…", "Ctrl+D"), ("Bookmark All Tabs…", "Ctrl+Shift+D"),
                  None, ("Bookmarks Sidebar", "Ctrl+B"), ("Bookmarks Toolbar", "Ctrl+Shift+B"),
                  ("Manage Bookmarks", "Ctrl+Shift+O"), firefox_menu("Browse Bookmarks…", "B")],
    "Tools": [("Downloads", "Ctrl+Shift+Y"), ("Extensions and Themes", "Ctrl+Shift+F"),
              None, ("Take a Screenshot", "Ctrl+Shift+S"), ("Page Info", "Ctrl+I"), ("Page Source", "Ctrl+U"),
              None, ("Web Developer Tools", "Ctrl+Shift+I"), ("Task Manager", "Shift+Escape"),
              firefox_menu("More Tools…", "T")],
    "Help": [firefox_menu("Firefox Help Menu…", "H")],
}
FIREFOX_IDS = {"firefox", "firefox-default", "firefox-nightly", "firefox-esr", "firefox-aurora",
               "firefox-developer-edition", "org.mozilla.firefox"}
KEYS = {"equal": "=", "minus": "−", "comma": ",", "slash": "/", "Left": "←", "Right": "→",
        "BackSpace": "⌫", "Return": "↵"}


def profile(pid, app_id):
    try:
        proc = Path("/proc") / str(pid)
        exe = proc.joinpath("exe").readlink()
        if app_id == "folio" and exe.name == "folio":
            menu = FOLIO
        elif app_id.lower() in FIREFOX_IDS and exe.name in {"firefox", "firefox-bin", "firefox-esr"}:
            menu = FIREFOX
        elif (exe.name == "electron" or (exe.parent / "LICENSE.electron.txt").is_file()
              or (exe.parent / "resources/app.asar").is_file()):
            menu = T3 if app_id == "com.t3tools.T3Code" else ELECTRON
        else:
            return {}
        if any(v.startswith(b"OMARCHY_MENUS_DISABLE=") for v in (proc / "environ").read_bytes().split(b"\0")):
            return {}
        return menu
    except OSError:
        return {}


def ctl(*args):
    return subprocess.check_output(["hyprctl", *args], text=True, timeout=2)


def shortcut(address, pid, chords):
    # Target the original window explicitly. Recheck focus in the same
    # compositor dispatch so a focus change cannot redirect a shortcut.
    if not re.fullmatch(r"0x[0-9a-f]+", address):
        return
    keys = []
    for chord in chords:
        mods, _, key = chord.rpartition("+")
        keys.append(f'send("{mods.replace("+", " ").upper()}", "{key}")')
    ctl("eval", f"""
      local w = hl.get_active_window()
      if w and w.address == "{address}" and w.pid == {pid} then
        local function send(mods, key)
          for _, state in ipairs({{"down", "up"}}) do
            hl.dispatch(hl.dsp.send_key_state({{mods=mods, key=key,
                                              state=state, window="address:{address}"}}))
          end
        end
        {" ".join(keys)}
      end
    """)


def theme(radius):
    root = Path.home() / ".local/state/omarchy/current/theme"

    def read(name):
        try:
            with (root / name).open("rb") as stream:
                return tomllib.load(stream)
        except (OSError, ValueError):
            return {}

    colors = read("colors.toml")
    shell = read("shell.toml")

    def token(section, key):
        table = shell.get(section)
        return table.get(key) if isinstance(table, dict) else None

    def color(value, default):
        if isinstance(value, str) and value.startswith("hyprland."):
            value = token("hyprland", value.split(".", 1)[1])
        return value if isinstance(value, str) and re.fullmatch(r"#[0-9a-fA-F]{6}", value) else default

    def number(section, key, default, low=0, high=1):
        value = token(section, key)
        return value if isinstance(value, (int, float)) and low <= value <= high else default

    background = color(token("popups", "background"), color(colors.get("background"), "#000000"))
    foreground = color(token("popups", "text"), color(colors.get("foreground"), "#ffffff"))
    border = color(token("popups", "border"), color(colors.get("accent"), foreground))
    border_width = number("popups", "border-width", number("controls", "normal-border-width", 1, 0, 6), 0, 6)
    opacity = number("popups", "background-alpha", 1)
    border_opacity = number("popups", "border-alpha", 1)
    hover = color(token("controls", "hover-cursor-color"), foreground)
    fill = number("controls", "hover-cursor-fill-alpha", .08)
    base = number("font", "base-size", 12, 8, 20)
    size = number("font", "body", base, 8, 20)
    scale = number("spacing", "scale", 1, .5, 2)
    if token("spacing", "scale-with-font") is not False:
        scale *= base / 12
    row = number("spacing", "popup-row-height", round(28 * scale), 20, 64)
    padding = number("spacing", "control-padding-x", round(10 * scale), 0, 32)
    inset = number("spacing", "sm", round(4 * scale), 0, 24)
    return f"""
      window {{ background: transparent; box-shadow: none; }}
      .menu {{ background: alpha({background}, {opacity}); color: {foreground}; padding: {inset}px;
               border: {border_width}px solid alpha({border}, {border_opacity}); border-radius: {radius}px;
               min-width: {round(140 * scale)}px; font-family: monospace; font-size: {size}px; }}
      .menu button {{ background: transparent; border: none; box-shadow: none;
                      color: {foreground}; padding: 0 {padding}px; min-height: {row}px;
                      outline: none; border-radius: {radius}px; font: inherit; }}
      .menu button:hover, .menu button:focus-visible, .active-title {{ background: alpha({hover}, {fill}); }}
      .group-gap {{ min-height: {inset * 2}px; }}
      .hint {{ opacity: .65; }}
    """


class Popup:
    def __init__(self, address, pid, groups, index, monitor, edges, y, height, gap):
        options = ctl("-j", "--batch", "getoption decoration:rounding ; getoption animations:enabled")
        style = {o["option"]: o for o in (json.loads(chunk) for chunk in re.split(r"\n\s*\n", options.strip()))}
        css.load_from_string(theme(style.get("decoration:rounding", {}).get("int", 0)))
        self.animate = style.get("animations:enabled", {}).get("bool", True)
        self.groups = groups
        self.edges = edges
        self.y = y
        self.height = height
        self.gap = max(1, gap)
        self.area = monitor.get_geometry()
        self.address = address
        self.pid = pid
        self.window = win = Gtk.Window()
        Layer.init_for_window(win)
        Layer.set_namespace(win, "omarchy-titlebar-menu")
        Layer.set_layer(win, Layer.Layer.OVERLAY)
        Layer.set_monitor(win, monitor)
        Layer.set_exclusive_zone(win, -1)
        Layer.set_keyboard_mode(win, Layer.KeyboardMode.EXCLUSIVE)
        for edge in (Layer.Edge.TOP, Layer.Edge.BOTTOM, Layer.Edge.LEFT, Layer.Edge.RIGHT):
            Layer.set_anchor(win, edge, True)
        self.overlay = overlay = Gtk.Fixed()
        win.set_child(overlay)
        outside = Gtk.GestureClick(button=0)
        outside.connect("pressed", lambda gesture, n, px, py: self.dismiss()
                        if self.overlay and self.overlay.pick(px, py, Gtk.PickFlags.DEFAULT) == self.overlay else None)
        overlay.add_controller(outside)
        keys = Gtk.EventControllerKey()
        keys.set_propagation_phase(Gtk.PropagationPhase.CAPTURE)
        keys.connect("key-pressed", self.key)
        win.add_controller(keys)
        motion = Gtk.EventControllerMotion()
        self.pointer = None
        motion.connect("motion", self.motion)
        motion.connect("enter", self.motion)
        overlay.add_controller(motion)
        self.mark = Gtk.Box(css_classes=["active-title"], can_target=False)
        overlay.put(self.mark, 0, 0)
        self.menu = None
        self.show_group(index)
        win.present()
        # Acquire keyboard focus on map, then allow clicks on other displays.
        GLib.timeout_add(100, self.release_exclusive)

    def release_exclusive(self):
        if self.window:
            Layer.set_keyboard_mode(self.window, Layer.KeyboardMode.ON_DEMAND)
            self.window.connect("notify::is-active", self.focus_changed)
        return False

    def focus_changed(self, win, prop):
        if not win.is_active():
            self.dismiss()

    def motion(self, controller, x, y):
        # A layout change after keyboard navigation can synthesize motion.
        if self.pointer == (x, y):
            return
        self.pointer = (x, y)
        if self.y - self.height <= y < self.y:
            for i, (left, right) in enumerate(zip(self.edges, self.edges[1:])):
                if left <= x < right and i != self.index:
                    self.show_group(i)
                    break

    def show_group(self, index):
        first = self.menu is None
        if self.menu:
            self.overlay.remove(self.menu)
        self.index = index
        left = self.edges[index]
        self.mark.set_size_request(self.edges[index + 1] - left, max(1, self.height - 10))
        self.overlay.move(self.mark, left, self.y - self.height + 5)
        self.menu = menu = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, css_classes=["menu"])
        self.buttons = []
        for row in self.groups[index]:
            if not row:
                menu.append(Gtk.Box(css_classes=["group-gap"]))
                continue
            label, *chords = row
            box = Gtk.Box(spacing=30)
            box.append(Gtk.Label(label=label, xalign=0, hexpand=True))
            hint = "+".join(KEYS.get(k, k) for k in chords[0].split("+"))
            box.append(Gtk.Label(label=hint, css_classes=["hint"]))
            button = Gtk.Button(child=box, css_classes=["flat"])
            button.set_cursor_from_name("pointer")
            button.connect("clicked", self.choose, chords)
            self.buttons.append(button)
            menu.append(button)
        self.overlay.put(menu, 0, 0)
        width = menu.measure(Gtk.Orientation.HORIZONTAL, -1).natural
        height = menu.measure(Gtk.Orientation.VERTICAL, width).natural
        # Keep the card clear of the titlebar and screen edge. Flip it
        # above the window when there is no room below the label.
        gap = self.gap
        x = max(gap, min(left, self.area.width - width - gap))
        y = self.y + gap
        if y + height + gap > self.area.height:
            y = max(gap, self.y - self.height - height - gap)
        self.overlay.move(menu, x, y)
        if first and self.animate:
            menu.set_opacity(0)
            menu.add_tick_callback(self.fade_in, GLib.get_monotonic_time())

    @staticmethod
    def fade_in(menu, clock, start):
        progress = max(0, min(1, (clock.get_frame_time() - start) / 180000))
        menu.set_opacity(1 - (1 - progress) ** 4)
        return progress < 1

    def key(self, controller, key, code, mods):
        if key == Gdk.KEY_Escape:
            self.dismiss()
        elif key in (Gdk.KEY_Left, Gdk.KEY_Right):
            self.show_group((self.index + (1 if key == Gdk.KEY_Right else -1)) % len(self.groups))
            self.buttons[0].grab_focus()
        elif key in (Gdk.KEY_Up, Gdk.KEY_Down):
            focus = self.window.get_focus()
            index = self.buttons.index(focus) if focus in self.buttons else (0 if key == Gdk.KEY_Up else -1)
            self.buttons[(index + (1 if key == Gdk.KEY_Down else -1)) % len(self.buttons)].grab_focus()
        else:
            return False
        return True

    def dismiss(self):
        if self.window:
            win, self.window = self.window, None
            win.destroy()
            # Break references back through the GTK signal handlers.
            self.menu = self.overlay = self.mark = None
            self.buttons.clear()

    def choose(self, button, chords):
        self.dismiss()
        # Let Wayland restore keyboard focus after the layer goes away.
        Gdk.Display.get_default().sync()
        shortcut(self.address, self.pid, chords)


class Service:
    def __init__(self):
        self.popup = None
        self.owner = None
        bus = Gio.bus_get_sync(Gio.BusType.SESSION)
        bus.register_object(PATH, INTERFACE, self.call)
        Gio.bus_watch_name_on_connection(bus, "org.omarchy.Titlebars", Gio.BusNameWatcherFlags.NONE,
                                         self.appeared, self.vanished)
        Gio.bus_own_name_on_connection(bus, NAME, Gio.BusNameOwnerFlags.DO_NOT_QUEUE, None, lambda *_: loop.quit())

    def appeared(self, bus, name, owner):
        self.owner = owner

    def vanished(self, *_):
        self.owner = None
        if self.popup:
            self.popup.dismiss()
            self.popup = None

    def call(self, bus, sender, path, interface, method, args, reply):
        if not self.owner or sender != self.owner:
            reply.return_dbus_error("org.freedesktop.DBus.Error.AccessDenied", "Expected the titlebar service")
            return
        if method == "GetMenu":
            reply.return_value(GLib.Variant("(as)", (list(profile(*args.unpack())),)))
            return
        reply.return_value(None)
        address, pid, index, gap, edges, height = args.unpack()
        win = json.loads(ctl("-j", "activewindow"))
        if win.get("address") != address or win.get("pid") != pid:
            return
        groups = list(profile(pid, win["class"]).values())
        groups = groups[:max(0, len(edges) - 1)]
        if not 0 <= index < len(groups):
            return
        monitors = json.loads(ctl("-j", "monitors"))
        for output in monitors:
            if output["id"] != win["monitor"]:
                continue
            for monitor in Gdk.Display.get_default().get_monitors():
                if monitor.get_connector() == output["name"]:
                    if self.popup:
                        self.popup.dismiss()
                    positions = [win["at"][0] + edge - output["x"] for edge in edges]
                    self.popup = Popup(address, pid, groups, index, monitor, positions,
                                       win["at"][1] - output["y"], height, gap)
                    return


if __name__ == "__main__":
    Gtk.init()
    css = Gtk.CssProvider()
    Gtk.StyleContext.add_provider_for_display(Gdk.Display.get_default(), css, Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION)
    loop = GLib.MainLoop()
    service = Service()
    loop.run()
