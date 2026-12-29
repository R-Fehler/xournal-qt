// Markdown: write the Markdown of a page, or of a Markdown text box on it, beside the pages (right). The page shows
// it formatted as you type (a box is a Xournal++ text in a layer "Markdown": Xournal++ shows the source). The
// formatting bar's tools (MarkdownFormatBar, as on the page) change the source, each one undo step of the source;
// Enter continues a list. Done keeps it (one undo step), Cancel restores the page.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import XournalQt.Canvas

Pane {
    id: panel
    objectName: "markdownPanel"
    visible: false
    padding: 0
    /// Below the page (a portrait tablet or phone: Main.qml's sourceAtBottom), else beside it (right)
    property bool atBottom: false
    // (below the page: room above the title for the divider's grip)
    topPadding: atBottom ? 10 : 0
    background: Rectangle {
        color: "#fafafa"
        Rectangle {  // the line towards the pages
            width: panel.atBottom ? parent.width : 1
            height: panel.atBottom ? 1 : parent.height
            color: "#d5d8dc"
        }
    }

    /// On a phone while the soft keyboard is open for the source (the panel ends above it): its format bar at the
    /// panel's bottom, right above the keyboard, as the page's format bar
    readonly property bool barDocked: win.layout.phoneLayout
                                      && win.insets.keyboardOpen && area.activeFocus
    /// The text's cursor scrolled into view in its scroll view
    function showCursor() {
        const f = areaScroll.contentItem
        if (!f || f.contentY === undefined) return
        const r = area.cursorRectangle
        const top = r.y - 8, bottom = r.y + r.height + 8
        if (top < f.contentY) f.contentY = Math.max(0, top)
        else if (bottom > f.contentY + f.height) f.contentY = Math.max(0, Math.min(bottom - f.height, f.contentHeight - f.height))
    }
    property int zoomBefore: 100
    function open(page) { start(app.beginMarkdown(page === undefined ? -1 : page)) }
    /// The Markdown text box at a point of a page (page coordinates), or a new one there.
    function openBox(page, x, y) { start(app.beginMarkdownBox(page, x, y)) }
    function start(source) {
        if (!visible) zoomBefore = app.zoomPercent
        area.text = source
        visible = true
        Qt.callLater(function() { app.keyTarget.fitWidth() })  // the whole page beside the panel
        area.cursorPosition = area.length
        area.forceActiveFocus()
    }
    function close(keep) {
        pageUpdate.stop()
        if (keep) app.updateMarkdown(area.text)
        app.endMarkdown(keep)
        visible = false
        Qt.callLater(app.setZoomPercent, zoomBefore)
    }
    // The page follows shortly after typing
    Timer {
        id: pageUpdate
        interval: 150
        onTriggered: app.updateMarkdown(area.text)
    }
    Connections {
        target: app
        // Another tab or the home screen: editing ended there
        function onMarkdownChanged() { if (!app.markdownActive && panel.visible) { pageUpdate.stop(); panel.visible = false } }
    }

    // --- emoji ------------------------------------------------------------------------------------------------------
    /// ":smi" before the cursor: the emoji suggested ({emoji, name} each); Escape closes them for that shortcode
    property var emojiSuggestions: []
    property int emojiCurrent: 0
    property string emojiQuery: ""
    property string emojiDismissed: ""
    function updateEmoji() {
        const pos = area.cursorPosition
        const before = area.selectedText === "" ? area.text.substring(lineStart(pos), pos) + area.preeditText : ""
        const shortcode = Emoji.typedShortcode(before)
        const name = shortcode !== "" ? ":" + shortcode : Emoji.typedReference(before)  // (":smi", "@fig:ge")
        if (name === emojiQuery) return
        emojiQuery = name
        if (emojiDismissed !== "" && !name.startsWith(emojiDismissed)) emojiDismissed = ""
        emojiSuggestions = name !== "" && emojiDismissed === "" ? (shortcode !== "" ? Emoji.completions(shortcode) : Emoji.labels(area.text, name)) : []
        emojiCurrent = 0
    }
    /// Suggestion `index` in place of the shortcode typed
    function chooseEmoji(index) {
        const e = emojiSuggestions[index].text || emojiSuggestions[index].emoji
        Qt.inputMethod.commit()
        const pos = area.cursorPosition
        const from = pos - emojiQuery.length
        area.remove(from, pos)
        area.insert(from, e)
        area.cursorPosition = from + e.length
        emojiSuggestions = []
        area.forceActiveFocus()
    }
    function insertEmoji(e) {
        if (area.selectedText !== "") area.remove(area.selectionStart, area.selectionEnd)
        area.insert(area.cursorPosition, e)
        area.forceActiveFocus()
    }
    /// Left / Right / Backspace / Delete over a whole emoji (👩‍💻, 🇩🇪): Qt 6.7 splits flags
    function graphemeKey(event) {
        const shift = event.modifiers & Qt.ShiftModifier
        if (event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)) return false
        const pos = area.cursorPosition
        const hasSelection = area.selectionStart !== area.selectionEnd
        if (event.key === Qt.Key_Left || event.key === Qt.Key_Right) {
            if (hasSelection && !shift) return false
            const to = Emoji.graphemeStep(area.text, pos, event.key === Qt.Key_Right)
            if (shift) area.moveCursorSelection(to, TextEdit.SelectCharacters)
            else area.cursorPosition = to
            return true
        }
        if ((event.key === Qt.Key_Backspace || event.key === Qt.Key_Delete) && !hasSelection) {
            const forward = event.key === Qt.Key_Delete
            const to = Emoji.graphemeStep(area.text, pos, forward)
            if (to === pos) return true
            area.remove(Math.min(pos, to), Math.max(pos, to))
            return true
        }
        return false
    }

    // --- editing helpers (on the source) ---------------------------------------------------------------------------
    function lineStart(pos) { return area.text.lastIndexOf("\n", pos - 1) + 1 }
    readonly property var prefixPattern: /^(\s*)(#{1,6} |[-*+] \[[ xX]\] |[-*+] |\d+[.)] |> )?/

    /// What is at the cursor, for the formatting bar
    property var format: ({})
    function anchorPosition() { return area.cursorPosition === area.selectionStart ? area.selectionEnd : area.selectionStart }
    function updateFormat() { if (visible) format = app.markdownFormatOf(area.text, anchorPosition(), area.cursorPosition) }
    /// The selection after a tool ({anchor, caret})
    function select(selection) {
        if (selection && selection.anchor !== undefined) {
            area.cursorPosition = selection.anchor
            area.moveCursorSelection(selection.caret, TextEdit.SelectCharacters)
        }
        area.forceActiveFocus()
        updateFormat()
    }
    /// A formatting tool (md::format: "bold", "heading2", ...) on the source: one undo step of the source
    function applyFormat(action, arg) {
        select(app.formatMarkdownIn(area.textDocument, anchorPosition(), area.cursorPosition, action, arg || ""))
    }
    /// Find and replace on the source (the search bar's replace row, qt/docs/features/md-editor.md): `all`, or the selection if it
    /// is a match, then the next one selected (the keys stay in the bar). One undo step of the source each.
    function replaceInSource(withText, all) {
        Qt.inputMethod.commit()
        const r = app.replaceInSource(area.textDocument, area.selectionStart, area.selectionEnd, withText, all)
        if (r && r.anchor !== undefined) {
            area.select(r.anchor, r.caret)
            Qt.callLater(showCursor)
        }
        return r
    }
    function editTable() {
        const anchor = anchorPosition(), caret = area.cursorPosition
        panelTable.openFor(app.markdownTableIn(area.text, caret), function(cells, aligns) {
            panel.select(app.writeMarkdownTableIn(area.textDocument, anchor, caret, cells, aligns))
        })
    }
    /// Enter in a list or quote: the next line gets the same mark (the next number); on an empty item, the list ends.
    function returnPressed() {
        const pos = area.cursorPosition
        const start = lineStart(pos)
        const line = area.text.substring(start, pos)
        const m = line.match(prefixPattern)
        const mark = m[2] || ""
        if (!mark || mark.startsWith("#")) return false
        if (line.trim() === mark.trim()) {  // an empty item: end the list
            area.remove(start, pos)
            return false
        }
        let next = mark
        const number = mark.match(/^(\d+)([.)]) $/)
        if (number) next = (parseInt(number[1]) + 1) + number[2] + " "
        else if (/\[[xX]\]/.test(mark)) next = mark.replace(/\[[xX]\]/, "[ ]")
        area.insert(pos, "\n" + m[1] + next)
        return true
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Title and Done
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 14
            Layout.rightMargin: 6
            Layout.topMargin: 4
            Label {
                Layout.fillWidth: true
                text: !app.markdownIsPageText ? qsTr("Markdown text box on page %1").arg(app.markdownPage + 1)
                      : app.markdownLastPage > app.markdownPage
                        ? qsTr("Markdown on pages %1–%2").arg(app.markdownPage + 1).arg(app.markdownLastPage + 1)
                        : qsTr("Markdown on page %1").arg(app.markdownPage + 1)
                font.weight: Font.DemiBold
                elide: Text.ElideRight
            }
            Button { objectName: "markdownCancel"; text: qsTr("Cancel"); flat: true; onClicked: panel.close(false) }
            Button { objectName: "markdownDone"; text: qsTr("Done"); highlighted: true; onClicked: panel.close(true) }
        }

        // The formatting tools (as on the page): here, or on a phone while the soft keyboard is open, at the panel's
        // bottom, right above the keyboard (panelBarBottom)
        Item {
            id: panelBarTop
            Layout.fillWidth: true
            Layout.preferredHeight: panelBar.parent === panelBarTop ? panelBar.implicitHeight : 0
        }
        MarkdownFormatBar {
            id: panelBar
            parent: panel.barDocked ? panelBarBottom : panelBarTop
            width: parent ? parent.width : 0
            namePrefix: "panel"
            textSizes: false  // (the field below)
            color: "transparent"
            fadeColor: "#fafafa"
            format: panel.format
            onFormatRequested: function(action, arg) { panel.applyFormat(action, arg) }
            onTableRequested: panel.editTable()
        }
        // The size of the text (the text's font size: the drawing follows)
        RowLayout {
            Layout.leftMargin: 14
            Layout.rightMargin: 8
            Label { text: qsTr("Size"); color: "#5f6368" }
            SpinBox {
                objectName: "markdownSize"
                from: 4; to: 72
                value: Math.round(app.markdownBoxSize)
                editable: true
                focusPolicy: Qt.NoFocus
                onValueModified: { app.setMarkdownBoxSize(value); area.forceActiveFocus() }
            }
            ToolSeparator {}
            // Emoji (or ":" and a name typed: the suggestions below the cursor)
            ToolButton {
                id: emojiButton
                objectName: "markdownEmoji"
                text: "\u{1F642}"
                font.family: "Xournal Qt Emoji"
                font.pixelSize: 18
                implicitWidth: 40
                implicitHeight: 40
                focusPolicy: Qt.NoFocus
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Emoji (or type : and a name, like :smile)")
                ToolTip.delay: 600
                onClicked: panelEmojiPicker.open()
                EmojiPicker {
                    id: panelEmojiPicker
                    owner: emojiButton
                    ownerY: emojiButton.height
                    ownerX: Math.min(0, panel.width - width - emojiButton.mapToItem(panel, 0, 0).x - 8)
                    onPicked: function(emoji) { close(); panel.insertEmoji(emoji) }
                }
            }
        }

        // The text does not fit on the page
        Label {
            objectName: "markdownOverflow"
            visible: app.markdownOverflow > 0
            Layout.fillWidth: true
            Layout.leftMargin: 14
            Layout.rightMargin: 14
            wrapMode: Text.Wrap
            color: "#b3261e"
            font.pixelSize: 12
            text: (app.markdownIsPageText ? qsTr("A block is higher than a page (about %1 lines below the margin).")
                                          : qsTr("The text is longer than the page (about %1 lines below the margin)."))
                    .arg(Math.max(1, Math.round(app.markdownOverflow / (app.markdownBoxSize * 1.25))))
        }

        ScrollView {
            id: areaScroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.margins: 8
            clip: true
            // Shorter (the soft keyboard came, the format bar moved down): the cursor stays in view
            onHeightChanged: if (area.activeFocus) Qt.callLater(panel.showCursor)
            background: Rectangle { color: "#ffffff"; border.width: 1; border.color: "#d5d8dc"; radius: 4 }
            TextArea {
                id: area
                objectName: "markdownArea"
                textFormat: TextEdit.PlainText
                wrapMode: TextEdit.Wrap
                selectByMouse: true
                persistentSelection: true
                font.family: "monospace"
                font.pixelSize: 14
                background: null
                padding: 14
                placeholderText: qsTr("Markdown: # heading, **bold**, *italic*, - list, 1. list, > quote, ``` code")
                onTextChanged: { if (panel.visible) pageUpdate.restart(); panel.updateEmoji() }
                onCursorPositionChanged: { panel.updateFormat(); panel.updateEmoji() }
                onSelectionStartChanged: panel.updateFormat()
                onSelectionEndChanged: panel.updateFormat()
                onPreeditTextChanged: panel.updateEmoji()
                onSelectedTextChanged: panel.updateEmoji()

                Keys.onPressed: function(event) {
                    const ctrl = event.modifiers & Qt.ControlModifier
                    const n = panel.emojiSuggestions.length
                    if (n > 0 && !ctrl && (event.key === Qt.Key_Up || event.key === Qt.Key_Down)) {
                        panel.emojiCurrent = (panel.emojiCurrent + (event.key === Qt.Key_Down ? 1 : n - 1)) % n
                        event.accepted = true
                    } else if (n > 0 && !ctrl && (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Tab)) {
                        panel.chooseEmoji(panel.emojiCurrent); event.accepted = true
                    } else if (n > 0 && event.key === Qt.Key_Escape) {
                        panel.emojiDismissed = panel.emojiQuery; panel.emojiSuggestions = []; event.accepted = true
                    } else if (panel.graphemeKey(event)) {
                        event.accepted = true
                    } else if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && !(event.modifiers & Qt.ShiftModifier)) {
                        event.accepted = panel.returnPressed()
                    } else if (event.key === Qt.Key_Tab) {
                        area.insert(panel.lineStart(area.cursorPosition), "  "); event.accepted = true
                    } else if (event.key === Qt.Key_Backtab) {
                        const start = panel.lineStart(area.cursorPosition)
                        const spaces = area.text.substring(start, start + 2).match(/^ {0,2}/)[0].length
                        area.remove(start, start + spaces); event.accepted = true
                    } else if (ctrl && event.key === Qt.Key_B) {
                        panel.applyFormat("bold"); event.accepted = true
                    } else if (ctrl && event.key === Qt.Key_I) {
                        panel.applyFormat("italic"); event.accepted = true
                    } else if (ctrl && event.key === Qt.Key_E) {
                        panel.applyFormat("code"); event.accepted = true
                    } else if (ctrl && event.key === Qt.Key_K) {
                        panel.applyFormat("link"); event.accepted = true
                    } else if (ctrl && event.key >= Qt.Key_0 && event.key <= Qt.Key_3) {
                        panel.applyFormat(event.key === Qt.Key_0 ? "paragraph" : "heading" + (event.key - Qt.Key_0)); event.accepted = true
                    } else if (event.key === Qt.Key_Escape) {
                        panel.close(true); event.accepted = true
                    } else if (event.matches(StandardKey.Paste) && app.clipboardLinkMarkdown() !== "") {
                        // A copied link (Copy link): as a Markdown link relative to this document
                        const link = app.clipboardLinkMarkdown()
                        if (area.selectedText !== "") area.remove(area.selectionStart, area.selectionEnd)
                        area.insert(area.cursorPosition, link); event.accepted = true
                    } else if (event.matches(StandardKey.Paste)) {
                        // Formulas as chat apps write them, \( \) and \[ \]: pasted as $ $ and $$ $$ (one undo step)
                        event.accepted = app.pasteMarkdown(area.textDocument, area.selectionStart, area.selectionEnd)
                    }
                }
            }
        }

        Item {
            id: panelBarBottom
            Layout.fillWidth: true
            Layout.preferredHeight: panelBar.parent === panelBarBottom ? panelBar.implicitHeight : 0
        }
    }

    MarkdownTableEditor {
        id: panelTable
        namePrefix: "panel"
        onClosed: area.forceActiveFocus()
    }

    // ":smi" typed: the emoji suggested, below the cursor (over the panel, not clipped by the text's scroll view)
    EmojiSuggestions {
        objectName: "markdownEmojiSuggestions"
        model: panel.emojiSuggestions
        current: panel.emojiCurrent
        cursor: panel.emojiSuggestions.length > 0 ? area.mapToItem(parent, area.cursorRectangle) : Qt.rect(0, 0, 0, 0)
        onChosen: function(index) { panel.chooseEmoji(index) }
    }
}
