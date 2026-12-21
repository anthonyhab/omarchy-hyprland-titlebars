#!/bin/bash

# Tests the redirect and the rebuilds in a throwaway home. Loads no plugin and
# touches no session, unit or notification, so it is safe on a desktop in use.
# It compiles the plugin a few times against the installed Hyprland.

set -euo pipefail

here=$(dirname "$(realpath "${BASH_SOURCE[0]}")")
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT

mkdir "$scratch/lua"
lua "$here/redirect_test.lua" "$scratch/lua"

export HOME=$scratch/home
export TITLEBARS_HYPRLAND=$scratch/Hyprland
export TITLEBARS_PACMAN_DB=$scratch/pacman
export TITLEBARS_NOTIFY=$scratch/notify
export TITLEBARS_COMPOSITOR=
export TITLEBARS_TRIAL_SECONDS=0
root=$HOME/.local/share/omarchy-titlebars-app-menus
packaged=$(pacman -Q omarchy-hyprland-titlebars | awk '{ sub(/-[^-]*$/, "", $2); print $2 }')

mkdir -p "$root/source" "$HOME/.config/hypr" "$TITLEBARS_PACMAN_DB"
cp "$here"/../*.{cpp,hpp,txt} "$root/source/"
echo test >"$root/revision"
echo "$packaged" >"$root/base"
echo 'pcall(dofile, os.getenv("HOME") .. "/.local/share/omarchy-titlebars-app-menus/redirect.lua")' >"$HOME/.config/hypr/hyprland.lua"
printf '#!/bin/bash\necho "$*" >>"%s/notified"\n' "$scratch" >"$TITLEBARS_NOTIFY"
chmod +x "$TITLEBARS_NOTIFY"
touch "$scratch/notified"
cp /usr/bin/Hyprland "$TITLEBARS_HYPRLAND"

id() {
  readelf -n "$TITLEBARS_HYPRLAND" | awk '/Build ID:/ { print $3 }'
}

pass() {
  echo "PASS: $1"
}

fail() {
  echo "FAIL: $1" >&2
  cat "$scratch/output" "$scratch/notified" >&2
  exit 1
}

ensure() {
  : >"$scratch/notified"
  "$here/titlebars-app-menus" ensure >"$scratch/output" 2>&1
}

ensure || fail "the first build"
first=$root/builds/$(id)/current
[[ -s $(sed -n 1p "$first") && ! -s $scratch/notified ]] || fail "no build for the installed Hyprland"
grep -q '/libsdbus-c++\.so' "$first" || fail "the build's libraries are not listed"
pass "builds for the installed Hyprland and passes its checks"

ensure || fail "the second run"
! grep -q Building "$scratch/output" || fail "built again with nothing changed"
pass "does nothing when nothing changed"

# The same Hyprland with another build id, as a package rebuild has, while
# pacman is still at work.
touch "$TITLEBARS_PACMAN_DB/db.lck"
python3 -I - "$TITLEBARS_HYPRLAND" "$(id)" <<'PYTHON'
import sys
path, build_id = sys.argv[1:]
data = open(path, 'rb').read()
old = bytes.fromhex(build_id)
assert data.count(old) == 1
open(path, 'wb').write(data.replace(old, bytes(20 * [7])))
PYTHON
ensure &
running=$!
sleep 3
[[ ! -e $root/builds/$(id) ]] || fail "built during a pacman transaction"
rm "$TITLEBARS_PACMAN_DB/db.lck"
wait "$running" || fail "the rebuild"
[[ -s $(sed -n 1p "$root/builds/$(id)/current") && ! -e $first ]] || fail "no new build, or the old one was left"
pass "rebuilds once pacman is done with a Hyprland update, and drops the old build"

echo "0.0.1" >"$root/base"
ensure || fail "a newer packaged version"
grep -q 'still based on 0.0.1' "$scratch/notified" || fail "no word of a newer packaged version"
ensure
[[ ! -s $scratch/notified ]] || fail "said it twice"
echo "$packaged" >"$root/base"
pass "says once that the packaged version moved on"

mv "$HOME/.config/hypr/hyprland.lua" "$scratch/config"
echo '-- omarchy-titlebars-app-menus/redirect.lua' >"$HOME/.config/hypr/hyprland.lua"
ensure
grep -q 'no longer loads them' "$scratch/notified" || fail "no word of a lost config line"
mv "$scratch/config" "$HOME/.config/hypr/hyprland.lua"
pass "says when the config lost its line"

printf '1\n/gone/titlebars.so\n' >"$root/trial"
ensure
[[ -e $root/trial ]] || fail "a session that died passed its trial"
grep -q 'did not last' "$scratch/notified" || fail "no word of a session that died"
rm "$root/trial"
pass "keeps a build that took its session down turned off"

# A program without Hyprland's symbols stands in for a Hyprland that changed
# under its headers.
current=$root/builds/$(id)/current
cp "$TITLEBARS_HYPRLAND" "$scratch/real"
cp /usr/bin/true "$TITLEBARS_HYPRLAND"
if ensure; then fail "accepted a build Hyprland can't resolve"; fi
grep -q 'does not have these symbols' "$root/build.log" || fail "the wrong failure"
grep -q 'did not build' "$scratch/notified" || fail "no word of the failure"
[[ ! -e $root/builds/$(id)/current ]] || fail "offered a build that failed its checks"
pass "refuses a build that uses symbols Hyprland lacks, and says so"

cp "$scratch/real" "$TITLEBARS_HYPRLAND"
echo changed >"$root/revision"
echo '#error broken' >>"$root/source/main.cpp"
[[ -e $current ]] || fail "the last good build went with another's failure"
if ensure; then fail "a broken source built"; fi
[[ ! -e $current ]] || fail "kept offering a build of the last source"
grep -q 'did not build' "$scratch/notified" || fail "no word of a broken build"
pass "falls back to the packaged titlebars when the source does not compile"

[[ -z $(find "$root" -maxdepth 1 -name 'work.*') ]] || fail "left its work behind"
