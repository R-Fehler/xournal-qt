// "Comment" and "Send" (qt/docs/features/collections.md) beside a mark that was tapped again
// (qt/docs/features/comments.md): offered then, never while marking. A tap elsewhere closes it, and so do sending with
// the key and another document in the window. A mark that has a comment already selects its card instead (NotePill).
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

Popup {
    id: pill
    property Item canvasItem: canvas
    property var target: app.edit
    parent: Overlay.overlay
    padding: 4
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    function openAt(viewPos) {
        const p = canvasItem.mapToItem(win.contentItem, viewPos.x, viewPos.y)
        x = Math.max(8, Math.min(p.x - implicitWidth / 2, win.width - implicitWidth - 8))
        y = p.y - implicitHeight - 18 < 8 ? p.y + 18 : p.y - implicitHeight - 18
        open()
    }
    Connections {
        target: app.collect
        function onSent() { pill.close() }
    }
    Connections {
        target: app
        function onCurrentTabChanged() { pill.close() }
    }
    background: Rectangle {
        radius: 22
        color: "#ffffff"
        border.width: 1
        border.color: "#d5d8dc"
    }
    contentItem: Row {
        ToolButton {
            objectName: "commentOnMarkButton"
            text: qsTr("Comment")
            icon.source: app.iconUrl("xqt-comment")
            icon.width: 20
            icon.height: 20
            onClicked: { pill.close(); pill.target.commentOnMark() }
        }
        SendButton {
            objectName: "sendMarkButton"
            what: "mark"
            onDone: pill.close()
        }
    }
}
