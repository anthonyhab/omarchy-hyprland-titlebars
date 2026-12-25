#include "theme.hpp"

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <fcntl.h>
#include <string>
#include <sys/stat.h>
#include <toml++/toml.hpp>
#include <unistd.h>

namespace OmarchyTitlebarTheme {
namespace {
std::optional<Style> style;

toml::table load(const std::string &path) {
  // Never block the compositor on a named pipe or parse a large file.
  constexpr size_t limit = 128 * 1024;
  std::string input(limit, '\0');
  const int fd = open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
  if (fd < 0)
    return {};
  struct stat st{};
  const auto n = fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_size <= limit ? read(fd, input.data(), limit) : -1;
  close(fd);
  if (n <= 0 || n != st.st_size)
    return {};
  input.resize(n);
  try {
    return toml::parse(input);
  } catch (const toml::parse_error &) {
    return {};
  }
}

uint32_t color(const toml::node_view<toml::node> &node, uint32_t fallback = 0) {
  const auto value = node.value<std::string_view>();
  if (!value || value->size() != 7 || value->front() != '#')
    return fallback;
  uint32_t rgb;
  auto end = value->data() + 7;
  auto result = std::from_chars(value->data() + 1, end, rgb, 16);
  return result.ec == std::errc{} && result.ptr == end ? rgb | 0xff000000u : fallback;
}
} // namespace

const std::optional<Style> &current() { return style; }

void reload(bool omarchy) {
  style.reset();
  auto home = std::getenv("HOME");
  if (!omarchy || !home)
    return;
  const auto root = std::string(home) + "/.local/state/omarchy/current/theme/";
  auto palette = load(root + "colors.toml");
  auto shell = load(root + "shell.toml");
  const auto bg = color(palette["background"]);
  const auto fg = color(palette["foreground"]);
  if (!bg || !fg)
    return;
  // Replace only the raised surface chosen by Omarchy's workspace-modes.lua.
  // User overrides and app-specific rules still take priority.
  auto stock = color(palette["lighter_background"]);
  if (!stock || stock == bg)
    stock = color(palette["selection"], bg);
  auto font = shell["font"];
  auto controls = shell["controls"];
  style = Style{stock, color(shell["bar"]["background"], bg), fg, color(shell["bar"]["text"], fg),
                std::clamp(font["body"].value_or(font["base-size"].value_or(12)), 8, 20),
                std::clamp(controls["hover-cursor-fill-alpha"].value_or(0.08f), 0.f, 1.f),
                std::clamp(controls["selected-fill-alpha"].value_or(0.18f), 0.f, 1.f)};
}
} // namespace OmarchyTitlebarTheme
