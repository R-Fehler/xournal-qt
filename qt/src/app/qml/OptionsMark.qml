// xournal-qt: the ◢ in the lower right corner of a tool bar item that has more than a tap: its options or its
// alternatives (qt/docs/features/toolbox.md, "Options"; the author, 2026-12-16: "these further options we usually have
// with the three vertical dots are not so easily discoverable"). A tap in that corner opens them, whatever a tap
// elsewhere on the item does (takes it, cycles, opens a group's list). On the tool in hand it is larger and in the
// accent color: there a tap anywhere on a plain tool (a pen) opens its options too.
// It only draws; the item's own pointer handling asks `contains` where it was tapped.
import QtQuick
import QtQuick.Controls.Material

Item {
    id: mark
    /// The item has options (else nothing is drawn and no corner is taken)
    property bool shown: false
    /// The item is the tool in hand
    property bool strong: false
    anchors.fill: parent
    z: 3
    visible: shown

    /// The corner a tap opens the options from: about two fifths of the item, at least 16 px
    readonly property real zone: Math.max(16, Math.round(Math.min(width, height) * 0.4))
    /// A tap at (x, y) (the item's coordinates) is in that corner
    function hits(x, y) { return shown && x >= width - zone && y >= height - zone }

    Item {
        objectName: "optionsMark"
        readonly property real side: mark.strong ? 11 : 8
        width: side
        height: side
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.rightMargin: 3
        anchors.bottomMargin: 3
        clip: true
        Rectangle {
            // (a square turned by 45°, half of it inside: a triangle in the corner)
            width: parent.side * 1.42
            height: width
            x: parent.side - width / 2
            y: parent.side - height / 2
            rotation: 45
            antialiasing: true
            color: mark.strong ? Material.accentColor : "#8a8f96"
        }
    }
}
