// Typst files (qt/docs/features/typst.md): the source at the left of its pages, with its tools, and what the compiler
// says below it. Where there is no room for both (a phone, a narrow window), the source or the pages: the panel covers
// the pages then, "Pages" and "Source" (TypstPages.qml) change between them.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Pane {
    id: panel
    objectName: "typstPanel"
    /// The room of the source and the pages together
    property real areaLeft: 0
    property real areaWidth: 0

    /// The current tab's file (TypstDocument), or null
    readonly property var document: app.typst.current
    readonly property bool offered: document !== null && !app.homeVisible && !app.presenting
                                    && !win.modes.readOnlyOn && !win.modes.replaying
    /// Room for both
    readonly property bool beside: areaWidth >= 720
    /// Without room for both: the source is shown, not the pages
    property bool sourceShown: false
    /// Review: the frozen pages alone, as wide as the window, as any PDF written on (TypstReviewStrip's switch); the
    /// source beside them again with it, or when Review ends
    property bool reviewPdfOnly: false
    readonly property bool pdfOnly: reviewPdfOnly && app.typst.reviewing
    // (the keys go to the pages then: undo is of the notes)
    onPdfOnlyChanged: if (pdfOnly) { if (editor) editor.area.focus = false; app.typst.sourceFocused = false }
    readonly property bool covers: offered && !pdfOnly && !beside && sourceShown
    visible: offered && !pdfOnly && (beside || sourceShown)
    /// The source's share of the width, dragged at its edge and remembered for this size class
    readonly property real share: {
        const v = parseFloat(win.layoutChoice("typstSplit"))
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
    onDocumentChanged: {
        // A new, empty file: to write in
        if (document && editor && editor.area.length === 0) showSource()
    }
    // The pages as wide as their room when they first come, and again when the room changes, unless they were zoomed
    property int fittedAt: -1
    function fitPages() {
        if (!document || app.homeVisible) return
        app.edit.fitWidth()
        fittedAt = app.zoomPercent
    }
    Connections {
        target: panel.document
        function onFirstPages() { Qt.callLater(panel.fitPages) }
        function onResultChanged() { if (panel.document.state === "missing" && panel.fittedAt < 0) Qt.callLater(panel.fitPages) }
    }
    Connections {
        target: canvas
        function onWidthChanged() { if (panel.document && app.zoomPercent === panel.fittedAt) Qt.callLater(panel.fitPages) }
    }
    function showSource() {
        sourceShown = true
        if (editor) { editor.area.forceActiveFocus(); Qt.callLater(editor.showCursor) }
    }
    /// The pages, at the place of the cursor
    function showPages() {
        sourceShown = false
        canvas.forceActiveFocus()
        if (document) document.showInPages()
    }

    // --- the search bar works on the source while it is shown (SearchBar.qml, `sourcePanel`) -------------------------------
    readonly property bool finds: true
    readonly property bool replaces: document !== null && document.editable
    function findInSource(query, backward, stay) {
        if (!editor) return { count: 0, index: -1 }
        const a = editor.area
        const from = backward || stay ? a.selectionStart : a.selectionEnd
        const options = app.replacing
        const r = app.typst.find(a.textDocument, query, options && app.searchCaseSensitive, options && app.searchWholeWord,
                                 options && app.searchRegex, from, backward)
        if (r.count > 0) editor.select(r)
        return r
    }
    function replaceInSource(withText, all) {
        if (!editor || !replaces) return {}
        Qt.inputMethod.commit()
        const a = editor.area
        const r = app.replaceInSource(a.textDocument, a.selectionStart, a.selectionEnd, withText, all)
        if (r) editor.select(r)
        return r
    }

    // (what is beside the text in the panel takes its presses: nothing goes to the pages below)
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; hoverEnabled: true; onWheel: function(w) { w.accepted = true } }

    component Tool: IconButton {
        property string does
        implicitWidth: 40
        implicitHeight: 40
        icon.width: 20
        icon.height: 20
        focusPolicy: Qt.NoFocus  // (the text keeps the keys and the keyboard)
        enabled: panel.document !== null && panel.document.editable
        onClicked: if (panel.editor) panel.editor.act(does)
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Item {
            id: toolsTop
            Layout.fillWidth: true
            Layout.preferredHeight: tools.parent === toolsTop ? tools.height : 0
        }
        Rectangle {
            id: tools
            objectName: "typstTools"
            // On a phone while the on-screen keyboard is open: right above it, within reach of the thumbs
            parent: win.layout.phoneLayout && win.insets.keyboardOpen ? toolsBottom : toolsTop
            width: parent ? parent.width : 0
            height: 44
            color: "#ffffff"
            Hairline { anchors.bottom: parent.bottom; width: parent.width; color: "#e3e5e8" }
            Flickable {
                id: toolFlick
                anchors.left: parent.left
                anchors.leftMargin: 4
                anchors.right: placeButton.left
                height: parent.height
                contentWidth: toolRow.implicitWidth
                contentHeight: height
                flickableDirection: Flickable.HorizontalFlick
                clip: true
                Row {
                    id: toolRow
                    anchors.verticalCenter: parent.verticalCenter
                    Tool { objectName: "typstHeading"; does: "heading"; iconName: "xqt-heading-1"; tip: qsTr("Heading: = (again: a level deeper)") }
                    Tool { objectName: "typstStrong"; does: "strong"; iconName: "xqt-bold"; tip: qsTr("Bold: *text* (Ctrl+B)") }
                    Tool { objectName: "typstEmphasis"; does: "emphasis"; iconName: "xqt-italic"; tip: qsTr("Italic: _text_ (Ctrl+I)") }
                    Tool { objectName: "typstBullets"; does: "bulletList"; iconName: "xqt-list"; tip: qsTr("List: - item") }
                    Tool { objectName: "typstNumbers"; does: "numberedList"; iconName: "xqt-list-ordered"; tip: qsTr("Numbered list: + item") }
                    Tool { objectName: "typstFormula"; does: "formula"; iconName: "xqt-sigma"; tip: qsTr("Formula: $x$") }
                    Tool { objectName: "typstReference"; does: "reference"; iconName: "xqt-book-open"; tip: qsTr("Reference or citation: @ and the labels and keys of the bibliography to choose from") }
                    Tool { objectName: "typstFigure"; does: "figure"; iconName: "xqt-file-image"; tip: qsTr("Picture as a figure (a copied picture: paste it, Ctrl+V)") }
                    Tool { objectName: "typstTable"; does: "table"; iconName: "xqt-table"; tip: qsTr("Table") }
                    Tool { objectName: "typstRaw"; does: "raw"; iconName: "xqt-code"; tip: qsTr("Code: `text`") }
                    Tool { objectName: "typstComment"; does: "comment"; iconName: "xqt-eye-off"; tip: qsTr("Comment: the lines are left out of the pages (Ctrl+/)") }
                    Tool { objectName: "typstIndent"; does: "indent"; iconName: "xqt-indent"; tip: qsTr("Indent (Tab)") }
                    Tool { objectName: "typstUnindent"; does: "unindent"; iconName: "xqt-outdent"; tip: qsTr("Unindent (Shift+Tab)") }
                }
            }
            Button {
                id: placeButton
                objectName: "typstShowPages"
                anchors.right: parent.right
                anchors.rightMargin: 6
                anchors.verticalCenter: parent.verticalCenter
                flat: true
                focusPolicy: Qt.NoFocus
                text: panel.beside ? "" : qsTr("Pages")
                icon.source: app.iconUrl("xqt-page-single")
                icon.width: 20
                icon.height: 20
                leftPadding: 10
                rightPadding: 10
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: panel.beside ? qsTr("Show the cursor's place in the pages") : qsTr("The pages, at the cursor's place")
                onClicked: panel.beside ? panel.document.showInPages() : panel.showPages()
            }
        }
        // An included file: the pages are its document's (qt/docs/features/typst.md, "Included files")
        Rectangle {
            objectName: "typstPartOf"
            visible: panel.document !== null && panel.document.mainName !== ""
            Layout.fillWidth: true
            Layout.preferredHeight: visible ? 32 : 0
            color: "#f1f3f4"
            Hairline { anchors.bottom: parent.bottom; width: parent.width; color: "#e3e5e8" }
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 4
                spacing: 4
                Label {
                    Layout.fillWidth: true
                    elide: Text.ElideMiddle
                    font.pixelSize: 12
                    color: "#5f6368"
                    textFormat: Text.PlainText
                    text: panel.document ? qsTr("A part of %1: its pages are shown here").arg(panel.document.mainName) : ""
                }
                Button {
                    objectName: "typstCompileAlone"
                    flat: true
                    focusPolicy: Qt.NoFocus
                    font.pixelSize: 12
                    text: qsTr("On its own")
                    ToolTip.visible: hovered
                    ToolTip.delay: 600
                    ToolTip.text: qsTr("Make the pages of this file alone")
                    onClicked: panel.document.compileAlone()
                }
            }
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Repeater {
                id: editors
                model: app.typst.documents
                TypstEditor { anchors.fill: parent }
            }
        }

        TypstMessages {
            Layout.fillWidth: true
            // (more while packages are asked for: their list and buttons are not to be cut off)
            Layout.maximumHeight: Math.max(44, Math.round(panel.height
                                  * (panel.document && panel.document.packagesState !== "" ? 0.6 : 0.35)))
            Layout.preferredHeight: implicitHeight
            document: panel.document
            onChosen: function(index) {
                panel.document.goToDiagnostic(index)
                if (panel.editor) panel.editor.area.forceActiveFocus()
            }
        }
        Item {
            id: toolsBottom
            Layout.fillWidth: true
            Layout.preferredHeight: tools.parent === toolsBottom ? tools.height : 0
        }
    }

    // The edge between the source and its pages: dragged, the share is remembered
    Rectangle {
        parent: panel
        visible: panel.beside
        x: panel.width - width
        width: 1
        height: panel.height
        color: "#d5d8dc"
    }
    Item {
        objectName: "typstDivider"
        parent: panel.parent  // (half of it is over the pages: beside the panel, or the canvas would take its presses)
        visible: panel.visible && panel.beside
        x: panel.x + panel.width - width / 2
        y: panel.y
        width: 16
        height: panel.height
        z: 3
        Rectangle {
            anchors.centerIn: parent
            width: 6
            height: 44
            radius: 3
            color: divide.active ? Material.accentColor : "#dfe2e6"
            border.width: 1
            border.color: "#60000000"
        }
        HoverHandler { cursorShape: Qt.SplitHCursor }
        DragHandler {
            id: divide
            target: null
            yAxis.enabled: false
            property real from: 0
            onActiveChanged: {
                if (active) {
                    from = panel.width
                    panel.liveShare = panel.share
                } else {
                    const s = panel.liveShare
                    win.chooseLayout("typstSplit", Math.abs(s - 0.45) < 0.01 ? "" : s.toFixed(3))
                    panel.liveShare = -1
                }
            }
            onTranslationChanged: if (active) panel.liveShare = Math.max(0.25, Math.min(0.75, (from + translation.x) / panel.areaWidth))
        }
    }
}
