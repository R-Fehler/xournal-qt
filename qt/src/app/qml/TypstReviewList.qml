// The review copies of a Typst document (qt/docs/features/typst.md, "Review copies"), in the sidebar's Review tab: the
// pages as they were at a time, as PDFs to write on, the newest first. "Make a review copy" keeps the pages as they are
// now. A tap opens one as a tab of its own; its menu (⋮, or a right click) compares it beside the pages as they are now,
// copies it with its notes into the library, shows it in the file manager or deletes it.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import "Popups.js" as Popups

Item {
    id: reviews
    /// It is looked at: its folder is read again
    property bool active: visible
    onActiveChanged: if (active) app.typst.refreshReviews()
    Component.onCompleted: if (active) app.typst.refreshReviews()

    ColumnLayout {
        anchors.fill: parent
        spacing: 6
        Button {
            objectName: "typstMakeReview"
            Layout.fillWidth: true
            Layout.leftMargin: 4
            Layout.rightMargin: 4
            highlighted: true
            enabled: app.typst.current !== null && app.typst.current.hasPages
            text: qsTr("Make a review copy")
            icon.source: app.iconUrl("xqt-plus")
            ToolTip.visible: hovered
            ToolTip.delay: 600
            ToolTip.text: qsTr("The pages as they are now, as a PDF to write on; the source stays as it is")
            onClicked: app.typst.makeReviewCopy()
        }
        Label {
            objectName: "typstReviewsEmpty"
            visible: app.typst.reviews.length === 0
            Layout.fillWidth: true
            Layout.margins: 8
            wrapMode: Text.Wrap
            font.pixelSize: 12
            color: "#5f6368"
            text: qsTr("A review copy keeps the pages as they are now. Write your notes on it, then compare it with the "
                       + "pages after your changes. The copies are kept in the folder “.review” next to the document.")
        }
        ListView {
            id: list
            objectName: "typstReviewList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            model: app.typst.reviews
            clip: true
            spacing: 2
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            TouchpadMomentum { flickable: list }
            delegate: ItemDelegate {
                id: row
                required property var modelData
                required property int index
                objectName: "typstReview" + index
                width: list.width
                padding: 4
                Accessible.name: qsTr("Open the review copy of %1").arg(modelData.made)
                onClicked: app.openPath(modelData.path)
                TapHandler {
                    acceptedButtons: Qt.RightButton
                    onTapped: Popups.openAt(menu)
                }
                onPressAndHold: Popups.openAt(menu)
                background: Rectangle {
                    radius: 8
                    color: row.pressed ? "#d5d8dc" : row.hovered ? "#e1e4e8" : "transparent"
                }
                contentItem: RowLayout {
                    spacing: 8
                    Image {
                        Layout.leftMargin: 6
                        source: app.iconUrl(row.modelData.notes ? "xqt-file-pen" : "xqt-file-doc")
                        sourceSize.width: 20
                        sourceSize.height: 20
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 0
                        Label {
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            font.pixelSize: 13
                            font.weight: Font.Medium
                            text: row.modelData.made
                        }
                        Label {
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            font.pixelSize: 12
                            color: "#5f6368"
                            text: row.modelData.notes ? qsTr("With notes") : qsTr("No notes yet")
                        }
                    }
                    IconButton {
                        objectName: "typstReviewResolve" + row.index
                        iconName: "xqt-check-circle"
                        implicitWidth: 36
                        implicitHeight: 36
                        icon.width: 18
                        icon.height: 18
                        tip: qsTr("Resolved: to the bin")
                        onClicked: app.typst.resolveReview(row.modelData.path)
                    }
                    IconButton {
                        objectName: "typstReviewMenu" + row.index
                        iconName: "xqt-more"
                        implicitWidth: 36
                        implicitHeight: 36
                        icon.width: 16
                        icon.height: 16
                        tip: qsTr("More")
                        onClicked: Popups.openAt(menu, this)
                    }
                }
                AdaptiveMenu {
                    id: menu
                    objectName: "typstReviewActions" + row.index
                    title: row.modelData.made
                    AdaptiveMenuItem {
                        objectName: "typstReviewOpen"
                        text: qsTr("Open")
                        icon.source: app.iconUrl("xqt-file-doc")
                        onTriggered: app.openPath(row.modelData.path)
                    }
                    AdaptiveMenuItem {
                        objectName: "typstReviewCompare"
                        text: qsTr("Compare with the pages now")
                        icon.source: app.iconUrl("xqt-compare")
                        onTriggered: app.openAsReference(row.modelData.path)
                    }
                    AdaptiveMenuItem {
                        objectName: "typstReviewToLibrary"
                        text: qsTr("Copy to the library")
                        icon.source: app.iconUrl("xqt-copy")
                        onTriggered: app.typst.copyReviewToLibrary(row.modelData.path)
                    }
                    AdaptiveMenuItem {
                        objectName: "typstReviewShow"
                        offered: app.canShowInFileManager
                        text: qsTr("Show in the file manager")
                        icon.source: app.iconUrl("xqt-folder")
                        onTriggered: app.showInFileManager(row.modelData.path)
                    }

                }
            }
        }
    }
}
