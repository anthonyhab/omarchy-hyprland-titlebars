import QtQuick
import QtQuick.Controls

ApplicationWindow {
    id: root
    width: 700
    height: 400
    visible: true
    property string document: "Notes"
    title: menuBar && menuBar.height > 0 ? "Local menu" : document
    menuBar: MenuBar {
        Menu {
            title: "&File"
            Action {
                text: "&New"
                onTriggered: root.document = "New note"
            }
            Action {
                text: "&Close"
                shortcut: "Ctrl+W"
                onTriggered: Qt.quit()
            }
        }
        Menu {
            title: "&Edit"
            Action { text: "&Undo" }
        }
    }
}
