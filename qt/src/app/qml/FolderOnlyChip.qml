// "Only in <folder>": a page of the library (Tags, To-dos, Memos) shows the library's current folder and those below it, or all
// of the library. At the top of the library it does nothing.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

ToolButton {
    id: chip
    property bool on: false
    enabled: app.library.folder !== ""
    checkable: true
    checked: on && enabled
    text: app.library.folder !== "" ? qsTr("Only in %1").arg(app.library.folder.split("/").pop()) : qsTr("Only in this folder")
    font.pixelSize: 13
    implicitHeight: win.adaptive.phoneLayout ? 44 : 36
    background: Rectangle {
        radius: height / 2
        color: chip.checked ? "#d2e3fc" : (chip.pressed ? "#d5d8dc" : "#e8eaed")
    }
}
