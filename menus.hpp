#pragma once

// Window menus for the titlebar, read over D-Bus.
//
// Session bus name org.omarchy.Titlebars, object /org/omarchy/Titlebars,
// interface org.omarchy.Titlebars.AppMenu1. Applications own the popups.
//
//   SetMenu(s xdgForeignHandle, a(isb) items) replaces the top row.
//   Presented(s handle, b complete) tells the app when it can hide its row.
//   Activate(s handle, i id, i x, i y) requests a popup at the label's
//   bottom left, in logical pixels relative to the window content.
//
// Tagged clients can still use RegisterWindow(s tag, o menu) with a
// com.canonical.dbusmenu object and UnregisterWindow(s tag). They receive
// Event(id, "clicked", (ii) x y, timestamp) at the same coordinates.

#include <hyprland/src/desktop/DesktopTypes.hpp>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace OmarchyFloatingMenus {

struct SItem {
  int32_t id = 0;
  std::string label;
  bool enabled = true;
};

// A change identifies either an exported window or a legacy tag.
using Changed = std::function<void(const std::string &tag, const Desktop::View::CWindow *window)>;
void start(Changed changed);
void stop();

// A declaration on the window takes precedence over a tagged dbusmenu.
const std::vector<SItem> &items(const PHLWINDOW &window, const std::string &tag);

// Only suppress a toolkit's local row while every title is accessible.
void presented(const PHLWINDOW &window, bool complete);
bool declared(const PHLWINDOW &window);
bool shortcutMenu(const PHLWINDOW &window, const std::string &tag);

void click(const PHLWINDOW &window, const std::string &tag, int32_t id, int32_t x, int32_t y,
           const std::vector<int32_t> &edges, int32_t height);

// "_File" -> "File", "__" -> "_" (dbusmenu marks mnemonics with underscores).
std::string plainLabel(const std::string &label);

} // namespace OmarchyFloatingMenus
