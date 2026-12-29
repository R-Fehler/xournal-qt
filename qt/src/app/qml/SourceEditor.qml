// The source of one text (SourceDocument; ADR 0010): the text with its colours, line numbers at the left, suggestions,
// descriptions. Each open file has its own, so each keeps its undo history, its cursor and its place. What a kind of
// file does differently comes in from outside (TypstEditor.qml).
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import XournalQt.Canvas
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
    /// Text to be read: an on-screen keyboard may correct it and begin sentences with a capital
    property bool prose: false
    /// Escape in the text (nothing else to close there) is `escaped`; else it is the window's
    property bool takesEscape: false
    signal escaped()
    /// Shown while there is no text
    property string placeholder: ""

    function anchorPosition() { return area.cursorPosition === area.selectionStart ? area.selectionEnd : area.selectionStart }
    function select(selection) {
        if (!selection || selection.anchor === undefined) return
        area.select(selection.anchor, selection.caret)
        Qt.callLater(showCursor)
    }
    /// What a key or a button does, by the command's name: the editor's own ones, else the language's
    /// (SourceDocument::edit)
    function act(action) {
        switch (action) {
        case "zoomIn": zoom(1); return
        case "zoomOut": zoom(-1); return
        case "zoomReset": zoom(0); return
        case "goToLine": lineBox.open(); return
        case "outline": if (outlined) outlineBox.open(); return
        case "definition": document.goToDefinition(area.cursorPosition); return
        case "suggest":
            if (!area.readOnly) { asked = true; document.composing = area.preeditText; document.suggest(area.cursorPosition, true) }
            return
        }
        if (area.readOnly && action !== "selectLine") return
        Qt.inputMethod.commit()
        if (editor.ownCommand(action)) return
        select(editor.document.edit(anchorPosition(), area.cursorPosition, action))
    }

    /// A sign that is written in pairs, or Backspace between the two: true if it is done
    function typePair(event) {
        const plain = !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))
        const sign = event.key === Qt.Key_Backspace ? (plain ? "\b" : "") : event.text
        // (Windows says Ctrl+Alt for AltGr, which writes brackets on many keyboards)
        const altGr = (event.modifiers & Qt.ControlModifier) && (event.modifiers & Qt.AltModifier)
        if (sign.length !== 1 || !(plain || altGr) || (sign !== "\b" && sign.charCodeAt(0) < 33)
                || area.preeditText !== "") return false
        const s = document.typed(anchorPosition(), area.cursorPosition, sign)
        if (s.anchor === undefined) return false
        select(s)
        if (sign !== "\b" && app.editor.suggestions && wantsSuggestions()) suggestTimer.restart()
        return true
    }

    /// Left, Right, Backspace and Delete over a whole sign of several letters (👩‍💻, 🇩🇪): Qt 6.7 splits flags
    function wholeSign(event) {
        if (event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)) return false
        const erases = event.key === Qt.Key_Backspace || event.key === Qt.Key_Delete
        if (!erases && event.key !== Qt.Key_Left && event.key !== Qt.Key_Right) return false
        const shift = event.modifiers & Qt.ShiftModifier
        if (area.selectionStart !== area.selectionEnd && (erases || !shift)) return false
        const forward = event.key === Qt.Key_Right || event.key === Qt.Key_Delete
        const p = area.cursorPosition, begin = Math.max(0, p - 64)
        const near = area.getText(begin, Math.min(area.length, p + 64))
        const to = begin + Emoji.graphemeStep(near, p - begin, forward)
        if (Math.abs(to - p) < 2) return false  // (one letter: as always)
        if (erases) area.remove(Math.min(p, to), Math.max(p, to))
        else if (shift) area.moveCursorSelection(to, TextEdit.SelectCharacters)
        else area.cursorPosition = to
        return true
    }

    // --- suggestions and descriptions (SourceDocument::suggest, describe) ---
    /// The suggestions asked for last, and where they replace the text from
    property var suggestions: []
    property int suggestFrom: -1
    property int lastLength: 0
    property int dismissedAt: -1
    property bool asked: false
    function wantsSuggestions() {
        const p = area.cursorPosition
        return editor.suggestsAfter(area.getText(Math.max(0, p - 80), p) + area.preeditText, suggestionList.visible)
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
        Qt.inputMethod.commit()
        select(editor.document.applySuggestion(from, area.cursorPosition, item.apply))
    }
    /// The suggestions that fit what was typed of the name: those that begin with it first
    function filtered() {
        if (suggestFrom < 0 || suggestFrom > area.cursorPosition) return []
        const typed = (area.getText(suggestFrom, area.cursorPosition) + area.preeditText).toLowerCase()
        if (!typed) return suggestions
        const first = [], then = []
        for (const s of suggestions) {
            const l = s.label.toLowerCase()
            if (s.fits || l.startsWith(typed)) first.push(s)  // (`fits`: chosen for just what is typed)
            else if (l.indexOf(typed) >= 0) then.push(s)
        }
        return first.concat(then)
    }
    Timer {
        id: suggestTimer
        interval: 90
        onTriggered: {
            if (!editor.document) return
            editor.document.composing = area.preeditText
            editor.document.suggest(area.cursorPosition, false)
        }
    }
    Connections {
        target: editor.document
        function onSuggested(position, from, items) {
            if (position !== area.cursorPosition || !area.activeFocus) return
            // (closed with Escape for what is written there)
            if (from === editor.dismissedAt && !editor.asked) return
            editor.dismissedAt = -1
            editor.asked = false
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
    // --- the search bar's (SearchBar.qml, `sourcePanel`) ---
    /// The next hit of `query` from the cursor, or the one before; `stay`: the one at the cursor counts. It is selected
    function find(query, backward, stay) {
        const options = app.replacing
        const r = document.find(query, options && app.searchCaseSensitive, options && app.searchWholeWord,
                                options && app.searchRegex, backward || stay ? area.selectionStart : area.selectionEnd,
                                backward)
        if (r.count > 0) select(r)
        return r
    }
    /// `all`, or the selection if it is a hit, then the next one is selected. One step to undo each
    function replace(withText, all) {
        Qt.inputMethod.commit()
        const r = app.replaceInSource(area.textDocument, area.selectionStart, area.selectionEnd, withText, all)
        if (r) select(r)
        return r
    }
    /// Pasted into Markdown: a copied link relative to this document, pictures, formulas as chat apps write them; null:
    /// as it is (one step to undo)
    function pasteMarkdown() {
        const link = app.clipboardLinkMarkdown()
        if (link !== "") {
            if (area.selectedText !== "") area.remove(area.selectionStart, area.selectionEnd)
            area.insert(area.cursorPosition, link)
        } else if (!app.pasteMarkdown(area.textDocument, area.selectionStart, area.selectionEnd)) {
            return null
        }
        return { anchor: area.cursorPosition, caret: area.cursorPosition }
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
    // The hits are marked while the search is open
    Connections {
        target: searchBar
        function onVisibleChanged() { if (!searchBar.visible && editor.document) editor.document.clearHits() }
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
        height: scroll.height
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
        height: parent.height - status.height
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
            inputMethodHints: editor.prose ? Qt.ImhNone : Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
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
            // (Material's own placeholder would stay over the text as a title)
            Label {
                objectName: editor.namePrefix + "Placeholder"
                x: area.leftPadding
                y: area.topPadding
                width: area.width - area.leftPadding - area.rightPadding
                visible: area.length === 0 && area.preeditText === "" && text !== ""
                text: editor.placeholder
                font: area.font
                color: "#80868b"
                wrapMode: Text.Wrap
            }
            SourceBackdrop {
                z: -1
                y: scroll.contentItem.contentY
                width: area.width
                height: scroll.height
                source: area.textDocument
                document: editor.document
                scrolled: y
                topPadding: area.topPadding
                leftPadding: area.leftPadding
                cursor: area.activeFocus && area.selectionStart === area.selectionEnd ? area.cursorPosition : -1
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

            // (an on-screen keyboard writes a word at the cursor before it puts it into the text)
            onPreeditTextChanged: {
                if (readOnly || !app.editor.suggestions) return
                if (preeditText !== "" && editor.wantsSuggestions()) suggestTimer.restart()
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
                                font.pixelSize: modelData.kind === "emoji" ? 16 : 12
                                font.bold: modelData.kind !== "emoji"
                                // (the app's own, EmojiFont.h)
                                font.family: modelData.kind === "emoji" ? "Xournal Qt Emoji" : Qt.application.font.family
                                readonly property var marks: ({ syntax: ["#", "#7b8794"], "function": ["f", "#1a73e8"],
                                    type: ["T", "#0b8043"], parameter: ["p", "#b06000"], constant: ["c", "#8430ce"],
                                    path: ["/", "#5f6368"], "package": ["P", "#c5221f"], label: ["@", "#d01884"],
                                    font: ["A", "#5f6368"], symbol: ["\u03a9", "#00838f"] })
                                text: modelData.kind === "emoji" ? modelData.apply : (marks[modelData.kind] || ["?"])[0]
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
            /// While it is only read: the keys that are the text's (besides copying and selecting all)
            function takesKey(key, modifiers) {
                return commandOf({ key: key, modifiers: modifiers }) !== "" || (editor.takesEscape && key === Qt.Key_Escape)
            }
            Component.onCompleted: app.sources.leaveKeysToWindow(area)
            /// The keys that are typing: they come here and not to the window's single keys (the handler below decides
            /// in place of the text field itself). Undo and redo are the window's (they may be set to other keys).
            function typing(event) {
                const others = event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)
                if (suggestionList.visible && !others && [Qt.Key_Escape, Qt.Key_Up, Qt.Key_Down, Qt.Key_Return,
                        Qt.Key_Enter, Qt.Key_Tab, Qt.Key_PageUp, Qt.Key_PageDown].indexOf(event.key) >= 0) return true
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
            /// The command on these keys (app.editor.keys, Settings → Source editor), "" for none, or for one that
            /// changes a text that is only read
            function commandOf(event) {
                const command = app.editor.commandOn(event.key, event.modifiers)
                return plainKeys || ["zoomIn", "zoomOut", "zoomReset", "definition", "selectLine", "goToLine", "outline"].indexOf(command) >= 0 ? command : ""
            }
            Keys.onShortcutOverride: function(event) { event.accepted = typing(event) || commandOf(event) !== ""
                                                     || (editor.takesEscape && event.key === Qt.Key_Escape) }
            Keys.onPressed: function(event) {
                const ctrl = event.modifiers & Qt.ControlModifier
                if (suggestionList.visible && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))) {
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
                        editor.dismissedAt = editor.suggestFrom; editor.closeSuggestions(); event.accepted = true; return
                    }
                }
                if (editor.takesEscape && event.key === Qt.Key_Escape) { editor.escaped(); event.accepted = true; return }
                const command = commandOf(event)
                if (command !== "") { editor.act(command); event.accepted = true; return }
                // Home: to the line's text, again: before its spaces (in a wrapped line's later rows: as always)
                if (event.key === Qt.Key_Home && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))) {
                    const to = editor.document.homeOf(cursorPosition)
                    if (Math.abs(positionToRectangle(to).y - cursorRectangle.y) < 2) {
                        if (event.modifiers & Qt.ShiftModifier) moveCursorSelection(to, TextEdit.SelectCharacters)
                        else cursorPosition = to
                        event.accepted = true; return
                    }
                }
                if (!plainKeys) return
                if (event.matches(StandardKey.Paste)) {
                    const s = editor.pasteOwn()
                    const now = s && s.anchor !== undefined ? s : editor.document.pasteLink(editor.anchorPosition(), area.cursorPosition)
                    if (now.anchor !== undefined) { editor.select(now); event.accepted = true }
                    return
                }
                if (app.editor.pairs && editor.typePair(event)) { event.accepted = true; return }
                if (editor.wholeSign(event)) { event.accepted = true; return }
                if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && !ctrl) {
                    editor.act(event.modifiers & Qt.ShiftModifier ? "plainLine" : "newLine"); event.accepted = true
                } else if (event.key === Qt.Key_Tab && !ctrl) {
                    editor.act("indent"); event.accepted = true
                } else if (event.key === Qt.Key_Backtab) {
                    editor.act("unindent"); event.accepted = true
                }
            }
        }
    }

    Popup {
        id: lineBox
        objectName: editor.namePrefix + "LineBox"
        background: Rectangle { color: "#ffffff"; border.color: "#d0d4d9"; radius: 6 }
        x: Math.max(4, (editor.width - width) / 2)
        y: 8
        padding: 8
        focus: true
        onOpened: { lineField.text = ""; lineField.forceActiveFocus() }
        onClosed: area.forceActiveFocus()
        contentItem: TextField {
            id: lineField
            objectName: editor.namePrefix + "LineField"
            implicitWidth: 200
            placeholderText: qsTr("Line, or line:column")
            inputMethodHints: Qt.ImhPreferNumbers
            onAccepted: { if (editor.document.goToPlace(text)) lineBox.close(); else selectAll() }
        }
    }
    /// The language has headings to go to
    readonly property bool outlined: document && (document.language === "markdown" || document.language === "typst")
    // The headings and labels; typing filters them, up and down choose, Enter goes there
    Popup {
        id: outlineBox
        objectName: editor.namePrefix + "OutlineBox"
        background: Rectangle { color: "#ffffff"; border.color: "#d0d4d9"; radius: 6 }
        property var all: []
        readonly property var shown: {
            const words = outlineField.text.toLowerCase().split(/\s+/).filter(w => w !== "")
            if (words.length === 0) return all
            return all.filter(h => words.every(w => h.title.toLowerCase().indexOf(w) >= 0))
        }
        width: Math.min(460, editor.width - 8)
        height: Math.min(editor.height - 16, 72 + Math.max(1, shown.length) * outlineList.rowHeight)
        x: (editor.width - width) / 2
        y: 8
        padding: 8
        focus: true
        onAboutToShow: {
            outlineField.text = ""
            all = editor.document.outline()
            // The one the cursor is in
            let at = 0
            for (let i = 0; i < all.length; ++i) if (all[i].level > 0 && all[i].position <= area.cursorPosition) at = i
            outlineList.currentIndex = at
            Qt.callLater(outlineList.positionViewAtIndex, at, ListView.Center)
        }
        onOpened: outlineField.forceActiveFocus()
        onClosed: area.forceActiveFocus()
        function goTo(row) {
            const h = shown[row]
            if (!h) return
            close()
            area.deselect()
            editor.document.jumpTo(h.position)  // (cursorRequested: goTo; Back comes back)
        }
        contentItem: Column {
            spacing: 4
            TextField {
                id: outlineField
                objectName: editor.namePrefix + "OutlineField"
                width: parent.width
                height: 48
                placeholderText: editor.document && editor.document.language === "typst" ? qsTr("Heading or label") : qsTr("Heading")
                inputMethodHints: Qt.ImhNoPredictiveText
                onTextChanged: outlineList.currentIndex = 0
                onAccepted: outlineBox.goTo(outlineList.currentIndex)
                Keys.onPressed: function(event) {
                    const by = event.key === Qt.Key_Down ? 1 : event.key === Qt.Key_Up ? -1
                             : event.key === Qt.Key_PageDown ? 8 : event.key === Qt.Key_PageUp ? -8 : 0
                    if (by === 0) return
                    outlineList.currentIndex = Math.max(0, Math.min(outlineList.count - 1, outlineList.currentIndex + by))
                    event.accepted = true
                }
            }
            ListView {
                id: outlineList
                objectName: editor.namePrefix + "OutlineList"
                readonly property int rowHeight: win.adaptive.touchProfile ? win.adaptive.minTarget : 32
                width: parent.width
                height: parent.height - outlineField.height - parent.spacing
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                highlightMoveDuration: 0
                model: outlineBox.shown
                ScrollBar.vertical: ScrollBar {}
                delegate: ItemDelegate {
                    required property var modelData
                    required property int index
                    width: outlineList.width
                    height: outlineList.rowHeight
                    highlighted: index === outlineList.currentIndex
                    focusPolicy: Qt.NoFocus
                    onClicked: outlineBox.goTo(index)
                    contentItem: Label {
                        leftPadding: modelData.level > 1 ? (modelData.level - 1) * 14 : 0
                        verticalAlignment: Text.AlignVCenter
                        elide: Text.ElideRight
                        textFormat: Text.PlainText
                        text: modelData.level === 0 ? "@" + modelData.title : modelData.title
                        color: modelData.level === 0 ? "#d01884" : "#202124"
                        font.weight: modelData.level === 1 ? Font.DemiBold : Font.Normal
                    }
                }
                Label {
                    visible: outlineList.count === 0
                    anchors.centerIn: parent
                    color: "#6b6f75"
                    text: outlineBox.all.length === 0 ? qsTr("No headings yet") : qsTr("Nothing has this name")
                }
            }
        }
    }
    // Where the cursor is, and how much is written (or selected)
    Item {
        id: status
        objectName: editor.namePrefix + "Status"
        anchors.bottom: parent.bottom
        width: parent.width
        height: visible ? 22 : 0
        // (not where every line counts: over an on-screen keyboard)
        visible: editor.height > 260
        property var now: ({})
        function update() { if (visible && editor.document) now = editor.document.statusOf(editor.anchorPosition(), area.cursorPosition) }
        onVisibleChanged: update()
        Timer { id: statusTimer; interval: 120; onTriggered: status.update() }
        Connections {
            target: area
            function onCursorPositionChanged() { if (!statusTimer.running) statusTimer.start() }
            function onSelectedTextChanged() { if (!statusTimer.running) statusTimer.start() }
            function onTextChanged() { if (!statusTimer.running) statusTimer.start() }
        }
        Component.onCompleted: Qt.callLater(update)
        Rectangle { anchors.fill: parent; color: "#f8f9fa" }
        Label {
            objectName: editor.namePrefix + "StatusPlace"
            anchors { left: parent.left; leftMargin: 10; verticalCenter: parent.verticalCenter }
            font.pixelSize: 11
            color: "#5f6368"
            text: status.now.line === undefined ? "" : qsTr("Line %1, column %2").arg(status.now.line).arg(status.now.column)
            TapHandler { onTapped: lineBox.open() }
        }
        Label {
            objectName: editor.namePrefix + "StatusOutline"
            anchors.centerIn: parent
            visible: editor.outlined && editor.width > 360
            font.pixelSize: 11
            color: "#5f6368"
            text: qsTr("Headings")
            TapHandler { onTapped: outlineBox.open() }
        }
        Label {
            objectName: editor.namePrefix + "StatusCount"
            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
            font.pixelSize: 11
            color: "#5f6368"
            text: status.now.line === undefined ? ""
                  : (status.now.of ? (status.now.words === 1 ? qsTr("Selected: %1 word, %2 characters") : qsTr("Selected: %1 words, %2 characters"))
                                   : (status.now.words === 1 ? qsTr("%1 word, %2 characters") : qsTr("%1 words, %2 characters")))
                        .arg(Number(status.now.words).toLocaleString(Qt.locale(), "f", 0))
                        .arg(Number(status.now.characters).toLocaleString(Qt.locale(), "f", 0))
        }
    }
}
