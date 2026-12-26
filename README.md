# omarchy-hyprland-titlebars

A native Hyprland plugin that gives Omarchy's floating workspace mode its window titlebars. It draws titlebars on floating windows using the current Omarchy theme. Dragging one moves the window, and a maximized window dragged by its titlebar comes back to its floating size under the pointer.

Omarchy core has no build step, so the plugin ships as its own package, `omarchy-hyprland-titlebars`, which [omarchy-pkgs](https://github.com/omacom/omarchy-pkgs) builds from this repository's GitHub releases. Omarchy loads it from its Lua config only while a workspace floats, from a fixed path:

```lua
hl.plugin.load("/usr/lib/omarchy-hyprland-titlebars/titlebars.so")
```

That path is a contract with Omarchy core. The plugin still registers itself with Hyprland as `hyprbars` and keeps the `hl.plugin.hyprbars.add_button()` Lua interface and the `plugin.hyprbars.*` options, because Omarchy's config is written against those names.

## Origin and license

This is a fork of Hypr Development's [BSD-licensed hyprbars](https://github.com/hyprwm/hyprland-plugins/tree/main/hyprbars). The source was adapted from the Omarchy Windows 98 theme's `vendor/hyprbars` fork ([theme project](https://github.com/omacom/omarchy-98-theme)), which supplies Hyprland 0.56 Lua API support and safe coexistence with the earlier Windows XP fork. Omarchy supplies the layout, font, rounding and actions. For the standard `omarchy-titlebar` workspace tag, the plugin follows the active theme's `shell.toml` bar colors, font size and control highlights on config reload. It falls back to `colors.toml` and keeps custom Hyprland color overrides. Inactive windows use quieter labels and controls.

The original hyprbars license is in `LICENSE` (BSD-3-Clause). Omarchy's changes are under the MIT license in `LICENSE.MIT`. The package installs both under `/usr/share/licenses/omarchy-hyprland-titlebars/`.

## Added options

These are in addition to the upstream `plugin.hyprbars` titlebar settings.

| Option | Default | Behavior |
| --- | --- | --- |
| `enabled` | false | Upstream defaults to true. Off here, so a plugin left loaded after the config stops configuring it draws nothing. |
| `bar_app_icon` | false | Shows the app's icon in the titlebar, with the title or on its own when `bar_title_enabled` is false. Unclaimed `org.omarchy.*` windows fall back to the `omarchy` icon; windows without an icon stay blank. |
| `bar_color_inactive` | transparent | Inactive titlebar color; transparent falls back to `bar_color`. |
| `workspace_tag` | empty | When set, titlebars apply only to floating windows with this tag. Removing the tag or tiling the window immediately releases titlebar space. |

## Following a window's own decorations

The `hyprbars:no_bar` window rule hides the titlebar outright when true. Set to `"csd"`, it hides it only while the window draws its own decorations:

```lua
hl.window_rule({ match = { class = "google-chrome" }, ["hyprbars:no_bar"] = "csd" })
```

A window that asks the compositor for server-side decorations through xdg-decoration then gets a titlebar, and one that asks for client-side ones, or does not ask, gets none. A Chromium browser asks according to its "Use system title bar and borders" setting, so the titlebar follows that setting, live, and never doubles the browser's own frame.

## Titlebars without buttons

The `hyprbars:no_buttons` window rule keeps a window's titlebar, title and menus and leaves out its buttons, for a window that draws its own, such as a streamed Mac window with its traffic lights. Hyprland reports a rule effect it doesn't know as a config error, even under `pcall`, so `hl.plugin.hyprbars.rules()` lists the effects the loaded build registers:

```lua
if hl.plugin.hyprbars.rules then
  for _, rule in ipairs(hl.plugin.hyprbars.rules()) do
    if rule == "hyprbars:no_buttons" then
      hl.window_rule({ match = { class = "^gangway-.*$" }, ["hyprbars:no_buttons"] = true })
    end
  end
end
```

## App menus

A Wayland app can put File, Edit and its other menus beside the title. Hyprland draws the labels. The app opens its own popup, so actions, shortcuts, submenus and check marks stay in the toolkit. Existing apps can use automatic discovery. Apps can also integrate directly, one window at a time.

### Automatic menus for existing apps

After [installing this branch](app-menus/README.md), run `titlebars-app-menus automatic on` once and log in again. Supported Wayland apps pick up the modules at startup without source changes. Each window keeps its normal menu until the whole row fits in the titlebar. Narrow windows and windows without a titlebar fall back to the original row.

| Toolkit | What the desktop module recognizes |
| --- | --- |
| [Qt 6 Widgets](https://doc.qt.io/qt-6/qguiapplication.html#supported-command-line-options) | A `QMainWindow` with its standard `QMenuBar`. Native global bars and bars containing corner widgets are skipped. |
| Qt 6 Quick Controls | An `ApplicationWindow` with a standard `menuBar: MenuBar`. Menus open inside the app and keep their QML actions. |
| [GTK 3.24](https://docs.gtk.org/gtk3/running.html#gtk3_modules) | A `GtkMenuBar` with labeled submenu items. It reuses the actual `GtkMenu` popups. |
| [GTK 4.12+](https://docs.gtk.org/gtk4/running.html#gtk_path) | An enabled application menubar or a `GtkPopoverMenuBar` at the top of the window’s main vertical box. GTK 4 discovery depends on its versioned GIO module scan and may vary across builds. |

The modules load inside applications through their toolkit plugin paths. GTK 4 uses the scan of the `immodules` directory without registering an input method. Qt requires the same Qt build as the module. Apps that isolate their environment, bundle a different toolkit, use X11, draw custom menus or provide only a hamburger button may keep their own UI.

For apps without an exported bar, the optional shortcut service adds File, Edit, View and Go to Folio, and Edit and View to detected Electron windows. T3 Code also gets File → Settings.

Firefox and Omafire get File, Edit, View, History, Bookmarks, Tools and Help. Common commands use Firefox’s Linux shortcuts. The last item in each menu opens the corresponding Firefox Alt menu, so the browser handles live lists such as recent history and bookmarks. The shortcuts and menu access keys follow English Firefox 162 defaults.

The popup sends a predefined keyboard shortcut only while the same window still has focus. Apps can remap or ignore these shortcuts. The service leaves existing in-app controls alone and gives app-provided titlebar menus priority.

Use `OMARCHY_MENUS_DISABLE=1` in an app's launch environment to skip automatic discovery for that process. Run `titlebars-app-menus automatic off` to disable it for the next login. Direct integrations continue to work.

### Reuse a toolkit menu

The optional [client libraries](clients) build separately from the plugin. Add `clients` with CMake's `add_subdirectory` and link the target below. Set `OMARCHY_GTK4` or `OMARCHY_QT6` to `OFF` to skip the other toolkit. Neither toolkit is loaded into Hyprland.

**GTK 4.12+** · Link `omarchy-menu-gtk4`. Pass the [application menubar](https://docs.gtk.org/gtk4/method.Application.set_menubar.html) or a window-specific `GMenuModel` containing labeled submenu links. An underscore marks a mnemonic. Use two for a literal underscore.

```c
#include "omarchy-menu-gtk4.h"
omarchy_window_set_menubar(GTK_WINDOW(window), gtk_application_get_menubar(app));
```

Changes to the model are live. Call again if replacing the model, or pass `NULL` to detach. For the automatic local fallback, enable `show-menubar` on the `GtkApplicationWindow` and pass its application model. [GTK example](clients/gtk-notes.c)

**Qt 6 Widgets** · Link `omarchy-menu-qt6`. Attach once to the window's existing [QMenuBar](https://doc.qt.io/qt-6/qmenubar.html) after parenting it. Qt handles `&File`, `&&`, shortcuts and action changes.

```cpp
#include "omarchy-menu-qt6.h"
Omarchy::attachMenuBar(window.menuBar());
```

**Qt Quick** · With the same library, call `Omarchy::attachQuickMenuBar(window)` on a Qt Quick Controls application window. [QML example](tools/quick-notes.qml)

The adapter uses Qt's private Unix platform service for the Wayland window handle. Build with matching Qt GuiPrivate headers and rebuild with Qt updates. Tested with Qt 6.12.1. [Qt example](clients/qt-notes.cpp)

The adapters keep the local row available until the full menu fits in a left-aligned Omarchy titlebar. They restore it when the bar runs out of room or the plugin goes away. They leave the app's original visibility setting alone on other desktops.

### Declare a menu directly

Use the session bus name `org.omarchy.Titlebars`, object `/org/omarchy/Titlebars` and interface `org.omarchy.Titlebars.AppMenu1`. Export the mapped window with xdg-foreign v2 and keep the export alive. Use the raw handle without a `wayland:` prefix. The D-Bus caller and the Wayland window must belong to the same process.

| Member | Meaning |
| --- | --- |
| Method `SetMenu(s handle, a(isb) items)` | Replace the top row with ordered triples of ID, plain label and enabled state. Send an empty array to remove it. |
| Signal `Presented(s handle, b complete)` | Hide the local row only while complete is true. Assume false initially and whenever the service disappears. |
| Signal `Activate(s handle, i id, i x, i y)` | Open the matching popup at the bottom left of its label in logical pixels relative to the window content, or run the action directly. |

For example, `[(1, "File", true), (2, "Edit", false)]` shows File and a dimmed Edit. IDs must be unique and nonnegative. Keep IDs stable or allocate new ones when replacing actions so delayed activations cannot select a different item. The limit is 64 items. Labels must be nonempty and single-line, with no tabs. The bar clips them at a UTF-8 boundary within 128 bytes. Invalid updates preserve the previous menu.

Subscribe to both signals from the service before declaring. Only the registering connection gets signals for that window. Watch the bus name and publish again when a new owner appears. Dropping the export, destroying the toplevel or disconnecting releases the registration. [Direct D-Bus example and tests](tools/declarations.py)

The original `RegisterWindow` and `UnregisterWindow` methods still accept xdg-toplevel tags and `com.canonical.dbusmenu` objects. A direct declaration takes priority. [Tagged example](tools/fakemenu.py)

## Titles

A titlebar shows the name of the app the window belongs to, when a desktop entry claims the window's class through `StartupWMClass` or its file name, and the window's own title otherwise. A web app titles its window with its page or just its domain, so this is what keeps `web.whatsapp.com` reading WhatsApp. A web app's window is named after the address it opened at, and its entry names only the window the app starts at, so a window opened further into the app, such as `chrome-app.hey.com__messages_new-Default` from an email link, goes to the entry whose `StartupWMClass` is on the same host (`chrome-app.hey.com__-Default`) when none names it outright. Entries are read from `$XDG_DATA_HOME/applications` and then `$XDG_DATA_DIRS`, so a user's own entry wins, and an entry added while Hyprland runs is picked up within a couple of seconds.

## Icons

With `bar_app_icon` on, the icon is the `Icon` of the desktop entry that claims the window, looked up under hicolor in the same data directories: `scalable/apps` first, then the largest fixed size, then `/usr/share/pixmaps`.

An entry may name another icon for titlebars with `X-Omarchy-Titlebar-Icon`. A launcher icon is often drawn as a window of its own, such as a terminal with the app's logo in it, which reads as a window inside a window on a titlebar, so the entry can point at the logo alone:

```ini
Icon=omarchy-agent-claude
X-Omarchy-Titlebar-Icon=omarchy-agent-claude-logo
```

The value is an icon name or an absolute path, as `Icon` is. When it names nothing that is installed, the titlebar shows the entry's `Icon`, so an entry can name an icon only some icon sets draw.

## Resizing from the top

A titlebar sits over the window's top border, and Hyprland measures the band it resizes from out of the window's content, so that band lands under the titlebar, where a press drags the window instead. With `general:resize_on_border` on, the titlebar takes over the top edge itself: a press in the band from the titlebar's top 4 pixels out over the border and `general:extend_border_grab_area` resizes the window from its top, or from a top corner past either end. Hyprland doesn't point that band out either, so the titlebar shows the resize cursor over it.

## Drawn button icons

A button's `icon` is text, drawn in whichever font has the glyph, so a row of them never quite shares a box, a baseline or a stroke. A button may name a `shape` instead, which the plugin draws itself: `minimize`, `maximize`, `tile` or `close`.

```lua
hl.plugin.hyprbars.add_button({
  bg_color = "rgb(24283b)", fg_color = "rgb(c0caf5)", size = 20, icon = "□", shape = "maximize",
  action = [[hyprctl dispatch 'hl.dsp.window.fullscreen({ mode = "maximized", action = "toggle", window = "address:%WINDOW%" })']],
})
```

The shapes share one frame, half the button's size, and one stroke, a twentieth of it, laid out in whole physical pixels at every monitor scale. `tile` is the `maximize` square split into a master pane and a stack of two. `icon` stays required: it is what a shape this build doesn't know falls back to, and what an older build shows.

## Button hover

A button under the pointer is highlighted in its own icon color at low opacity, so the effect follows any theme without a setting of its own.

## Window targeting with `%WINDOW%`

Button `action` commands and `on_double_click` may contain `%WINDOW%`. Every occurrence is replaced synchronously with the clicked titlebar's window address, such as `0x1234abcd`, before the command is spawned. Use it to keep asynchronous actions targeted at the clicked window when focus changes before the command runs:

```lua
hl.plugin.hyprbars.add_button({
  bg_color = "rgb(f7768e)", fg_color = "rgb(1a1b26)", size = 18, icon = "×",
  action = [[hyprctl dispatch 'hl.dsp.window.close({ window = "address:%WINDOW%" })']],
})
```

The replacement contains only `0x` and hexadecimal digits; no window title or other application-controlled text enters the command.

## Hyprland ABI

A Hyprland plugin is only compatible with the exact Hyprland build whose headers it was compiled against, and Hyprland refuses to load a mismatched build. The package in omarchy-pkgs is rebuilt whenever `hyprland` changes, and the same automated bump moves its `hyprland=` dependency to the version it was rebuilt against, so the package always demands the Hyprland it loads into.

Plugin-owned C++ symbols have an `OmarchyFloating` prefix and the library is built with `-fno-gnu-unique`, so it can be unloaded and reloaded cleanly alongside other hyprbars forks such as the Windows XP theme's. Do not use whole-library hidden visibility: Hyprland shares inline state through its headers.

## Layout

The plugin source sits at the top level and builds with CMake. `app-menus/` keeps a build of this branch in use across package updates; see [its README](app-menus/README.md). `tools/verify.py` is a nested-compositor verifier, with `pointer.c` and the wlr virtual pointer protocol it uses to drive real pointer input; it is not part of the build.

## Building

With `tomlplusplus`, `sdbus-c++` and the headers from the `hyprland` package installed:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

To release, make a GitHub release tagged `vX.Y.Z` with notes on what changed. omarchy-pkgs watches this repository's releases and turns each new one into a package update within the hour, built from the tag's source tarball.

## Verifying

```bash
python3 tools/verify.py build/titlebars.so
```

The verifier needs a running Hyprland session with exactly one Hyprland instance, plus `foot`, `grim`, `wayland-scanner`, `wayland-protocols`, `pkg-config`, and a C compiler. It starts a disposable nested Hyprland with its own runtime directory and never loads the candidate library into the parent compositor. It checks repeated load/reload/unload, interleaved with the Windows XP fork when `/usr/lib/omarchy-windows-xp/hyprbars.so` is installed, and that a loaded plugin the config no longer configures reserves no titlebar space. It then exercises real pointer titlebar dragging to the screen edges without snapping or losing the titlebar off the top, double-click maximize, and restoring a maximized window by dragging its titlebar. A two-window regression check deliberately delays button and double-click commands and changes focus before they run, to verify that actions keep the clicked window as their target. A final check confirms that `workspace_tag`-scoped titlebars release their space immediately when a window is tiled or untagged.

The menu checks use a private session bus. The first run covers tagged dbusmenu clients. The second uses PyGObject, `gdbus`, `wtype` and both example apps to exercise direct registration, native popups, Alt+F, local menu fallback and plugin reloads. The third exercises the same interactions in GTK 3, GTK 4 and Qt 6 apps built without the adapters.

```bash
python3 tools/menus.py build/titlebars.so
cmake -S clients -B build/clients -DOMARCHY_MENU_EXAMPLES=ON -DOMARCHY_AUTO_MENUS=ON
cmake --build build/clients
python3 tools/menus.py build/titlebars.so --clients build/clients
python3 tools/menus.py build/titlebars.so --clients build/clients --automatic
# With qml6, electron45 and folio installed, add --desktop to test those apps and theme changes.
```

Both open the nested compositor as a window on the session that runs them. Run them in a guest to keep them off a desktop in use.

Screenshots and logs go to `/tmp/omarchy-hyprland-titlebars-verification` by default; pass `--artifacts DIR` to change it.
