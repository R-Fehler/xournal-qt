// A document something is linked to (a to-do, a memo): its name as a chip that opens it
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

AbstractButton {
    id: chip
    property real maximumWidth: 260
    implicitHeight: win.adaptive.touchProfile ? 32 : 22
    Accessible.name: qsTr("Open %1").arg(text)
    background: Rectangle {
        radius: height / 2
        color: chip.pressed ? "#c2d7f7" : chip.hovered ? "#d2e3fc" : "#e8f0fe"
    }
    contentItem: RowLayout {
        spacing: 4
        Image {
            Layout.leftMargin: 8
            source: app.iconUrl("xqt-link")
            sourceSize.width: 12
            sourceSize.height: 12
        }
        Label {
            Layout.rightMargin: 8
            Layout.maximumWidth: Math.max(60, chip.maximumWidth - 32)
            text: chip.text
            elide: Text.ElideMiddle
            font.pixelSize: 12
            color: "#1a56b0"
        }
    }
}
