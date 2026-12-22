// xournal-qt: part of the main window (Main.qml), a direct child of it there.
import QtQuick

// Zen's pill open: the view pill shown over the page in the dot's place (ViewPill; qt/docs/features/zen.md, "The dot").
// It draws nothing itself: the page number, the mode, the zoom and the switch to leave Zen are the view pill's. (Its own
// entries - Show controls, Read only, the page, the fits - were the view pill's in another shape: one way to do things.)
Item {
    id: zenPill
    objectName: "zenPill"
    property bool opened: false
    visible: opened && win.modes.zenShown && !pageGrid.visible && !contentsOverview.visible
    onVisibleChanged: if (!visible) opened = false
    // (where the view pill is, which is what shows: for the hit tests and the tests)
    x: viewPill.x
    y: viewPill.y
    width: viewPill.width
    height: viewPill.height
}
