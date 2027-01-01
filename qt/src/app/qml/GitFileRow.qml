// A file in git's lists: what happened to it ("new", "changed", "deleted", "renamed" from, "conflict"), its name and folder.
// Buttons and a tick go into it.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

AbstractButton {
    id: row
    property string kind
    property string name
    property string folder
    property string from
    property alias before: beforeSlot.data
    property alias after: afterSlot.data
    readonly property var look: ({ "new": ["N", "#1e7e34", qsTr("New")], "changed": ["M", "#1a5fb4", qsTr("Changed")],
                                   "deleted": ["D", "#b3261e", qsTr("Deleted")], "renamed": ["R", "#6f42c1", qsTr("Renamed")], "conflict": ["!", "#e65100", qsTr("Changed here and on the server")] })[kind]
                                 || ["", "#5f6368", ""]
    implicitHeight: Math.max(win.adaptive.minTarget, 44)
    implicitWidth: 300
    leftPadding: 4
    rightPadding: 4
    Accessible.name: name + ", " + look[2]
    background: Rectangle { radius: 6; color: row.hovered || row.visualFocus ? "#f1f3f4" : "transparent" }
    contentItem: RowLayout {
        spacing: 6
        Row { id: beforeSlot }
        Rectangle {
            implicitWidth: 20; implicitHeight: 20
            radius: 4
            color: row.look[1]
            Label { anchors.centerIn: parent; text: row.look[0]; color: "#ffffff"; font.pixelSize: 12; font.weight: Font.Bold }
            HoverHandler { id: kindHover }
            ToolTip.visible: kindHover.hovered
            ToolTip.delay: 500
            ToolTip.text: row.look[2]
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 0
            Label {
                Layout.fillWidth: true
                elide: Text.ElideMiddle
                text: row.name
                font.pixelSize: 14
                font.strikeout: row.kind === "deleted"
            }
            Label {
                Layout.fillWidth: true
                visible: text !== ""
                elide: Text.ElideMiddle
                text: row.from !== "" ? qsTr("was %1").arg(row.from) : row.folder
                font.pixelSize: 11
                color: "#6b6f75"
            }
        }
        Row { id: afterSlot }
    }
}
