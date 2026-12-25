# Titlebars with app menus, next to the packaged ones

Omarchy's package owns `/usr/lib/omarchy-hyprland-titlebars/titlebars.so`, and every update puts its own build back there. So this branch's build is never copied over it. It lives in the home directory, one build for each Hyprland, and a line at the top of `hyprland.lua` hands Hyprland that build when Omarchy asks for the packaged one. The packaged titlebars stay installed and load whenever no build matches.

## Commands

From a checkout of this branch, as your own user:

```bash
app-menus/titlebars-app-menus install     # also updates to the checkout's commit
titlebars-app-menus status                # what is loaded, and what the next login loads
```

`install` builds, adds the line to `~/.config/hypr/hyprland.lua` and enables the build, package watcher and shortcut menu user units. It never changes the titlebars of a running session: they load at the next login.

To go back:

```bash
titlebars-app-menus off                   # packaged titlebars from the next login on
titlebars-app-menus uninstall             # after that login: removes everything
```

If a build ever keeps a session from starting, the next login gets the packaged titlebars by itself. From a text console, `~/.local/bin/titlebars-app-menus off` does the same.

It needs `cmake`, a C++ compiler, `tomlplusplus` and `sdbus-cpp`.

## Automatic menus

Run `titlebars-app-menus automatic on` after installation to enable [menu discovery in existing apps](../README.md#automatic-menus-for-existing-apps). This builds the GTK 3, GTK 4 and Qt 6 modules under your home directory and links `~/.config/uwsm/env.d/60-titlebar-menus` to the session settings. You need the development files for `gtk3`, `gtk4`, and `qt6-base`, including Qt's private GUI headers. The existing update service rebuilds the modules when those packages or the source change.

The `titlebars-shortcuts.service` user service starts at graphical login when automatic menus are enabled. It uses `python-gobject` and `gtk4-layer-shell` for themed Folio and Electron shortcut menus. It checks the window process for Electron packaging and the opt-out flag and sends shortcuts through Hyprland. `titlebars-app-menus status` reports whether this service is running.

The setting takes effect at the next login. `titlebars-app-menus automatic off` removes that link for the next login and leaves direct app integrations available. `titlebars-app-menus off` also skips the modules while the titlebar plugin is disabled.

## What happens on an update

A user path unit runs `titlebars-app-menus ensure` after every pacman transaction, and a service runs it at login. It waits for pacman to finish, and builds when the Hyprland binary, the libraries that share its ABI or this source changed. A build is offered to Hyprland only after these checks:

- The installed headers are the ones from the installed `hyprland` package.
- Every library the build links to is there, in the version Hyprland links to.
- Every symbol it uses exists. Hyprland resolves symbols on first use, so a missing one would otherwise crash it later.
- It can be unloaded, and has a plugin's entry points.

A failure shows a critical notification and leaves the packaged titlebars to load. `build.log` in `~/.local/share/omarchy-titlebars-app-menus` has the details.

Hyprland's own check compares its commit and library versions. Omarchy also rebuilds Hyprland with different patches under the same commit, which that check passes. Builds here go by the build id of the Hyprland binary, and `redirect.lua` compares it with the running compositor's, so a session that outlives an update keeps what fits it.

A build is on trial for its first 30 seconds in each session. If the compositor dies or refuses the build in that time, the packaged titlebars load from then on, a notification says so, and `titlebars-app-menus on` tries the build again. Logging out within those 30 seconds looks the same.

Two things need a person, and each gets one notification:

- The packaged titlebars moved past the version this branch is based on. The build keeps working on the old base. Rebase the branch on the new tag and run `install` again.
- `hyprland.lua` lost its line, as `omarchy refresh` can do. `status` prints it. If that happens while the build is loaded, Hyprland swaps to the packaged titlebars at that moment.

## Other routes considered

| Route | Why not |
| --- | --- |
| Copy over the packaged file | Every update of the package undoes it without a word. |
| The same package, patched, with `IgnorePkg` or an epoch | Either a Hyprland update is blocked with it, or it stays behind and no longer fits. |
| A package of its own that conflicts with Omarchy's and pins `hyprland=` | It fails loudly, but by blocking the whole system update, and the packaged fallback is gone. |
| A pacman hook that rebuilds over the packaged file | It compiles as root inside the transaction, changes a file another package owns, and has nothing to fall back on. |
| Upstream the features | The best end. It needs the Omarchy maintainers, and this branch can carry the patches until then. |

## Testing

`app-menus/test.sh` tests the redirect and the rebuilds in a throwaway home. It loads no plugin, so it is safe in a desktop session. `tools/verify.py` and `tools/menus.py` test the plugin itself. Run those in a guest.
