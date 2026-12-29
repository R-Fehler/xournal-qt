// The source of one text (SourceDocument; ADR 0010): the text with its colours, line numbers at the left, suggestions,
// descriptions. Each open file has its own, so each keeps its undo history, its cursor and its place. What a kind of
// file does differently comes in from outside (TypstEditor.qml).
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import XournalQt.Shell

FocusScope {
    id: editor
    /// SourceDocument
    required property var document
    /// It is the one of the current tab
    property bool current: true
    /// The names of its parts for the tests: "typst" → "typstArea"
    property string namePrefix: "source"
    property alias area: area
    /// The text has the keys
    readonly property bool focused: area.activeFocus

    // --- what a kind of file does itself ---
    /// A command that is not only a change of the text: true if it is taken
    property var ownCommand: function(command) { return false }
    /// What is pasted: the selection after it, or null for text as it is
    property var pasteOwn: function() { return null }
    /// Suggestions are asked for after this text before the cursor (`open`: they are shown now)
    property var suggestsAfter: function(before, open) { return false }

    function anchorPosition() { return area.cursorPosition === area.selectionStart ? area.selectionEnd : area.selectionStart }
    function select(selection) {
        if (!selection || selection.anchor === undefined) return
        area.select(selection.anchor, selection.caret)
        Qt.callLater(showCursor)
    }
    /// What a key or a button does (SourceDocument::edit)
    function act(action) {
        if (area.readOnly) return
        Qt.inputMethod.commit()
        if (editor.ownCommand(action)) return
        select(editor.document.edit(anchorPosition(), area.cursorPosition, action))
    }

    // --- suggestions and descriptions (SourceDocument::suggest, describe) ---
    /// The suggestions asked for last, and where they replace the text from
    property var suggestions: []
    property int suggestFrom: -1
    property int lastLength: 0
    function wantsSuggestions() {
        const p = area.cursorPosition
        return editor.suggestsAfter(area.getText(Math.max(0, p - 80), p), suggestionList.visible)
    }
    function closeSuggestions() {
        suggestTimer.stop()
        if (editor.document) editor.document.stopSuggesting()
        suggestions = []
        suggestionList.close()
    }
    function acceptSuggestion(index) {
        const item = suggestionList.shown[index]
        if (!item) return
        const from = suggestFrom
        closeSuggestions()
        select(editor.document.applySuggestion(from, area.cursorPosition, item.apply))
    }
    /// The suggestions that fit what was typed of the name: those that begin with it first
    function filtered() {
        if (suggestFrom < 0 || suggestFrom > area.cursorPosition) return []
        const typed = area.getText(suggestFrom, area.cursorPosition).toLowerCase()
        if (!typed) return suggestions
        const first = [], then = []
        for (const s of suggestions) {
            const l = s.label.toLowerCase()
            if (l.startsWith(typed)) first.push(s)
            else if (l.indexOf(typed) >= 0) then.push(s)
        }
        return first.concat(then)
    }
    Timer {
        id: suggestTimer
        interval: 90
        onTriggered: if (editor.document) editor.document.suggest(area.cursorPosition, false)
    }
    Connections {
        target: editor.document
        function onSuggested(position, from, items) {
            if (position !== area.cursorPosition || !area.activeFocus) return
            editor.suggestFrom = from
            editor.suggestions = items
            suggestionList.index = 0
            if (suggestionList.shown.length > 0) suggestionList.open()
            else suggestionList.close()
        }
        function onDescribed(position, text, code) {
            if (position !== hover.asked || !text) return
            description.code = code
            description.text = text
            description.x = Math.min(hover.point.x, Math.max(0, area.width - description.width))
            description.y = hover.point.y + 18
            description.open()
        }
        function onSelectionRequested(start, end) {
            area.select(start, end)
            area.forceActiveFocus()
            Qt.callLater(editor.showCursor)
        }
    }

    /// The cursor in view; far away: in the middle
    function showCursor() {
        const f = scroll.contentItem
        const r = area.cursorRectangle
        const top = r.y - 8, bottom = r.y + r.height + 8
        if (r.x < f.contentX + 8 || r.x > f.contentX + f.width - 8)  // (long lines not wrapped)
            f.contentX = Math.max(0, Math.min(r.x - f.width / 2, f.contentWidth - f.width))
        if (top >= f.contentY && bottom <= f.contentY + f.height) return
        const far = bottom < f.contentY || top > f.contentY + f.height
        const y = far ? r.y - f.height / 2 : top < f.contentY ? top : bottom - f.height
        f.contentY = Math.max(0, Math.min(y, Math.max(0, f.contentHeight - f.height)))
    }
    /// The text larger or smaller (1, -1), or as it is at first (0): the line at the top stays there
    function zoom(by) {
        const f = scroll.contentItem
        const at = area.positionAt(0, f.contentY + area.topPadding), off = f.contentY - area.positionToRectangle(at).y
        app.editor.zoom(by)
        f.contentY = Math.max(0, Math.min(area.positionToRectangle(at).y + off, Math.max(0, f.contentHeight - f.height)))
        if (area.activeFocus) Qt.callLater(showCursor)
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
        document.setIndent(app.editor.indent)
        document.attach(area.textDocument)
        area.cursorPosition = 0
        lastLength = area.length
    }

    LineGutter {
        id: gutter
        objectName: editor.namePrefix + "Gutter"
        visible: app.editor.lineNumbers
        width: visible ? needed : 0
        x: scroll.x - width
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
    Rectangle { anchors.fill: parent; z: -1; color: "#ffffff" }  // (beside a text of limited width)
    TextMetrics { id: letter; font: area.font; text: "0" }
    Connections {
        target: app.editor
        function onChanged() { if (editor.document) editor.document.setIndent(app.editor.indent) }
    }
    ScrollView {
        id: scroll
        // The text at most app.editor.lineWidth letters wide, in the middle with its numbers
        readonly property real most: app.editor.wrap && app.editor.lineWidth > 0
                ? app.editor.lineWidth * letter.advanceWidth + area.leftPadding + area.rightPadding : Infinity
        readonly property real room: parent.width - gutter.width
        width: Math.min(room, most)
        height: parent.height
        x: gutter.width + Math.round((room - width) / 2)
        clip: true
        // Shorter (the on-screen keyboard came): the cursor stays in view
        onHeightChanged: if (area.activeFocus) Qt.callLater(editor.showCursor)
        TextArea {
            id: area
            objectName: editor.namePrefix + "Area"
            focus: true
            textFormat: TextEdit.PlainText
            wrapMode: app.editor.wrap ? TextEdit.Wrap : TextEdit.NoWrap
            selectByMouse: true
            persistentSelection: true
            readOnly: !editor.document || !editor.document.editable
            // (a source: no capitals and no words the keyboard finds better)
            inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
            font.family: app.editor.font
            font.pixelSize: app.editor.fontSize
            leftPadding: 6
            rightPadding: 14
            // (the text is cut off at these, also while it scrolls)
            topPadding: 6
            bottomPadding: 6
            // The line of the cursor (seen without the keys, too: a tap on the pages moves it)
            background: Rectangle { color: "#ffffff" }
            Rectangle {
                objectName: editor.namePrefix + "CurrentLine"
                z: -1
                y: area.cursorRectangle.y
                width: parent.width
                height: area.cursorRectangle.height
                color: "#eef3fd"
            }
            // While typing the pages stay where they are, unless the place leaves them; else they follow the cursor
            onCursorPositionChanged: {
                if (editor.document) editor.document.setCursor(cursorPosition, activeFocus || searchBar.visible)
                if (suggestionList.visible && (cursorPosition < editor.suggestFrom)) editor.closeSuggestions()
            }
            // One character typed (also by an on-screen keyboard): maybe suggestions
            onLengthChanged: {
                const typed = length === editor.lastLength + 1
                editor.lastLength = length
                if (!activeFocus || readOnly) return
                if (typed && app.editor.suggestions && editor.wantsSuggestions()) suggestTimer.restart()
                else if (suggestionList.visible) {
                    if (editor.wantsSuggestions()) suggestTimer.restart(); else editor.closeSuggestions()
                }
            }

            // Ctrl + the wheel, or two fingers: the text's size (here, or the scrolling takes the wheel first)
            WheelHandler {
                acceptedModifiers: Qt.ControlModifier
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                property real turned: 0
                onWheel: function(event) {
                    turned += event.angleDelta.y
                    const steps = Math.trunc(turned / 120)
                    if (steps !== 0) { turned -= steps * 120; editor.zoom(steps) }
                }
            }
            PinchHandler {
                target: null
                property int from: 0
                onActiveChanged: if (active) from = app.editor.fontSize
                onActiveScaleChanged: {
                    const by = Math.round(from * activeScale) - app.editor.fontSize
                    if (active && by !== 0) editor.zoom(by)
                }
            }
            // Hovering with the mouse: what the thing there is, after a moment
            HoverHandler {
                id: hover
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                property point point
                property int asked: -1
                onPointChanged: {
                    const p = point.position
                    if (description.visible && (Math.abs(p.x - hover.point.x) > 24 || Math.abs(p.y - hover.point.y) > 16))
                        description.close()
                    if (!description.visible) { hover.point = p; describeTimer.restart() }
                }
                onHoveredChanged: if (!hovered) { describeTimer.stop(); description.close() }
            }
            Timer {
                id: describeTimer
                interval: 700
                onTriggered: {
                    if (!editor.document || suggestionList.visible) return
                    hover.asked = area.positionAt(hover.point.x, hover.point.y)
                    editor.document.describe(hover.asked)
                }
            }
            // Ctrl+click: to where it is defined (also F12 at the cursor)
            TapHandler {
                acceptedModifiers: Qt.ControlModifier
                acceptedButtons: Qt.LeftButton
                onTapped: function(point) {
                    if (editor.document) editor.document.goToDefinition(area.positionAt(point.position.x, point.position.y))
                }
            }

            ToolTip {
                id: description
                objectName: editor.namePrefix + "Description"
                property bool code: false
                width: Math.min(460, area.width - 8)
                contentItem: Label {
                    text: description.text
                    textFormat: description.code ? Text.PlainText : Text.MarkdownText
                    font.family: description.code ? "monospace" : Qt.application.font.family
                    font.pixelSize: 13
                    wrapMode: Text.Wrap
                    maximumLineCount: 18
                    elide: Text.ElideRight
                }
            }

            Popup {
                id: suggestionList
                objectName: editor.namePrefix + "SuggestionPopup"
                readonly property var shown: editor.filtered()
                property int index: 0
                // (the keys stay with the text; it comes and goes at once, as it follows the typing)
                focus: false
                enter: null
                exit: null
                closePolicy: Popup.CloseOnPressOutside
                padding: 2
                width: Math.min(420, Math.max(220, area.width * 0.6))
                height: Math.min(8, shown.length) * 30 + 4
                x: Math.min(area.cursorRectangle.x, Math.max(0, area.width - width))
                y: area.cursorRectangle.y + area.cursorRectangle.height + 2
                onShownChanged: {
                    if (visible && shown.length === 0) close()
                    index = Math.min(index, Math.max(0, shown.length - 1))
                }
                background: Rectangle { color: "#ffffff"; border.color: "#d0d4d9"; radius: 4 }
                contentItem: ListView {
                    id: suggestionView
                    objectName: editor.namePrefix + "Suggestions"
                    clip: true
                    model: suggestionList.shown
                    currentIndex: suggestionList.index
                    boundsBehavior: Flickable.StopAtBounds
                    highlightMoveDuration: 0
                    delegate: ItemDelegate {
                        required property var modelData
                        required property int index
                        objectName: editor.namePrefix + "Suggestion" + index
                        width: suggestionView.width
                        height: 30
                        highlighted: index === suggestionList.index
                        padding: 0
                        focusPolicy: Qt.NoFocus
                        onClicked: editor.acceptSuggestion(index)
                        contentItem: Row {
                            spacing: 8
                            leftPadding: 6
                            Label {
                                width: 18
                                anchors.verticalCenter: parent.verticalCenter
                                horizontalAlignment: Text.AlignHCenter
                                font.pixelSize: 12
                                font.bold: true
                                readonly property var marks: ({ syntax: ["#", "#7b8794"], "function": ["f", "#1a73e8"],
                                    type: ["T", "#0b8043"], parameter: ["p", "#b06000"], constant: ["c", "#8430ce"],
                                    path: ["/", "#5f6368"], "package": ["P", "#c5221f"], label: ["@", "#d01884"],
                                    font: ["A", "#5f6368"], symbol: ["\u03a9", "#00838f"] })
                                text: (marks[modelData.kind] || ["?"])[0]
                                color: (marks[modelData.kind] || ["", "#5f6368"])[1]
                            }
                            Label {
                                anchors.verticalCenter: parent.verticalCenter
                                text: modelData.label
                                font.family: "monospace"
                                font.pixelSize: 13
                                elide: Text.ElideRight
                                width: Math.min(implicitWidth, suggestionView.width * 0.55)
                            }
                            Label {
                                anchors.verticalCenter: parent.verticalCenter
                                text: modelData.detail.split("\n")[0]
                                color: "#80868b"
                                font.pixelSize: 12
                                elide: Text.ElideRight
                                width: Math.max(0, suggestionView.width - x - 8)
                            }
                        }
                    }
                }
            }

            property double leftAt: 0
            onActiveFocusChanged: {
                if (!activeFocus) { leftAt = Date.now(); editor.closeSuggestions() }
            }

            readonly property bool plainKeys: !readOnly
            /// The keys that are typing: they come here and not to the window's single keys (the handler below decides
            /// in place of the text field itself). Undo and redo are the window's (they may be set to other keys).
            function typing(event) {
                const others = event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)
                if (suggestionList.visible && !others && [Qt.Key_Escape, Qt.Key_Up, Qt.Key_Down, Qt.Key_Return,
                        Qt.Key_Enter, Qt.Key_Tab, Qt.Key_PageUp, Qt.Key_PageDown].indexOf(event.key) >= 0) return true
                if (event.key === Qt.Key_F12 && !others) return true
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
            /// Zoom keys: 1, -1, 0 (the usual size), or undefined
            function zoomOf(event) {
                if (event.matches(StandardKey.ZoomIn)) return 1
                if (event.matches(StandardKey.ZoomOut)) return -1
                if (!(event.modifiers & Qt.ControlModifier) || (event.modifiers & (Qt.AltModifier | Qt.MetaModifier))) return undefined
                return event.key === Qt.Key_Plus || event.key === Qt.Key_Equal ? 1 : event.key === Qt.Key_Minus ? -1
                       : event.key === Qt.Key_0 ? 0 : undefined
            }
            function takes(event) {
                const ctrl = event.modifiers & Qt.ControlModifier
                return ctrl && !(event.modifiers & (Qt.AltModifier | Qt.ShiftModifier))
                       && [Qt.Key_B, Qt.Key_I, Qt.Key_Slash, Qt.Key_Space].indexOf(event.key) >= 0
            }
            Keys.onShortcutOverride: function(event) { event.accepted = zoomOf(event) !== undefined || typing(event) || (plainKeys && takes(event)) }
            Keys.onPressed: function(event) {
                const by = zoomOf(event)
                if (by !== undefined) { editor.zoom(by); event.accepted = true; return }
                if (!plainKeys) return
                const ctrl = event.modifiers & Qt.ControlModifier
                if (suggestionList.visible && !ctrl) {
                    const n = suggestionList.shown.length
                    if (event.key === Qt.Key_Down || event.key === Qt.Key_PageDown) {
                        suggestionList.index = Math.min(n - 1, suggestionList.index + (event.key === Qt.Key_Down ? 1 : 7))
                        event.accepted = true; return
                    } else if (event.key === Qt.Key_Up || event.key === Qt.Key_PageUp) {
                        suggestionList.index = Math.max(0, suggestionList.index - (event.key === Qt.Key_Up ? 1 : 7))
                        event.accepted = true; return
                    } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Tab) {
                        editor.acceptSuggestion(suggestionList.index); event.accepted = true; return
                    } else if (event.key === Qt.Key_Escape) {
                        editor.closeSuggestions(); event.accepted = true; return
                    }
                }
                if (event.key === Qt.Key_F12 && !ctrl) {
                    editor.document.goToDefinition(area.cursorPosition); event.accepted = true; return
                }
                if (event.matches(StandardKey.Paste)) {
                    const s = editor.pasteOwn()
                    if (s && s.anchor !== undefined) { editor.select(s); event.accepted = true }
                    return
                }
                if (ctrl && event.key === Qt.Key_Space) {
                    editor.document.suggest(area.cursorPosition, true); event.accepted = true; return
                }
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
