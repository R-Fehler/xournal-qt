// The commits, the newest first: of the whole repository, or those that changed a file or a folder (GitSheet.qml).
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ColumnLayout {
    id: view
    required property var host
    readonly property var git: host.git
    readonly property string path: git.historyOf
    readonly property bool ofFile: host.page.file === true && path !== ""
    spacing: 8
    RowLayout {
        Layout.fillWidth: true
        visible: view.path !== ""
        Label {
            objectName: "gitHistoryOf"
            Layout.fillWidth: true
            elide: Text.ElideMiddle
            font.weight: Font.DemiBold
            text: view.path
        }
        Button { flat: true; text: qsTr("All commits"); onClicked: view.host.showHistory("") }
    }
    ListView {
        id: list
        objectName: "gitCommits"
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: view.git.commits
        ScrollBar.vertical: ScrollBar {}
        TouchpadMomentum { flickable: list }
        delegate: AbstractButton {
            id: row
            required property var modelData
            required property int index
            objectName: "gitCommit_" + index
            width: list.width - 10
            implicitHeight: Math.max(win.adaptive.minTarget, words.implicitHeight + 16)
            padding: 8
            background: Rectangle { radius: 6; color: row.hovered || row.visualFocus ? "#f1f3f4" : "transparent" }
            onClicked: {
                if (view.ofFile) {
                    // (by the name it had then; restored under the one it has now)
                    view.git.showChange(modelData.id, modelData.path)
                    view.host.push("compare", { path: modelData.path, now: view.path, commit: modelData.id, title: view.path.substring(view.path.lastIndexOf("/") + 1),
                                                when: modelData.when, about: modelData.title })
                } else {
                    view.git.showCommit(modelData.id)
                    view.host.push("commit", { commit: modelData })
                }
            }
            contentItem: RowLayout {
                spacing: 10
                // (a line of dots, hollow while not on the server)
                Rectangle {
                    implicitWidth: 12; implicitHeight: 12; radius: 6
                    color: row.modelData.pushed ? "#1a5fb4" : "#ffffff"
                    border { width: 2; color: "#1a5fb4" }
                }
                ColumnLayout {
                    id: words
                    Layout.fillWidth: true
                    spacing: 1
                    Label { Layout.fillWidth: true; elide: Text.ElideRight; font.pixelSize: 14; text: row.modelData.title }
                    Label {
                        objectName: "gitCommitLine"
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                        font.pixelSize: 12
                        color: "#6b6f75"
                        text: [row.modelData.author, view.host.ago(row.modelData.when), row.modelData.short].join(" · ")
                              + (!row.modelData.pushed && view.host.repo.server !== "" ? " · " + qsTr("not sent yet") : "")
                              + (view.ofFile && row.modelData.path !== view.path ? " · " + qsTr("as %1").arg(row.modelData.path) : "")
                    }
                }
            }
        }
        footer: Button {
            visible: view.git.moreCommits
            height: visible ? implicitHeight : 0
            flat: true
            text: qsTr("Older commits")
            onClicked: view.git.showMore()
        }
        Label {
            anchors.centerIn: parent
            visible: list.count === 0
            color: "#5f6368"
            text: qsTr("No commits yet.")
        }
    }
}
