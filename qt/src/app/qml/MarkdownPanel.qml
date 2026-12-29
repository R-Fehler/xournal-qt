// Markdown: write the Markdown of a page, or of a Markdown text box on it, beside the pages (right). The page shows
// it formatted as you type (a box is a Xournal++ text in a layer "Markdown": Xournal++ shows the source). The
// formatting bar's tools (MarkdownFormatBar, as on the page) change the source, each one undo step of the source;
// Done keeps it (one undo step), Cancel restores the page. The text itself is in the source editor, as every source
// (SourceEditor.qml, qt/docs/features/source-editor.md).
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
    readonly property var area: editor.area
    property int zoomBefore: 100
    function open(page) { start(app.beginMarkdown(page === undefined ? -1 : page)) }
    /// The Markdown text box at a point of a page (page coordinates), or a new one there.
    function openBox(page, x, y) { start(app.beginMarkdownBox(page, x, y)) }
    function start(source) {
        if (!visible) zoomBefore = app.zoomPercent
        app.sources.beside.begin(source)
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

    function insert(e) {
        if (area.selectedText !== "") area.remove(area.selectionStart, area.selectionEnd)
        area.insert(area.cursorPosition, e)
        area.forceActiveFocus()
    }
    // --- editing helpers (on the source) ---------------------------------------------------------------------------
    /// What is at the cursor, for the formatting bar
    property var format: ({})
    function updateFormat() { if (visible) format = app.markdownFormatOf(area.text, editor.anchorPosition(), area.cursorPosition) }
    /// The selection after a tool ({anchor, caret})
    function select(selection) {
        editor.select(selection)
        area.forceActiveFocus()
        updateFormat()
    }
    /// A formatting tool (md::format: "bold", "heading2", ...) on the source: one undo step of the source
    function applyFormat(action, arg) {
        select(app.formatMarkdownIn(area.textDocument, editor.anchorPosition(), area.cursorPosition, action, arg || ""))
    }
    /// Find and replace on the source (the search bar's replace row, qt/docs/features/md-editor.md): `all`, or the selection if it
    /// is a match, then the next one selected (the keys stay in the bar). One undo step of the source each.
    function replaceInSource(withText, all) {
        Qt.inputMethod.commit()
        const r = app.replaceInSource(area.textDocument, area.selectionStart, area.selectionEnd, withText, all)
        if (r && r.anchor !== undefined) {
            editor.select(r)
        }
        return r
    }
    function editTable() {
        const anchor = editor.anchorPosition(), caret = area.cursorPosition
        panelTable.openFor(app.markdownTableIn(area.text, caret), function(cells, aligns) {
            panel.select(app.writeMarkdownTableIn(area.textDocument, anchor, caret, cells, aligns))
        })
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
                    onPicked: function(emoji) { close(); panel.insert(emoji) }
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

        SourceEditor {
            id: editor
            Layout.fillWidth: true
            Layout.fillHeight: true
            namePrefix: "markdown"
            document: app.sources.beside
            prose: true
            takesEscape: true
            onEscaped: panel.close(true)
            placeholder: qsTr("Markdown: # heading, **bold**, *italic*, - list, 1. list, > quote, ``` code")
            suggestsAfter: function(before, open) { return /:[A-Za-z0-9_+-]{2,}$|@[^\s@]*$/.test(before) }
            pasteOwn: function() {
                // A copied link (Copy link): as a Markdown link relative to this document
                const link = app.clipboardLinkMarkdown()
                if (link !== "") panel.insert(link)
                // Pictures, and formulas as chat apps write them, \( \) and \[ \]: pasted as $ $ and $$ $$ (one undo step)
                if (link !== "" || app.pasteMarkdown(area.textDocument, area.selectionStart, area.selectionEnd))
                    return { anchor: area.cursorPosition, caret: area.cursorPosition }
                return null
            }
        }
        Connections {
            target: app.sources.beside
            function onWritten() { if (panel.visible) pageUpdate.restart() }
        }
        Connections {
            target: editor.area
            function onCursorPositionChanged() { panel.updateFormat() }
            function onSelectionStartChanged() { panel.updateFormat() }
            function onSelectionEndChanged() { panel.updateFormat() }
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
}
