// xournal-qt: part of the main window (Main.qml), over the pages of a Typst file (qt/docs/features/typst.md): where the
// cursor of the source is, whether the pages are older than the text, and "Source" where there is no room for both. It
// takes no presses but on its buttons (inputTransparent: the canvas gets those between them).
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Item {
    id: pages
    objectName: "typstPages"
    readonly property bool inputTransparent: true
    property Item canvasItem
    /// TypstPanel
    property Item panel
    readonly property var document: app.typst.current
    visible: document !== null && !app.homeVisible && !app.presenting && !panel.covers
             && !pageGrid.visible && !contentsOverview.visible
    x: canvasItem.x
    y: canvasItem.y
    width: canvasItem.width
    height: canvasItem.height
    clip: true

    // The cursor's place: what stands there lightly marked, and the cursor in it
    Rectangle {
        id: spot
        objectName: "typstSpot"
        readonly property bool inputTransparent: true
        readonly property rect placed: {
            if (!pages.visible || !pages.document || pages.document.spotPage < 0) return Qt.rect(0, 0, 0, 0)
            // (the canvas's viewport: a binding on it moves the mark with the page)
            void (pages.canvasItem.contentX, pages.canvasItem.contentY, pages.canvasItem.contentWidth, pages.canvasItem.contentHeight)
            return pages.canvasItem.pageRectToItem(pages.document.spotPage, pages.document.spotRect)
        }
        visible: pages.panel.offered && !pages.panel.pdfOnly && placed.width > 0 && placed.height > 0
        x: placed.x - 2
        y: placed.y - 1
        width: placed.width + 4
        height: placed.height + 2
        radius: 2
        color: "#1f1a73e8"
        Rectangle {
            objectName: "typstSpotCaret"
            readonly property bool inputTransparent: true
            visible: pages.document !== null && pages.document.spotCaret >= 0
            x: 2 + (pages.document && pages.document.spotRect.width > 0
                    ? pages.document.spotCaret * spot.placed.width / pages.document.spotRect.width : 0) - width / 2
            y: -1
            width: 2
            height: parent.height + 2
            color: "#1a73e8"
        }
    }

    // How it goes: the pages are older than the text, they are being made, there are none
    Rectangle {
        id: note
        objectName: "typstPagesNote"
        readonly property var d: pages.document
        readonly property bool slow: d !== null && d.slow
        readonly property bool bad: d !== null && (d.state === "errors" || d.state === "stopped")
        visible: (slow || bad) && !app.typst.reviewing  // (review: the pages shown are frozen)
        anchors.horizontalCenter: parent.horizontalCenter
        y: 10 + (sourceButton.visible && x < sourceButton.x + sourceButton.width + 8 ? sourceButton.height + 8 : 0)
        width: Math.min(noteRow.implicitWidth + 24, pages.width - 24)
        height: noteRow.implicitHeight + 8
        radius: 18
        color: slow ? "#f7fafafa" : "#fdecea"
        border.width: 1
        border.color: slow ? "#40000000" : "#73d6342c"
        TapHandler {
            enabled: note.bad && !note.slow
            onTapped: {
                pages.panel.showSource()
                if (pages.document.errorCount > 0) pages.document.goToDiagnostic(0)
            }
        }
        RowLayout {
            id: noteRow
            anchors.fill: parent
            anchors.leftMargin: 14
            anchors.rightMargin: 10
            spacing: 6
            Label {
                objectName: "typstPagesNoteText"
                Layout.fillWidth: true
                Layout.minimumHeight: 28
                verticalAlignment: Text.AlignVCenter
                wrapMode: Text.Wrap
                font.pixelSize: 13
                color: note.slow ? "#3c4043" : "#8c1d18"
                text: {
                    if (note.slow) return qsTr("Making the pages…")
                    if (!note.bad) return ""
                    const why = note.d.state === "stopped" ? note.d.message : qsTr("the text has errors")
                    return note.d.hasPages ? qsTr("Older pages: %1").arg(why) : qsTr("No pages yet: %1").arg(why)
                }
            }
            Button {
                visible: note.slow
                flat: true
                focusPolicy: Qt.NoFocus
                text: qsTr("Stop")
                onClicked: pages.document.stop()
            }
        }
    }

    // No compiler here
    Rectangle {
        objectName: "typstMissing"
        visible: pages.document !== null && pages.document.state === "missing"
        anchors.centerIn: parent
        width: Math.min(420, pages.width - 32)
        height: missing.height + 40
        radius: 8
        color: "#ffffff"
        border.width: 1
        border.color: "#d5d8dc"
        EmptyPage {
            id: missing
            y: 20
            iconName: "xqt-file-code"
            text: qsTr("Typst is not available here")
            hint: qsTr("The text can be written and saved, but its pages cannot be made.") + "\n"
                  + (pages.document ? pages.document.message : "")
        }
    }

    // One at a time: to the source
    Button {
        id: sourceButton
        objectName: "typstShowSource"
        visible: pages.panel.offered && !pages.panel.beside
        x: 8 + win.layout.canvasControlsLeft - pages.x
        y: 8 + win.layout.canvasControlsTop - pages.y
        text: qsTr("Source")
        icon.source: app.iconUrl("xqt-file-code")
        icon.width: 20
        icon.height: 20
        focusPolicy: Qt.NoFocus
        onClicked: pages.panel.showSource()
    }
}
