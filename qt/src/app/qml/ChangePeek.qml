// One change of a source at its place in the text, under its lines (qt/docs/features/text-changes.md): what was there
// and what is there now, to undo, and to the next one. Opened at a bar in the margin; part of SourceEditor.qml's text.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import XournalQt.Shell

Popup {
    id: peek
    required property var host
    readonly property var area: host.area
    readonly property var changes: host.document ? host.document.changes : null
    /// Which change (SourceChanges::Base, its number)
    property int base: 0
    property int hunk: -1
    /// How much of the text is in view
    property real viewHeight: 400
    readonly property int target: win.adaptive.touchProfile ? 42 : 28
    property double closedAt: 0
    /// The one shown last
    property int shownBase: 0
    property int shownHunk: -1
    signal listWanted()

    /// {base, hunk} (SourceChanges::at, next)
    function show(change) {
        if (!change || change.hunk === undefined) return false
        base = change.base
        hunk = change.hunk
        shownBase = base
        shownHunk = hunk
        place()
        open()
        return true
    }
    function place() {
        const end = changes.endOf(base, hunk)
        const r = area.positionToRectangle(Math.max(0, end))
        y = end < 0 ? r.y : r.y + r.height + 2
    }
    function toNext(backward) {
        const next = changes.next(changes.positionOf(base, hunk), backward)
        if (next.hunk === undefined) return
        host.goTo(next.position)
        show(next)
    }
    onClosed: { closedAt = Date.now(); hunk = -2 }
    Connections {
        target: peek.visible ? peek.changes : null
        // (written on: the change that is there now)
        function onChanged() {
            const c = peek.changes.at(host.lineOfCursor())
            if (c.hunk === undefined) peek.close()
            else Qt.callLater(peek.show, c)
        }
    }

    objectName: host.namePrefix + "ChangePeek"
    focus: false
    enter: null
    exit: null
    closePolicy: Popup.CloseOnPressOutside
    padding: 1
    x: 2
    width: Math.min(860, area.width - 8)
    background: Rectangle {
        color: "#ffffff"
        radius: 6
        border.color: peek.base !== 0 ? "#34a853" : "#f29900"
    }
    ChangeRows {
        id: rows
        document: peek.visible && peek.host.document ? peek.host.document : null
        base: peek.base
        only: peek.hunk
    }
    FontMetrics { id: letters; font: peek.area.font }
    component Tool: IconButton {
        implicitWidth: peek.target + 4; implicitHeight: peek.target
        padding: 0
        icon.width: 18; icon.height: 18
        focusPolicy: Qt.NoFocus
    }
    contentItem: Column {
        RowLayout {
            width: parent.width
            spacing: 0
            Label {
                Layout.fillWidth: true
                Layout.leftMargin: 10
                elide: Text.ElideRight
                font.pixelSize: 12
                color: "#5f6368"
                text: peek.base === 2 ? qsTr("Saved, not committed yet") : peek.base === 1 ? qsTr("Saved since the file was opened") : qsTr("Not saved yet")
            }
            Tool {
                objectName: peek.host.namePrefix + "PeekUndo"
                visible: !peek.area.readOnly
                iconName: "xopp-edit-undo"; label: qsTr("Undo this change"); tip: label
                onClicked: { const b = peek.base, h = peek.hunk; peek.close(); peek.changes.undo(b, h) }
            }
            Tool {
                objectName: peek.host.namePrefix + "PeekCopy"
                visible: peek.base >= 0 && peek.hunk >= 0 && peek.changes !== null && peek.changes.oldText(peek.base, peek.hunk) !== ""
                iconName: "xqt-copy"; label: qsTr("Copy the old text"); tip: label
                onClicked: { peek.changes.copyOldText(peek.base, peek.hunk); peek.close() }
            }
            Tool {
                objectName: peek.host.namePrefix + "PeekPrevious"
                iconName: "xqt-chevron-up"; label: qsTr("Previous change"); tip: label
                onClicked: peek.toNext(true)
            }
            Tool {
                objectName: peek.host.namePrefix + "PeekNext"
                iconName: "xqt-chevron-down"; label: qsTr("Next change"); tip: label
                onClicked: peek.toNext(false)
            }
            Tool {
                objectName: peek.host.namePrefix + "PeekAll"
                iconName: "xqt-compare"; label: qsTr("All changes"); tip: label
                onClicked: { peek.close(); peek.listWanted() }
            }
            Tool {
                iconName: "xqt-close"; label: qsTr("Close"); tip: label
                onClicked: peek.close()
            }
        }
        ListView {
            id: list
            objectName: peek.host.namePrefix + "PeekLines"
            width: parent.width
            height: Math.min(contentHeight, Math.max(90, 0.45 * peek.viewHeight))
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: rows
            ScrollBar.vertical: ScrollBar { policy: list.contentHeight > list.height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff }
            delegate: ChangeLine {
                width: list.width
                narrow: true
                namePrefix: peek.host.namePrefix
                textFont: peek.area.font
                numberWidth: letters.advanceWidth("0") * Math.max(2, String(peek.area.lineCount).length) + 6
            }
        }
        Item { width: 1; height: 5 }
    }
}
