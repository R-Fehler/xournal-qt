// "Older than the code" at the outputs of js cells that are not of the code as it is now (qt/docs/features/calc-cells.md, app.cells.stale):
// over the pages while they can be written, never part of them. A tap puts the cursor into the cell, where Run is.
import QtQuick
import QtQuick.Controls

Item {
    id: marks
    property Item canvasItem
    /// Counts what moves the pages, so that the marks go along
    property int moved: 0
    visible: !win.modes.readOnlyOn && !app.homeVisible && !app.presenting && list.count > 0
    clip: true
    Connections {
        target: marks.canvasItem
        enabled: list.count > 0
        function onViewportChanged() { ++marks.moved }
    }
    Repeater {
        id: list
        model: app.cells.stale
        AbstractButton {
            objectName: "cellStale" + index
            required property int index
            required property var modelData
            readonly property rect at: (marks.moved, marks.canvasItem.pageRectToItem(modelData.page, Qt.rect(modelData.x, modelData.y, 0, 0)))
            x: Math.max(4, Math.min(at.x - width, marks.width - width - 4))
            y: at.y - 8  // (the room for a finger is around it)
            width: implicitWidth
            height: 40
            visible: at.y > -height && at.y < marks.height
            focusPolicy: Qt.NoFocus
            text: qsTr("Older than the code")
            Accessible.name: text
            onClicked: app.cells.goToStale(index)
            contentItem: Item {
                implicitWidth: words.implicitWidth + 16
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width
                    height: 22
                    radius: 11
                    color: "#f2fff4e0"
                    border.width: 1
                    border.color: "#e0b45c"
                    Label {
                        id: words
                        anchors.centerIn: parent
                        text: qsTr("Older than the code")
                        font.pixelSize: 12
                        color: "#7a4f00"
                    }
                }
            }
        }
    }
}
