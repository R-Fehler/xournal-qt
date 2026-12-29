// xournal-qt: part of the main window (Main.qml). Go to a heading (Ctrl+Shift+O, qt/docs/features/navigation.md): the
// headings of the whole document, typing filters them, Up and Down choose, Enter goes there (a step of Back).
//  - Typst: the headings of all its files, as typeset (the outline of its pages); the source's cursor follows.
//  - Markdown written as its source: the headings of the text (exact places in it).
//  - Any other document: its table of contents (the PDF's outline, else the chapters written in it).
// While searching, a Typst document's labels and figures come after the headings that match.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

Popup {
    id: box
    objectName: "headingsBox"
    /// What it lies over (the canvas)
    property Item over: null
    property var all: []
    /// Typst: its labelled elements and figures (shown only when searching, after the headings)
    property var more: []
    property var landmarksOf: null
    /// The source the headings are of (kind "text"), else null (kind "page")
    property var source: null
    property Item returnTo: null
    readonly property var shown: {
        const words = field.text.toLowerCase().split(/\s+/).filter(w => w !== "")
        if (words.length === 0) return all
        const has = (text, w) => text.toLowerCase().indexOf(w) >= 0
        return all.filter(h => words.every(w => has(h.title, w)))
                  .concat(more.filter(h => words.every(w => has(h.title, w) || has(h.label, w))))
    }
    parent: Overlay.overlay
    // (in the window's middle, below its bars: where `over` begins when it opens)
    property real topY: 0
    width: Math.min(520, win.width - 32)
    height: Math.min(win.height - topY - 24, 72 + Math.max(1, shown.length) * listView.rowHeight)
    x: (win.width - width) / 2
    y: topY + 12
    padding: 8
    focus: true
    background: Rectangle { color: "#ffffff"; border.color: "#d0d4d9"; radius: 6 }

    function textHeadings(of) {
        return of ? of.outline().filter(h => h.level > 0).map(h => ({ title: h.title, level: h.level, position: h.position, kind: "text" })) : []
    }
    /// Open with the headings of `asking` (a source's editor), else of the current tab
    function openFor(asking) {
        const current = asking || app.typst.current || app.sources.current
        const language = current ? current.language : ""
        source = null
        more = []
        let list = []
        if (language === "markdown") {
            source = current
            list = textHeadings(current)
        } else {
            list = app.outline.headings().map(h => ({ title: h.title, level: h.level + 1, page: h.page, top: h.top, left: h.left, kind: "page" }))
            if (language === "typst") {
                more = current.landmarks().map(l => ({ title: l.title || l.label, label: l.label, figure: l.figure, level: 1,
                                                       page: l.page, top: l.top, left: l.left, kind: "page", extra: true,
                                                       file: l.file, startByte: l.startByte }))
                landmarksOf = current
            }
            if (list.length === 0 && language === "typst") {
                source = current  // (not typeset yet: the headings of the text)
                list = textHeadings(current)
            }
        }
        all = list
        // The one shown now: the last heading on a page up to the current one
        let at = 0
        const page = app.pageNumber - 1
        for (let i = 0; i < list.length; ++i) if (list[i].kind === "page" && list[i].page <= page) at = i
        returnTo = win.activeFocusItem
        topY = over ? over.mapToItem(null, 0, 0).y : 0
        field.text = ""
        open()
        listView.currentIndex = at
        Qt.callLater(listView.positionViewAtIndex, at, ListView.Center)
    }
    function goTo(row) {
        const h = shown[row]
        if (!h) return
        const from = source
        returnTo = h.kind === "text" ? returnTo : null  // (a page: the pages keep the focus)
        close()
        if (h.kind === "text") {
            from.jumpTo(h.position)  // (Back comes back)
        } else if (h.extra) {
            // (the pages to it, the cursor to where it is written: exact, also for a figure with no text at its top)
            app.jumpToPlace(h.page, Qt.rect(Math.max(0, h.left), h.top, 10, 10))
            landmarksOf.goToLandmark(h.file, h.startByte)
        } else {
            app.goToHeading(h.page, h.top, h.left)
        }
    }
    onOpened: field.forceActiveFocus()
    onClosed: if (returnTo) returnTo.forceActiveFocus()

    contentItem: Column {
        spacing: 4
        TextField {
            id: field
            objectName: "headingsField"
            width: parent.width
            height: 48
            placeholderText: qsTr("Heading")
            inputMethodHints: Qt.ImhNoPredictiveText
            onTextChanged: listView.currentIndex = 0
            onAccepted: box.goTo(listView.currentIndex)
            Keys.onPressed: function(event) {
                const by = event.key === Qt.Key_Down ? 1 : event.key === Qt.Key_Up ? -1
                         : event.key === Qt.Key_PageDown ? 8 : event.key === Qt.Key_PageUp ? -8 : 0
                if (by === 0) return
                listView.currentIndex = Math.max(0, Math.min(listView.count - 1, listView.currentIndex + by))
                event.accepted = true
            }
        }
        ListView {
            id: listView
            objectName: "headingsList"
            readonly property int rowHeight: win.adaptive.touchProfile ? win.adaptive.minTarget : 32
            width: parent.width
            height: parent.height - field.height - parent.spacing
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            highlightMoveDuration: 0
            model: box.shown
            ScrollBar.vertical: ScrollBar {}
            delegate: ItemDelegate {
                required property var modelData
                required property int index
                width: listView.width
                height: listView.rowHeight
                highlighted: index === listView.currentIndex
                focusPolicy: Qt.NoFocus
                onClicked: box.goTo(index)
                contentItem: Item {
                    Label {
                        id: kindLabel
                        anchors { left: parent.left; verticalCenter: parent.verticalCenter }
                        visible: modelData.extra === true
                        width: visible ? implicitWidth + 8 : 0
                        text: modelData.figure ? qsTr("Figure") : qsTr("Label")
                        color: "#6b6f75"
                        font.pixelSize: 11
                    }
                    Label {
                        id: labelName
                        anchors { right: pageLabel.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
                        visible: modelData.extra === true && modelData.label !== ""
                        width: visible ? Math.min(implicitWidth, parent.width / 3) : 0
                        elide: Text.ElideRight
                        textFormat: Text.PlainText
                        text: modelData.label ? "@" + modelData.label : ""
                        color: "#d01884"
                        font.pixelSize: 12
                    }
                    Label {
                        anchors { left: kindLabel.right; right: labelName.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
                        leftPadding: modelData.extra ? 0 : (modelData.level - 1) * 14
                        elide: Text.ElideRight
                        textFormat: Text.PlainText
                        text: modelData.title
                        color: "#202124"
                        font.weight: modelData.level === 1 && !modelData.extra ? Font.DemiBold : Font.Normal
                    }
                    Label {
                        id: pageLabel
                        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                        visible: modelData.kind === "page"
                        text: modelData.kind === "page" ? String(modelData.page + 1) : ""
                        color: "#6b6f75"
                        font.pixelSize: 12
                    }
                }
            }
            Label {
                visible: listView.count === 0
                anchors.centerIn: parent
                color: "#6b6f75"
                text: box.all.length === 0 ? qsTr("No headings yet") : qsTr("Nothing has this name")
            }
        }
    }
}
