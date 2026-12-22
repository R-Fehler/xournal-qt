// xournal-qt: part of the main window (Main.qml), a direct child of it there: its z, anchors and parent are the
// window's.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Zen's only mark: a small faint dot in the lower right corner of the page, where the view pill is (10 px; faint after
// 2 s, clearer while the mouse or the pen is near), a finger-wide target, clear of the safe area. A tap opens the view
// pill in its place (zenPill.opened), with Zen's switch to leave it (the author, 2026-12-22: "change the zen dot to be on
// the right side like the pill. when pressing the dot it should now expand into the normal pill").
// (Presenting with the controls has none: Ctrl+F5 or the floating toolbox's ⋯ hide them.)
AbstractButton {
    id: zenDot
    objectName: "zenDot"
    visible: win.modes.zenShown && !pageGrid.visible && !contentsOverview.visible && !zenPill.opened
    z: 91
    x: win.layout.canvasControlsRight - width
    y: win.layout.canvasControlsBottom - height
    width: 48
    height: 48
    focusPolicy: Qt.NoFocus  // (the keys stay with the page)
    hoverEnabled: true
    Accessible.name: qsTr("The view pill: the page, the mode, the zoom, leave Zen")
    ToolTip.visible: hovered && !pressed && !zenPill.visible
    ToolTip.text: qsTr("Tap: the view pill (leave Zen there). Hold: the next mode")
    ToolTip.delay: 600
    /// 2 s after it showed, or after the pointer went away from it: faint
    property bool resting: false
    /// The mouse or the pen near it (or its pill open): clearer
    readonly property bool near: hovered || zenNear.hovered || pressed || zenPill.visible
    function wake() {
        resting = false
        restTimer.restart()
    }
    onVisibleChanged: if (visible) wake()
    onNearChanged: if (!near) wake()
    Timer { id: restTimer; interval: 2000; onTriggered: zenDot.resting = true }
    background: null
    contentItem: Item {
        Rectangle {
            objectName: "zenDotMark"
            width: 10
            height: 10
            radius: 5
            x: parent.width - 13 - width / 2
            y: parent.height - 13 - height / 2
            // The document's mode (win.modes.docMode: ink red, text blue, read only grey), with a light rim: as faint
            // on a white page as on the dark around it
            color: win.modes.docModeOffered ? win.modes.docModeColor(win.modes.docMode) : "#80868b"
            Behavior on color { ColorAnimation { duration: 200 } }
            border.width: 1
            border.color: "#99ffffff"
            opacity: zenDot.near ? 0.9 : zenDot.resting ? 0.2 : 0.6
            Behavior on opacity { NumberAnimation { duration: 250 } }
        }
    }
    onClicked: zenPill.opened = true
    // Held: the next mode, ink → text on the page → read only (the author, 2026-12-17: "toggle when long pressing the
    // zen mode dot"); its name shows above the dot for a moment
    onPressAndHold: {
        if (!win.modes.docModeOffered) return
        win.modes.cycleDocMode()
        modeName.show()
        wake()
    }
    Label {
        id: modeName
        objectName: "zenDotModeName"
        function show() { opacity = 1; nameTimer.restart() }
        opacity: 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: 200 } }
        Timer { id: nameTimer; interval: 1500; onTriggered: modeName.opacity = 0 }
        x: zenDot.width - width - 4
        y: -height - 2
        text: win.modes.docModeName(win.modes.docMode)
        color: "#ffffff"
        padding: 6
        leftPadding: 10
        rightPadding: 10
        background: Rectangle { radius: height / 2; color: win.modes.docModeColor(win.modes.docMode) }
    }
}
