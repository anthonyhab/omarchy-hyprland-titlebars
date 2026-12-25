const { app, BrowserWindow, Menu } = require('electron')
app.whenReady().then(() => {
  const win = new BrowserWindow({ width: 700, height: 400, autoHideMenuBar: true, titleBarStyle: 'hidden' })
  Menu.setApplicationMenu(Menu.buildFromTemplate([
    { label: 'File', submenu: [{ label: 'Settings…', accelerator: 'Ctrl+,', click: () => win.setTitle('Settings') }] },
    { role: 'editMenu' },
    { label: 'View', submenu: [{ label: 'Reload', accelerator: 'Ctrl+R', click: () => win.setTitle('Reloaded') }] }
  ]))
  win.loadURL('data:text/html,<title>Notes</title><textarea autofocus>Titlebar test</textarea>')
})
