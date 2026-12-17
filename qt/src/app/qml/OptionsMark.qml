// xournal-qt: the ◢ in the lower right corner of a tool bar item that has more than a tap: its options or its
// alternatives (qt/docs/features/toolbox.md, "Options"; the author, 2026-12-16: "these further options we usually have
// with the three vertical dots are not so easily discoverable"). Drawn as the item's corner folded over, and only that
// drawn triangle takes a tap (2026-12-17: "the user has to be careful not accidentally touch the lower triangle or vice
// versa"): what is seen is what is hit, a little larger for a finger. A tap there opens the options, never runs
// anything by itself (Toolbox.openOptions: a menu that names them). On the tool in hand it is in the accent color.
// It only draws; the item's own pointer handling asks `hits` where it was tapped.
import QtQuick
import QtQuick.Window
import QtQuick.Controls.Material
import "DevicePixels.js" as DevicePixels

Item {
    id: mark
    /// The item has options (else nothing is drawn and no corner is taken)
    property bool shown: false
    /// The item is the tool in hand
    property bool strong: false
    anchors.fill: parent
    z: 3
    visible: shown

    /// The folded corner's side: larger with the touch profile (a finger), at most a third of the item
    readonly property real side: Math.min(Math.round(Math.min(width, height) / 3),
                                          win.adaptive.touchProfile ? 18 : 14)
    /// A tap at (x, y) (the item's coordinates) is on the folded corner (with a few pixels of slack along its edge)
    function hits(x, y) {
        return shown && (width - x) + (height - y) <= side + 4
    }

    Item {
        objectName: "optionsMark"
        width: mark.side
        height: mark.side
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        clip: true
        Rectangle {
            // (a square turned by 45°, half of it inside: a triangle in the corner)
            width: mark.side * 1.42
            height: width
            x: mark.side - width / 2
            y: mark.side - height / 2
            rotation: 45
            antialiasing: true
            color: mark.strong ? Material.accentColor : "#9aa0a6"
            opacity: mark.strong ? 0.95 : 0.75
            border.width: DevicePixels.whole(1, Screen.devicePixelRatio)  // (whole device pixels: even at 150 %)
            border.color: "#ffffff"
        }
    }
}
