// xournal-qt: Settings → Shortcuts: the keys of every action (ShortcutsModel).
// The source editor's are in Settings → Source editor.
// Part of SettingsPage.qml, instantiated once there: it reads the sheet through `sheet` (SettingsPage.qml's
// context: `sheet.s` is app.settings, `sheet.narrow`, `sheet.win`); its rows are Settings*Row.qml.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtQuick.Dialogs

ColumnLayout {
    spacing: 0
    RowLayout {
        Layout.fillWidth: true
        Layout.margins: 16
        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: qsTr("Tap a shortcut and press the keys. Backspace removes it, Esc keeps it as it is.")
            color: "#5f6368"
        }
        Button {
            objectName: "resetShortcutsButton"
            text: qsTr("Default keys")
            onClicked: app.shortcuts.resetAll()
        }
    }
    ShortcutList {
        objectName: "shortcutList"
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.leftMargin: 16
        Layout.rightMargin: 16
        Layout.bottomMargin: 16
        model: app.shortcuts
        ScrollBar.vertical: ScrollBar {}
    }
}
