#pragma once

#include <cstdint>
#include <optional>

namespace OmarchyTitlebarTheme {
// Snapshot taken at config reload. No theme file access on the render path.
struct Style {
  uint32_t stockBar, background, stockText, foreground;
  int textSize;
  float hover, selected;
};

void reload(bool omarchy);
const std::optional<Style> &current();
} // namespace OmarchyTitlebarTheme
