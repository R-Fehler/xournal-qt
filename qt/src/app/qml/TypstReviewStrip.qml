// xournal-qt: part of the main window (Main.qml), over the pages of a review copy of a Typst document
// (qt/docs/features/typst.md, "Review"): what it is, the way back to the source, and "Resolved". Also over a copy opened
// on its own (from the file manager, the library): then the way back opens the source.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Rectangle {
    id: strip
    objectName: "typstReviewStrip"
    property Item canvasItem
    visible: app.typst.reviewOf !== "" && !app.homeVisible && !app.presenting && !win.modes.zenShown
             && !pageGrid.visible && !contentsOverview.visible
    x: canvasItem.x + (canvasItem.width - width) / 2
    y: canvasItem.y + 10
    width: Math.min(stripRow.implicitWidth + 24, canvasItem.width - 24)
    height: stripRow.implicitHeight + 8
    radius: 18
    color: win.modes.docModeTint("review")
    border.width: 1
    border.color: win.modes.docModeEdge("review")
    RowLayout {
        id: stripRow
        anchors.fill: parent
        anchors.leftMargin: 12
        anchors.rightMargin: 6
        spacing: 4
        Image {
            source: app.iconUrl("xqt-snowflake")
            sourceSize: Qt.size(16, 16)
        }
        Label {
            objectName: "typstReviewStripText"
            Layout.fillWidth: true
            Layout.minimumHeight: 28
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
            font.pixelSize: 13
            color: "#3c4043"
            text: app.typst.reviewMade !== ""
                  ? qsTr("Review copy of %1 · %2").arg(app.typst.reviewOf).arg(app.typst.reviewMade)
                  : qsTr("Review copy of %1").arg(app.typst.reviewOf)
        }
        Button {
            objectName: "typstReviewSource"
            flat: true
            focusPolicy: Qt.NoFocus
            text: app.typst.reviewing ? qsTr("Source") : qsTr("Open the source")
            onClicked: app.typst.showSource()
        }
        Button {
            objectName: "typstReviewResolved"
            flat: true
            focusPolicy: Qt.NoFocus
            icon.source: app.iconUrl("xqt-check-circle")
            text: qsTr("Resolved")
            onClicked: app.typst.resolveReview(app.typst.reviewPath)
        }
    }
}
