// xournal-qt: part of the main window (Main.qml), a direct child of it there: its z, anchors and parent are the
// window's.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Back / forward after jumps, where the tab strip with its arrows is not shown (phone, Zen, presenting)
Pane {
    id: navPill
    objectName: "navPill"
    visible: (app.canGoBack || app.canGoForward) && !pageGrid.visible && !win.modes.hudHidden && !tabStrip.visible
    anchors.left: canvas.left
    anchors.leftMargin: 20 + win.layout.canvasControlsLeft - canvas.x
    readonly property real clearY: win.layout.clearOfPills(navPill, win.layout.canvasControlsBottom - 24 - height, [viewPill])
    y: clearY
    padding: 2
    Material.foreground: "#303030"
    background: Rectangle {
        radius: height / 2
        color: "#f7fafafa"
        border.width: 1
        border.color: "#40000000"
    }
    RowLayout {
        spacing: 0
        IconButton {
            objectName: "navBack"
            iconName: "xopp-navigate-back"
            tip: qsTr("Back to where you were") + win.keyNote("back")
            enabled: app.canGoBack
            onClicked: app.navigateBack()
        }
        IconButton {
            objectName: "navForward"
            iconName: "xopp-navigate-forward"
            tip: qsTr("Forward") + win.keyNote("forward")
            enabled: app.canGoForward
            onClicked: app.navigateForward()
        }
        IconButton {
            iconName: "xqt-close"
            tip: qsTr("Forget these places")
            implicitWidth: 36
            onClicked: app.clearNavigation()
        }
    }
}
