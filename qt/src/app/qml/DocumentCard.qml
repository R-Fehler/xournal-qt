// A document or folder in the library / recent grids: its cover (or a folder), name and details.
// Tap to open (while items are selected: to select it too); Ctrl / Shift + click and the circle in the corner select;
// right click or the ⋮ button for the menu; press and hold (without moving) selects it (a library's card: its menu);
// press and hold, then move to drag it
// (with the other selected items) onto a folder (when `dragOverlay` is set). On the title (name and details) a press
// and hold, or a double click with the mouse, edits the name in place instead (qt/rename; a click there opens a
// moment later, the time a double click may take).
// Extended library search (`stripHeight` > 0): below the title, the pages with hits (marked), side by side;
// tapping one opens the document at that page. A Markdown file shows a card per passage with hits instead: the
// passage drawn as it is formatted, the headings above it on top; tapping one opens the file there.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import "Fuzzy.js" as Fuzzy
import "DevicePixels.js" as DevicePixels

Item {
    id: card
    property string name
    /// Fuzzy search: the characters of the name its query matched (highlighted)
    property var nameMarks: []
    readonly property string markedName: Fuzzy.marked(name, nameMarks, "#c2410c")
    property string path
    property string subtitle
    property string cover
    property bool isFolder: false
    /// A folder opened as a library (Recent): the folder with a library mark
    property bool isLibrary: false
    /// The library's Stickers folder (qt/docs/features/stickers.md): the folder with a sticker mark
    property bool isStickers: false
    /// The library's Templates folder (qt/docs/features/templates.md): the folder with a template mark
    property bool isTemplates: false
    property int itemCount: 0
    property bool hasPdf: false
    property bool hasXopp: false
    /// "notes", "pdf", "md", "image", "typst", "text", "other" (a PDF or an image with its .xopp: "pdf" / "image" and hasXopp)
    property string kind
    /// A document whose file is a PDF: what the PDF is (the library index knows it): "plain", "notes" (a PDF with
    /// notes), "text" (a PDF text document), "archive", "archive-text"; "" while not known
    property string pdfKind
    /// A PDF with notes that keeps its versions (version history): how many (0: none). A clock on the cover.
    property int versions: 0
    /// A PDF protected with a password: the library does not read it (a lock on the cover).
    property bool locked: false
    readonly property bool pdfText: pdfKind === "text" || pdfKind === "archive-text"
    readonly property bool pdfArchive: pdfKind === "archive" || pdfKind === "archive-text"
    /// A text or other file: the icon of its type (shown instead of a cover for other files)
    property string fileIcon
    /// A text or other file: its extension in capitals ("DOCX"; "" without one)
    readonly property string extension: {
        if (kind !== "other" && kind !== "text" && kind !== "typst") return ""
        const dot = name.lastIndexOf(".")
        return dot > 0 && name.length - dot <= 6 ? name.substring(dot + 1).toUpperCase() : ""
    }
    /// When it was last read in this app (formatted; "": never) and at which page (0-based; -1: not known)
    property string lastRead
    property int lastPage: -1
    property int hits: 0
    /// Conflict copies of sync apps next to it (their number): a badge that opens "compare / keep one"
    property int conflicts: 0
    /// In a git repository, with changes that are not committed (qt/docs/features/git.md): a mark at the top left
    property bool uncommitted: false
    property string snippet
    /// A favourite (starred): a star on the card, tap it to take the star away; the mouse over a card shows an empty
    /// star to add it (qt/docs/features/bookmarks.md)
    property bool favourite: false
    /// Its tags (qt/docs/features/tags.md): a few on the cover, then "+N"
    property var tags: []
    /// How many are shown before "+N"
    readonly property int tagsShown: width < 170 ? 1 : width < 240 ? 2 : 3
    /// Whether the card offers the star (documents: not folders, libraries or other files)
    property bool canStar: !isFolder && !isLibrary && kind !== "other"
    signal favouriteToggled()
    property bool highlighted: false
    /// A narrow card (two columns on a phone): the name on up to two lines instead of cut short in the middle
    property bool twoLineName: false
    /// Fingers in use (the window's touch profile): the ⋮ as big as a finger needs
    readonly property bool touch: win.adaptive.touchProfile
    property bool selected: false
    /// Items are being selected: the circles are shown on all cards.
    property bool selectionMode: false
    /// Load the cover (not while the grid is hidden: drawing covers costs time)
    property bool active: true
    /// A dragged document is over this folder.
    property bool dropTarget: false
    property var dragOverlay: null
    property int row: -1
    /// Pages with search hits: [{ page, count, aspect }], their image URL base, the height of their row (0: none)
    property var hitPages: []
    property string hitPageBase
    property int stripHeight: 0
    /// Markdown: the passages with hits, [{ passage, count, headings }], and their image URL base
    property var hitPassages: []
    property string hitPassageBase
    signal pageActivated(int page)
    signal passageActivated(int passage)
    /// A tap or click (with the keyboard modifiers of a click)
    signal activated(int modifiers)
    signal toggleRequested()
    signal conflictsRequested()
    signal menuRequested(Item item, real x, real y)
    /// Its title can be edited in place (qt/rename): a press and hold on the title, or a double click with the mouse
    property bool renamable: !isLibrary
    /// The name as the model's rename takes it (a text or other file: with its extension)
    signal renameAccepted(string name)
    /// A text or other file: the extension of its name stays as it is when it is renamed in place
    readonly property string nameExtension: {
        if (isFolder || (kind !== "other" && kind !== "text" && kind !== "typst")) return ""
        const dot = name.lastIndexOf(".")
        return dot > 0 ? name.substring(dot) : ""
    }
    function startRename() {
        titleRename.extension = nameExtension
        titleRename.start(name.substring(0, name.length - nameExtension.length), "")
    }

    HoverHandler { id: hover }

    Rectangle {
        id: frame
        anchors.fill: parent
        anchors.margins: 8
        radius: 12
        color: card.dropTarget || card.selected ? "#e8eaf6" : "#ffffff"
        border.width: card.highlighted || card.dropTarget || card.selected || card.hits > 0 ? 3 : 1
        border.color: card.dropTarget || card.selected ? Material.accentColor
                                      : card.hits > 0 ? "#f9a825" : card.highlighted ? Material.accentColor : "#d5d8dc"

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 8
            spacing: 4

            Rectangle {
                id: previewBox
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: 6
                color: card.isFolder ? "#eef1f8" : "#f4f5f7"
                clip: true
                Image {
                    id: previewImage
                    visible: !card.isFolder && card.kind !== "other"
                    anchors.fill: parent
                    anchors.margins: 6
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                    source: card.isFolder || !card.active || card.kind === "other" ? "" : card.cover
                    sourceSize.width: 360
                    // Paper look: a little shadow around the page
                    Rectangle {
                        z: -1
                        x: (parent.width - parent.paintedWidth) / 2 - 1
                        y: (parent.height - parent.paintedHeight) / 2 - 1
                        width: parent.paintedWidth + 2
                        height: parent.paintedHeight + 2
                        color: "#20000000"
                        visible: parent.status === Image.Ready
                    }
                }
                BusyIndicator {
                    anchors.centerIn: parent
                    visible: previewImage.visible && card.cover !== "" && previewImage.status === Image.Loading
                    running: visible
                    implicitWidth: 36
                    implicitHeight: 36
                }
                Image {
                    id: folderIcon
                    visible: card.isFolder
                    anchors.centerIn: parent
                    source: app.iconUrl("xqt-folder")
                    readonly property int iconSize: Math.min(96, previewBox.width * 0.45)
                    sourceSize: Qt.size(iconSize, iconSize)
                    opacity: 0.8
                }
                // A library: its mark on the folder
                Rectangle {
                    objectName: "libraryMark"
                    visible: card.isLibrary
                    readonly property int size: Math.round(folderIcon.iconSize * 0.5)
                    x: folderIcon.x + folderIcon.width - size * 0.7
                    y: folderIcon.y + folderIcon.height - size * 0.8
                    width: size
                    height: size
                    radius: size / 2
                    color: "#ffffff"
                    border.width: 1
                    border.color: "#c5cae9"
                    Image {
                        anchors.centerIn: parent
                        source: app.iconUrl("xqt-library")
                        sourceSize: Qt.size(parent.size * 0.62, parent.size * 0.62)
                    }
                }
                // The library's Stickers folder: a sticker mark on the folder
                Rectangle {
                    objectName: card.isTemplates ? "templatesMark" : "stickersMark"
                    visible: card.isFolder && (card.isStickers || card.isTemplates)
                    readonly property int size: Math.round(folderIcon.iconSize * 0.5)
                    x: folderIcon.x + folderIcon.width - size * 0.7
                    y: folderIcon.y + folderIcon.height - size * 0.8
                    width: size
                    height: size
                    radius: size / 2
                    color: "#ffffff"
                    border.width: 1
                    border.color: "#ffd7a8"
                    Image {
                        anchors.centerIn: parent
                        source: app.iconUrl(card.isTemplates ? "xqt-file-plus" : "xqt-sticker")
                        sourceSize: Qt.size(parent.size * 0.62, parent.size * 0.62)
                    }
                }
                // Another file: the icon of its type
                Image {
                    objectName: "fileTypeIcon"
                    visible: !card.isFolder && card.kind === "other"
                    anchors.centerIn: parent
                    source: visible ? app.iconUrl(card.fileIcon !== "" ? card.fileIcon : "xqt-file") : ""
                    readonly property int iconSize: Math.min(96, previewBox.width * 0.45)
                    sourceSize: Qt.size(iconSize, iconSize)
                    opacity: 0.85
                }
                // "PDF" for documents with a PDF (annotated or not), "MD" for Markdown files, "IMG" for images, the
                // extension of text and other files. With notes (a .xopp next to it, or in the PDF): "PDF ✎"; a PDF
                // text document: "PDF MD" in blue (a PDF that carries Markdown, as the "MD" of Markdown files); an archive PDF: "PDF/A" (qt/docs/features/library.md, "Kinds of PDFs").
                Rectangle {
                    id: pdfBadge
                    objectName: "kindBadge"
                    readonly property bool isPdf: card.hasPdf || card.kind === "pdf"
                    readonly property bool withNotes: card.hasXopp || (isPdf && card.pdfKind !== "" && card.pdfKind !== "plain")
                    readonly property string label: isPdf ? (card.pdfArchive ? qsTr("PDF/A") : qsTr("PDF"))
                                                    : card.kind === "md" ? qsTr("MD")
                                                    : card.kind === "image" ? qsTr("IMG")
                                                    : card.kind === "typst" ? qsTr("TYP")
                                                    : card.kind === "text" ? (card.extension !== "" ? card.extension : qsTr("TXT"))
                                                    : card.kind === "other" ? card.extension : ""
                    /// What the badge stands for, in words (its tooltip and accessible name)
                    readonly property string description:
                        isPdf ? (card.pdfText ? (card.pdfArchive ? qsTr("PDF text document (archive PDF)") : qsTr("PDF text document"))
                                 : card.pdfArchive ? qsTr("Archive PDF with notes")
                                 : card.pdfKind === "notes" ? qsTr("PDF with notes")
                                 : card.hasXopp ? qsTr("PDF with notes (its .xopp next to it)") : qsTr("PDF"))
                        : card.kind === "md" ? qsTr("Markdown file")
                        : card.kind === "image" ? (card.hasXopp ? qsTr("Image with notes") : qsTr("Image"))
                        : card.kind === "typst" ? qsTr("Typst file")
                        : card.kind === "text" ? qsTr("Text file")
                        : label
                    visible: !card.isFolder && label !== ""
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 6
                    radius: 4
                    color: card.kind === "md" ? "#455a64" : card.kind === "image" ? "#00897b"
                           : card.kind === "typst" ? "#00838f"
                           : card.kind === "text" ? "#6d4c41" : card.kind === "other" ? "#5f6368"
                           : isPdf && card.pdfText ? "#1565c0" : "#d93025"
                    width: pdfLabel.implicitWidth + 8
                    height: 16
                    Accessible.role: Accessible.StaticText
                    Accessible.name: description
                    Label {
                        id: pdfLabel
                        objectName: "kindBadgeText"
                        anchors.centerIn: parent
                        text: pdfBadge.isPdf && card.pdfText ? pdfBadge.label + " MD"
                              : pdfBadge.withNotes ? pdfBadge.label + " ✎" : pdfBadge.label
                        font.pixelSize: 10
                        font.weight: Font.Bold
                        color: "#ffffff"
                    }
                    HoverHandler { id: badgeHover }
                    ToolTip.visible: badgeHover.hovered
                    ToolTip.delay: 500
                    ToolTip.text: description
                }
                HitBadge {
                    id: hitBadge
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 6
                    anchors.topMargin: pdfBadge.visible ? 26 : 6
                    count: card.hits
                }
                // It keeps its versions (version history): a clock under the badge, the number in its tooltip
                Rectangle {
                    id: versionsMark
                    objectName: "versionsMark"
                    visible: !card.isFolder && card.versions > 0
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 6
                    anchors.topMargin: (pdfBadge.visible ? 26 : 6) + (hitBadge.visible ? hitBadge.height + 4 : 0)
                    width: 18
                    height: 18
                    radius: 9
                    color: "#ffffff"
                    border.color: "#c4c7c5"
                    readonly property string description: qsTr("Keeps its versions (%n)", "", card.versions)
                    Accessible.role: Accessible.StaticText
                    Accessible.name: description
                    Image {
                        anchors.centerIn: parent
                        source: app.iconUrl("xqt-history")
                        sourceSize: Qt.size(12, 12)
                    }
                    HoverHandler { id: versionsHover }
                    ToolTip.visible: versionsHover.hovered
                    ToolTip.delay: 500
                    ToolTip.text: description
                }
                // Protected with a password: a lock under the other marks (the library does not read it)
                Rectangle {
                    id: lockMark
                    objectName: "lockMark"
                    visible: !card.isFolder && card.locked
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 6
                    anchors.topMargin: (pdfBadge.visible ? 26 : 6) + (hitBadge.visible ? hitBadge.height + 4 : 0) +
                                       (versionsMark.visible ? 22 : 0)
                    width: 18
                    height: 18
                    radius: 9
                    color: "#ffffff"
                    border.color: "#c4c7c5"
                    readonly property string description: qsTr("Protected with a password")
                    Accessible.role: Accessible.StaticText
                    Accessible.name: description
                    Image {
                        anchors.centerIn: parent
                        source: app.iconUrl("xqt-lock")
                        sourceSize: Qt.size(12, 12)
                    }
                    HoverHandler { id: lockHover }
                    ToolTip.visible: lockHover.hovered
                    ToolTip.delay: 500
                    ToolTip.text: description
                }
                // Last read in this app, and at which page - a tag like "PDF", in the accent of "Last page"
                Rectangle {
                    objectName: "lastReadTag"
                    visible: !card.isFolder && card.lastRead !== "" && card.snippet === ""
                    anchors.left: parent.left
                    anchors.bottom: parent.bottom
                    anchors.margins: 6
                    radius: 4
                    color: Material.accentColor
                    width: readRow.implicitWidth + 8
                    height: 16
                    Row {
                        id: readRow
                        anchors.centerIn: parent
                        spacing: 3
                        Image {
                            anchors.verticalCenter: parent.verticalCenter
                            source: app.iconUrl("xqt-clock-light")
                            sourceSize: Qt.size(10, 10)
                        }
                        Label {
                            objectName: "lastReadText"
                            anchors.verticalCenter: parent.verticalCenter
                            text: card.lastRead + (card.lastPage >= 0 ? " · " + qsTr("p.%1").arg(card.lastPage + 1) : "")
                            font.pixelSize: 10
                            font.weight: Font.Bold
                            color: "#ffffff"
                        }
                    }
                }
                // Its tags: a few, then "+N" (above the "last read" tag)
                Row {
                    id: tagRow
                    objectName: "cardTags"
                    visible: !card.isFolder && card.tags.length > 0
                    anchors.left: parent.left
                    anchors.bottom: parent.bottom
                    anchors.margins: 6
                    anchors.bottomMargin: card.lastRead !== "" && card.snippet === "" ? 26 : 6
                    width: parent.width - 12
                    spacing: 3
                    clip: true
                    z: 2
                    Repeater {
                        model: card.tags.slice(0, card.tagsShown)
                        delegate: Rectangle {
                            required property string modelData
                            objectName: "cardTag"
                            radius: 4
                            color: "#d2e3fc"
                            height: 16
                            width: Math.min(tagText.implicitWidth + 8,
                                            (tagRow.width - (card.tags.length > card.tagsShown ? 30 : 0)) / Math.min(card.tagsShown, card.tags.length) - 3)
                            Label {
                                id: tagText
                                anchors.centerIn: parent
                                width: Math.min(implicitWidth, parent.width - 8)
                                text: "#" + parent.modelData
                                elide: Text.ElideRight
                                font.pixelSize: 10
                                font.weight: Font.Bold
                                color: "#174ea6"
                            }
                        }
                    }
                    Rectangle {
                        objectName: "cardTagsMore"
                        visible: card.tags.length > card.tagsShown
                        radius: 4
                        color: "#e8eaed"
                        height: 16
                        width: moreText.implicitWidth + 8
                        Label {
                            id: moreText
                            anchors.centerIn: parent
                            text: "+" + (card.tags.length - card.tagsShown)
                            font.pixelSize: 10
                            font.weight: Font.Bold
                            color: "#3c4043"
                        }
                    }
                    ToolTip.visible: tagHover.hovered && card.tags.length > 0
                    ToolTip.text: card.tags.map(function(t) { return "#" + t }).join("  ")
                    ToolTip.delay: 500
                    HoverHandler { id: tagHover }
                }
                Rectangle {
                    objectName: "uncommittedMark"
                    visible: !card.isFolder && card.uncommitted
                    anchors.left: parent.left
                    anchors.bottom: parent.bottom
                    anchors.margins: 6
                    anchors.bottomMargin: card.lastRead !== "" && card.snippet === "" ? 28 : 6
                    z: 2
                    width: 18
                    height: 18
                    radius: 9
                    color: "#1a5fb4"
                    readonly property string description: qsTr("Changed since the last commit")
                    Accessible.role: Accessible.StaticText
                    Accessible.name: description
                    Label { anchors.centerIn: parent; text: "M"; font.pixelSize: 10; font.weight: Font.Bold; color: "#ffffff" }
                    HoverHandler { id: uncommittedHover }
                    ToolTip.visible: uncommittedHover.hovered
                    ToolTip.delay: 500
                    ToolTip.text: description
                }
                // Sync conflicts: a badge that opens "compare / keep one" (conflictsRequested)
                Rectangle {
                    objectName: "conflictBadge"
                    visible: !card.isFolder && card.conflicts > 0
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.margins: 6
                    // (above the "last read" tag, which a narrow card fills across)
                    anchors.bottomMargin: card.lastRead !== "" && card.snippet === "" ? 28 : 6
                    z: 3
                    radius: 4
                    color: "#e65100"
                    width: conflictLabel.implicitWidth + 12
                    height: 22
                    Label {
                        id: conflictLabel
                        anchors.centerIn: parent
                        text: card.conflicts === 1 ? qsTr("Conflict") : qsTr("%1 conflicts").arg(card.conflicts)
                        font.pixelSize: 11
                        font.weight: Font.Bold
                        color: "#ffffff"
                    }
                    MouseArea {
                        objectName: "conflictBadgeArea"
                        anchors.fill: parent
                        anchors.margins: -6  // (a finger's size)
                        onClicked: card.conflictsRequested()
                    }
                }
                // Search: the text around the first match
                Rectangle {
                    visible: card.snippet !== ""
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: Math.min(parent.height * 0.5, snippetLabel.implicitHeight + 10)
                    color: "#f0fffbe6"
                    Label {
                        id: snippetLabel
                        anchors.fill: parent
                        anchors.margins: 5
                        text: card.snippet
                        wrapMode: Text.Wrap
                        elide: Text.ElideRight
                        maximumLineCount: 4
                        font.pixelSize: 11
                        color: "#4a3b00"
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 0
                Item {
                    Layout.fillWidth: true
                    implicitHeight: titleColumn.implicitHeight
                    ColumnLayout {
                        id: titleColumn
                        anchors.left: parent.left
                        anchors.right: parent.right
                        spacing: 0
                        Label {
                            objectName: "cardName"
                            visible: !titleRename.active
                            Layout.fillWidth: true
                            text: card.markedName !== "" ? card.markedName : card.name
                            textFormat: card.markedName !== "" ? Text.StyledText : Text.AutoText
                            wrapMode: card.twoLineName ? Text.WrapAtWordBoundaryOrAnywhere : Text.NoWrap
                            maximumLineCount: card.twoLineName ? 2 : 1
                            elide: card.twoLineName ? Text.ElideRight : Text.ElideMiddle
                            font.weight: Font.DemiBold
                            color: "#202124"
                        }
                        InlineRename {
                            id: titleRename
                            objectName: "cardRename"
                            visible: active
                            Layout.fillWidth: true
                            check: function(typed) {
                                return app.renameProblem(card.path, typed.trim() + titleRename.extension)
                            }
                            onAccepted: function(typed) { card.renameAccepted(typed + titleRename.extension) }
                        }
                        Label {
                            Layout.fillWidth: true
                            text: card.subtitle
                            elide: Text.ElideMiddle
                            font.pixelSize: 12
                            color: "#6b6f75"
                        }
                    }
                    // The title: a press and hold or a double click (mouse) edits the name in place; a tap opens,
                    // a right click opens the menu, as on the rest of the card
                    RenameGestures {
                        id: titleArea
                        objectName: "cardTitleArea"
                        anchors.fill: titleColumn
                        visible: !titleRename.active
                        renamable: card.renamable
                        onTapped: function(modifiers) { card.activated(modifiers) }
                        onMenuRequested: function(x, y) { card.menuRequested(titleArea, x, y) }
                        onRenameRequested: card.startRename()
                    }
                }
                ToolButton {
                    objectName: "cardMenuButton"
                    Layout.alignment: Qt.AlignTop
                    implicitWidth: card.touch ? 44 : 40
                    implicitHeight: card.touch ? 48 : 40
                    Accessible.name: qsTr("Menu")
                    icon.source: app.iconUrl("xqt-more")
                    icon.color: "#5f6368"
                    icon.width: 20
                    icon.height: 20
                    display: AbstractButton.IconOnly
                    onClicked: card.menuRequested(this, width / 2, height)
                }
            }
            // A Markdown file: the passages with hits, as snippet cards
            ListView {
                id: passageStrip
                objectName: "hitPassageStrip"
                visible: card.stripHeight > 0 && card.hitPassages.length > 0
                Layout.fillWidth: true
                Layout.preferredHeight: card.stripHeight
                orientation: ListView.Horizontal
                spacing: 6
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: visible ? card.hitPassages : []
                cacheBuffer: Math.max(0, width)
                ScrollBar.horizontal: ScrollBar { height: 6 }
                delegate: AbstractButton {
                    id: passageCard
                    required property var modelData
                    objectName: "hitPassage"
                    width: Math.round(Math.max(120, Math.min(passageStrip.height * 1.8, passageStrip.width * 0.9)))
                    height: passageStrip.height - 8
                    onClicked: card.passageActivated(modelData.passage)
                    contentItem: Rectangle {
                        color: "#ffffff"
                        border.width: passageCard.hovered ? 2 : 1
                        border.color: passageCard.hovered ? Material.accentColor : "#d5d8dc"
                        radius: 4
                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 4
                            spacing: 2
                            Label {
                                objectName: "hitPassageHeadings"
                                Layout.fillWidth: true
                                Layout.rightMargin: 22
                                visible: text !== ""
                                text: passageCard.modelData.headings
                                elide: Text.ElideLeft
                                font.pixelSize: 10
                                font.italic: true
                                color: "#5f6368"
                            }
                            Item {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                clip: true
                                Image {
                                    anchors.fill: parent
                                    asynchronous: true
                                    fillMode: Image.PreserveAspectFit
                                    horizontalAlignment: Image.AlignLeft
                                    verticalAlignment: Image.AlignTop
                                    source: card.active && card.hitPassageBase !== ""
                                            ? card.hitPassageBase + "/" + passageCard.modelData.passage : ""
                                    sourceSize.width: Math.ceil(width)  // (Qt Quick asks the provider for these times the pixel ratio)
                                    sourceSize.height: Math.ceil(height)
                                }
                            }
                        }
                        HitBadge {
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.margins: 3
                            count: passageCard.modelData.count
                        }
                    }
                    background: null
                }
            }
            // The pages with hits
            ListView {
                id: strip
                objectName: "hitPageStrip"
                visible: card.stripHeight > 0 && card.hitPassages.length === 0
                Layout.fillWidth: true
                Layout.preferredHeight: card.stripHeight
                orientation: ListView.Horizontal
                spacing: 6
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: card.stripHeight > 0 ? card.hitPages : []
                cacheBuffer: Math.max(0, width)  // the next pages are ready when scrolling
                ScrollBar.horizontal: ScrollBar { height: 6 }
                Label {
                    anchors.centerIn: parent
                    visible: strip.count === 0
                    text: card.hits > 0 ? qsTr("Found in the text") : qsTr("Found in the name")
                    color: "#80868b"
                }
                delegate: AbstractButton {
                    id: hitPage
                    required property var modelData
                    readonly property real thumbHeight: strip.height - 22
                    objectName: "hitPage"
                    width: Math.max(24, Math.round(thumbHeight / (modelData.aspect > 0 ? modelData.aspect : 1.414)))
                    height: strip.height
                    onClicked: card.pageActivated(modelData.page)
                    // Press and hold, or a right click: a link to this page (qt/docs/features/links.md)
                    onPressAndHold: hitMenu.openMenu()
                    TapHandler { acceptedButtons: Qt.RightButton; onTapped: function(point) { hitMenu.openMenu(point.position) } }
                    AdaptiveMenu {
                        id: hitMenu
                        AdaptiveMenuItem {
                            objectName: "copyHitPageLink"
                            text: qsTr("Copy link to this page")
                            onTriggered: app.copyDocumentLink(card.path, hitPage.modelData.page)
                        }
                    }
                    contentItem: Item {
                        Rectangle {
                            id: paper
                            width: parent.width
                            height: hitPage.thumbHeight
                            color: "#ffffff"
                            border.width: DevicePixels.whole(hitPage.hovered ? 2 : 1, Screen.devicePixelRatio)
                            border.color: hitPage.hovered ? Material.accentColor : "#d5d8dc"
                            Image {
                                anchors.fill: parent
                                anchors.margins: 1
                                asynchronous: true
                                fillMode: Image.PreserveAspectFit
                                source: card.active && card.hitPageBase !== "" ? card.hitPageBase + "/" + hitPage.modelData.page : ""
                                sourceSize.width: Math.ceil(width)
                            }
                            HitBadge {
                                anchors.right: parent.right
                                anchors.top: parent.top
                                anchors.margins: 3
                                count: hitPage.modelData.count
                            }
                        }
                        Label {
                            anchors.top: paper.bottom
                            anchors.topMargin: 2
                            anchors.horizontalCenter: paper.horizontalCenter
                            text: hitPage.modelData.page + 1
                            font.pixelSize: 11
                            color: "#5f6368"
                        }
                    }
                    background: null
                }
            }
        }

        // The star of a favourite (beside the circle when that shows)
        AbstractButton {
            id: starButton
            objectName: "cardStar"
            x: cardCheck.visible ? 44 : 6
            y: 6
            z: 2
            width: 40
            height: 40
            visible: card.canStar && (card.favourite || hover.hovered)
            onClicked: card.favouriteToggled()
            Accessible.name: card.favourite ? qsTr("Remove from favourites") : qsTr("Add to favourites")
            ToolTip.visible: hovered
            ToolTip.delay: 600
            ToolTip.text: Accessible.name
            contentItem: Item {
                Rectangle {
                    anchors.centerIn: parent
                    width: 28
                    height: 28
                    radius: 14
                    color: "#e6ffffff"
                    visible: card.favourite || starButton.hovered
                }
                Image {
                    anchors.centerIn: parent
                    source: app.iconUrl(card.favourite ? "xqt-star-filled" : "xqt-star")
                    sourceSize: Qt.size(20, 20)
                    opacity: card.favourite || starButton.hovered ? 1 : 0.6
                }
            }
            background: null
        }

        // Select without opening
        AbstractButton {
            id: cardCheck
            objectName: "cardCheck"
            x: 4
            y: 4
            z: 2
            width: 44
            height: 44
            visible: !card.isLibrary && (card.selected || card.selectionMode || hover.hovered)
            onClicked: card.toggleRequested()
            contentItem: Item {
                Rectangle {
                    anchors.centerIn: parent
                    width: 26
                    height: 26
                    radius: 13
                    color: card.selected ? Material.accentColor : "#e6ffffff"
                    border.width: 2
                    border.color: card.selected ? Material.accentColor : "#80868b"
                    Label {
                        anchors.centerIn: parent
                        visible: card.selected
                        text: "✓"
                        color: "#ffffff"
                        font.pixelSize: 15
                        font.weight: Font.Bold
                    }
                }
            }
            background: null
        }

        MouseArea {
            id: area
            anchors.fill: parent
            z: -1  // under the ⋮ button
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            pressAndHoldInterval: 450
            property bool held: false
            property bool dragging: false
            property point pressPos
            onPressed: function(mouse) { pressPos = Qt.point(mouse.x, mouse.y); held = false }
            onClicked: function(mouse) {
                if (held) return
                if (mouse.button === Qt.RightButton) card.menuRequested(area, mouse.x, mouse.y)
                else card.activated(mouse.modifiers)
            }
            onPressAndHold: function(mouse) {
                if (mouse.button !== Qt.LeftButton) return
                held = true
                if (card.dragOverlay) preventStealing = true  // the grid must not scroll now
                // Selected at once, while still held (as a phone's file manager; the author, 2026-12-17: it felt slow
                // when it came only with letting go); moved on, the drag carries it
                if (!card.isLibrary && !card.selected) card.toggleRequested()
            }
            onPositionChanged: function(mouse) {
                if (!held || !card.dragOverlay) return
                if (!dragging && Math.hypot(mouse.x - pressPos.x, mouse.y - pressPos.y) > 8) {
                    dragging = true
                    card.dragOverlay.start(card.row, card.name, card.isFolder, mapToItem(card.dragOverlay, mouse.x, mouse.y))
                }
                if (dragging) card.dragOverlay.moveTo(mapToItem(card.dragOverlay, mouse.x, mouse.y))
            }
            onReleased: function(mouse) {
                if (dragging) card.dragOverlay.finish()
                // held without moving: selected already (at the hold); a library's card in Recent cannot be: its menu
                else if (held && card.isLibrary) card.menuRequested(area, mouse.x, mouse.y)
                dragging = false
                preventStealing = false
            }
            onCanceled: {
                if (dragging) card.dragOverlay.stop()
                dragging = false
                held = false
                preventStealing = false
            }
        }
    }
}
