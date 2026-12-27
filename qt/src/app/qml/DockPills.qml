// xournal-qt: part of the main window (Main.qml), a direct child of it there: its z, anchors and parent are the
// window's.
//
// A phone held upright (qt/docs/features/adaptive-layout.md, "The phone chrome"): the dock's whole width goes to the
// tools, and what it held besides them floats over the page's lower corners as two small, see-through pills (the
// author, 2026-12-16: "make the undo and redo arrows and the grid semi transparent small pills (left undo/redo, right
// grid), and have the full bottom bar width for tools"):
//   left:  undo | redo
//   right: the document's mode (a tap: the next one, DocModeButton.qml) | the page number (a tap: all pages)
// While a pen or a finger is on the page they fade almost away (`inking`), so they neither hide the writing nor take a
// palm's touch near the edge; they come back when it lifts.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Item {
    id: pills
    objectName: "dockPills"
    anchors.fill: canvas
    // Only the pills take presses: the page around them is the canvas's (DocumentCanvasItem::claims looks through it)
    property bool inputTransparent: true
    /// A pen or a finger is on the page (Main.qml: the canvas's passive point handler)
    property bool inking: false
    readonly property bool shown: win.layout.dockPills && !pageGrid.visible && !contentsOverview.visible
                                  && !win.modes.hudHidden
    visible: shown
    signal pagesRequested()

    component PillPane: Pane {
        padding: 2
        property color tint: "#c8fafafa"  // (see-through: the page shows under it)
        property color edge: "#30000000"
        opacity: pills.inking ? 0.12 : 1
        Behavior on opacity { NumberAnimation { duration: 150 } }
        Material.foreground: "#303030"
        background: Rectangle {
            radius: height / 2
            color: parent.tint
            border.width: 1
            border.color: parent.edge
            Behavior on color { ColorAnimation { duration: 150 } }
        }
    }

    PillPane {
        id: undoPill
        objectName: "dockUndoPill"
        visible: win.modes.docMode !== "read"  // (read only: nothing to undo)
        anchors.left: parent.left
        anchors.leftMargin: 10 + Math.max(0, win.layout.canvasControlsLeft - canvas.x)
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 10
        RowLayout {
            spacing: 0
            IconButton {
                objectName: "dockPillUndo"
                implicitWidth: 44; implicitHeight: 40
                icon.width: 20; icon.height: 20
                iconName: "xopp-edit-undo"
                label: qsTr("Undo")
                tip: win.withKeys(qsTr("Undo"), "undo")
                enabled: app.canUndo
                onClicked: app.undo()
            }
            IconButton {
                objectName: "dockPillRedo"
                implicitWidth: 44; implicitHeight: 40
                icon.width: 20; icon.height: 20
                iconName: "xopp-edit-redo"
                label: qsTr("Redo")
                tip: win.withKeys(qsTr("Redo"), "redo")
                enabled: app.canRedo
                onClicked: app.redo()
            }
        }
    }
    PillPane {
        id: pagePill
        objectName: "dockPagePill"
        // (the mode's hue, as the view pill takes it, see-through as the pills are: ink warm, text blue, read none)
        readonly property string mode: win.modes.docModeOffered ? win.modes.docMode : "read"
        tint: mode === "ink" ? "#c8fdeceb" : mode === "text" ? "#c8e4eefc" : "#c8fafafa"
        edge: mode === "read" ? "#30000000" : win.modes.docModeEdge(mode)
        anchors.right: parent.right
        anchors.rightMargin: 10 + Math.max(0, canvas.x + canvas.width - win.layout.canvasControlsRight)
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 10
        RowLayout {
        spacing: 0
        DocModeButton {
            objectName: "dockPillMode"
            visible: win.modes.docModeOffered
        }
        ToolButton {
            objectName: "dockPillPage"
            implicitHeight: 40
            leftPadding: 12
            rightPadding: 12
            focusPolicy: Qt.NoFocus
            text: app.pageNumber + " / " + app.pageCount
            font.pixelSize: 14
            Accessible.name: qsTr("All pages")
            ToolTip.visible: hovered
            ToolTip.text: qsTr("All pages, the contents and the zoom") + win.keyNote("pageGrid")
            ToolTip.delay: 600
            onClicked: pills.pagesRequested()
        }
        }
    }
}
