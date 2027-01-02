// Text files written as their source (qt/docs/features/source-editor.md, app.sources): a .md while its source is shown,
// at the left of its formatted pages (where there is no room for both: over them); a .txt or a code file always, in
// place of its pages, which are for printing and reading. The formatting bar above works on the .md's source.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

Pane {
    id: panel
    objectName: "textPanel"
    /// The room of the source and the pages together
    property real areaLeft: 0
    property real areaWidth: 0

    /// The current tab's text (SourceDocument), or null
    readonly property var document: app.sources.current
    readonly property bool markdown: document !== null && document.language === "markdown"
    visible: document !== null && !app.homeVisible && !app.presenting && !win.modes.replaying
             && (markdown || !win.modes.readOnlyOn)  // (a .txt to be read: its pages)
    /// The pages are beside it
    readonly property bool wide: areaWidth >= 720
    readonly property bool beside: markdown && wide && win.modes.sourceView !== "source"
    readonly property bool covers: visible && !beside
    /// The source's share of the width, dragged at its edge and remembered for this size class
    readonly property real share: {
        const v = parseFloat(win.layoutChoice("textSplit"))
        return liveShare >= 0 ? liveShare : v >= 0.25 && v <= 0.75 ? v : 0.45
    }
    property real liveShare: -1

    x: areaLeft
    width: beside ? Math.round(areaWidth * share) : areaWidth
    padding: 0
    z: covers ? 45 : 0  // (over the pages' pills, under the sidebar)
    background: Rectangle { color: "#fafafa" }

    /// The editor of the current file (each open file has one)
    readonly property Item editor: {
        for (let i = 0; i < editors.count; ++i) {
            const e = editors.itemAt(i)
            if (e && e.document === document) return e
        }
        return null
    }
    // The keys go to it at once, but on a touch screen, where the keyboard would come: only to write a new file
    onEditorChanged: {
        takeKeys()
        updateFormat()
        if (beside) Qt.callLater(fitPages)
    }
    onVisibleChanged: {
        if (visible) { takeKeys(); updateFormat(); if (beside) Qt.callLater(fitPages) }
        else if (editor && editor.focused) canvas.forceActiveFocus()
    }
    function takeKeys() {
        if (editor && visible && (!win.adaptive.touchProfile || editor.area.length === 0)) editor.area.forceActiveFocus()
    }
    // The pages as wide as their room, again when that changes, unless they were zoomed
    property int fittedAt: -1
    function fitPages() {
        if (!visible || !beside) return
        app.edit.fitWidth()
        fittedAt = app.zoomPercent
    }
    Connections {
        target: canvas
        function onWidthChanged() { if (panel.beside && app.zoomPercent === panel.fittedAt) Qt.callLater(panel.fitPages) }
    }

    // --- the search bar works on the source (SearchBar.qml, `sourcePanel`) -------------------------------------------
    readonly property bool finds: true
    readonly property bool replaces: document !== null && document.editable
    function findInSource(query, backward, stay) {
        return editor ? editor.find(query, backward, stay) : { count: 0, index: -1 }
    }
    function replaceInSource(withText, all) { return editor && replaces ? editor.replace(withText, all) : {} }

    // --- the formatting bar of a .md works on it (Main.qml) ------------------------------------------------------------
    property var format: ({})
    function updateFormat() {
        format = editor && visible && markdown
                 ? app.markdownFormatOf(editor.area.text, editor.anchorPosition(), editor.area.cursorPosition) : ({})
    }
    function applyFormat(action, arg) {
        if (!editor || !replaces) return
        Qt.inputMethod.commit()
        editor.select(app.formatMarkdownIn(editor.area.textDocument, editor.anchorPosition(), editor.area.cursorPosition,
                                           action, arg || ""))
        editor.area.forceActiveFocus()
        updateFormat()
    }
    function editTable(dialog) {
        const e = editor
        if (!e || !replaces) return
        const anchor = e.anchorPosition(), caret = e.area.cursorPosition
        dialog.openFor(app.markdownTableIn(e.area.text, caret), function(cells, aligns) {
            e.select(app.writeMarkdownTableIn(e.area.textDocument, anchor, caret, cells, aligns))
            e.area.forceActiveFocus()
        })
    }

    // (what is beside the text in the panel takes its presses: nothing goes to the pages below)
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; hoverEnabled: true; onWheel: function(w) { w.accepted = true } }

    Repeater {
        id: editors
        model: app.sources.documents
        SourceEditor {
            id: one
            anchors.fill: parent
            objectName: "textEditor"
            namePrefix: "text"
            current: document === app.sources.current
            visible: current
            prose: document.language !== "code"
            suggestsAfter: function(before, open) {
                return document.language === "markdown" && /:[A-Za-z0-9_+-]{2,}$|@[^\s@]*$|\[\[[^\[\]|#]*$|[\w$.\u0370-\u03ff]$/.test(before)
            }
            pasteOwn: function() {
                if (document.language !== "markdown") return null
                return pasteMarkdown()
            }
            Connections {
                target: one.current && panel.markdown ? one.area : null
                function onCursorPositionChanged() { formatSoon.restart() }
                function onSelectionStartChanged() { formatSoon.restart() }
                function onSelectionEndChanged() { formatSoon.restart() }
            }
        }
    }
    // (the whole text is looked through for it: not for every key)
    Timer { id: formatSoon; interval: 60; onTriggered: panel.updateFormat() }

    // The pages are covered: the way to them, and to the mode, which are in their pill otherwise
    Row {
        parent: panel
        visible: panel.covers && !win.layout.phoneChrome && !(panel.editor && panel.editor.changesShown)
        anchors.right: parent.right
        anchors.rightMargin: 20
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 32
        spacing: 4
        IconButton {
            objectName: "textPanelPages"
            visible: panel.markdown
            iconName: "xqt-markdown"
            checked: true
            label: qsTr("Markdown source")
            tip: qsTr("Show the text formatted") + win.keyNote("markdownSource")
            implicitWidth: 40; implicitHeight: 40
            onClicked: app.textSource = false
        }
        SourceViewButton { objectName: "textPanelSourceView" }
        DocModeButton { objectName: "textPanelMode"; visible: win.modes.docModeOffered }
    }
    PanelEdge { objectName: "textDivider"; panel: panel; choice: "textSplit" }
}
