#!/bin/bash
# Exercise the toolkit build and UWSM settings without touching a login.
set -euo pipefail
here=$(dirname "$(realpath "${BASH_SOURCE[0]}")")
export HOME
HOME=$(mktemp -d)
trap 'rm -rf "$HOME"' EXIT
root=$HOME/.local/share/omarchy-titlebars-app-menus
env_file=$HOME/.config/uwsm/env.d/60-titlebar-menus
mkdir -p "$root/source/app-menus" "$(dirname "$env_file")"
cp -R "$here/../clients" "$root/source/"
cp "$here/uwsm-env" "$root/source/app-menus/"
echo test >"$root/revision"
command=$here/titlebars-app-menus

echo unrelated >"$env_file"
if "$command" automatic on; then exit 1; fi
"$command" automatic off
[[ $(cat "$env_file") == unrelated ]]
unlink "$env_file"

"$command" automatic on
[[ -L $env_file ]]
before=$(stat -c '%i' "$root/modules/libomarchy-gtk3.so")
"$command" automatic on
[[ $before == "$(stat -c '%i' "$root/modules/libomarchy-gtk3.so")" ]]
export QT_QPA_GENERIC_PLUGINS=other GTK3_MODULES=existing QT_PLUGIN_PATH=/qt GTK_PATH=/gtk
# shellcheck disable=SC1090
. "$env_file"
[[ $QT_QPA_GENERIC_PLUGINS == other,omarchy-menus && $QT_PLUGIN_PATH == "$root/modules:/qt" ]]
[[ $GTK3_MODULES == "existing:$root/modules/libomarchy-gtk3.so" && $GTK_PATH == "$root/modules:/gtk" ]]
unset QT_QPA_GENERIC_PLUGINS GTK3_MODULES QT_PLUGIN_PATH GTK_PATH
# shellcheck disable=SC1090
. "$env_file"
gtk_abi=$(pkg-config --variable=gtk_binary_version gtk4)
[[ -f $GTK3_MODULES && -f $GTK_PATH/$gtk_abi/immodules/libomarchy-gtk4.so ]]
[[ -f $QT_PLUGIN_PATH/generic/libomarchy-qt6.so && $QT_QPA_GENERIC_PLUGINS == omarchy-menus ]]
"$command" off
unset QT_QPA_GENERIC_PLUGINS GTK3_MODULES QT_PLUGIN_PATH GTK_PATH
# shellcheck disable=SC1090
. "$env_file"
[[ ! -v QT_QPA_GENERIC_PLUGINS && ! -v GTK3_MODULES && ! -v QT_PLUGIN_PATH && ! -v GTK_PATH ]]
"$command" automatic off
[[ ! -L $env_file ]]
echo 'PASS: module build, cache, UWSM environment, conflict handling and opt-out'
