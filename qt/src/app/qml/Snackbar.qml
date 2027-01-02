// Short note at the bottom of the window ("3 pages deleted") with Undo for page operations.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Rectangle {
    id: bar
    property string text
    property bool undoable: false
    /// Another action instead of Undo (e.g. "Copy"), and what it does
    property string actionText: ""
    property var action: null
    /// A second action beside it ("Undo" and "Show")
    property string action2Text: ""
    property var action2: null
    function show(message, canUndo, actionName, actionCall, action2Name, action2Call) {
        text = message
        undoable = canUndo
        actionText = actionName || ""
        action = actionCall || null
        action2Text = action2Name || ""
        action2 = action2Call || null
        visible = true
        hideTimer.restart()
    }
    visible: false
    radius: 8
    color: "#323232"
    implicitHeight: Math.max(48, row.implicitHeight + 16)
    implicitWidth: row.implicitWidth + 32

    RowLayout {
        id: row
        anchors.centerIn: parent
        spacing: 16
        Label {
            objectName: "snackbarText"
            text: bar.text
            color: "#ffffff"
            wrapMode: Text.Wrap  // (a longer note, e.g. where pasted PDF pages are kept)
            Layout.maximumWidth: bar.parent ? Math.max(200, bar.parent.width - 160) : 560
        }
        Button {
            objectName: "snackbarUndo"
            visible: bar.undoable
            text: qsTr("Undo")
            flat: true
            Material.foreground: "#8ab4f8"
            onClicked: {
                app.undoPages()
                bar.visible = false
            }
        }
        Button {
            objectName: "snackbarAction"
            visible: bar.actionText !== "" && !bar.undoable
            text: bar.actionText
            flat: true
            Material.foreground: "#8ab4f8"
            onClicked: {
                const run = bar.action
                bar.visible = false  // (first: the action may have a message of its own)
                if (run) run()
            }
        }
        Button {
            objectName: "snackbarAction2"
            visible: bar.action2Text !== "" && !bar.undoable
            text: bar.action2Text
            flat: true
            Material.foreground: "#8ab4f8"
            onClicked: {
                const run = bar.action2
                bar.visible = false
                if (run) run()
            }
        }
    }
    Timer {
        id: hideTimer
        interval: bar.text.length > 60 || bar.actionText !== "" ? 9000 : 5000  // time to read a longer note
        onTriggered: bar.visible = false
    }
}
