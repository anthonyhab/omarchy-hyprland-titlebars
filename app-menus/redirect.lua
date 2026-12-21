-- Loads the app-menus build of the titlebars in place of the packaged one.
--
-- hyprland.lua runs this before Omarchy's defaults. Omarchy asks for the
-- packaged library by path, and that path belongs to pacman, so the request is
-- redirected rather than the file replaced. The packaged library stays what
-- loads whenever there is no build for the Hyprland that is running.

local PROC_SELF = TITLEBARS_TEST_PROC or "/proc/self"
local HERE = debug.getinfo(1, "S").source:match("^@(.*)/[^/]*$")
local STOCK = "omarchy%-hyprland%-titlebars/titlebars%.so$"
-- The header of an ELF build-id note: name size 4, id size 20, type 3, "GNU".
local BUILD_ID_NOTE = "\4\0\0\0\20\0\0\0\3\0\0\0GNU\0"

local function read(path, amount)
  local file = io.open(path, "rb")
  if not file then
    return nil
  end
  local text = file:read(amount or "a")
  file:close()
  return text
end

local function exists(path)
  local file = io.open(path, "rb")
  if file then
    file:close()
  end
  return file ~= nil
end

-- The Hyprland that is running, not the one on disk: after an update and
-- before the next login they differ.
local function running_build_id()
  local head = read(PROC_SELF .. "/exe", 65536) or ""
  local _, last = head:find(BUILD_ID_NOTE, 1, true)
  local id = last and head:sub(last + 1, last + 20) or ""
  if #id < 20 then
    return nil
  end
  return (id:gsub(".", function(byte)
    return ("%02x"):format(byte:byte())
  end))
end

-- A titlebars library this compositor already has, by the path it was loaded
-- from.
local function loaded()
  for line in (read(PROC_SELF .. "/maps") or ""):gmatch("[^\n]+") do
    local path = line:gsub(" %(deleted%)$", ""):match("(/.*/titlebars%.so)$")
    if path then
      return path
    end
  end
end

local function choose(stock)
  -- Asking for another path than the loaded one makes Hyprland swap plugins
  -- under open windows, so a config reload never changes what is loaded. A new
  -- build, or turning this off, waits for the next login.
  local current = loaded()
  if current then
    return current
  end

  if exists(HERE .. "/disabled") or exists(HERE .. "/trial") then
    return stock
  end

  local id = running_build_id()
  local build = id and read(HERE .. "/builds/" .. id .. "/current")
  if not build then
    return stock
  end

  -- The library, then every library it links to. With one missing Hyprland
  -- could load no titlebars at all.
  local library
  for path in build:gmatch("[^\n]+") do
    if not exists(path) then
      return stock
    end
    library = library or path
  end
  if not library then
    return stock
  end

  -- Left behind when the compositor dies with the build, so the next login
  -- gets the packaged one, and when Hyprland refuses the build, so the reload
  -- that follows does. `titlebars-app-menus ensure` removes it once the session
  -- has lasted. Checking a config loads no plugins.
  if not (read(PROC_SELF .. "/cmdline") or ""):find("--verify-config", 1, true) then
    local trial = io.open(HERE .. "/trial", "w")
    if not trial then
      return stock
    end
    trial:write((read(PROC_SELF .. "/stat") or ""):match("^%d+") or "", "\n", library, "\n")
    trial:close()
  end

  return library
end

-- Hyprland keeps this table over a config reload, so wrap its own function
-- once rather than the last wrapper again.
hl.plugin.load_as_asked = hl.plugin.load_as_asked or hl.plugin.load
hl.plugin.load = function(path)
  if type(path) == "string" and path:find(STOCK) then
    local ok, chosen = pcall(choose, path)
    path = ok and chosen or path
  end
  return hl.plugin.load_as_asked(path)
end
