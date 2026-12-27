// The to-dos of the current document in the sidebar beside it (qt/docs/features/todos.md, "Beside a document"): those of
// the library's lists with a link to it. One written here gets the link by itself and is in the To-dos view as well.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

Item {
    id: side
    readonly property var todos: app.documentTodos
    /// It has a file a link can lead to
    readonly property bool saved: app.documentFile !== ""
    Binding { target: side.todos; property: "linkedTo"; value: app.documentFile }
    Binding { target: side.todos; property: "active"; value: side.visible && side.saved && !app.homeVisible }

    Flickable {
        id: flick
        anchors.fill: parent
        anchors.leftMargin: 4
        anchors.rightMargin: 4
        visible: side.saved
        clip: true
        contentWidth: width
        contentHeight: body.implicitHeight
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}
        TouchpadMomentum { flickable: flick }
        Column {
            id: body
            width: flick.width
            TodoLists {
                objectName: "documentTodoLists"
                width: parent.width
                rows: side.todos
                beside: true
                flickable: flick
            }
            Button {
                objectName: "documentTodosDone"
                visible: side.todos.doneCount > 0
                flat: true
                font.pixelSize: 12
                text: side.todos.showDone ? qsTr("Hide done ones") : qsTr("Show done ones (%1)").arg(side.todos.doneCount)
                onClicked: side.todos.showDone = !side.todos.showDone
            }
            Label {
                objectName: "documentTodosHint"
                visible: side.todos.total === 0
                width: parent.width
                padding: 10
                wrapMode: Text.Wrap
                font.pixelSize: 12
                color: "#6b6f75"
                text: qsTr("No to-do is linked to this document. One you add here is, and is listed with all others in the library's To-dos.")
            }
        }
    }
    Label {
        visible: !side.saved
        width: parent.width
        padding: 14
        wrapMode: Text.Wrap
        color: "#6b6f75"
        text: qsTr("Save the document to add to-dos for it.")
    }
}
