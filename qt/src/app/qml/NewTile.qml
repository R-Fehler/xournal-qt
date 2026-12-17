// xournal-qt: the "new" tile, the first free cell after the last card of the library's grid (DocumentGrid) and after
// the last tab of the tab overview (qt/docs/features/library.md, "The new tile"; the author, 2026-12-16: "the empty new
// note/document placeholder UI element could exist in the library as well, not just the tab overview. here it could
// offer new file but also import and has a small hint text saying that you can drag and drop files/folders").
//   Note        a document of notes in the library's current folder, named "Untitled", the paper of last time (in the
//               PDF files mode a PDF with notes: one kind of new document, so no "New PDF" beside it)
//   Markdown    a Markdown file there (or a text document, as Settings → Documents says: "Text")
//   Paper & template…   the new document dialog (name, paper, a template)
//   (the library only) Import files… · a folder… · or drop them here
// It only adds a place: the same actions as "+" (HomeHeader's newMenu), the same functions.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Item {
    id: tile
    /// The library's grid: also Import and the hint about dropping files (the tab overview: only the new ones)
    property bool importOffered: false
    /// After one of its actions (the tab overview closes)
    signal acted()
    /// "Paper & template…": the new document dialog (the home screen's; the window opens it from the tab overview)
    signal paperRequested()

    Rectangle {
        anchors.fill: parent
        anchors.margins: 8
        radius: 12
        color: "#f8f9fb"
        border.width: 1
        border.color: "#c4c8d0"

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 8
            spacing: 4

            component Choice: AbstractButton {
                id: choice
                property string iconName
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 48
                hoverEnabled: true
                background: Rectangle {
                    radius: 8
                    color: choice.pressed ? "#dfe3ee" : choice.hovered ? "#eceff6" : "#ffffff"
                    border.width: 1
                    border.color: "#e0e3ea"
                }
                contentItem: ColumnLayout {
                    spacing: 2
                    Item { Layout.fillHeight: true }
                    Image {
                        Layout.alignment: Qt.AlignHCenter
                        source: app.iconUrl(choice.iconName)
                        sourceSize.width: 28
                        sourceSize.height: 28
                    }
                    Label {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        text: choice.text
                        elide: Text.ElideRight
                        color: "#202124"
                    }
                    Item { Layout.fillHeight: true }
                }
            }
            component Link: Label {
                id: link
                signal activated()
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
                font.pixelSize: 13
                color: linkArea.containsMouse ? "#1a4fb0" : Material.accentColor
                font.underline: linkArea.containsMouse
                topPadding: 4
                bottomPadding: 4
                MouseArea {
                    id: linkArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: link.activated()
                }
            }

            Choice {
                objectName: "newTileNote"
                text: qsTr("Note")
                iconName: "xqt-notebook-pen"
                onClicked: { tile.acted(); app.createDocument("", app.library.available) }
            }
            Choice {
                objectName: "newTileText"
                text: app.newTextAsPdf ? qsTr("Text") : qsTr("Markdown")
                iconName: "xqt-markdown"
                enabled: app.library.available
                onClicked: { tile.acted(); app.createTextDocument("") }
            }
            Link {
                objectName: "newTilePaper"
                text: qsTr("Paper & template…")
                onActivated: { tile.acted(); tile.paperRequested() }
            }
            Link {
                objectName: "newTileImport"
                visible: tile.importOffered
                text: qsTr("Import files…")
                topPadding: 0
                onActivated: importDialogs.importDialog.open()
            }
            Link {
                objectName: "newTileImportFolder"
                visible: tile.importOffered
                text: qsTr("Import a folder…")
                topPadding: 0
                onActivated: importDialogs.importFolderDialog.open()
            }
            Label {
                visible: tile.importOffered
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
                font.pixelSize: 11
                color: "#80868b"
                text: qsTr("or drop files and folders here")
            }
        }
    }
}
