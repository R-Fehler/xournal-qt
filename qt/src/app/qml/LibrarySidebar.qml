// xournal-qt: the library's sidebar (qt/docs/features/library.md, "The sidebar"): the library's name with the menu of
// the libraries, its sections (Recent, Tags, To-dos, Memos, Stickers) with their numbers, and its folders and documents
// as a tree.
// LibraryDrawer shows it beside the library's grid (or over it): a section shows its page there, a folder opens in
// the grid, a document opens as a tab.
// The page sidebar's Library tab (PageSidebar.qml) shows the same beside a document (`inDocument`): there a folder
// unfolds in the sidebar and the page stays; "Open in library" at its end goes to the library tab at that folder.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import XournalQt.Shell
import "Popups.js" as Popups

Rectangle {
    id: side
    color: "#eceef1"
    /// The folders and documents listed (LibraryTreeModel): made by the place that shows it
    required property var tree
    /// The home screen (its pages, its dialogs)
    required property var home
    /// Beside a document's page, not in the library tab
    property bool inDocument: false
    /// Room at the bottom for the system's navigation bar (the tree ends above it; the color goes on below)
    property real bottomInset: 0
    /// Something was chosen that is shown elsewhere now (a drawer closes then)
    signal chosen()

    readonly property bool touch: win.adaptive.touchProfile
    /// A row: what a finger needs, else a compact line
    readonly property int rowHeight: touch ? win.adaptive.minTarget : 34

    /// A page of the home screen (HomeView's `page`)
    function showPage(page) {
        home.page = page
        toLibrary()
    }
    /// A folder of the library (relative) in the grid
    function showFolder(folder) {
        home.showFolder(folder)
        toLibrary()
    }
    function toLibrary() {
        side.chosen()
        if (side.inDocument) app.homeVisible = true
    }
    function openDocument(path) {
        side.chosen()
        app.openListed([path])  // (a file that is not a document: with the system's app)
    }

    LibraryCounts {
        id: counts
        library: app.library
        todos: app.libraryTodos
        active: side.visible
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.topMargin: 6
        spacing: 0

        // The library shown: its name; a tap opens the menu of the libraries
        AbstractButton {
            id: libraryMenuButton
            objectName: "libraryMenuButton"
            Layout.fillWidth: true
            Layout.leftMargin: 6
            Layout.rightMargin: 6
            implicitHeight: win.adaptive.minTarget
            readonly property string label: app.library.available ? app.library.name : qsTr("Library")
            Accessible.name: qsTr("Libraries: %1").arg(label)
            // (a folder elsewhere opened as library: where it is)
            ToolTip.visible: hovered && !libraryMenu.visible
            ToolTip.text: app.library.external ? qsTr("%1 — a folder in %2").arg(label)
                                                     .arg(app.displayPath(app.library.rootPath.substring(0, app.library.rootPath.lastIndexOf("/"))))
                                               : qsTr("Libraries")
            ToolTip.delay: 600
            onClicked: Popups.openAt(libraryMenu)
            background: Rectangle {
                radius: 8
                color: libraryMenuButton.pressed ? "#d5d8dc" : libraryMenuButton.hovered ? "#e1e4e8" : "transparent"
            }
            contentItem: RowLayout {
                spacing: 8
                Image {
                    Layout.leftMargin: 8
                    source: app.iconUrl(app.library.external ? "xqt-folder" : "xqt-library")
                    sourceSize.width: 20
                    sourceSize.height: 20
                }
                Label {
                    objectName: "librarySidebarName"
                    text: libraryMenuButton.label
                    elide: Text.ElideRight
                    font.pixelSize: 16
                    font.weight: Font.DemiBold
                    color: "#202124"
                    Layout.maximumWidth: implicitWidth + 1
                    Layout.fillWidth: true
                }
                Image {
                    source: app.iconUrl("xqt-chevron-down")
                    sourceSize.width: 18
                    sourceSize.height: 18
                }
                Item { Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.preferredWidth: 0 }
            }
            LibraryMenu { id: libraryMenu; home: side.home; onLeaving: side.chosen() }
        }

        ListView {
            id: list
            objectName: "libraryTree"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: side.tree
            // (the sections scroll with the tree: a short window has room for the folders)
            header: ColumnLayout {
                width: list.width
                spacing: 0
                // --- the sections ---
                SectionRow {
                    objectName: "recentPageButton"
                    page: 1
                    text: qsTr("Recent")
                    iconName: "xqt-history"
                    note: app.recent.count > 0 ? app.recent.count : ""
                }
                SectionRow {
                    objectName: "tagsPageButton"
                    page: 4
                    text: qsTr("Tags")
                    iconName: "xqt-tag"
                    note: counts.tags > 0 ? counts.tags : ""
                    visible: app.library.available
                }
                SectionRow {
                    objectName: "todosPageButton"
                    page: 3
                    text: qsTr("To-dos")
                    iconName: "xqt-list-todo"
                    note: counts.openTodos > 0 ? qsTr("%1 open").arg(counts.openTodos) : ""
                    visible: app.library.available
                    addTip: qsTr("New to-do")
                    onAdd: { side.showPage(3); side.home.newTodo() }
                }
                SectionRow {
                    objectName: "memosPageButton"
                    page: 5
                    text: qsTr("Memos")
                    iconName: "xqt-mic"
                    visible: app.library.available
                    addTip: app.audio.available ? qsTr("New memo") : ""
                    onAdd: { side.showPage(5); side.home.newMemo() }
                }
                // The library's sticker collections: there once the folder is
                SectionRow {
                    objectName: "stickersSectionRow"
                    folder: "Stickers"
                    text: qsTr("Stickers")
                    iconName: "xqt-sticker"
                    visible: app.library.available && counts.hasStickers
                }

                // --- the folders ---
                Rectangle {
                    visible: app.library.available
                    Layout.fillWidth: true
                    Layout.topMargin: 6
                    Layout.leftMargin: 14
                    Layout.rightMargin: 14
                    implicitHeight: 1
                    color: "#d5d8dc"
                }
                // Folders: the documents the library shows. Files: everything on disk (kept per library; the grid the same)
                Rectangle {
                    visible: app.library.available
                    Layout.fillWidth: true
                    Layout.leftMargin: 10
                    Layout.rightMargin: 10
                    Layout.topMargin: 8
                    Layout.bottomMargin: 4
                    implicitHeight: side.touch ? 44 : 30
                    radius: height / 2
                    color: "#e1e4e8"
                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 2
                        spacing: 2
                        ListedTab {
                            objectName: "librarySidebarFolders"
                            text: qsTr("Folders")
                            files: false
                            tip: qsTr("The folders with the documents the library shows")
                        }
                        ListedTab {
                            objectName: "librarySidebarFiles"
                            text: qsTr("Files")
                            files: true
                            tip: qsTr("Every file in the folders; one that is not a document opens with its app")
                        }
                    }
                }
            }
            ScrollBar.vertical: ScrollBar {}
            TouchpadMomentum { flickable: list }
            footer: Item { width: 1; height: 8 + side.bottomInset }
            // The folder the grid shows (the open document) stays in view
            readonly property int marked: side.tree ? side.tree.currentRow : -1
            onMarkedChanged: showMarked()
            onHeightChanged: showMarked()
            Component.onCompleted: showMarked()
            function showMarked() { if (marked >= 0) Qt.callLater(list.positionViewAtIndex, marked, ListView.Contain) }
            delegate: TreeRow {}
            Label {
                objectName: "libraryTreeEmpty"
                visible: app.library.available && list.count === 0
                x: 14
                y: (list.headerItem ? list.headerItem.height : 0) + 6
                width: list.width - 28
                wrapMode: Text.Wrap
                font.pixelSize: 13
                color: "#6b6f75"
                text: app.library.allFiles ? qsTr("No folders or files yet") : qsTr("No folders or documents yet")
            }
        }
    }

    // A section: its icon, its name and its number; chosen while its page (or its folder) is shown
    component SectionRow: AbstractButton {
        id: section
        property int page: -1
        property string folder: ""
        property string iconName
        property string note
        /// It has a "+" at its end: what it makes
        property string addTip: ""
        signal add()
        readonly property bool active: app.homeVisible && (folder !== "" ? side.home.page === 0 && app.library.folder === folder
                                                                         : side.home.page === page)
        Layout.fillWidth: true
        Layout.leftMargin: 6
        Layout.rightMargin: 6
        implicitHeight: side.rowHeight
        focusPolicy: Qt.TabFocus
        Accessible.name: note !== "" ? text + ", " + note : text
        onClicked: folder !== "" ? side.showFolder(folder) : side.showPage(page)
        background: Rectangle {
            radius: 8
            color: section.active ? "#ffffff" : section.pressed ? "#d5d8dc" : section.hovered ? "#e1e4e8" : "transparent"
        }
        contentItem: RowLayout {
            spacing: 10
            Image {
                Layout.leftMargin: 9
                source: app.iconUrl(section.iconName)
                sourceSize.width: 18
                sourceSize.height: 18
            }
            Label {
                Layout.fillWidth: true
                text: section.text
                elide: Text.ElideRight
                font.weight: section.active ? Font.DemiBold : Font.Normal
                color: "#202124"
            }
            Label {
                objectName: section.objectName + "Count"
                Layout.rightMargin: plus.visible ? 0 : 10
                visible: text !== ""
                text: section.note
                font.pixelSize: 12
                color: "#5f6368"
            }
            Loader {
                id: plus
                active: section.addTip !== "" && !win.modes.readOnlyOn
                visible: active
                sourceComponent: IconButton {
                    objectName: section.objectName + "Add"
                    iconName: "xqt-plus"
                    tip: section.addTip
                    label: section.addTip
                    implicitWidth: side.touch ? 44 : 30
                    implicitHeight: side.touch ? 44 : 30
                    icon.width: 18
                    icon.height: 18
                    onClicked: section.add()
                }
            }
        }
    }

    // One side of the switch Folders | Files
    component ListedTab: AbstractButton {
        id: listed
        property bool files: false
        property string tip
        readonly property bool active: app.library.allFiles === files
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.preferredWidth: 1
        focusPolicy: Qt.TabFocus
        Accessible.name: text
        Accessible.checkable: true
        Accessible.checked: active
        onClicked: app.library.allFiles = files
        ToolTip.visible: hovered
        ToolTip.text: tip
        ToolTip.delay: 600
        background: Rectangle {
            radius: height / 2
            color: listed.active ? "#ffffff" : listed.pressed ? "#d5d8dc" : "transparent"
        }
        contentItem: Label {
            text: listed.text
            elide: Text.ElideRight
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            font.pixelSize: 13
            font.weight: listed.active ? Font.DemiBold : Font.Normal
            color: listed.active ? "#202124" : "#5f6368"
        }
    }

    // A folder (its arrow folds it) or a document of the tree
    component TreeRow: AbstractButton {
        id: row
        required property int index
        required property string name
        required property string path
        required property string folder
        required property int depth
        required property bool isFolder
        required property bool expanded
        required property bool hasChildren
        required property bool current
        required property string kind
        required property string fileIcon
        /// Not a document: greyed a little, it opens with the system's app
        readonly property bool foreign: kind === "other"
        objectName: isFolder ? "libraryTreeFolder" : "libraryTreeDocument"
        width: ListView.view ? ListView.view.width : 0
        // (a long name takes up to three lines)
        height: Math.max(side.rowHeight, Math.ceil(nameLabel.implicitHeight) + 10)
        /// Without the .xopp every note has (as on the cards); with Files the whole file name
        readonly property string shownName: isFolder || app.library.allFiles ? name : name.replace(/\.(xopp|xoj)$/i, "")
        /// A finger held on it: the whole name and where it is, while held
        property bool held: false
        PointHandler { id: finger; acceptedDevices: PointerDevice.TouchScreen }
        property bool heldPointer: false  // (a mouse or a pen held on it: a click, once it is let go)
        onPressAndHold: if (finger.active) held = true; else heldPointer = true
        onReleased: {
            const click = heldPointer
            held = false
            heldPointer = false
            if (click) row.clicked()
        }
        onCanceled: { held = false; heldPointer = false }
        /// The whole name, and below it the folder it is in
        readonly property string whole: {
            const above = isFolder ? folder.substring(0, Math.max(0, folder.lastIndexOf("/"))) : folder
            return above !== "" ? name + "\n" + above.replace(/\//g, " › ") : name
        }
        Loader {
            active: row.held
            sourceComponent: ToolTip {
                objectName: "libraryTreeHeld"
                visible: true
                delay: 0
                text: row.whole
                y: -height - 12
            }
        }
        focusPolicy: Qt.TabFocus
        leftPadding: 0
        rightPadding: 0
        Accessible.name: name
        // (deep folders: no further in, the names keep their room)
        readonly property bool narrow: side.inDocument  // (beside a page: the names need the room)
        readonly property real indent: narrow ? 2 + Math.min(depth, 5) * 9 : 6 + Math.min(depth, 6) * 12
        /// The arrow's place before the icon (a finger's target reaches under the icon where it is narrow)
        readonly property int foldRoom: !side.touch ? 24 : narrow ? 30 : 40
        ToolTip.visible: !held && hovered && nameLabel.truncated
        ToolTip.text: whole
        ToolTip.delay: 600
        onClicked: {
            if (!isFolder) side.openDocument(path)
            else if (!side.inDocument) side.showFolder(folder)
            else if (hasChildren) side.tree.setExpanded(folder, !expanded)
        }
        background: Rectangle {
            anchors.fill: parent
            anchors.leftMargin: 6
            anchors.rightMargin: 6
            radius: 8
            color: row.current ? "#ffffff" : row.pressed ? "#d5d8dc" : row.hovered ? "#e1e4e8" : "transparent"
        }
        contentItem: Item {
            AbstractButton {
                id: fold
                objectName: "libraryTreeFold"
                visible: row.isFolder && row.hasChildren
                x: row.indent
                width: side.touch ? 40 : 24
                height: parent.height
                Accessible.name: row.expanded ? qsTr("Fold %1").arg(row.name) : qsTr("Unfold %1").arg(row.name)
                onClicked: side.tree.setExpanded(row.folder, !row.expanded)
                contentItem: Item {
                    Image {
                        x: Math.round((row.foldRoom - width) / 2)
                        anchors.verticalCenter: parent.verticalCenter
                        source: app.iconUrl(row.expanded ? "xqt-chevron-down" : "xqt-chevron-right")
                        sourceSize.width: 16
                        sourceSize.height: 16
                        opacity: 0.7
                    }
                }
            }
            Image {
                id: rowIcon
                x: row.indent + row.foldRoom
                anchors.verticalCenter: parent.verticalCenter
                source: app.iconUrl(row.isFolder ? "xqt-folder" : side.iconOf(row.kind, row.fileIcon))
                sourceSize.width: 17
                sourceSize.height: 17
                opacity: row.isFolder ? 1 : row.foreign ? 0.5 : 0.75
            }
            Label {
                id: nameLabel
                objectName: "libraryTreeName"
                anchors.verticalCenter: parent.verticalCenter
                anchors.left: rowIcon.right
                anchors.leftMargin: 7
                anchors.right: openInLibrary.visible ? openInLibrary.left : parent.right
                anchors.rightMargin: openInLibrary.visible ? 2 : 12
                text: row.shownName
                wrapMode: Text.Wrap
                maximumLineCount: row.current ? 6 : 3  // (the marked one, in bold: whole)
                elide: Text.ElideRight
                lineHeight: 0.95
                font.weight: row.current ? Font.DemiBold : Font.Normal
                color: row.foreign ? "#80868b" : "#202124"
            }
            // Beside a document a folder unfolds here; this goes to it in the library tab: the library's icon and a ›
            // (the icon alone is the sidebar's Library tab, which does not leave the page). No words: the names need the
            // room. A finger held on it shows what it does, and letting go then does nothing.
            AbstractButton {
                id: openInLibrary
                objectName: "libraryTreeOpen"
                visible: side.inDocument && row.isFolder
                anchors.right: parent.right
                anchors.rightMargin: 6
                width: side.touch ? 40 : 30
                height: parent.height
                focusPolicy: Qt.TabFocus
                Accessible.name: qsTr("Open %1 in the library").arg(row.name)
                property bool held: false
                property bool heldPointer: false  // (a mouse or a pen held on it: a click, once it is let go)
                PointHandler { id: openFinger; acceptedDevices: PointerDevice.TouchScreen }
                onPressAndHold: if (openFinger.active) held = true; else heldPointer = true
                onReleased: {
                    const click = heldPointer
                    held = false
                    heldPointer = false
                    if (click) openInLibrary.clicked()
                }
                onCanceled: { held = false; heldPointer = false }
                ToolTip.visible: hovered && !held
                ToolTip.text: qsTr("Open in library")
                ToolTip.delay: 600
                Loader {
                    active: openInLibrary.held
                    sourceComponent: ToolTip {
                        objectName: "libraryTreeOpenHeld"
                        visible: true
                        delay: 0
                        text: qsTr("Open in library")
                        x: openInLibrary.width - width
                        y: -height - 12
                    }
                }
                onClicked: side.showFolder(row.folder)
                background: Rectangle {
                    radius: 8
                    color: openInLibrary.pressed ? "#c9ccd1" : openInLibrary.hovered ? "#d5d8dc" : "transparent"
                }
                contentItem: Item {
                    Row {
                        anchors.centerIn: parent
                        spacing: 2
                        Image {
                            anchors.verticalCenter: parent.verticalCenter
                            source: app.iconUrl("xqt-library")
                            sourceSize.width: 14
                            sourceSize.height: 14
                            opacity: 0.8
                        }
                        Label {
                            anchors.verticalCenter: parent.verticalCenter
                            text: "›"
                            font.pixelSize: 16
                            font.weight: Font.DemiBold
                            color: Material.accentColor
                        }
                    }
                }
            }
        }
    }
    function iconOf(kind, fileIcon) {
        if (fileIcon !== "") return fileIcon
        return kind === "notes" ? "xqt-notebook-pen" : kind === "md" ? "xqt-markdown" : kind === "image" ? "xqt-file-image"
                                                                                                          : "xqt-file-text"
    }
}
