// xournal-qt: part of the main window (Main.qml), a direct child of it there: its z, anchors and parent are the
// window's.
import QtQuick

// On the home screen a finger from the left edge pulls the sidebar in; let go past a third, or while moving in, it opens
// (qt/docs/features/adaptive-layout.md, "The sidebar"). Not beside a document: strokes begin at the edge there.
Item {
    objectName: "sidebarSwipe"
    visible: app.homeVisible && win.adaptive.touchProfile && !win.layout.sidebarShown && homeView.selectionCount === 0
    z: 53
    x: win.insets.left
    width: 32
    height: parent.height
    DragHandler {
        id: pull
        target: null
        acceptedDevices: PointerDevice.TouchScreen
        yAxis.enabled: false
        onActiveChanged: if (!active) win.layout.releaseDrawer(win.layout.drawerSlide > 0.33 || pull.centroid.velocity.x > 300)
        onActiveTranslationChanged: if (active) win.layout.pullDrawer(activeTranslation.x / sidebar.width)
    }
}
