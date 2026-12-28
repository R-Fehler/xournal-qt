// The window's sidebar (qt/docs/features/adaptive-layout.md, "The sidebar"): one for the library and the documents, at
// the same place, as wide and as open in both (ChromeLayout.qml). The library's part (LibrarySidebar) is all of it while
// the home screen is shown; beside a document it is the first of its tabs. The others: the pages, the layers, the
// contents, the annotations (AnnotationList), the to-dos linked to the document (DocumentTodos), its recordings
// (RecordingList) and its version history (HistoryPanel: the versions a PDF with notes keeps; while it keeps none, what
// that is and the switch).
// The pages: thumbnails; tap one to go there; Ctrl/Shift+click to select pages; a finger held on a page starts the
// selection mode with that page selected (taps then select, until the selection is empty or the bar's ✕); press and hold,
// then move, to drag the selected pages to another place; right click or ⋮ for the page menu; Ctrl+C/X/V, Delete and
// Ctrl+Z (the one undo of the document) with the keyboard. While searching, pages with hits are framed and the list can
// be limited to them.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtQuick.Window
import XournalQt.Shell
import "DevicePixels.js" as DevicePixels

Rectangle {
    id: sidebar
    color: "#eceef1"
    // (nothing below it takes a tap or the wheel)
    MouseArea { anchors.fill: parent; onWheel: function(wheel) { wheel.accepted = true } }
    // (the home screen is nearly of its color)
    Rectangle { visible: sidebar.atHome; z: 1; anchors.right: parent.right; width: 1; height: parent.height; color: "#d5d8dc" }
    /// The tab chosen beside a document: "library", "pages", "layers", "contents", "annotations", "todos", "recordings" or
    /// "history" (kept while the home screen is shown)
    property string mode: "pages"
    /// The home screen is shown: the library, and no tabs
    readonly property bool atHome: app.homeVisible
    /// What it shows now
    readonly property string shownMode: atHome ? "library" : mode
    readonly property bool showContents: shownMode === "contents"
    /// A table of contents, or bookmarks (listed at the top of it)
    readonly property bool hasContents: app.outline.available || app.bookmarks.length > 0
    /// Read again a moment after a change (it looks at every page)
    property bool hasRecordings: false
    function lookForRecordings() {
        hasRecordings = app.audio.hasRecordings()
        if (mode === "recordings" && !hasRecordings) mode = "pages"
    }
    onVisibleChanged: if (visible) recordingsTimer.restart()
    onAtHomeChanged: if (!atHome) recordingsTimer.restart()
    Component.onCompleted: recordingsTimer.restart()
    Timer { id: recordingsTimer; interval: 400; onTriggered: if (sidebar.visible && !sidebar.atHome) sidebar.lookForRecordings() }
    Connections {
        target: app
        function onUndoRedoChanged() { recordingsTimer.restart() }
        function onTitleChanged() { recordingsTimer.restart() }
    }
    /// A page, an entry of the contents or an annotation was tapped and is shown now (a drawer closes then)
    signal pagePicked()
    /// The History panel asks for a version's message (-1: "Save with a message…")
    signal versionMessageRequested(int id)
    /// Room at the bottom for the system's navigation bar (its lists end above it; the sidebar's color goes on below)
    property real bottomInset: 0
    /// Touch: taps select pages instead of going there (a finger held on a page turns it on; it ends when the selection
    /// is empty)
    property bool selectionMode: false
    Connections {
        target: app.pages
        function onSelectionChanged() { if (app.pages.selectionCount === 0) sidebar.selectionMode = false }
    }
    // The annotations are read only while they are shown
    Binding { target: app.annotations; property: "active"; value: sidebar.visible && sidebar.shownMode === "annotations" }
    // The versions too (reading them reads the whole file)
    Binding { target: app.versions; property: "active"; value: sidebar.visible && sidebar.shownMode === "history" }
    onModeChanged: if (mode === "contents" && !hasContents) mode = "pages"

    // The modes: an icon each (their words do not fit side by side: 210 px beside the page; in two rows where a
    // finger's targets do not fit in one), the name of the one shown below them. A tip on hover, the name above a
    // finger held on it.
    // (which of them are shown is not in the list: it would be another one whenever a document gets its first bookmark or
    // recording, with buttons made anew under the finger)
    readonly property var modes: [
        { key: "library", text: qsTr("Library"), icon: "xqt-library" },
        { key: "pages", text: qsTr("Pages"), icon: "xqt-pages-grid" },
        { key: "layers", text: qsTr("Layers"), icon: "xqt-layers" },
        { key: "contents", text: qsTr("Contents"), icon: "xqt-toc" },
        { key: "annotations", text: qsTr("Annotations"), icon: "xopp-tool-highlighter" },
        // (the to-dos linked to it, of the library's lists)
        { key: "todos", text: qsTr("To-dos"), icon: "xqt-list-todo" },
        { key: "recordings", text: qsTr("Recordings"), icon: "xqt-volume" },
        // (the versions a PDF with notes keeps)
        { key: "history", text: qsTr("Version history"), icon: "xqt-history" }
    ]
    function offers(key) {
        return key === "contents" ? hasContents : key === "todos" ? app.library.available
             : key === "recordings" ? hasRecordings : true
    }
    Column {
        id: switchRow
        visible: !sidebar.atHome
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: 6
        spacing: 2
        Flow {
            id: switchFlow
            width: parent.width
            /// The smallest tab, and how many of them go into a row
            readonly property int smallest: win.adaptive.touchProfile ? win.adaptive.minTarget : 30
            readonly property int count: {
                let n = 0
                for (const m of sidebar.modes) if (sidebar.offers(m.key)) ++n
                return n
            }
            readonly property int perRow: Math.max(1, Math.min(count, Math.floor(width / smallest)))
            Repeater {
                model: sidebar.modes
                delegate: IconButton {
                    id: switchButton
                    required property var modelData
                    readonly property bool active: sidebar.mode === modelData.key
                    objectName: "sidebar" + modelData.key.charAt(0).toUpperCase() + modelData.key.slice(1) + "Button"
                    visible: sidebar.offers(modelData.key)
                    width: Math.floor(switchFlow.width / switchFlow.perRow)
                    height: switchFlow.smallest  // (a finger: bigger)
                    padding: 0
                    iconName: modelData.icon
                    icon.width: 19
                    icon.height: 19
                    tip: modelData.text
                    Accessible.name: modelData.text
                    onClicked: sidebar.mode = modelData.key
                    background: Rectangle {
                        radius: 16
                        color: switchButton.active ? "#ffffff" : switchButton.pressed ? "#d5d8dc" : "transparent"
                    }
                }
            }
        }
        Label {
            objectName: "sidebarModeName"
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
            font.pixelSize: 12
            font.weight: Font.DemiBold
            color: "#5f6368"
            text: {
                for (const m of sidebar.modes) if (m.key === sidebar.mode) return m.text
                return ""
            }
        }
    }
    // The library's sidebar, made when it is first looked at. Its folders stay as they were unfolded, from the home
    // screen to a document and back; marked is the folder of the grid, or the document shown
    LibraryTreeModel {
        id: libraryTree
        library: app.library
        followsGrid: sidebar.atHome
        currentFile: app.documentFile
        active: libraryLoader.visible
    }
    Loader {
        id: libraryLoader
        objectName: "sidebarLibrary"
        property bool used: false
        onVisibleChanged: if (visible) used = true
        Component.onCompleted: if (visible) used = true  // (there from the start: on the home screen)
        active: used
        visible: sidebar.visible && sidebar.shownMode === "library"
        anchors.top: sidebar.atHome ? parent.top : switchRow.bottom
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        sourceComponent: LibrarySidebar {
            objectName: "librarySidebar"
            home: homeView
            tree: libraryTree
            color: "transparent"
            bottomInset: sidebar.bottomInset
            onChosen: sidebar.pagePicked()
            // (a document opened here, the sidebar beside it: the tree that was at hand stays)
            onDocumentOpened: if (win.layout.sidebarDocked && !app.homeVisible) sidebar.mode = "library"
        }
    }
    // Where the panels of the modes are, but for the library's (which goes on below the navigation bar) and the pages'
    Item {
        id: panels
        anchors.top: switchRow.bottom
        anchors.topMargin: 4
        anchors.bottom: parent.bottom
        anchors.bottomMargin: sidebar.bottomInset
        anchors.left: parent.left
        anchors.right: parent.right
    }
    HistoryPanel {
        objectName: "historyPanel"
        onPicked: sidebar.pagePicked()
        onMessageRequested: function(id) { sidebar.versionMessageRequested(id) }
        visible: sidebar.shownMode === "history"
        anchors.fill: panels
    }
    DocumentTodos {
        objectName: "documentTodos"
        visible: sidebar.shownMode === "todos"
        anchors.fill: panels
    }
    RecordingList {
        objectName: "recordingList"
        onPagePicked: sidebar.pagePicked()
        visible: sidebar.shownMode === "recordings"
        anchors.fill: panels
        anchors.leftMargin: 4
        anchors.rightMargin: 4
    }
    AnnotationList {
        onPicked: sidebar.pagePicked()
        visible: sidebar.shownMode === "annotations"
        anchors.fill: panels
    }
    LayerList {
        visible: sidebar.shownMode === "layers"
        anchors.fill: panels
    }
    OutlineList {
        onPicked: sidebar.pagePicked()
        visible: sidebar.showContents && sidebar.hasContents
        anchors.fill: panels
    }

    // The selection mode: how many pages are selected, their menu, and the way out
    Pane {
        id: selectionBar
        objectName: "sidebarSelectionBar"
        visible: sidebar.selectionMode && sidebar.shownMode === "pages"
        anchors.top: switchRow.bottom
        anchors.topMargin: 4
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.leftMargin: 6
        anchors.rightMargin: 6
        padding: 0
        leftPadding: 10
        background: Rectangle { radius: height / 2; color: "#ffffff" }
        RowLayout {
            width: parent.width
            spacing: 0
            Label {
                Layout.fillWidth: true
                elide: Text.ElideRight
                text: app.pages.selectionCount === 1 ? qsTr("1 page selected")
                                                     : qsTr("%1 pages selected").arg(app.pages.selectionCount)
                color: "#3c4043"
            }
            IconButton {
                objectName: "sidebarSelectionMenu"
                iconName: "xqt-more"
                tip: qsTr("What to do with the selected pages")
                implicitWidth: 40; implicitHeight: 40
                icon.width: 20; icon.height: 20
                enabled: app.pages.selectionCount > 0
                onClicked: pageMenu.openFor(app.pages.selectedPages()[0], this, 0, height)
            }
            IconButton {
                objectName: "sidebarSelectionDone"
                iconName: "xqt-close"
                tip: qsTr("Clear the selection")
                implicitWidth: 40; implicitHeight: 40
                icon.width: 20; icon.height: 20
                onClicked: { app.pages.clearSelection(); sidebar.selectionMode = false }
            }
        }
    }

    SearchFilterChip {
        id: filterChip
        anchors.top: selectionBar.visible ? selectionBar.bottom : (switchRow.visible ? switchRow.bottom : parent.top)
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: 8
        visible: app.searchQuery !== "" && sidebar.shownMode === "pages"
    }

    PageKeys { id: pageKeys }
    PageMenu { id: pageMenu }

    ListView {
        id: list
        objectName: "sidebarList"
        visible: sidebar.shownMode === "pages"
        anchors.top: filterChip.visible ? filterChip.bottom
                   : selectionBar.visible ? selectionBar.bottom : (switchRow.visible ? switchRow.bottom : parent.top)
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.topMargin: 10
        anchors.bottomMargin: 10 + sidebar.bottomInset
        spacing: 14
        clip: true
        model: app.filteredPages
        boundsBehavior: Flickable.StopAtBounds
        // (count: re-evaluated when the filter changes)
        currentIndex: (app.filteredPages.count, app.filteredPages.rowOf(app.pages.currentPage))
        onCurrentIndexChanged: if (currentIndex >= 0 && !pageDrag.active) positionViewAtIndex(currentIndex, ListView.Contain)
        ScrollBar.vertical: ScrollBar {}
        TouchpadMomentum { flickable: list }
        property RaceWatch race: RaceWatch { flickable: list }
        // At the end: add pages
        footer: AppendPages { width: list.width; visible: !app.homeVisible && !win.modes.readOnlyOn && app.textDocument !== "typst" }

        Keys.onShortcutOverride: function(event) { event.accepted = pageKeys.isPageKey(event) }
        Keys.onPressed: function(event) {
            if (pageKeys.handle(event)) event.accepted = true
            else if (event.key === Qt.Key_Escape) { app.pages.clearSelection(); sidebar.selectionMode = false; event.accepted = true }
        }

        delegate: Item {
            id: entry
            required property int pageIndex
            required property int pageNumber
            required property real aspect
            required property string thumbnail
            required property string sketch
            required property bool current
            required property bool selected
            required property var searchHits
            required property int currentSearchHit
            required property int searchHitCount
            /// Its bookmark as shown ("": none)
            required property string bookmark
            /// It has a recording
            required property bool audio
            /// It differs from the version it is compared with (app.compare)
            required property bool differs
            width: list.width
            height: frame.height + pageLabel.height + 4

            Rectangle {
                id: frame
                anchors.horizontalCenter: parent.horizontalCenter
                // (at its own width the sidebar has room for the names in Library, and the pages stay small enough
                // to see several; dragged wider they grow with it)
                width: win.adaptive.phone ? list.width - 36
                     : Math.min(list.width - 36, 174 + Math.max(0, sidebar.width - win.layout.sidebarAuto))
                height: width * entry.aspect
                color: "white"
                border.width: DevicePixels.whole(entry.current || entry.selected || entry.searchHitCount > 0 ? 3 : 1, Screen.devicePixelRatio)
                border.color: entry.selected || entry.current ? Material.accentColor
                            : (entry.searchHitCount > 0 ? "#f9a825" : "#b9bcc1")
                PagePicture {
                    anchors.fill: parent
                    anchors.margins: frame.border.width
                    objectName: "sidebarThumbnail"
                    sketch: entry.sketch
                    thumbnail: entry.thumbnail
                    racing: list.race.racing
                    // By the frame, not by this image: the frame's border is thicker on the current page, and a new
                    // size would draw the page again - each page that is scrolled past blinked
                    // (while the sidebar's width is dragged the picture is only scaled: drawn again once let go)
                    sourceWidth: drawnWidth
                    property int drawnWidth: Math.round(frame.width)
                    Binding on drawnWidth {
                        when: win.layout.sidebarWidthLive === 0
                        value: Math.round(frame.width)
                        restoreMode: Binding.RestoreNone
                    }
                }
                Repeater {
                    model: entry.searchHits
                    delegate: Rectangle {
                        required property var modelData
                        required property int index
                        x: modelData.x * frame.width - 1
                        y: modelData.y * frame.height - 1
                        width: Math.max(3, modelData.width * frame.width + 2)
                        height: Math.max(3, modelData.height * frame.height + 2)
                        color: index === entry.currentSearchHit ? "#ccff7800" : "#a0ffd200"
                    }
                }
                SelectionMark { visible: entry.selected }
                // Changed in a comparison (app.compare): a bar along its left edge
                Rectangle {
                    objectName: "sidebarDiffers"
                    visible: entry.differs
                    anchors.right: parent.left
                    anchors.rightMargin: 3
                    width: 5
                    height: parent.height
                    radius: 2
                    color: "#9334e6"
                }
                HitBadge { count: entry.searchHitCount; anchors.left: parent.left; anchors.top: parent.top; anchors.margins: 4 }
                // A bookmarked page: the ribbon (qt/docs/features/bookmarks.md)
                Image {
                    objectName: "sidebarRibbon"
                    visible: entry.bookmark !== ""
                    anchors.right: parent.right
                    anchors.rightMargin: 42
                    y: -3
                    source: app.iconUrl("xqt-bookmark-filled")
                    sourceSize: Qt.size(16, 20)
                }
                AudioMark { objectName: "sidebarAudio"; visible: entry.audio }
                PageArea {
                    dragOverlay: pageDrag
                    pageIndex: entry.pageIndex
                    delegateItem: entry
                    onTapped: function(modifiers) {
                        list.forceActiveFocus()
                        if (modifiers & (Qt.ControlModifier | Qt.ShiftModifier)) {
                            app.pages.select(entry.pageIndex, modifiers)
                        } else if (sidebar.selectionMode) {
                            app.pages.toggleSelected(entry.pageIndex)
                        } else {
                            app.pages.clearSelection()
                            app.pages.setAnchor(entry.pageIndex)
                            app.jumpToPage(entry.pageIndex)
                            sidebar.pagePicked()
                        }
                    }
                    onHeld: list.forceActiveFocus()
                    // A finger held on a page: the selection mode with the page selected (moving on drags it)
                    onHeldToSelect: {
                        sidebar.selectionMode = true
                        if (!app.pages.isSelected(entry.pageIndex)) app.pages.toggleSelected(entry.pageIndex)
                    }
                    onMenuRequested: function(x, y) { pageMenu.openFor(entry.pageIndex, frame, x, y) }
                }
                ToolButton {
                    anchors.top: parent.top
                    anchors.right: parent.right
                    implicitWidth: 40
                    implicitHeight: 40
                    icon.source: app.iconUrl("xqt-more")
                    icon.width: 20
                    icon.height: 20
                    icon.color: "#3c4043"
                    display: AbstractButton.IconOnly
                    opacity: entry.current || entry.selected || hovered ? 1 : 0.55
                    onClicked: pageMenu.openFor(entry.pageIndex, this, 0, height)
                }
            }
            Label {
                id: pageLabel
                anchors.top: frame.bottom
                anchors.topMargin: 3
                anchors.horizontalCenter: parent.horizontalCenter
                width: Math.min(implicitWidth, list.width - 16)
                elide: Text.ElideRight
                text: entry.bookmark !== "" ? entry.pageNumber + " · " + entry.bookmark : entry.pageNumber
                color: entry.current ? Material.accentColor : "#5f6368"
                font.weight: entry.current ? Font.DemiBold : Font.Normal
            }
        }
    }
    PageDragOverlay {
        id: pageDrag
        view: list
    }
}
