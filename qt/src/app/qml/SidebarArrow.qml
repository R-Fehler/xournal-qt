// xournal-qt: part of the main window (Main.qml), a direct child of it there: its z, anchors and parent are the
// window's.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// The sidebar's tab (qt/docs/features/adaptive-layout.md, "The sidebar"): an arrow at the left edge of the
// canvas area opens it (beside the page where there is room, else as the drawer); at the sidebar's edge, "‹" closes it and, dragged, changes its width.
// A finger's size in the touch profile; not in the compact chrome or Zen, nor while presenting. With the top bar put
// away it stays: nothing else opens the sidebar then. On the home screen it is there while the sidebar is open: its
// header has the button that opens it, and an arrow over the cards would take their taps.
AbstractButton {
    id: sidebarArrow
    objectName: "sidebarArrow"
    readonly property bool open: win.layout.sidebarShown && sidebar.visible
    visible: app.homeVisible ? open : win.modes.fullChrome && !win.modes.hudHidden && !app.presenting
    z: app.homeVisible ? 54 : 50  // (over the drawer and its dimmed page)
    width: win.adaptive.touchProfile ? win.adaptive.minTarget : 24
    height: win.adaptive.touchProfile ? 64 : 56
    // (40 % down: clear of the search bar at the top and the pills at the bottom)
    x: open ? sidebar.x + sidebar.width : Math.max(typstPanel.visible ? typstPanel.x : referenceSplit.x, win.insets.controlsLeft)
    readonly property Item beside: app.homeVisible ? homeView : referenceSplit
    y: beside.y + Math.round(beside.height * 0.4 - height / 2)
    focusPolicy: Qt.NoFocus
    hoverEnabled: true
    Accessible.name: open ? qsTr("Close the sidebar") : qsTr("Open the sidebar")
    ToolTip.visible: hovered && !widthDrag.active
    ToolTip.text: open ? (win.adaptive.phone ? qsTr("Close the sidebar") : qsTr("Close the sidebar; drag to change its width")) : qsTr("Library, pages, layers, contents, annotations")
    ToolTip.delay: 600
    onClicked: win.layout.showSidebar(!open)
    DragHandler {
        id: widthDrag
        target: null
        enabled: sidebarArrow.open && !win.adaptive.phone
        yAxis.enabled: false
        property real startX: 0
        onActiveChanged: {
            if (active) {
                startX = centroid.scenePressPosition.x
                win.layout.beginSidebarDrag()
            } else {
                win.layout.endSidebarDrag()
            }
        }
        onCentroidChanged: if (active) win.layout.dragSidebar(centroid.scenePosition.x - startX)
    }
    background: null
    contentItem: Item {
        Rectangle {  // a slim tab against the edge
            x: -radius
            anchors.verticalCenter: parent.verticalCenter
            width: 18 + radius
            height: 48
            radius: 8
            color: sidebarArrow.pressed || widthDrag.active ? "#e8e8e8" : "#f2ffffff"
            border.width: 1
            border.color: "#c9ccd1"
            Image {
                x: parent.radius + (18 - width) / 2
                anchors.verticalCenter: parent.verticalCenter
                source: app.iconUrl(sidebarArrow.open ? "xqt-chevron-left" : "xqt-chevron-right")
                sourceSize.width: 16
                sourceSize.height: 16
            }
        }
    }
}
