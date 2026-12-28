// xournal-qt: part of the main window (Main.qml), a direct child of it there: its z, anchors and parent are the
// window's.
import QtQuick

// The edge of the sidebar: dragged with the mouse, its width is remembered for this size class
// (qt/docs/features/adaptive-layout.md, "Its width"). A finger and a pen drag the arrow (SidebarArrow.qml): the strip
// lets them through, so that a stroke may begin right beside the sidebar.
MouseArea {
    id: sidebarEdge
    objectName: "sidebarEdge"
    visible: sidebar.visible && !win.adaptive.phone && (win.layout.sidebarDocked || win.layout.drawerSlide === 1)
    z: app.homeVisible ? 53 : 49  // (over the page and the drawer, under the arrow)
    x: sidebar.x + sidebar.width - 2
    y: sidebar.y
    width: 8
    height: sidebar.height
    cursorShape: Qt.SplitHCursor
    preventStealing: true
    property real startX: 0
    property bool moved: false
    onPressed: function(mouse) {
        if (mouse.source !== Qt.MouseEventNotSynthesized) {
            mouse.accepted = false
            return
        }
        startX = mapToItem(null, mouse.x, 0).x
        moved = false
    }
    onPositionChanged: function(mouse) {
        if (!pressed) return  // (only over it)
        const by = mapToItem(null, mouse.x, 0).x - startX
        if (!moved && Math.abs(by) < 3) return
        if (!moved) win.layout.beginSidebarDrag()
        moved = true
        win.layout.dragSidebar(by)
    }
    onReleased: end()
    onCanceled: end()  // (let go over another control, e.g. the toolbox: the width it has stays)
    function end() {
        if (moved) win.layout.endSidebarDrag()
        moved = false
    }
    Rectangle {  // the edge under the pointer
        x: 1
        width: 2
        height: parent.height
        color: "#5f6368"
        opacity: sidebarEdge.containsMouse || sidebarEdge.pressed ? 0.6 : 0
    }
    hoverEnabled: true
}
