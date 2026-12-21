-- Runs redirect.lua on a fake /proc/self and a fake hl:
--   lua redirect_test.lua DIR    (DIR is empty and ends up holding the fakes)

local DIR = arg[1]
local SOURCE = arg[0]:match("^(.*)/[^/]*$") or "."
local STOCK = "/usr/lib/omarchy-hyprland-titlebars/titlebars.so"
local ID = ("ab"):rep(20)
local BUILD = DIR .. "/builds/" .. ID .. "/f00/titlebars.so"

local function write(path, text)
  local file = assert(io.open(path, "wb"))
  file:write(text)
  file:close()
end

local function read(path)
  local file = io.open(path, "rb")
  if not file then
    return nil
  end
  local text = file:read("a")
  file:close()
  return text
end

assert(os.execute(("mkdir -p '%s/proc' '%s'"):format(DIR, BUILD:match("^(.*)/"))))
write(DIR .. "/redirect.lua", read(SOURCE .. "/redirect.lua"))
TITLEBARS_TEST_PROC = DIR .. "/proc"

-- What Hyprland would be asked to load, over `loads` config reloads in one
-- process.
local function asked_for(fake)
  local note = "\4\0\0\0\20\0\0\0\3\0\0\0GNU\0" .. ("\xab"):rep(20)
  write(DIR .. "/proc/exe", "\127ELF" .. ("\0"):rep(900) .. (fake.exe or note) .. ("x"):rep(900))
  write(DIR .. "/proc/maps", "7f00-7f01 r-xp 00000000 00:1f 1    /usr/lib/libc.so.6\n" .. (fake.maps or ""))
  write(DIR .. "/proc/cmdline", fake.cmdline or "Hyprland\0")
  write(DIR .. "/proc/stat", "4242 (Hyprland) S 1\n")
  for name in pairs({ trial = 1, disabled = 1 }) do
    os.remove(DIR .. "/" .. name)
    if fake[name] then
      write(DIR .. "/" .. name, "1\n")
    end
  end
  write(BUILD, "")
  write(DIR .. "/builds/" .. ID .. "/current", BUILD .. "\n" .. (fake.needs or "") )

  local asked = {}
  hl = { plugin = { load = function(path) asked[#asked + 1] = path end } }
  for _ = 1, fake.loads or 1 do
    dofile(DIR .. "/redirect.lua")
    hl.plugin.load(fake.path or STOCK)
  end
  return asked[#asked], #asked
end

local function check(what, got, want)
  assert(got == want, ("FAIL: %s: got %s, want %s"):format(what, got, want))
  print("PASS: " .. what)
end

local function mapped(path)
  return "7f02-7f03 r-xp 00000000 00:1f 2                   " .. path .. "\n"
end

check("the build for this Hyprland loads", asked_for({}), BUILD)
check("and is on trial until the session has lasted", read(DIR .. "/trial"), "4242\n" .. BUILD .. "\n")
check("a build whose last session died does not load", asked_for({ trial = true }), STOCK)
check("nor one that is turned off", asked_for({ disabled = true }), STOCK)
check("nor one for another Hyprland", asked_for({ exe = "\4\0\0\0\20\0\0\0\3\0\0\0GNU\0" .. ("\xcd"):rep(20) }), STOCK)
check("nor one when the build id can't be read", asked_for({ exe = "" }), STOCK)
check("nor one that links to a library that is gone", asked_for({ needs = "/nowhere/libgone.so.1\n" }), STOCK)
check("a reload keeps the packaged library that is loaded", asked_for({ maps = mapped(STOCK) }), STOCK)
check("even after pacman replaced it", asked_for({ maps = mapped(STOCK .. " (deleted)") }), STOCK)
check("a reload keeps the build that is loaded", asked_for({ maps = mapped(BUILD), disabled = true }), BUILD)
check("an older build that is loaded stays too", asked_for({ maps = mapped("/a b/old/titlebars.so (deleted)") }), "/a b/old/titlebars.so")
check("other plugins are left alone", asked_for({ path = "/usr/lib/other/plugin.so" }), "/usr/lib/other/plugin.so")
asked_for({ cmdline = "Hyprland\0--verify-config\0" })
check("checking a config starts no trial", read(DIR .. "/trial"), nil)
local _, calls = asked_for({ maps = mapped(BUILD), loads = 5 })
check("reloads don't stack wrappers", calls, 5)
