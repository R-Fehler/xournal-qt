// The library's to-do lists as lists to write in (qt/docs/features/todos.md, "The lists"): rows of a TodoListsModel. In
// the To-dos view every list with its name, a field for a new to-do at the end of each and one for a new list; beside a
// document (`beside`, the sidebar's To-dos tab) only the to-dos linked to it.
// The check box ticks a to-do, a tap on its text edits it in place, the grip at its end drags it to another place (Alt+Up
// and Alt+Down, and the menu, move it without dragging), a chip opens the document it is linked to.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Item {
    id: lists
    /// app.todoLists or app.documentTodos
    required property var rows
    /// Beside a document: narrow, its own link is not shown
    property bool beside: false
    /// What scrolls them (a to-do dragged to its edge scrolls on)
    property Flickable flickable: null
    readonly property bool touch: win.adaptive.touchProfile
    readonly property int rowHeight: touch ? 48 : beside ? 32 : 36
    readonly property bool canWrite: !win.modes.readOnlyOn
    implicitHeight: column.implicitHeight

    /// The row being edited (a to-do's text or a list's name; -1: none)
    property int editing: -1
    property var editor: null  ///< its field
    function edit(row) {
        if (editor) editor.end(true)
        editing = row
    }
    /// (here and not in the field: that is gone once nothing is edited)
    function endEdit(row, ofList, written) {
        editor = null
        editing = -1
        if (written === "") return
        if (ofList) rows.renameList(row, written)
        else rows.setText(row, written)
    }
    /// Write a new to-do now (the "+" of the sidebar's section)
    function startNew() {
        const entry = repeater.itemAt(rows.firstAddRow())
        if (entry && entry.item) entry.item.write()
    }
    function dueText(due) {
        const d = new Date(due + "T00:00:00")
        if (isNaN(d.getTime())) return due
        const today = new Date()
        today.setHours(0, 0, 0, 0)
        const days = Math.round((d.getTime() - today.getTime()) / 86400000)
        if (days === 0) return qsTr("Today")
        if (days === 1) return qsTr("Tomorrow")
        if (days === -1) return qsTr("Yesterday")
        if (days > 1 && days < 7) return d.toLocaleDateString(Qt.locale(), "dddd")
        return d.toLocaleDateString(Qt.locale(), Locale.ShortFormat)
    }
    function removeTodo(row) {
        if (rows.remove(row)) snackbar.show(qsTr("To-do deleted"), false, qsTr("Undo"), function() { app.undoTodoChange() })
    }

    // --- dragging a to-do ---
    property int dragged: -1
    /// The row it would go before (-1: nowhere)
    property int dropRow: -1
    property real dragY: 0  ///< in the window
    function dragTo(sceneY) {
        dragY = sceneY
        const y = column.mapFromItem(null, 0, sceneY).y
        let to = repeater.count
        for (let i = 0; i < repeater.count; ++i) {
            const it = repeater.itemAt(i)
            if (it && y < it.y + it.height / 2) { to = i; break }
        }
        dropRow = to !== dragged && to !== dragged + 1 && rows.canMoveTo(dragged, to) ? to : -1
    }
    function endDrag(drop) {
        const from = dragged, to = dropRow
        dragged = -1
        dropRow = -1
        if (drop && from >= 0 && to >= 0) rows.moveTo(from, to)
    }
    Timer {
        interval: 16
        repeat: true
        running: lists.dragged >= 0 && lists.flickable !== null
        onTriggered: {
            const f = lists.flickable
            const y = f.mapFromItem(null, 0, lists.dragY).y
            const by = y < 40 ? -Math.min(12, (40 - y) / 3) : y > f.height - 40 ? Math.min(12, (y - f.height + 40) / 3) : 0
            if (by === 0) return
            const to = Math.max(f.originY, Math.min(f.originY + Math.max(0, f.contentHeight - f.height), f.contentY + by))
            if (to !== f.contentY) { f.contentY = to; lists.dragTo(lists.dragY) }
        }
    }

    Column {
        id: column
        width: lists.width
        Repeater {
            id: repeater
            model: lists.rows
            delegate: Loader {
                id: entry
                required property int index
                required property string kind
                required property string path
                required property string text
                required property string editText
                required property bool done
                required property string due
                required property string dueState
                required property var links
                required property int depth
                required property int list
                required property bool empty
                width: column.width
                visible: lists.canWrite || (kind !== "add" && kind !== "addList")
                height: visible && item ? item.implicitHeight : 0
                opacity: lists.dragged === index ? 0.4 : 1
                sourceComponent: kind === "todo" ? todoRow : kind === "list" ? nameRow : kind === "file" ? fileRow : newRow

                // --- a folder's lists (there are several files) ---
                Component {
                    id: fileRow
                    AbstractButton {
                        objectName: "todoFile"
                        implicitHeight: 42
                        Accessible.name: entry.text
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Open the lists as a text")
                        ToolTip.delay: 600
                        onClicked: app.openPath(entry.path)
                        contentItem: RowLayout {
                            spacing: 8
                            Image {
                                Layout.leftMargin: 6
                                Layout.topMargin: 8
                                source: app.iconUrl("xqt-folder")
                                sourceSize.width: 18
                                sourceSize.height: 18
                            }
                            Label {
                                objectName: "todoFileName"
                                Layout.fillWidth: true
                                Layout.topMargin: 8
                                text: entry.text
                                elide: Text.ElideMiddle
                                font.pixelSize: lists.beside ? 13 : 15
                                font.weight: Font.DemiBold
                                color: "#3c4043"
                            }
                        }
                    }
                }
                // --- a list's name ---
                Component {
                    id: nameRow
                    Item {
                        objectName: "todoList"
                        implicitHeight: lists.beside ? 28 : 44
                        RowLayout {
                            anchors.fill: parent
                            anchors.topMargin: lists.beside ? 4 : 10
                            anchors.leftMargin: 10
                            Label {
                                objectName: "todoListName"
                                visible: lists.editing !== entry.index
                                text: entry.text
                                Layout.fillWidth: true
                                elide: Text.ElideRight
                                font.pixelSize: lists.beside ? 12 : 14
                                font.weight: Font.DemiBold
                                color: lists.beside ? "#5f6368" : "#202124"
                                TapHandler { enabled: lists.canWrite && !lists.beside; onTapped: lists.edit(entry.index) }
                            }
                            Loader {
                                active: lists.editing === entry.index
                                visible: active
                                Layout.fillWidth: true
                                sourceComponent: EditField {
                                    objectName: "todoListNameField"
                                    initial: entry.editText
                                    row: entry.index
                                    ofList: true
                                }
                            }
                            IconButton {
                                objectName: "removeTodoList"
                                visible: entry.empty && lists.canWrite && !lists.beside && lists.editing !== entry.index
                                iconName: "xqt-close"
                                tip: qsTr("Remove this list")
                                label: tip
                                implicitWidth: 34; implicitHeight: 34
                                icon.width: 16; icon.height: 16
                                onClicked: lists.rows.removeList(entry.index)
                            }
                        }
                    }
                }
                // --- a to-do ---
                Component {
                    id: todoRow
                    Item {
                        id: row
                        objectName: "listTodoRow"
                        implicitHeight: Math.max(lists.rowHeight, content.implicitHeight + 6)
                        activeFocusOnTab: true
                        Accessible.role: Accessible.ListItem
                        Accessible.name: entry.text
                        Keys.onPressed: function(event) {
                            const step = event.key === Qt.Key_Up ? -1 : event.key === Qt.Key_Down ? 1 : 0
                            if (step !== 0 && (event.modifiers & Qt.AltModifier) && lists.canWrite) {
                                lists.rows.moveBy(entry.index, step)
                            } else if ((event.key === Qt.Key_Return || event.key === Qt.Key_F2) && lists.canWrite) {
                                lists.edit(entry.index)
                            } else if (event.key === Qt.Key_Space && lists.canWrite) {
                                lists.rows.setDone(entry.index, !entry.done)
                            } else {
                                return
                            }
                            event.accepted = true
                        }
                        Rectangle {
                            anchors.fill: parent
                            radius: 8
                            color: row.activeFocus ? "#e0e3f5" : hover.hovered ? (lists.beside ? "#e1e4e8" : "#e8eaed") : "transparent"
                        }
                        HoverHandler { id: hover }
                        TapHandler {
                            acceptedButtons: Qt.RightButton
                            onTapped: function(point) { rowMenu.openFor(entry, row, point.position) }
                        }
                        TapHandler {
                            enabled: lists.editing !== entry.index
                            onTapped: if (lists.canWrite) lists.edit(entry.index)
                            onLongPressed: rowMenu.openFor(entry, row, point.position)
                        }
                        RowLayout {
                            id: content
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.leftMargin: Math.min(3, entry.depth) * 20
                            anchors.rightMargin: lists.beside ? 6 : 14  // (clear of the scroll bar)
                            spacing: 2
                            CheckBox {
                                objectName: "listTodoCheck"
                                Layout.preferredHeight: lists.rowHeight
                                padding: lists.touch ? 6 : 2
                                checked: entry.done
                                enabled: lists.canWrite
                                onClicked: lists.rows.setDone(entry.index, checked)
                                Accessible.name: entry.done ? qsTr("Mark as open") : qsTr("Mark as done")
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    objectName: "listTodoText"
                                    visible: lists.editing !== entry.index
                                    Layout.fillWidth: true
                                    text: entry.text
                                    wrapMode: Text.Wrap
                                    maximumLineCount: 6
                                    elide: Text.ElideRight
                                    font.pixelSize: lists.beside ? 13 : 14
                                    font.strikeout: entry.done
                                    color: entry.done ? "#80868b" : "#202124"
                                }
                                Loader {
                                    active: lists.editing === entry.index
                                    visible: active
                                    Layout.fillWidth: true
                                    sourceComponent: EditField {
                                        objectName: "listTodoField"
                                        initial: entry.editText
                                        row: entry.index
                                    }
                                }
                                // The documents it is linked to
                                Flow {
                                    Layout.fillWidth: true
                                    spacing: 4
                                    visible: lists.editing !== entry.index && chips.count > 0
                                    Repeater {
                                        id: chips
                                        model: entry.links.filter(function(l) { return !l.here })
                                        delegate: AbstractButton {
                                            id: chip
                                            required property var modelData
                                            objectName: "todoLink"
                                            implicitHeight: lists.touch ? 32 : 22
                                            Accessible.name: qsTr("Open %1").arg(modelData.title)
                                            onClicked: app.openLinkOf(entry.path, modelData.target)
                                            background: Rectangle {
                                                radius: height / 2
                                                color: chip.pressed ? "#c2d7f7" : chip.hovered ? "#d2e3fc" : "#e8f0fe"
                                            }
                                            contentItem: RowLayout {
                                                spacing: 4
                                                Image {
                                                    Layout.leftMargin: 8
                                                    source: app.iconUrl("xqt-link")
                                                    sourceSize.width: 12
                                                    sourceSize.height: 12
                                                }
                                                Label {
                                                    Layout.rightMargin: 8
                                                    Layout.maximumWidth: Math.max(60, content.width - 110)
                                                    text: chip.modelData.title
                                                    elide: Text.ElideMiddle
                                                    font.pixelSize: 12
                                                    color: "#1a56b0"
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                            DueLabel {
                                objectName: "listTodoDue"
                                visible: entry.due !== "" && lists.editing !== entry.index
                                text: lists.dueText(entry.due)
                                state: entry.done ? "" : entry.dueState
                            }
                            // The grip: a drag moves the to-do
                            Item {
                                objectName: "todoGrip"
                                visible: lists.canWrite
                                opacity: lists.touch || hover.hovered || lists.dragged === entry.index ? 0.7 : 0
                                Layout.preferredWidth: lists.touch ? 40 : 24
                                Layout.preferredHeight: lists.rowHeight
                                Image {
                                    anchors.centerIn: parent
                                    source: app.iconUrl("xqt-grip")
                                    sourceSize.width: 16
                                    sourceSize.height: 16
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                                    preventStealing: true  // (the list below does not scroll with it)
                                    property real startY: 0
                                    onPressed: function(mouse) { startY = mouse.y }
                                    onPositionChanged: function(mouse) {
                                        if (lists.dragged < 0) {
                                            if (Math.abs(mouse.y - startY) < 6) return
                                            if (lists.editor) lists.editor.end(true)
                                            lists.dragged = entry.index
                                        }
                                        lists.dragTo(mapToItem(null, 0, mouse.y).y)
                                    }
                                    onReleased: lists.endDrag(true)
                                    onCanceled: lists.endDrag(false)
                                }
                            }
                        }
                    }
                }
                // --- a new to-do, or a new list ---
                Component {
                    id: newRow
                    Item {
                        id: fresh
                        readonly property bool forList: entry.kind === "addList"
                        objectName: forList ? "newTodoList" : "newTodo"
                        implicitHeight: lists.rowHeight + (forList ? 6 : 0)
                        function write() { field.forceActiveFocus() }
                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 8
                            anchors.rightMargin: 8
                            spacing: 6
                            Image {
                                source: app.iconUrl("xqt-plus")
                                sourceSize.width: 18
                                sourceSize.height: 18
                                opacity: field.activeFocus ? 1 : 0.6
                                TapHandler { onTapped: fresh.write() }
                            }
                            TextInput {
                                id: field
                                objectName: fresh.forList ? "newTodoListField" : "newTodoField"
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                verticalAlignment: TextInput.AlignVCenter
                                clip: true
                                selectByMouse: true
                                activeFocusOnTab: true
                                font.pixelSize: lists.beside ? 13 : 14
                                color: "#202124"
                                selectionColor: Material.accentColor
                                Accessible.name: hint.text
                                // (it stays, for the next one)
                                onAccepted: {
                                    const written = text
                                    if (written.trim() === "") return
                                    if (fresh.forList ? lists.rows.addList(entry.index, written) : lists.rows.add(entry.index, written)) text = ""
                                }
                                Keys.onEscapePressed: { text = ""; focus = false }
                                Label {
                                    id: hint
                                    anchors.fill: parent
                                    verticalAlignment: Text.AlignVCenter
                                    visible: field.text === "" && field.preeditText === ""
                                    text: fresh.forList ? qsTr("New list") : lists.beside ? qsTr("Add a to-do for this document")
                                                                                         : qsTr("Add a to-do")
                                    elide: Text.ElideRight
                                    font: field.font
                                    color: "#6b6f75"
                                }
                                HoverHandler { cursorShape: Qt.IBeamCursor }
                            }
                        }
                        Rectangle {
                            visible: field.activeFocus
                            anchors.bottom: parent.bottom
                            x: 32
                            width: parent.width - 40
                            height: 2
                            color: Material.accentColor
                        }
                    }
                }
            }
        }
    }
    // The text of a row while it is edited: Enter or another place keeps it, Esc does not
    component EditField: TextField {
        required property string initial
        required property int row
        property bool ofList: false  ///< a list's name, not a to-do
        property bool ended: false
        text: initial
        font.pixelSize: lists.beside ? 13 : 14
        topPadding: 6
        bottomPadding: 6
        leftPadding: 6
        selectByMouse: true
        Component.onCompleted: { lists.editor = this; forceActiveFocus(); cursorPosition = text.length }
        // (once: the row may be made anew by what is written)
        function end(keep) {
            if (ended) return
            ended = true
            const written = text.trim()
            lists.endEdit(row, ofList, keep && written !== initial ? written : "")
        }
        onAccepted: end(true)
        onActiveFocusChanged: if (!activeFocus) end(true)
        Keys.onEscapePressed: end(false)
    }
    // Where the dragged to-do goes
    Rectangle {
        objectName: "todoDropLine"
        visible: lists.dropRow >= 0
        x: 8
        width: parent.width - 16
        height: 3
        radius: 1.5
        color: Material.accentColor
        y: {
            const it = lists.dropRow >= 0 ? repeater.itemAt(lists.dropRow) : null
            return (it ? it.y : column.height) - 1.5
        }
    }

    AdaptiveMenu {
        id: rowMenu
        objectName: "listTodoMenu"
        property int row: -1
        property bool done: false
        property var links: []
        property string path: ""
        property int list: 0
        property bool hasDue: false
        property var others: []  ///< the file's other lists
        title: ""
        function openFor(entry, item, pos) {
            row = entry.index; done = entry.done; links = entry.links; path = entry.path; list = entry.list
            hasDue = entry.due !== ""
            title = entry.text
            others = lists.rows.listsOf(row).filter(function(l) { return l.list !== entry.list })
            openMenu(pos, item)
        }
        AdaptiveMenuItem {
            text: qsTr("Edit")
            offered: lists.canWrite
            onTriggered: lists.edit(rowMenu.row)
        }
        AdaptiveMenuItem {
            objectName: "linkTodoItem"
            text: qsTr("Link to a document…")
            offered: lists.canWrite
            onTriggered: { const row = rowMenu.row; quickSwitcher.pick(qsTr("Link the to-do to"), function(path) { lists.rows.link(row, path) }) }
        }
        Repeater {
            model: lists.canWrite ? rowMenu.links : []
            delegate: AdaptiveMenuItem {
                required property var modelData
                objectName: "unlinkTodoItem"
                text: qsTr("Remove the link to “%1”").arg(modelData.title)
                onTriggered: lists.rows.unlink(rowMenu.row, modelData.target)
            }
        }
        AdaptiveMenuItem {
            objectName: "todoUpItem"
            text: qsTr("Move up")
            offered: lists.canWrite
            onTriggered: lists.rows.moveBy(rowMenu.row, -1)
        }
        AdaptiveMenuItem {
            objectName: "todoDownItem"
            text: qsTr("Move down")
            offered: lists.canWrite
            onTriggered: lists.rows.moveBy(rowMenu.row, 1)
        }
        Repeater {
            model: lists.canWrite ? rowMenu.others : []
            delegate: AdaptiveMenuItem {
                required property var modelData
                objectName: "todoToListItem"
                text: qsTr("Move to “%1”").arg(modelData.name)
                onTriggered: lists.rows.moveToList(rowMenu.row, modelData.list)
            }
        }
        AdaptiveMenuItem {
            text: qsTr("Add to calendar")
            offered: rowMenu.hasDue
            onTriggered: app.addTodoToCalendar(lists.rows.get(rowMenu.row))
        }
        AdaptiveMenuItem {
            text: qsTr("Open the lists as a text")
            onTriggered: app.openPath(rowMenu.path)
        }
        AdaptiveMenuItem {
            objectName: "removeTodoItem"
            text: qsTr("Delete")
            offered: lists.canWrite
            onTriggered: lists.removeTodo(rowMenu.row)
        }
    }
}
