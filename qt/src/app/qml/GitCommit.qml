// A commit: its message and the files it changed (GitSheet.qml).
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ColumnLayout {
    id: view
    required property var host
    required property var asks
    readonly property var git: host.git
    readonly property var commit: host.page.commit || ({ id: "", title: "", text: "", author: "", when: new Date(), merge: false })
    spacing: 6
    Label {
        objectName: "gitCommitTitle"
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        font.pixelSize: 17
        font.weight: Font.DemiBold
        text: view.commit.title
    }
    Label { Layout.fillWidth: true; visible: text !== ""; wrapMode: Text.Wrap; text: view.commit.text }
    RowLayout {
        Layout.fillWidth: true
        Label {
            Layout.fillWidth: true
            elide: Text.ElideRight
            font.pixelSize: 12
            color: "#6b6f75"
            text: [view.commit.author, view.commit.when.toLocaleString(Qt.locale(), Locale.ShortFormat), view.commit.short].join(" · ")
        }
        Button {
            objectName: "gitRevert"
            visible: !view.commit.merge
            enabled: !view.host.working
            flat: true
            icon.source: app.iconUrl("xopp-edit-undo")
            icon.width: 18; icon.height: 18
            text: qsTr("Revert")
            ToolTip.visible: hovered
            ToolTip.delay: 600
            ToolTip.text: qsTr("Take its changes back with a new commit")
            onClicked: view.asks.askRevert(view.commit)
        }
    }
    ListView {
        id: list
        objectName: "gitCommitFiles"
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: view.git.commitFiles
        ScrollBar.vertical: ScrollBar {}
        TouchpadMomentum { flickable: list }
        delegate: GitFileRow {
            required property var modelData
            objectName: "gitCommitFile_" + modelData.path
            width: list.width - 10
            kind: modelData.kind
            name: modelData.name
            folder: modelData.folder
            from: modelData.from
            onClicked: {
                view.git.showChange(view.commit.id, modelData.path)
                view.host.push("compare", { path: modelData.path, commit: view.commit.id, title: modelData.name, when: view.commit.when, about: view.commit.title })
            }
        }
    }
}
