// The recordings of the document (qt/docs/features/audio.md, "In the app"), the first one first: when it was started, how
// long it is, the pages it is on and how much ink was written meanwhile. A tap plays it from its start and pauses it; its
// pages go there; × takes it from the document (its ink stays, the file too; undoable). In the sidebar's Recordings tab
// and in a dialog where there is no sidebar (RecordingsDialog.qml).
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import "AudioText.js" as AudioText

ListView {
    id: list
    /// It is looked at: it follows the document
    property bool active: visible
    /// Its pages were tapped: they are shown now
    signal pagePicked()
    property var items: []
    function refresh() { items = app.audio.recordings() }
    onActiveChanged: if (active) refresh()
    Component.onCompleted: if (active) refresh()
    Timer { id: later; interval: 400; onTriggered: if (list.active) list.refresh() }
    Connections {
        target: app
        enabled: list.active
        function onUndoRedoChanged() { later.restart() }  // (not after each stroke)
        function onTitleChanged() { later.restart() }     // (another document)
    }
    Connections {
        target: app.audio
        enabled: list.active
        function onRecordingChanged() { later.restart() }
    }

    model: items
    clip: true
    spacing: 2
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {}
    TouchpadMomentum { flickable: list }
    delegate: ItemDelegate {
        id: row
        required property var modelData
        required property int index
        readonly property bool plays: app.audio.playing && app.audio.playFile === "" && app.audio.playName === modelData.name
        objectName: "recordingRow" + index
        width: list.width
        padding: 4
        Accessible.name: qsTr("Play %1").arg(when.text)
        onClicked: {
            if (!plays) app.audio.play(modelData.name, 0)
            else if (app.audio.playPaused) app.audio.resumePlayback()
            else app.audio.pausePlayback()
        }
        background: Rectangle {
            radius: 8
            color: row.plays ? "#e0e3f5" : row.pressed ? "#d5d8dc" : row.hovered ? "#e1e4e8" : "transparent"
        }
        contentItem: RowLayout {
            spacing: 8
            Image {
                objectName: "recordingPlay" + row.index
                Layout.leftMargin: 6
                opacity: row.modelData.found ? 1 : 0.3
                source: app.iconUrl(row.plays && !app.audio.playPaused ? "xopp-audio-playback-pause" : "xqt-play")
                sourceSize.width: 20
                sourceSize.height: 20
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 0
                Label {
                    id: when
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                    font.pixelSize: 13
                    font.weight: Font.Medium
                    text: isNaN(row.modelData.when) ? row.modelData.title : AudioText.when(row.modelData.when)
                }
                Label {
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                    font.pixelSize: 12
                    color: "#5f6368"
                    text: (row.modelData.found ? AudioText.length(row.modelData.durationMs) : qsTr("file missing"))
                          + (row.modelData.elements > 0 ? "  ·  " + qsTr("%n with ink", "", row.modelData.elements) : "")
                }
                AbstractButton {
                    objectName: "recordingPages" + row.index
                    Accessible.name: qsTr("Go to page %1").arg(row.modelData.firstPage + 1)
                    implicitHeight: win.adaptive.touchProfile ? 32 : 20
                    onClicked: { app.jumpToPage(row.modelData.firstPage); list.pagePicked() }
                    contentItem: Label {
                        verticalAlignment: Text.AlignVCenter
                        text: row.modelData.pages.indexOf(",") >= 0 || row.modelData.pages.indexOf("–") >= 0
                              ? qsTr("Pages %1").arg(row.modelData.pages) : qsTr("Page %1").arg(row.modelData.pages)
                        font.pixelSize: 12
                        font.underline: parent.hovered
                        color: Material.accentColor
                    }
                }
            }
            IconButton {
                objectName: "recordingRemove" + row.index
                visible: !win.modes.readOnlyOn
                iconName: "xqt-close"
                implicitWidth: 36
                implicitHeight: 36
                icon.width: 16
                icon.height: 16
                tip: qsTr("Remove from the document (the ink stays)")
                label: qsTr("Remove")
                onClicked: { app.audio.removeRecording(row.modelData.name); list.refresh() }
            }
        }
    }
    Label {
        visible: list.items.length === 0
        width: list.width
        padding: 10
        wrapMode: Text.Wrap
        color: "#6b6f75"
        text: qsTr("No recordings yet. The microphone button records; ink written meanwhile plays its moment.")
    }
}
