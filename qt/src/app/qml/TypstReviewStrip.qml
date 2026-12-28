// xournal-qt: part of the main window (Main.qml), a small chip in the top right corner of the pages of a review copy of
// a Typst document (qt/docs/features/typst.md, "Review"): that these are frozen pages, not a compile now or a PDF of its
// own (the author, 2026-12-29: "at least 40 percent smaller ... not be intrusive to reading"), with PDF only, the way
// back to the source and "Resolved". Also over a copy opened on its own (from the file manager, the library): then the
// way back opens the source.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Rectangle {
    id: strip
    objectName: "typstReviewStrip"
    property Item canvasItem
    /// TypstPanel
    property Item panel
    readonly property bool pdfOnly: panel !== null && panel.pdfOnly
    visible: app.typst.reviewOf !== "" && !app.homeVisible && !app.presenting && !win.modes.zenShown
             && !pageGrid.visible && !contentsOverview.visible
    x: canvasItem.x + canvasItem.width - width - 8
    y: canvasItem.y + 8
    width: stripRow.implicitWidth + 12
    height: 28
    radius: 14
    color: win.modes.docModeTint("review")
    border.width: 1
    border.color: win.modes.docModeEdge("review")
    ToolTip.visible: chipHover.hovered
    ToolTip.delay: 600
    ToolTip.text: app.typst.reviewMade !== ""
                  ? qsTr("Frozen pages: review copy of %1, %2").arg(app.typst.reviewOf).arg(app.typst.reviewMade)
                  : qsTr("Frozen pages: review copy of %1").arg(app.typst.reviewOf)
    HoverHandler { id: chipHover }
    RowLayout {
        id: stripRow
        anchors.verticalCenter: parent.verticalCenter
        x: 8
        spacing: 2
        Image {
            source: app.iconUrl("xqt-snowflake")
            sourceSize: Qt.size(13, 13)
        }
        Label {
            objectName: "typstReviewStripText"
            Layout.rightMargin: 2
            font.pixelSize: 11
            color: "#5f6368"
            text: qsTr("Review copy")
        }
        // The frozen pages alone (as any PDF written on), or the source beside them again
        IconButton {
            objectName: "typstReviewPdfOnly"
            visible: app.typst.reviewing && strip.panel !== null && strip.panel.beside
            iconName: strip.pdfOnly ? "xqt-page-text" : "xqt-file-pen"
            checked: strip.pdfOnly
            label: strip.pdfOnly ? qsTr("Source beside") : qsTr("PDF only")
            tip: strip.pdfOnly ? qsTr("The source beside the pages again") : qsTr("The pages alone, as any PDF")
            implicitWidth: 26; implicitHeight: 26
            icon.width: 14; icon.height: 14
            onClicked: strip.panel.reviewPdfOnly = !strip.panel.reviewPdfOnly
        }
        IconButton {
            objectName: "typstReviewSource"
            iconName: "xqt-code"
            label: app.typst.reviewing ? qsTr("Write") : qsTr("Open the source")
            tip: app.typst.reviewing ? qsTr("Write: the source and the pages now") : qsTr("Open the source")
            implicitWidth: 26; implicitHeight: 26
            icon.width: 14; icon.height: 14
            onClicked: app.typst.showSource()
        }
        IconButton {
            objectName: "typstReviewResolved"
            iconName: "xqt-check-circle"
            label: qsTr("Resolved")
            tip: qsTr("Resolved: to the bin")
            implicitWidth: 26; implicitHeight: 26
            icon.width: 14; icon.height: 14
            onClicked: app.typst.resolveReview(app.typst.reviewPath)
        }
    }
}
