// The source of one Typst file (qt/docs/features/typst.md, "Writing"): the text with its colours, line numbers at the
// left. Each open file has its own, so each keeps its undo history, its cursor and its place.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import XournalQt.Shell

FocusScope {
    id: editor
    objectName: "typstEditor"
    /// TypstDocument
    required property var document
    property alias area: area
    readonly property bool current: document === app.typst.current
    visible: current

    function anchorPosition() { return area.cursorPosition === area.selectionStart ? area.selectionEnd : area.selectionStart }
    function select(selection) {
        if (!selection || selection.anchor === undefined) return
        area.select(selection.anchor, selection.caret)
        Qt.callLater(showCursor)
    }
    /// What a key or a button does (TypstControl::edit)
    function act(action) {
        if (area.readOnly) return
        Qt.inputMethod.commit()
        select(app.typst.edit(area.textDocument, anchorPosition(), area.cursorPosition, action))
    }
    /// The cursor in view; far away: in the middle
    function showCursor() {
        const f = scroll.contentItem
        const r = area.cursorRectangle
        const top = r.y - 8, bottom = r.y + r.height + 8
        if (top >= f.contentY && bottom <= f.contentY + f.height) return
        const far = bottom < f.contentY || top > f.contentY + f.height
        const y = far ? r.y - f.height / 2 : top < f.contentY ? top : bottom - f.height
        f.contentY = Math.max(0, Math.min(y, Math.max(0, f.contentHeight - f.height)))
    }
    function goTo(position) {
        area.cursorPosition = Math.max(0, Math.min(position, area.length))
        Qt.callLater(showCursor)
    }

    Connections {
        target: editor.document
        function onCursorRequested(position) {
            editor.goTo(position)
            // (from a click on the pages, which gave them the keys: back to the text if it had them)
            if (editor.current && canvas.activeFocus && Date.now() - area.leftAt < 1500) area.forceActiveFocus()
        }
    }
    Component.onCompleted: {
        document.attach(area.textDocument)
        area.cursorPosition = 0
    }

    LineGutter {
        id: gutter
        objectName: "typstGutter"
        width: needed
        height: parent.height
        source: area.textDocument
        document: editor.document
        font: area.font
        scrolled: scroll.contentItem.contentY
        topPadding: area.topPadding
        cursor: area.cursorPosition
        // A tap on a number: the cursor to the line
        TapHandler { onTapped: function(point) { editor.goTo(gutter.startOf(gutter.lineAt(point.position.y))) } }
    }
    ScrollView {
        id: scroll
        anchors.fill: parent
        anchors.leftMargin: gutter.width
        clip: true
        // Shorter (the on-screen keyboard came): the cursor stays in view
        onHeightChanged: if (area.activeFocus) Qt.callLater(editor.showCursor)
        TextArea {
            id: area
            objectName: "typstArea"
            focus: true
            textFormat: TextEdit.PlainText
            wrapMode: TextEdit.Wrap
            selectByMouse: true
            persistentSelection: true
            readOnly: !editor.document || !editor.document.editable
            // (a source: no capitals and no words the keyboard finds better)
            inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
            font.family: "monospace"
            font.pixelSize: 14
            leftPadding: 6
            rightPadding: 14
            // (the text is cut off at these, also while it scrolls)
            topPadding: 6
            bottomPadding: 6
            // The line of the cursor (seen without the keys, too: a tap on the pages moves it)
            background: Rectangle { color: "#ffffff" }
            Rectangle {
                objectName: "typstCurrentLine"
                z: -1
                y: area.cursorRectangle.y
                width: parent.width
                height: area.cursorRectangle.height
                color: "#eef3fd"
            }
            // While typing the pages stay where they are, unless the place leaves them; else they follow the cursor
            onCursorPositionChanged: if (editor.document) editor.document.setCursor(cursorPosition, activeFocus || searchBar.visible)

            property double leftAt: 0
            onActiveFocusChanged: if (!activeFocus) leftAt = Date.now()

            readonly property bool plainKeys: !readOnly
            /// The keys that are typing: they come here and not to the window's single keys (the handler below decides
            /// in place of the text field itself). Undo and redo are the window's (they may be set to other keys).
            function typing(event) {
                const others = event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)
                if (!others) return plainKeys && event.key !== Qt.Key_Escape && !(event.key >= Qt.Key_F1 && event.key <= Qt.Key_F35)
                if (event.matches(StandardKey.Copy) || event.matches(StandardKey.SelectAll)) return true
                if (!plainKeys) return false
                return event.matches(StandardKey.Paste) || event.matches(StandardKey.Cut)
                       || (others === Qt.ControlModifier
                           && [Qt.Key_Left, Qt.Key_Right, Qt.Key_Up, Qt.Key_Down, Qt.Key_Home, Qt.Key_End, Qt.Key_Backspace,
                               Qt.Key_Delete].indexOf(event.key) >= 0)
                       // (Windows says Ctrl+Alt for AltGr, which writes characters)
                       || (others === (Qt.ControlModifier | Qt.AltModifier) && event.text.length > 0
                           && event.text.charCodeAt(0) >= 32)
            }
            function takes(event) {
                const ctrl = event.modifiers & Qt.ControlModifier
                return ctrl && !(event.modifiers & (Qt.AltModifier | Qt.ShiftModifier))
                       && [Qt.Key_B, Qt.Key_I, Qt.Key_Slash].indexOf(event.key) >= 0
            }
            Keys.onShortcutOverride: function(event) { event.accepted = typing(event) || (plainKeys && takes(event)) }
            Keys.onPressed: function(event) {
                if (!plainKeys) return
                const ctrl = event.modifiers & Qt.ControlModifier
                if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && !ctrl) {
                    editor.act("newLine"); event.accepted = true
                } else if (event.key === Qt.Key_Tab && !ctrl) {
                    editor.act("indent"); event.accepted = true
                } else if (event.key === Qt.Key_Backtab) {
                    editor.act("unindent"); event.accepted = true
                } else if (takes(event)) {
                    editor.act(event.key === Qt.Key_B ? "strong" : event.key === Qt.Key_I ? "emphasis" : "comment")
                    event.accepted = true
                }
            }
        }
    }
}
