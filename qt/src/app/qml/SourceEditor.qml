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
    /// The cursor is in the lower half of what is in view
    function cursorIsLow() {
        const r = area.cursorRectangle, f = scroll.contentItem
        return r.y + r.height - f.contentY > 0.55 * f.height
    }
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
        case "outline": if (outlined) app.askHeadings(document); return  // (the window's list: HeadingsBox.qml)
        case "definition": document.goToDefinition(area.cursorPosition); return
        case "changes": showChanges(); return
        case "nextChange": toChange(false); return
        case "previousChange": toChange(true); return
        case "peekChange": if (!changePeek.visible) changePeek.show(document.changes.at(lineOfCursor())); else changePeek.close(); return
        case "suggest":
            if (!area.readOnly) { asked = true; document.composing = area.preeditText; document.suggest(area.cursorPosition, true) }
            return
        }
        if (area.readOnly && action !== "selectLine") return
        Qt.inputMethod.commit()
        if (action === "undoChange") {
            const c = document.changes.at(lineOfCursor())
            if (c.hunk !== undefined) document.changes.undo(c.base, c.hunk)
            return
        }
        if (editor.ownCommand(action)) return
        select(editor.document.edit(anchorPosition(), area.cursorPosition, action))
    }

    // --- what was changed (SourceChanges; qt/docs/features/text-changes.md) ---
    /// Its text is a file's, which it is compared with
    readonly property bool compares: document !== null && document.changes.available
    /// All changes are shown over the text
    readonly property bool changesShown: changesView.active
    /// … and with the last commit, where it is in a repository
    function compareWithCommit() { if (compares && app.git !== null) app.git.compareWithCommit(document) }
    onDocumentChanged: compareWithCommit()
    function lineOfCursor() { return gutter.lineOf(area.cursorPosition) }
    function toChange(backward) {
        const to = document.changes.next(area.cursorPosition, backward)
        if (to.hunk === undefined) return
        goTo(to.position)
        if (changePeek.visible) changePeek.show(to)
    }
    function showChanges() {
        if (!compares) return
        changePeek.close()
        Qt.inputMethod.commit()
        changesView.active = true
        changesView.item.begin(area.cursorPosition)
    }
    function hideChanges() {
        changesView.active = false
        area.forceActiveFocus()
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
            suggestionList.index = items.length > 0 && items[0].quiet ? -1 : 0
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
        compareWithCommit()
        document.setIndent(app.editor.indent)
        document.attach(area.textDocument)
        area.cursorPosition = 0
        lastLength = area.length
    }

    LineGutter {
        id: gutter
        objectName: editor.namePrefix + "Gutter"
        numbers: app.editor.lineNumbers
        changes: app.editor.changeMarks && editor.compares
        visible: needed > 0
        width: needed
        x: scroll.x - width
        height: scroll.height
        source: area.textDocument
        document: editor.document
        font: area.font
        scrolled: scroll.contentItem.contentY
        topPadding: area.topPadding
        cursor: area.cursorPosition
        /// How far from the right edge the bars of the changes take the mouse; a finger: everywhere
        readonly property real reach: win.adaptive.touchProfile || !numbers ? width : 14
        HoverHandler {
            id: gutterHover
            readonly property bool onBars: hovered && point.position.x >= gutter.width - gutter.reach
            readonly property bool onChange: onBars && gutter.changeAt(point.position.y).hunk !== undefined
            cursorShape: onChange ? Qt.PointingHandCursor : Qt.ArrowCursor
        }
        pointed: gutterHover.onChange ? gutterHover.point.position.y : -1
        // A tap on a number: the cursor to the line; on a bar: what was changed there
        TapHandler {
            /// The press closed the change shown: a second tap on its bar only does that
            property bool closes: false
            onPressedChanged: {
                if (!pressed) return
                closes = changePeek.visible || Date.now() - changePeek.closedAt < 50
                changePeek.closedAt = 0
            }
            onTapped: function(point) {
                const line = gutter.lineAt(point.position.y)
                const change = point.position.x >= gutter.width - gutter.reach ? gutter.changeAt(point.position.y) : ({})
                editor.goTo(gutter.startOf(line))
                if (change.hunk === undefined) return
                if (closes && changePeek.shownBase === change.base && changePeek.shownHunk === change.hunk) changePeek.close()
                else changePeek.show(change)
            }
        }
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
        // (Qt's text stops dead under the touchpad, as its lists do)
        TouchpadMomentum { flickable: scroll.contentItem }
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
                signatureTimer.restart()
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
                signatureTimer.restart()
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

            // The arguments of the function being written in a cell, above the cursor's line
            Timer {
                id: signatureTimer
                interval: 40
                onTriggered: {
                    const d = editor.document
                    const show = d && area.activeFocus && !area.readOnly && app.editor.suggestions && area.selectionStart === area.selectionEnd
                    if (show) d.composing = area.preeditText
                    const now = show ? d.signatureAt(area.cursorPosition) : ({})
                    if (now.name !== undefined && (!signaturePopup.visible || now.call !== hint.signature.call)) signaturePopup.cameAt = area.cursorRectangle.x
                    hint.signature = now
                    if (now.name !== undefined) signaturePopup.open()
                    else signaturePopup.close()
                }
            }
            Popup {
                id: signaturePopup
                objectName: editor.namePrefix + "SignaturePopup"
                property real cameAt: 0
                focus: false
                enter: null
                exit: null
                closePolicy: Popup.NoAutoClose
                padding: 0
                background: null
                x: Math.max(0, Math.min(cameAt, area.width - width))
                y: area.cursorRectangle.y - height - 4
                contentItem: Item {  // (a popup sizes its content: the hint has its own size)
                    implicitWidth: hint.width
                    implicitHeight: hint.height
                    SignatureHint {
                        id: hint
                        objectName: editor.namePrefix + "Signature"
                        most: Math.min(640, area.width - 8)
                    }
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
                /// Of a cell: the names with their arguments, and what they are below
                readonly property bool cells: shown.length > 0 && shown[0].quiet === true
                readonly property int rowHeight: cells ? 42 : 30
                CodeSuggestionRow { id: rowSizes; visible: false }
                width: cells ? Math.min(area.width - 4, rowSizes.widthFor(shown, 860) + 34) : Math.min(420, Math.max(220, area.width * 0.6))
                height: Math.min(8, shown.length) * rowHeight + 4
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
                        height: suggestionList.rowHeight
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
                                    font: ["A", "#5f6368"], symbol: ["\u03a9", "#00838f"],
                                    unit: ["u", "#0b8043"], value: ["=", "#b06000"], snippet: ["\u2026", "#5f6368"] })
                                text: modelData.kind === "emoji" ? modelData.apply : (marks[modelData.kind] || ["?"])[0]
                                color: (marks[modelData.kind] || ["", "#5f6368"])[1]
                            }
                            CodeSuggestionRow {
                                visible: suggestionList.cells
                                anchors.verticalCenter: parent.verticalCenter
                                width: suggestionView.width - x - 8
                                label: modelData.label
                                args: modelData.args || ""
                                detail: modelData.detail
                            }
                            Label {
                                visible: !suggestionList.cells
                                anchors.verticalCenter: parent.verticalCenter
                                text: modelData.label
                                font.family: "monospace"
                                font.pixelSize: 13
                                elide: Text.ElideRight
                                width: Math.min(implicitWidth, suggestionView.width * 0.55)
                            }
                            Label {
                                visible: !suggestionList.cells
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

            ChangePeek {
                id: changePeek
                host: editor
                viewHeight: scroll.height
                onListWanted: editor.showChanges()
            }

            property double leftAt: 0
            onActiveFocusChanged: {
                if (!activeFocus) { leftAt = Date.now(); editor.closeSuggestions() }
                signatureTimer.restart()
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
                if (changePeek.visible && !others && event.key === Qt.Key_Escape) return true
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
                return plainKeys || ["zoomIn", "zoomOut", "zoomReset", "definition", "selectLine", "goToLine", "outline",
                                     "changes", "nextChange", "previousChange", "peekChange"].indexOf(command) >= 0 ? command : ""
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
                        // (none is chosen in a cell: Enter is a new line there, Tab takes the first)
                        if (suggestionList.index >= 0 || event.key === Qt.Key_Tab) {
                            editor.acceptSuggestion(Math.max(0, suggestionList.index)); event.accepted = true; return
                        }
                        editor.closeSuggestions()
                    } else if (event.key === Qt.Key_Escape) {
                        editor.dismissedAt = editor.suggestFrom; editor.closeSuggestions(); event.accepted = true; return
                    }
                }
                if (changePeek.visible && event.key === Qt.Key_Escape) { changePeek.close(); event.accepted = true; return }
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
                // (the field may take them before the window does: its own undo knows nothing of what belongs together)
                if (event.matches(StandardKey.Undo)) { editor.document.undo(); event.accepted = true; return }
                if (event.matches(StandardKey.Redo)) { editor.document.redo(); event.accepted = true; return }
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

    // Where in the whole text it was changed, over the scroll bar
    ChangeTicks {
        objectName: editor.namePrefix + "ChangeTicks"
        visible: app.editor.changeMarks && editor.compares && scroll.contentItem.contentHeight > scroll.height
        anchors { right: parent.right; top: parent.top }
        width: 4
        height: scroll.height
        source: area.textDocument
        document: editor.document
    }
    Loader {
        id: changesView
        anchors.fill: parent
        z: 5
        active: false
        sourceComponent: ChangesView {
            objectName: editor.namePrefix + "Changes"
            host: editor
            onClosed: editor.hideChanges()
            onWanted: function(position) { editor.hideChanges(); editor.goTo(position) }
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
            id: statusPlace
            objectName: editor.namePrefix + "StatusPlace"
            anchors { left: parent.left; leftMargin: 10; verticalCenter: parent.verticalCenter }
            font.pixelSize: 11
            color: "#5f6368"
            text: status.now.line === undefined ? "" : qsTr("Line %1, column %2").arg(status.now.line).arg(status.now.column)
            TapHandler { onTapped: lineBox.open() }
        }
        // What was changed: lines added and removed since it was saved, else since the last commit or since it was opened
        Label {
            objectName: editor.namePrefix + "StatusChanges"
            anchors { left: statusPlace.right; leftMargin: 14; verticalCenter: parent.verticalCenter }
            readonly property var sum: editor.compares ? editor.document.changes.latest : ({})
            visible: sum.count > 0
            font.pixelSize: 11
            textFormat: Text.StyledText
            color: "#5f6368"
            text: "<font color='" + (sum.base !== 0 ? "#34a853" : "#f29900") + "'>●</font> <font color='#0b6b2c'>+" + sum.added
                  + "</font> <font color='#b3261e'>−" + sum.removed + "</font>"
            ToolTip.text: sum.base === 2 ? qsTr("Saved, not committed yet") : sum.base === 1 ? qsTr("Changed since the file was opened, and saved") : qsTr("Not saved yet")
            ToolTip.visible: changesHover.hovered
            ToolTip.delay: 600
            HoverHandler { id: changesHover; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: editor.showChanges() }
        }
        Label {
            objectName: editor.namePrefix + "StatusOutline"
            anchors.centerIn: parent
            visible: editor.outlined && editor.width > 360
            font.pixelSize: 11
            color: "#5f6368"
            text: qsTr("Headings")
            TapHandler { onTapped: app.askHeadings(editor.document) }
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
