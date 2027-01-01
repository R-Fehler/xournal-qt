// All changes of a source, over its text (qt/docs/features/text-changes.md): since it was saved or since it was opened,
// in one column or old and new beside each other, each to go to or to undo. To read: writing is done in the text.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import XournalQt.Shell

FocusScope {
    id: view
    /// The source editor it lies over (SourceEditor.qml)
    required property var host
    readonly property var changes: host.document.changes
    readonly property string namePrefix: host.namePrefix
    /// What it compares with (SourceChanges::Base), and the change one is at
    property int base: 0
    property int hunk: -1
    readonly property int hunks: base === 2 ? changes.sinceCommitted : base === 1 ? changes.sinceOpened : changes.unsaved
    /// Old and new beside each other: where there is room and it is wanted
    readonly property bool roomForTwo: width >= 760
    readonly property bool beside: roomForTwo && app.editor.changesBeside
    readonly property bool narrow: width < 560
    readonly property int target: win.adaptive.touchProfile ? 44 : 32
    signal closed()
    /// To this place in the text
    signal wanted(int position)

    function begin(position) {
        if (app.git !== null) app.git.compareWithCommit(host.document)
        base = changes.latest.base
        go(rows.hunkNear(position))
        forceActiveFocus()
    }
    /// The change `to` is the current one, in view
    function go(to) {
        hunk = hunks === 0 ? -1 : (to + hunks) % hunks
        const row = rows.rowOf(hunk)
        if (row < 0) return
        list.positionViewAtIndex(Math.max(0, row - 3), ListView.Beginning)
        list.returnToBounds()
    }
    function goNext(by) { go(hunk < 0 ? 0 : hunk + by) }
    function openInText(number) { if (number >= 0) view.wanted(changes.positionOf(base, number)) }
    function undo(number) {
        const y = list.contentY - list.originY
        changes.undo(base, number)
        hunk = hunks === 0 ? -1 : Math.min(number, hunks - 1)
        list.contentY = list.originY + y
        list.returnToBounds()
    }

    /// The command on these keys that is done here
    function commandOf(event) {
        const command = app.editor.commandOn(event.key, event.modifiers)
        return ["changes", "nextChange", "previousChange", "undoChange", "zoomIn", "zoomOut", "zoomReset"].indexOf(command) >= 0 ? command : ""
    }
    readonly property var plain: [Qt.Key_Escape, Qt.Key_Up, Qt.Key_Down, Qt.Key_PageUp, Qt.Key_PageDown, Qt.Key_Home,
                                  Qt.Key_End, Qt.Key_Return, Qt.Key_Enter]
    Keys.onShortcutOverride: function(event) { event.accepted = commandOf(event) !== "" || (!event.modifiers && plain.indexOf(event.key) >= 0) }
    Keys.onPressed: function(event) {
        event.accepted = true
        switch (commandOf(event)) {
        case "changes": view.closed(); return
        case "nextChange": goNext(1); return
        case "previousChange": goNext(-1); return
        case "undoChange": if (hunk >= 0 && host.document.editable) undo(hunk); return
        case "zoomIn": app.editor.zoom(1); return
        case "zoomOut": app.editor.zoom(-1); return
        case "zoomReset": app.editor.zoom(0); return
        }
        const scrollBy = function(by) { list.contentY += by; list.returnToBounds() }
        switch (event.key) {
        case Qt.Key_Escape: view.closed(); return
        case Qt.Key_Up: scrollBy(-40); return
        case Qt.Key_Down: scrollBy(40); return
        case Qt.Key_PageUp: scrollBy(-0.9 * list.height); return
        case Qt.Key_PageDown: scrollBy(0.9 * list.height); return
        case Qt.Key_Home: list.positionViewAtBeginning(); return
        case Qt.Key_End: list.positionViewAtEnd(); return
        case Qt.Key_Return:
        case Qt.Key_Enter: openInText(hunk); return
        }
        event.accepted = false
    }

    ChangeRows {
        id: rows
        document: view.host.document
        base: view.base
        beside: view.beside
    }
    // (presses do not go to the text below)
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; hoverEnabled: true; onWheel: function(w) { w.accepted = true } }
    Rectangle { anchors.fill: parent; color: "#ffffff" }

    component Choice: AbstractButton {
        id: choice
        property int value
        property int number
        checked: view.base === value
        focusPolicy: Qt.TabFocus
        implicitHeight: view.target - 4
        leftPadding: 12; rightPadding: 12
        onClicked: { view.base = value; view.go(rows.hunkNear(view.host.area.cursorPosition)) }
        contentItem: Label {
            verticalAlignment: Text.AlignVCenter
            font.pixelSize: 13
            font.weight: choice.checked ? Font.DemiBold : Font.Normal
            color: choice.checked ? "#174ea6" : "#5f6368"
            text: choice.text + (choice.number > 0 ? "  " + choice.number : "")
        }
        background: Rectangle {
            radius: height / 2
            color: choice.checked ? "#e1ebfd" : choice.hovered ? "#f1f3f4" : "transparent"
        }
    }
    component Tool: IconButton {
        implicitWidth: view.target; implicitHeight: view.target
        icon.width: 20; icon.height: 20
    }

    Rectangle {
        id: header
        width: parent.width
        height: bar.implicitHeight + 8
        color: "#f8f9fa"
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: "#dfe2e6" }
        GridLayout {
            id: bar
            anchors { left: parent.left; right: parent.right; leftMargin: 8; rightMargin: 4; verticalCenter: parent.verticalCenter }
            columns: view.narrow ? 1 : 2
            rowSpacing: 0
            columnSpacing: 8
            RowLayout {
                Layout.fillWidth: view.narrow
                spacing: 4
                Choice { objectName: view.namePrefix + "ChangesSaved"; value: 0; number: view.changes.unsaved; text: qsTr("Not saved yet") }
                Choice { objectName: view.namePrefix + "ChangesOpened"; value: 1; number: view.changes.sinceOpened; text: qsTr("Since opening") }
                Choice {
                    objectName: view.namePrefix + "ChangesCommitted"
                    visible: view.changes.hasCommitted
                    value: 2; number: view.changes.sinceCommitted
                    text: view.narrow ? qsTr("Commit") : qsTr("Since the last commit")
                }
                Item { Layout.fillWidth: true; visible: view.narrow }
                Tool {
                    visible: view.narrow
                    iconName: "xqt-close"; label: qsTr("Close"); tip: qsTr("Back to the text (Esc)")
                    onClicked: view.closed()
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 2
                Label {
                    objectName: view.namePrefix + "ChangesCount"
                    Layout.leftMargin: 8
                    visible: view.hunks > 0
                    font.pixelSize: 13
                    textFormat: Text.StyledText
                    readonly property var sum: { view.changes.latest; return view.changes.summary(view.base) }
                    text: "<font color='#0b6b2c'>+" + sum.added + "</font>&nbsp;&nbsp;<font color='#b3261e'>−" + sum.removed + "</font>"
                }
                Item { Layout.fillWidth: true }
                Label {
                    objectName: view.namePrefix + "ChangesPlace"
                    visible: view.hunks > 0
                    font.pixelSize: 12
                    color: "#5f6368"
                    text: qsTr("%1 of %2").arg(view.hunk + 1).arg(view.hunks)
                }
                Tool {
                    objectName: view.namePrefix + "ChangesPrevious"
                    enabled: view.hunks > 0
                    iconName: "xqt-chevron-up"; label: qsTr("Previous change"); tip: label
                    onClicked: view.goNext(-1)
                }
                Tool {
                    objectName: view.namePrefix + "ChangesNext"
                    enabled: view.hunks > 0
                    iconName: "xqt-chevron-down"; label: qsTr("Next change"); tip: label
                    onClicked: view.goNext(1)
                }
                Tool {
                    objectName: view.namePrefix + "ChangesBeside"
                    visible: view.roomForTwo
                    iconName: "xqt-columns"
                    checked: app.editor.changesBeside
                    label: qsTr("Side by side"); tip: qsTr("Old and new side by side")
                    onClicked: { const at = view.hunk; app.editor.changesBeside = !app.editor.changesBeside; view.go(at) }
                }
                Tool {
                    objectName: view.namePrefix + "ChangesUndoAll"
                    visible: view.host.document.editable
                    enabled: view.hunks > 0
                    iconName: "xopp-edit-undo"
                    label: qsTr("Undo all changes")
                    tip: view.base === 2 ? qsTr("The text of the last commit (can be undone)") : view.base === 1 ? qsTr("The text as it was opened (can be undone)") : qsTr("The text as it was saved (can be undone)")
                    onClicked: { view.changes.undoAll(view.base); view.hunk = view.hunks > 0 ? 0 : -1 }
                }
                Tool {
                    objectName: view.namePrefix + "ChangesClose"
                    visible: !view.narrow
                    iconName: "xqt-close"; label: qsTr("Close"); tip: qsTr("Back to the text (Esc)")
                    onClicked: view.closed()
                }
            }
        }
    }

    FontMetrics { id: letters; font: view.host.area.font }
    ListView {
        id: list
        objectName: view.namePrefix + "ChangesList"
        anchors { top: header.bottom; left: parent.left; right: parent.right; bottom: parent.bottom }
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        cacheBuffer: 400
        model: rows
        ScrollBar.vertical: ScrollBar {}
        TouchpadMomentum { flickable: list }
        delegate: ChangeLine {
            id: row
            width: list.width
            z: begins ? 1 : 0
            two: view.beside
            narrow: view.narrow
            namePrefix: view.namePrefix
            textFont: view.host.area.font
            numberWidth: letters.advanceWidth("0") * Math.max(3, String(view.host.area.lineCount).length) + 6
            current: hunk >= 0 && hunk === view.hunk
            keepFree: begins ? buttons.width + 4 : 0
            onUnfolded: rows.unfold(index)
            TapHandler {
                enabled: row.hunk >= 0
                onTapped: view.hunk = row.hunk
                onDoubleTapped: view.openInText(row.hunk)
            }
            Row {
                id: buttons
                visible: row.begins
                anchors.right: parent.right
                anchors.rightMargin: 10
                Repeater {
                    model: row.begins ? (view.host.document.editable ? ["go", "undo"] : ["go"]) : []
                    IconButton {
                        required property string modelData
                        readonly property bool undoes: modelData === "undo"
                        objectName: view.namePrefix + (undoes ? "ChangeUndo" : "ChangeGo") + row.hunk
                        implicitWidth: win.adaptive.touchProfile ? 40 : 26
                        implicitHeight: win.adaptive.touchProfile ? 34 : 22
                        padding: 0
                        icon.width: 16; icon.height: 16
                        iconName: undoes ? "xopp-edit-undo" : "xqt-arrow-right"
                        label: undoes ? qsTr("Undo this change") : qsTr("Go to it in the text")
                        tip: label
                        onClicked: if (undoes) view.undo(row.hunk); else view.openInText(row.hunk)
                    }
                }
            }
        }
    }
    Label {
        objectName: view.namePrefix + "ChangesNone"
        visible: view.hunks === 0
        anchors.centerIn: list
        width: Math.min(360, list.width - 40)
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        color: "#5f6368"
        text: view.base === 2 ? qsTr("Nothing was changed since the last commit.") : view.base === 1 ? qsTr("Nothing was changed since the file was opened.") : qsTr("Everything is saved.")
    }
}
