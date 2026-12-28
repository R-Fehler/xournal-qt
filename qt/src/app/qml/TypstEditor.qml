// The source of one Typst file (qt/docs/features/typst.md, "Writing"): the text with its colours, line numbers at the
// left. Each open file has its own, so each keeps its undo history, its cursor and its place.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Dialogs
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
        if (action === "figure") { figurePicker.open(); return }
        select(app.typst.edit(area.textDocument, anchorPosition(), area.cursorPosition, action))
        // (what may come after the @: the labels and the keys of the bibliography)
        if (action === "reference") Qt.callLater(function() { editor.document.suggest(area.cursorPosition, true) })
    }

    // --- writing help (qt/docs/features/typst.md, "Writing help") ---
    /// The suggestions asked for last, and where they replace the text from
    property var suggestions: []
    property int suggestFrom: -1
    property int lastLength: 0
    /// Suggestions are asked for after typing # or @ and the name after them, or ( and . in code, and as long as
    /// they are shown
    function wantsSuggestions() {
        const p = area.cursorPosition
        const before = area.getText(Math.max(0, p - 80), p)
        if (/[#@][A-Za-z0-9_.:-]*$/.test(before)) return true
        if (/[A-Za-z0-9_)\]]\.$/.test(before) && /#[^\s]*$/.test(before)) return true
        // in a call: its parameters after ( and ,
        if (/#[^\n]*\([^()\n]*$/.test(before) && /[(,]\s*$/.test(before)) return true
        return suggestionList.visible && /[A-Za-z0-9_.:-]$/.test(before)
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
        select(app.typst.applySuggestion(area.textDocument, from, area.cursorPosition, item.apply))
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
        function onDefinitionNotFound() { snackbar.show(qsTr("Defined in Typst itself, or nowhere in this document"), false) }
    }

    FileDialog {
        id: figurePicker
        objectName: "typstFigureDialog"
        title: qsTr("Picture as a figure")
        nameFilters: [qsTr("Pictures (*.png *.jpg *.jpeg *.gif *.svg *.webp *.pdf)"), qsTr("All files (*)")]
        onAccepted: editor.select(app.typst.insertFigure(area.textDocument, editor.anchorPosition(), area.cursorPosition,
                                                         selectedFile))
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
        lastLength = area.length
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
            onCursorPositionChanged: {
                if (editor.document) editor.document.setCursor(cursorPosition, activeFocus || searchBar.visible)
                if (suggestionList.visible && (cursorPosition < editor.suggestFrom)) editor.closeSuggestions()
            }
            // One character typed (also by an on-screen keyboard): maybe suggestions
            onLengthChanged: {
                const typed = length === editor.lastLength + 1
                editor.lastLength = length
                if (!activeFocus || readOnly) return
                if (typed && editor.wantsSuggestions()) suggestTimer.restart()
                else if (suggestionList.visible) {
                    if (editor.wantsSuggestions()) suggestTimer.restart(); else editor.closeSuggestions()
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
                objectName: "typstDescription"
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
                objectName: "typstSuggestionPopup"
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
                    objectName: "typstSuggestions"
                    clip: true
                    model: suggestionList.shown
                    currentIndex: suggestionList.index
                    boundsBehavior: Flickable.StopAtBounds
                    highlightMoveDuration: 0
                    delegate: ItemDelegate {
                        required property var modelData
                        required property int index
                        objectName: "typstSuggestion" + index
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
                app.typst.sourceFocused = activeFocus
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
            function takes(event) {
                const ctrl = event.modifiers & Qt.ControlModifier
                return ctrl && !(event.modifiers & (Qt.AltModifier | Qt.ShiftModifier))
                       && [Qt.Key_B, Qt.Key_I, Qt.Key_Slash, Qt.Key_Space].indexOf(event.key) >= 0
            }
            Keys.onShortcutOverride: function(event) { event.accepted = typing(event) || (plainKeys && takes(event)) }
            Keys.onPressed: function(event) {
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
                    // A copied picture: a figure, kept in the document's folder
                    const s = app.typst.pasteFigures(area.textDocument, editor.anchorPosition(), area.cursorPosition)
                    if (s.anchor !== undefined) { editor.select(s); event.accepted = true }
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
