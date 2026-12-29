// The edge between a source at the left and its pages (TypstPanel.qml, TextPanel.qml): dragged, the source's share of
// the width is remembered for this size class.
import QtQuick
import QtQuick.Controls.Material

Item {
    id: divider
    /// The panel: its `share` and `liveShare` (-1: not dragged), `beside`, `areaWidth`
    required property Item panel
    /// The name the share is remembered by
    property string choice: "typstSplit"
    parent: panel.parent  // (half of it is over the pages: beside the panel, or the canvas would take its presses)
    visible: panel.visible && panel.beside
    x: panel.x + panel.width - width / 2
    y: panel.y
    width: 16
    height: panel.height
    z: 3
    Rectangle {
        x: parent.width / 2 - 1
        width: 1
        height: parent.height
        color: "#d5d8dc"
    }
    Rectangle {
        anchors.centerIn: parent
        width: 6
        height: 44
        radius: 3
        color: divide.active ? Material.accentColor : "#dfe2e6"
        border.width: 1
        border.color: "#60000000"
    }
    HoverHandler { cursorShape: Qt.SplitHCursor }
    DragHandler {
        id: divide
        target: null
        yAxis.enabled: false
        property real from: 0
        onActiveChanged: {
            if (active) {
                from = divider.panel.width
                divider.panel.liveShare = divider.panel.share
            } else {
                const s = divider.panel.liveShare
                win.chooseLayout(divider.choice, Math.abs(s - 0.45) < 0.01 ? "" : s.toFixed(3))
                divider.panel.liveShare = -1
            }
        }
        onTranslationChanged: if (active) divider.panel.liveShare = Math.max(0.25, Math.min(0.75, (from + translation.x) / divider.panel.areaWidth))
    }
}
