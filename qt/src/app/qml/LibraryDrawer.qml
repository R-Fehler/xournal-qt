// xournal-qt: where the library's sidebar (LibrarySidebar.qml) goes in the library tab (qt/docs/features/library.md,
// "The sidebar"; qt/docs/features/adaptive-layout.md, "The library's sidebar"): beside the grid in a wide window, else
// a drawer over it that slides in from the left (the button at the start of the header; a finger from the left edge)
// and closes once something was chosen, by a tap on the dimmed grid, by Esc and by Back.
// Part of HomeView.qml, over all of it: it reads the home screen's state through `home`.
import QtQuick
import XournalQt.Shell

Item {
    id: drawer
    /// The width it takes from the grid (0: a drawer, or closed)
    readonly property real dockedWidth: docked ? dockWidth : 0
    readonly property real dockWidth: 240
    /// Room beside the grid: a window (not a phone) that leaves the grid three cards and its header the grouped row
    readonly property bool canDock: !home.phoneLayout && home.width >= 1000
    /// It opens there by itself where the header keeps a button for every action beside it
    readonly property bool roomy: canDock && home.width - dockWidth - 24 >= home.expandedNeed
    /// By hand, kept per size class: "shown", "hidden" ("": by itself)
    readonly property string choice: win.layoutChoice("librarySidebar")
    readonly property bool docked: canDock && (choice === "shown" || (choice === "" && roomy))
    /// The drawer is open (for the moment: not kept)
    property bool open: false
    readonly property bool shown: docked || open
    onCanDockChanged: closeNow()
    readonly property string layoutClass: win.adaptive.layoutClass
    onLayoutClassChanged: closeNow()  // (a drawer is for the moment, in the size it was opened in)

    /// The drawer slides in from the left and out again (0: out of sight, 1: in place)
    property real slide: 0
    NumberAnimation {
        id: slideAnimation
        target: drawer
        property: "slide"
        duration: 180
        easing.type: Easing.OutCubic
    }
    function slideTo(to) {
        slideAnimation.stop()
        slideAnimation.to = to
        slideAnimation.start()
    }
    function closeNow() {
        open = false
        slideAnimation.stop()
        slide = 0
    }
    /// The button: beside the grid where there is room (kept for this size class), else the drawer
    function show(on) {
        if (canDock) {
            win.chooseLayout("librarySidebar", on === roomy ? "" : on ? "shown" : "hidden")
        } else {
            open = on
            slideTo(on ? 1 : 0)
        }
    }

    // The grid dimmed behind the drawer; a tap there closes it
    Rectangle {
        objectName: "librarySidebarScrim"
        visible: !drawer.docked && drawer.slide > 0
        anchors.fill: parent
        color: "#4d000000"
        opacity: drawer.slide
        MouseArea {
            anchors.fill: parent
            enabled: drawer.open
            onClicked: drawer.show(false)
            onWheel: function(wheel) { wheel.accepted = true }
        }
    }
    LibraryTreeModel {
        id: libraryTree
        library: app.library
        followsGrid: true
        active: sidebar.visible
    }
    LibrarySidebar {
        id: sidebar
        objectName: "librarySidebar"
        home: drawer.homeScreen
        tree: libraryTree
        visible: home.visible && (drawer.docked || drawer.slide > 0)
        // (on a phone up to 85 % of the window: the page sidebar's drawer is as wide)
        width: drawer.canDock ? drawer.dockWidth
             : !home.phoneLayout ? 280
             : win.adaptive.layoutClass === "phoneShort" ? 300 : Math.min(360, Math.round(drawer.width * 0.85))
        height: parent.height
        x: drawer.docked ? 0 : -Math.round((1 - drawer.slide) * width)
        bottomInset: home.safeBottom
        onChosen: if (drawer.open) drawer.show(false)
        // (nothing below it takes a tap or the wheel)
        MouseArea { anchors.fill: parent; z: -1; onWheel: function(wheel) { wheel.accepted = true } }
        Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: "#d5d8dc" }
    }
    /// (inside LibrarySidebar `home` is its own property)
    readonly property var homeScreen: home

    // A finger from the left edge pulls the drawer in; let go past a third, or while moving in, it opens
    Item {
        objectName: "librarySidebarEdge"
        visible: home.touch && !drawer.docked && !drawer.open && home.selectionCount === 0
        width: 32
        height: parent.height
        DragHandler {
            id: pull
            target: null
            acceptedDevices: PointerDevice.TouchScreen
            yAxis.enabled: false
            onActiveChanged: {
                if (active) {
                    slideAnimation.stop()
                } else {
                    const on = drawer.slide > 0.33 || pull.centroid.velocity.x > 300
                    if (on && drawer.canDock) {  // (room beside the grid: it stays there)
                        drawer.closeNow()
                        drawer.show(true)
                    } else {
                        drawer.open = on
                        drawer.slideTo(on ? 1 : 0)
                    }
                }
            }
            onActiveTranslationChanged: {
                if (active) drawer.slide = Math.max(0, Math.min(1, activeTranslation.x / sidebar.width))
            }
        }
    }
}
