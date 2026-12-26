"""Verify titlebar menus in an isolated nested Hyprland on a private session bus.

  python3 tools/menus.py build/titlebars.so [--artifacts DIR] [--clients build/clients]

With --clients, check direct declarations and the GTK and Qt examples instead.
Add --automatic to run examples built without the adapters and discover their menus at startup.
Use --firefox PATH to exercise a Firefox binary with a disposable offline profile.
Use --gangway PATH to test the Gangway shell plugin checkout with a simulated viewer.

A fake app (fakemenu.py) serves a dbusmenu and registers it for a tagged
window (tagged.c). The check reads the titles off clicks along the bar: each
enabled top-level item must answer with its own Event at its own place, in
order, a disabled one and separators must take no clicks, a LayoutUpdated must
redraw the titles, an app that leaves must take its menu with it, and an app
must get its menu back after the plugin is unloaded and loaded again. With the
app's icon in place of the title, as Omarchy sets its bars, the menu must start
after the icon.

It re-runs itself under dbus-run-session, so the plugin never owns a name on
the user's bus, and never sends plugin commands outside the nested compositor.
"""

import argparse
import json
import os
import shutil
import signal
import subprocess
import sys
import tempfile
import time
from pathlib import Path

source = Path(__file__).resolve().parent
parser = argparse.ArgumentParser()
parser.add_argument('library', type=Path)
parser.add_argument('--automatic', action='store_true', help='load toolkit modules into unlinked examples')
parser.add_argument('--desktop', action='store_true', help='also exercise qml6, electron45 and Folio with --automatic')
parser.add_argument('--clients', type=Path, help='exercise GTK and Qt examples from this build directory')
parser.add_argument('--firefox', type=Path, help='test Firefox menus with this executable')
parser.add_argument('--omafire', action='store_true', help='use the installed Omafire theme in the disposable Firefox profile')
parser.add_argument('--gangway', type=Path, help='exercise the Gangway TitleMenus.qml in this directory')
parser.add_argument('--artifacts', type=Path, default=Path('/tmp/omarchy-hyprland-titlebars-menus'))
args = parser.parse_args()
args.library = args.library.resolve()
if args.omafire and not args.firefox:
  parser.error('--omafire requires --firefox')
if args.desktop and not args.automatic:
  parser.error('--desktop requires --automatic')
if args.automatic and not args.clients:
  parser.error('--automatic requires --clients')
if sum(bool(mode) for mode in [args.gangway, args.clients, args.firefox]) > 1:
  parser.error('run --firefox, --gangway and --clients separately')

if os.environ.get('OHT_PRIVATE_BUS') != '1':
  env = dict(os.environ, OHT_PRIVATE_BUS='1')
  sys.exit(subprocess.run(['dbus-run-session', '--', sys.executable, str(Path(__file__).resolve()), *sys.argv[1:]], env=env, check=False).returncode)

args.artifacts.mkdir(parents=True, exist_ok=True)
TAG = 'oht-menus-window'

with tempfile.TemporaryDirectory(prefix='oht-menus-') as scratch:
  scratch = Path(scratch)
  for xml, stem in [(source / 'wlr-virtual-pointer-unstable-v1.xml', 'pointer-protocol'),
                    (Path('/usr/share/wayland-protocols/stable/xdg-shell/xdg-shell.xml'), 'xdg-shell'),
                    (Path('/usr/share/wayland-protocols/staging/xdg-toplevel-tag/xdg-toplevel-tag-v1.xml'), 'xdg-toplevel-tag-v1')]:
    header = f'{stem}.h' if stem == 'pointer-protocol' else f'{stem}-client-protocol.h'
    subprocess.run(['wayland-scanner', 'client-header', str(xml), str(scratch / header)], check=True)
    subprocess.run(['wayland-scanner', 'private-code', str(xml), str(scratch / f'{stem}.c')], check=True)
  subprocess.run(['cc', str(source / 'pointer.c'), str(scratch / 'pointer-protocol.c'), '-I', str(scratch), '-lwayland-client', '-o', str(scratch / 'pointer')], check=True)
  subprocess.run(['cc', str(source / 'tagged.c'), str(scratch / 'xdg-shell.c'), str(scratch / 'xdg-toplevel-tag-v1.c'), '-I', str(scratch), '-lwayland-client',
                  '-o', str(scratch / 'tagged')], check=True)

  data = scratch / 'data'
  (data / 'applications').mkdir(parents=True)
  (scratch / 'icon.svg').write_text('<svg xmlns="http://www.w3.org/2000/svg" width="64" height="64"><rect width="64" height="64" fill="#ff00ff"/></svg>')
  (data / 'applications' / 'oht-menus.desktop').write_text(f'[Desktop Entry]\nType=Application\nName=Menus\nExec=true\nIcon={scratch / "icon.svg"}\n')
  config = scratch / 'hyprland.lua'
  config.write_text('''
hl.monitor({ output = "", mode = "1280x800@60", position = "0x0", scale = 1 })
hl.config({ general = { gaps_in = 8, gaps_out = 8, border_size = 2 }, animations = { enabled = false }, input = { follow_mouse = 0 }, misc = { disable_hyprland_logo = true, disable_splash_rendering = true } })
hl.window_rule({ name = "test-float", match = { class = ".*" }, float = true, size = { 700, 400 }, center = true })
if hl.plugin and hl.plugin.hyprbars then
  hl.config({ plugin = { hyprbars = {
    enabled = true, bar_height = 30, bar_color = "rgb(24283b)", col = { text = "rgb(c0caf5)" },
    bar_text_align = "left", bar_text_font = "Sans", bar_text_size = 12, bar_part_of_window = true, bar_padding = 10,
  } } })
  hl.plugin.hyprbars.add_button({ bg_color = "rgb(f7768e)", fg_color = "rgb(1a1b26)", size = 18, icon = "×", action = "true" })
end
''')
  parent_signature = os.environ.get("HYPRLAND_INSTANCE_SIGNATURE")
  parent_display = str(Path(os.environ['XDG_RUNTIME_DIR']) / os.environ['WAYLAND_DISPLAY'])
  env = dict(os.environ, XDG_RUNTIME_DIR=str(scratch), AQ_BACKEND='wayland', WAYLAND_DISPLAY=parent_display, HYPRLAND_NO_SD_NOTIFY='1', HYPRLAND_NO_SD_VARS='1',
             XDG_DATA_HOME=str(data))
  env.pop('HYPRLAND_INSTANCE_SIGNATURE', None)
  if args.desktop:
    env['HOME'] = str(scratch)
  log = (args.artifacts / 'compositor.log').open('w')
  compositor = subprocess.Popen(['Hyprland', '--config', str(config)], env=env, stdout=log, stderr=log)
  menu_log = scratch / 'menu.jsonl'
  menu_log.touch()
  children = []
  trace = []

  def ctl(*argv):
    if argv[0] == 'plugin':
      signature = env.get('HYPRLAND_INSTANCE_SIGNATURE')
      if not signature or signature == parent_signature or env['XDG_RUNTIME_DIR'] != str(scratch):
        raise RuntimeError('Refusing to send a plugin command outside the nested compositor')
    result = subprocess.run(['hyprctl', *argv], env=env, capture_output=True, text=True, timeout=5, check=True)
    if result.stdout.startswith('Err') or "Couldn't" in result.stdout:
      raise RuntimeError(result.stdout)
    return result.stdout

  def entries():
    return [json.loads(line) for line in menu_log.read_text().splitlines() if line.strip()]

  def wait_for(predicate, what, timeout=5):
    deadline = time.time() + timeout
    while time.time() < deadline:
      if predicate():
        return
      assert compositor.poll() is None, 'compositor exited'
      time.sleep(.05)
    raise AssertionError(f'timed out waiting for {what}; menu log: {entries()[-5:]}')

  def layouts():
    return sum(1 for e in entries() if e['call'] == 'GetLayout')

  def fake_menu():
    command = [sys.executable, str(source / 'fakemenu.py'), TAG, str(menu_log)]
    if args.gangway:
      command.append(str(start_panel()))
    p = subprocess.Popen(command, env=env)
    children.append(p)
    return p

  def capture(name):
    monitor = json.loads(ctl('monitors', '-j'))[0]['name']
    subprocess.run(['grim', '-o', monitor, str(args.artifacts / f'{name}.png')], env=env, check=True)

  def start_panel():
    panel = scratch / 'panel'
    panel.mkdir()
    shell = Path(os.environ.get('OMARCHY_PATH', '/usr/share/omarchy')) / 'shell'
    for directory in ['Ui', 'Commons', 'services', 'plugins']:
      (panel / directory).symlink_to(shell / directory)
    for file in ['TitleMenus.qml', 'GangwayModel.js']:
      shutil.copy(args.gangway / file, panel)
    (panel / 'shell.qml').write_text('''import QtQuick
import Quickshell
ShellRoot {
  TitleMenus {
    listening: true
    onShownChanged: console.log("menu shown", shown)
    onSelectedIndexChanged: console.log("selected row", selectedIndex)
  }
}
''')
    sock = scratch / 'gangway/titlebar-menus.sock'
    sock.parent.mkdir()
    panel_env = dict(env, HOME=str(scratch), XDG_CONFIG_HOME=str(scratch / 'config'), XDG_STATE_HOME=str(scratch / 'state'),
                     QT_QPA_PLATFORM='wayland', OMARCHY_MENUS_DISABLE='1', QT_QPA_GENERIC_PLUGINS='')
    with (args.artifacts / 'panel.log').open('w') as out:
      children.append(subprocess.Popen(['qs', '-p', str(panel)], env=panel_env, stdout=out, stderr=out))
    wait_for(sock.exists, 'the isolated Gangway shell menu')
    ctl('eval', 'hl.config({ plugin = { hyprbars = { bar_title_enabled = false, bar_app_icon = true } } })')
    return sock

  def gangway_checks(at):
    def pointer(x, y=-15, click=False, wait=180):
      actions = f'move {at[0] + x} {at[1] + y}\n'
      if click:
        actions += 'wait 35\ndown\nwait 40\nup\n'
      subprocess.run([str(scratch / 'pointer'), '1280', '800'], input=actions + f'wait {wait}\n',
                     text=True, env=env, check=True, timeout=5)

    def key(name):
      subprocess.run(['wtype', '-k', name, '-s', '150'], env=env, check=True, timeout=5)

    def events():
      return [e['id'] for e in entries() if e['call'] == 'Event']

    def replies():
      return [(e['id'], e['answer']) for e in entries() if e['call'] == 'reply']

    # A single click, then a sweep across three headings and back. The
    # popup must stay mapped and only the final connection gets the action.
    pointer(48, click=True)
    capture('gangway-open')
    for x in [83, 128, 83, 48]:
      pointer(x, wait=55)
    pointer(70, 23)
    pointer(70, 51)
    pointer(70, 3)  # Leave through the gap and return to the same point.
    pointer(70, 51)
    capture('gangway-back')
    pointer(70, 51, click=True)
    pointer(128)
    assert events() == [1, 2, 3, 2, 1], entries()
    closed = {'closed': True}
    assert replies() == [(i, closed) for i in [1, 2, 3, 2]] + [(1, {'press': [{'index': 1, 'title': 'File 2'}]})], replies()
    log_text = (args.artifacts / 'panel.log').read_text()
    assert log_text.count('menu shown true') == 1 and log_text.count('selected row 1\n') >= 2, log_text
    print('PASS: Gangway switched in place and activated the second row of the final menu', flush=True)

    pointer(128, click=True)
    key('Up')
    capture('gangway-last')
    key('Return')
    assert replies()[-1] == (3, {'press': [{'index': 39, 'title': 'View 40'}]}), replies()
    pointer(48, click=True)
    for name in ['Down', 'Down', 'Down', 'Right', 'Return']:
      key(name)
    assert replies()[-1] == (1, {'press': [{'index': 3, 'title': 'File 4'}, {'index': 0, 'title': 'Child'}]}), replies()
    for dismiss in [lambda: key('Escape'), lambda: pointer(48, click=True), lambda: pointer(400, 150, click=True)]:
      before = len(events())
      pointer(48, click=True)
      dismiss()
      pointer(83)
      assert len(events()) == len(replies()) == before + 1 and replies()[-1] == (1, closed), entries()
    print('PASS: Gangway keyboard wrap, submenu, Escape, title toggle and outside click', flush=True)

  def click(x, y):
    subprocess.run([str(scratch / 'pointer'), '1280', '800'],
                   input=f'move {x} {y}\nwait 80\ndown\nwait 50\nup\nwait 350\n',
                   text=True, env=env, check=True, timeout=5)

  # Use the compositor keymap for GTK 3. A temporary wtype keymap
  # does not activate GTK 3 accelerators even in an unmodified app.
  def shortcut(mods, key):
    for state in ['down', 'up']:
      ctl('eval', f'hl.dispatch(hl.dsp.send_key_state({{ mods = "{mods}", key = "{key}", state = "{state}" }}))')
    time.sleep(.25)

  def firefox_checks():
    def windows():
      return json.loads(ctl('clients', '-j'))

    profile = scratch / 'profile'
    profile.mkdir()
    prefs = {'network.dns.forceResolve': '127.0.0.1', 'browser.shell.checkDefaultBrowser': False,
             'browser.aboutwelcome.enabled': False, 'browser.startup.homepage_override.mstone': 'ignore',
             'browser.newtabpage.enabled': False, 'browser.tabs.inTitlebar': 0,
             'datareporting.policy.dataSubmissionPolicyBypassNotification': True}
    if args.omafire:
      shutil.copytree('/usr/share/omafire/firefox/chrome', profile / 'chrome')
      prefs.update({'omafire.managed': True, 'toolkit.legacyUserProfileCustomizations.stylesheets': True,
                    'sidebar.verticalTabs': True})
    (profile / 'user.js').write_text(''.join(f'user_pref("{k}", {json.dumps(v)});\n' for k, v in prefs.items()))
    browser_env = dict(env, HOME=str(scratch), XDG_CONFIG_HOME=str(scratch / 'config'), XDG_STATE_HOME=str(scratch / 'state'),
                       XDG_CACHE_HOME=str(scratch / 'cache'), GSETTINGS_BACKEND='memory', MOZ_ENABLE_WAYLAND='1',
                       MOZ_CRASHREPORTER_DISABLE='1', GDK_BACKEND='wayland', GTK_A11Y='none', PULSE_SERVER='unix:/nonexistent')
    ctl('eval', 'hl.config({ plugin = { hyprbars = { bar_title_enabled = false, bar_app_icon = true, button_rounding = 0 } } })')
    command = [str(args.firefox.resolve()), '--no-remote', '--offline', '--profile', str(profile), 'about:mozilla']
    with (args.artifacts / 'firefox.log').open('w') as out:
      app = subprocess.Popen(command, env=browser_env, cwd=scratch, stdout=out, stderr=out)
    children.append(app)
    wait_for(lambda: any('Mozilla' in w['title'] for w in windows()), 'Firefox test page', timeout=20)
    children.append(subprocess.Popen([sys.executable, str(source.parent / 'app-menus/shortcuts.py')], env=browser_env))
    time.sleep(1)
    win = windows()[0]
    x, y = win['at']
    print('Testing', win['class'], flush=True)
    capture('firefox')
    click(x + 38, y - 15)
    capture('firefox-file')
    # Cross the bar without another click. Only Tools has Extensions and Themes.
    for offset in [112, 223, 295]:
      subprocess.run([str(scratch / 'pointer'), '1280', '800'], input=f'move {x + offset} {y - 15}\nwait 120\n',
                     text=True, env=env, check=True, timeout=5)
    capture('firefox-tools')
    click(x + 325, y + 52)
    wait_for(lambda: any('Add-ons Manager' in w['title'] for w in windows()), 'Tools > Extensions and Themes')
    print('PASS: Firefox hover switching and Tools action', flush=True)
    click(x + 223, y - 15)
    capture('firefox-bookmarks')
    # Choose Manage Bookmarks in Firefox's own popup. The stationary
    # pointer can be over a different row when the popup opens.
    click(x + 246, y + 172)
    capture('firefox-native')
    click(x + 282, y + 43)
    wait_for(lambda: len(windows()) == 2, 'Firefox native bookmarks Library')
    capture('firefox-library')
    print('PASS: Firefox native Bookmarks handoff', flush=True)
    shortcut('CTRL', 'w')
    wait_for(lambda: len(windows()) == 1, 'Library close')
    click(x + 38, y - 15)
    click(x + 64, y + 52)
    wait_for(lambda: len(windows()) == 2, 'Firefox File > New Window')
    print('PASS: Firefox opened a second browser window', flush=True)

  def toolkit_checks():
    programs = ['gtk', 'qt']
    app_env = dict(env, QT_QPA_PLATFORM='wayland', GDK_BACKEND='wayland', GSK_RENDERER='cairo', GTK_A11Y='none', QT_STYLE_OVERRIDE='Fusion')
    if args.automatic:
      modules = args.clients.resolve() / 'modules'
      programs.extend(['gtk3', 'gtk-embedded'])
      app_env.update(QT_PLUGIN_PATH=str(modules), QT_QPA_GENERIC_PLUGINS='omarchy-menus', GTK_PATH=str(modules),
                     GTK3_MODULES=str(modules / 'libomarchy-gtk3.so'), NO_AT_BRIDGE='1')
    for toolkit in programs:
      output = args.artifacts / f'{toolkit}.log'
      with output.open('w') as out:
        program = ('stock-' if args.automatic else '') + f'{toolkit}-notes'
        command = [sys.executable, str(source / 'gtk3-notes.py')] if toolkit == 'gtk3' else [str(args.clients.resolve() / program)]
        if toolkit == 'gtk-embedded':
          command = [str(args.clients.resolve() / 'stock-gtk-notes')]
        child_env = dict(app_env, NOTES_EMBEDDED_BAR='1') if toolkit == 'gtk-embedded' else app_env
        app = subprocess.Popen(command, stdout=out, env=child_env)
      children.append(app)
      wait_for(lambda: json.loads(ctl('clients', '-j')), f'{toolkit} window')
      time.sleep(.7)
      x, y = json.loads(ctl('clients', '-j'))[0]['at']
      capture(toolkit)
      click(x + 64, y - 15)
      capture(toolkit + '-popup')
      if toolkit == 'qt':
        # Switch to Edit and back within the open menu before selecting New.
        for offset, name in [(102, 'edit'), (64, 'file')]:
          subprocess.run([str(scratch / 'pointer'), '1280', '800'],
                         input=f'move {x + offset} {y - 15}\nwait 250\n',
                         text=True, env=env, check=True, timeout=5)
          capture(toolkit + '-' + name)
      click(x + 88, y + 16)
      capture(toolkit + '-action')
      assert output.read_text().splitlines() == ['new note'], toolkit + ' titlebar action'
      if toolkit == 'gtk3':
        shortcut('ALT', 'f')
        capture(toolkit + '-alt')
        shortcut('', 'Return')
      else:
        subprocess.run(['wtype', '-M', 'alt', '-k', 'f', '-m', 'alt', '-s', '300'], env=env, check=True)
        capture(toolkit + '-alt')
        subprocess.run(['wtype', '-k', 'Home', '-k', 'Return', '-s', '200'], env=env, check=True)
      assert output.read_text().splitlines() == ['new note'] * 2, toolkit + ' Alt+F'
      # Make the titlebar too small for any label without hitting the window's minimum size.
      ctl('eval', 'hl.config({ plugin = { hyprbars = { bar_padding = 349 } } })')
      time.sleep(.3)
      capture(toolkit + '-narrow')
      click(x + 14, y + 12)
      click(x + 40, y + 42)
      assert output.read_text().splitlines() == ['new note'] * 3, toolkit + ' narrow fallback'
      ctl('reload')
      time.sleep(.3)
      ctl('plugin', 'unload', str(args.library))
      time.sleep(.5)
      capture(toolkit + '-fallback')
      ctl('plugin', 'load', str(args.library))
      ctl('reload')
      time.sleep(.5)
      capture(toolkit + '-reloaded')
      click(x + 64, y - 15)
      click(x + 88, y + 16)
      assert output.read_text().splitlines() == ['new note'] * 4, toolkit + ' reload'
      if toolkit == 'gtk3':
        shortcut('CTRL', 'w')
      else:
        subprocess.run(['wtype', '-M', 'ctrl', '-k', 'w', '-m', 'ctrl'], env=env, check=True)
      assert app.wait(timeout=5) == 0
      wait_for(lambda: not json.loads(ctl('clients', '-j')), 'window close')
      print(f'PASS: {toolkit} titlebar, Alt+F, local fallback, re-registration and Ctrl+W', flush=True)

    if args.desktop:
      ctl('eval', 'hl.config({ plugin = { hyprbars = { bar_title_enabled = false } } })')
      app_env.update(HOME=str(scratch), XDG_CONFIG_HOME=str(scratch / 'config'), XDG_STATE_HOME=str(scratch / 'state'),
                     XDG_CACHE_HOME=str(scratch / 'cache'), GSETTINGS_BACKEND='memory', PULSE_SERVER='unix:/nonexistent')
      app_env.pop('ELECTRON_RUN_AS_NODE', None)
      app_env.pop('NODE_OPTIONS', None)

      def windows():
        return json.loads(ctl('clients', '-j'))

      def launch(command):
        process = subprocess.Popen(command, env=app_env, cwd=scratch)
        children.append(process)
        wait_for(windows, command[0], timeout=12)
        time.sleep(.8)
        return process, windows()[0]['at']

      quick, (x, y) = launch(['qml6', str(source / 'quick-notes.qml')])
      click(x + 24, y - 15)
      capture('quick-popup')
      click(x + 40, y + 14)
      wait_for(lambda: windows()[0]['title'] == 'New note', 'Qt Quick popup action')
      normal = config.read_text()
      config.write_text(normal.replace('bar_padding = 10', 'bar_padding = 349'))
      ctl('reload')
      wait_for(lambda: windows()[0]['title'] == 'Local menu', 'Qt Quick local row')
      click(x + 15, y + 14)
      capture('quick-local')
      click(x + 30, y + 74)
      assert quick.wait(timeout=5) == 0
      wait_for(lambda: not windows(), 'Qt Quick close')
      print('PASS: Qt Quick original action and narrow window fallback', flush=True)

      config.write_text(normal.replace('bar_height = 30', 'bar_title_enabled = false, bar_height = 30'))
      ctl('reload')
      electron, (x, y) = launch(['electron45', '--ozone-platform=wayland', '--disable-gpu', str(source / 'electron-notes.cjs')])
      # A service starting after the window maps must refresh existing titlebars.
      helper = subprocess.Popen([sys.executable, str(source.parent / 'app-menus/shortcuts.py')], env=app_env)
      children.append(helper)
      time.sleep(.8)
      click(x + 24, y - 15)
      subprocess.run(['wtype', '-k', 'Escape', '-s', '200'], env=env, check=True)
      click(x + 24, y - 15)
      subprocess.run(['wtype', '-k', 'Right', '-s', '200'], env=env, check=True)
      capture('electron-popup')
      click(x + 90, y + 20)
      wait_for(lambda: windows()[0]['title'] == 'Reloaded', 'Electron View > Reload')
      electron.terminate()
      electron.wait(timeout=5)
      wait_for(lambda: not windows(), 'Electron close')
      print('PASS: Electron accelerator from View after service startup', flush=True)

      _, (x, y) = launch(['folio', str(scratch)])
      # Try both polarities in the same session. Match Omarchy's tag,
      # raised-surface default, icon layout and transparent shape buttons.
      import gi
      gi.require_version('GdkPixbuf', '2.0')
      from gi.repository import GdkPixbuf
      theme_dir = scratch / '.local/state/omarchy/current/theme'
      theme_dir.mkdir(exist_ok=True, parents=True)

      def check_theme(name, background, text, raised, accent):
        (theme_dir / 'colors.toml').write_text(
          f'background = "#{background}"\nforeground = "#{text}"\nlighter_background = "#{raised}"\naccent = "#{accent}"\n')
        (theme_dir / 'shell.toml').write_text(
          f'[bar]\nbackground = "#{background}"\ntext = "#{text}"\n[hyprland]\nactive-border = "#{accent}"\n'
          '[popups]\nborder = "hyprland.active-border"\n[font]\nbase-size = 12\n')
        config.write_text(normal.split('  hl.plugin.hyprbars.add_button')[0] + '''
  hl.window_rule({ name = "tag", match = { class = ".*" }, tag = "+omarchy-titlebar" })
  hl.config({ plugin = { hyprbars = {
    workspace_tag = "omarchy-titlebar", bar_text_font = "monospace", bar_title_enabled = false,
    bar_app_icon = true, bar_precedence_over_border = true,
    bar_color = "rgb(RAISED)", col = { text = "rgb(TEXT)" }, button_rounding = 0, bar_button_padding = 8
  } }, general = { gaps_out = 0, col = { active_border = "rgb(ACCENT)" } } })
  for _, shape in ipairs({"close", "tile", "maximize", "minimize"}) do
    hl.plugin.hyprbars.add_button({ bg_color = "rgba(00000000)", fg_color = "rgb(TEXT)", icon = "", shape = shape, size = 20, action = "true" })
  end
end
'''.replace('RAISED', raised).replace('TEXT', text).replace('ACCENT', accent))
        ctl('reload')
        time.sleep(.5)
        assert not ctl('configerrors').strip(), ctl('configerrors')
        capture(name)
        pix = GdkPixbuf.Pixbuf.new_from_file(str(args.artifacts / f'{name}.png'))
        pos = (y - 15) * pix.get_rowstride() + (x + 350) * pix.get_n_channels()
        actual = pix.get_pixels()[pos:pos + 3].hex()
        assert actual == background, (name, actual, background, ctl('configerrors'))
        print(f'PASS: {name} titlebar uses shell background #{actual}', flush=True)

      check_theme('latte', 'eff1f5', '4c4f69', 'dce0e8', '1e66f5')
      check_theme('vantablack', '000000', 'ffffff', '1a1a1a', '8d8d8d')
      click(x + 47, y - 15)
      # Switch to Edit and back with the pointer, then verify the panel
      # has a single border and a clear gap even with outer gaps disabled.
      for offset, name in [(100, 'folio-edit'), (47, 'folio-popup')]:
        subprocess.run([str(scratch / 'pointer'), '1280', '800'], input=f'move {x + offset} {y - 15}\nwait 250\n',
                       text=True, env=env, check=True, timeout=5)
        capture(name)
      pix = GdkPixbuf.Pixbuf.new_from_file(str(args.artifacts / 'folio-popup.png'))
      pixels = pix.get_pixels()
      def sample(dy):
        offset = (y + dy) * pix.get_rowstride() + (x + 90) * pix.get_n_channels()
        return pixels[offset:offset + 3].hex()
      assert [sample(n) for n in [5, 6, 7]] == ['000000', '8d8d8d', '000000'], 'popup edge and gap'
      click(x + 60, y + 52)
      wait_for(lambda: len(windows()) == 2, 'Folio File > New Window')
      capture('folio-new')
      print('PASS: Folio opened a second window', flush=True)
      helper.terminate()
      helper.wait(timeout=5)
      time.sleep(.3)
      assert compositor.poll() is None
      capture('helper-stopped')

  def sweep():
    """Clicks along the bar's left half; the Events they made, in order."""
    window = json.loads(ctl('clients', '-j'))[0]
    y = window['at'][1] - 15
    seen = []
    for x in range(window['at'][0] + 4, window['at'][0] + 460, 10):
      before = len(entries())
      subprocess.run([str(scratch / 'pointer'), '1280', '800'], input=f'move {x} {y}\nwait 40\ndown\nwait 30\nup\nwait 60\n', text=True, env=env, check=True, timeout=10)
      time.sleep(.45)  # no double click
      got = [e for e in entries()[before:] if e['call'] == 'Event']
      now = json.loads(ctl('clients', '-j'))[0]['at']
      trace.append((x - window['at'][0], now, [(e['id'], e['data'][0]) for e in got]))
      seen += got
    return seen

  def runs(events):
    """Each item clicked, once, with where the click said it was."""
    out = []
    for e in events:
      if not out or out[-1]['id'] != e['id']:
        out.append(e)
      else:
        assert out[-1]['data'] == e['data'], f'one item, two places: {out[-1]} {e}'
    return out

  try:
    for _ in range(80):
      try:
        instances = json.loads(ctl('instances', '-j'))
      except (ValueError, subprocess.SubprocessError):
        instances = []
      if instances:
        env['HYPRLAND_INSTANCE_SIGNATURE'] = instances[0]['instance']
        env['WAYLAND_DISPLAY'] = instances[0]['wl_socket']
        break
      time.sleep(.1)
    else:
      raise RuntimeError('Isolated compositor did not start')
    time.sleep(.2)

    ctl('plugin', 'load', str(args.library))
    time.sleep(.3)
    ctl('reload')
    time.sleep(.2)
    if args.firefox:
      firefox_checks()
      sys.exit(0)
    if args.clients:
      subprocess.run([sys.executable, str(source / 'declarations.py'), str(scratch / 'pointer')], check=True, timeout=20,
                     env=dict(env, GDK_BACKEND='wayland', GSK_RENDERER='cairo', GTK_A11Y='none'))
      wait_for(lambda: not json.loads(ctl('clients', '-j')), 'declaration window close')
      toolkit_checks()
      sys.exit(0)
    window = subprocess.Popen([str(scratch / 'tagged'), 'oht-menus', TAG], env=env)
    children.append(window)
    wait_for(lambda: json.loads(ctl('clients', '-j')), 'the window')
    app = fake_menu()
    wait_for(lambda: layouts() >= 1, 'the bar to read the menu')
    time.sleep(.3)
    capture('menus')

    at = json.loads(ctl('clients', '-j'))[0]['at']
    if args.gangway:
      gangway_checks(at)
      sys.exit(0)
    raw = sweep()
    print('window before', at, 'after', json.loads(ctl('clients', '-j'))[0]['at'], [(e['id'], e['data']) for e in raw], flush=True)
    clicked = runs(raw)
    ids = [e['id'] for e in clicked]
    assert ids == [1, 2, 3, 5], f'clicked items {ids}, want File Edit View Help (Disabled takes none)'
    assert all(e['event'] == 'clicked' and e['data'][1] == 0 for e in clicked), clicked
    xs = [e['data'][0] for e in clicked]
    assert xs == sorted(xs) and len(set(xs)) == len(xs) and xs[0] > 0, xs
    print(f'PASS: titles answer clicks in order at x {xs}', flush=True)

    before = layouts()
    app.send_signal(signal.SIGUSR1)
    wait_for(lambda: layouts() > before, 'a re-read after LayoutUpdated')
    time.sleep(.3)
    capture('renamed')
    ids = [e['id'] for e in runs(sweep())]
    assert ids == [1, 2, 3], f'after a rename, clicked {ids}'
    print('PASS: LayoutUpdated redraws the titles', flush=True)

    app.terminate()
    app.wait(timeout=5)
    time.sleep(.5)
    capture('gone')
    assert compositor.poll() is None
    print('PASS: an app that leaves takes its menu (see gone.png)', flush=True)

    app = fake_menu()
    wait_for(lambda: sum(1 for e in entries() if e['call'] == 'registered') >= 2, 'a second registration')
    for cycle in range(3):
      ctl('plugin', 'unload', str(args.library))
      time.sleep(.3)
      assert compositor.poll() is None
      registered = sum(1 for e in entries() if e['call'] == 'registered')
      ctl('plugin', 'load', str(args.library))
      ctl('reload')
      wait_for(lambda before=registered: sum(1 for e in entries() if e['call'] == 'registered') > before, f'registration after reload {cycle}')
    before = layouts()
    wait_for(lambda: layouts() >= before, 'the menu read after reloads')
    time.sleep(.3)
    capture('reloaded')
    ids = [e['id'] for e in runs(sweep())]
    assert ids == [1, 2, 3, 5], f'after reloads, clicked {ids}'
    print('PASS: unload/load keeps the compositor up and the menu comes back', flush=True)

    ctl('eval', 'hl.config({ plugin = { hyprbars = { bar_title_enabled = false, bar_app_icon = true } } })')
    time.sleep(.3)
    capture('icon')
    clicked = runs(sweep())
    ids = [e['id'] for e in clicked]
    # Padding + icon + gap, less the window border under the bar.
    assert ids == [1, 2, 3, 5] and clicked[0]['data'][0] == 10 + 18 + 8 - 2, f'beside an icon, clicked {clicked}'
    print(f"PASS: beside an icon the menu starts after it, at x {clicked[0]['data'][0]}", flush=True)
  except AssertionError:
    for t in trace:
      print('trace', t, flush=True)
    raise
  finally:
    for p in children:
      if p.poll() is None:
        p.terminate()
    for p in children:
      try:
        p.wait(timeout=3)
      except subprocess.TimeoutExpired:
        p.kill()
    compositor.terminate()
    try:
      compositor.wait(timeout=5)
    except subprocess.TimeoutExpired:
      compositor.kill()
      compositor.wait()
    log.close()
print(f'Artifacts: {args.artifacts}')
