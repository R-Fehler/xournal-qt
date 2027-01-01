// What is not committed: the files with a tick each, the message, and Commit / Sync below; above them the conflicts
// that wait for a choice (GitSheet.qml, qt/docs/features/git.md).
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ColumnLayout {
    id: view
    required property var host
    required property var asks
    readonly property var git: host.git
    readonly property var repo: host.repo
    readonly property var files: repo.files || []
    readonly property var conflicts: repo.conflicts || []
    readonly property bool online: (repo.server || "") !== ""
    readonly property bool blocked: host.working || (repo.other || "") !== ""
    /// What was ticked or unticked by hand; else the library's files are ticked, others of the repository are not
    property var byHand: ({})
    function isTicked(f) { return byHand[f.path] !== undefined ? byHand[f.path] : f.here }
    readonly property var ticked: files.filter(isTicked).map(function(f) { return f.path })
    function tick(paths, on) {
        const now = Object.assign({}, byHand)
        for (const p of paths) now[p] = on
        byHand = now
    }
    readonly property string suggested: git.suggestedMessage(ticked)
    readonly property string text: message.edited ? message.text : suggested
    function commit() { git.commit(ticked, text); message.edited = false }
    function sync() { git.sync(ticked, text); message.edited = false }
    spacing: 8

    // Another git program is in the middle of something
    Label {
        objectName: "gitOther"
        Layout.fillWidth: true
        visible: text !== ""
        wrapMode: Text.Wrap
        color: "#8a4b00"
        text: view.repo.other || ""
    }

    // --- conflicts ---
    Rectangle {
        objectName: "gitConflicts"
        Layout.fillWidth: true
        visible: view.conflicts.length > 0
        implicitHeight: conflictColumn.implicitHeight + 20
        radius: 8
        color: "#fff8f1"
        border.color: "#f3c48b"
        ColumnLayout {
            id: conflictColumn
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 10 }
            spacing: 4
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Changed here and on the server. Choose what stays; until then nothing is sent, and your files are as you left them.")
            }
            Repeater {
                model: view.conflicts
                ColumnLayout {
                    id: entry
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: 0
                    GitFileRow {
                        objectName: "gitConflict_" + entry.modelData.path
                        Layout.fillWidth: true
                        kind: "conflict"
                        name: entry.modelData.name
                        folder: entry.modelData.hereGone ? qsTr("Deleted here, changed on the server")
                                : entry.modelData.thereGone ? qsTr("Changed here, deleted on the server") : entry.modelData.folder
                        enabled: entry.modelData.text
                        onClicked: choose()
                        function choose() { view.git.showConflict(entry.modelData.path); view.host.push("conflict", { path: entry.modelData.path, title: entry.modelData.name }) }
                        after: Label {
                            visible: entry.modelData.chosen
                            text: "✓ " + qsTr("chosen")
                            color: "#1b5e20"
                            font.pixelSize: 12
                        }
                    }
                    Flow {
                        Layout.fillWidth: true
                        Layout.leftMargin: 26
                        spacing: 4
                        Button {
                            objectName: "gitChoosePlaces"
                            visible: entry.modelData.text
                            flat: true; highlighted: true
                            text: qsTr("Choose place by place")
                            onClicked: { view.git.showConflict(entry.modelData.path); view.host.push("conflict", { path: entry.modelData.path, title: entry.modelData.name }) }
                        }
                        Button {
                            objectName: "gitCompareSides"
                            visible: !entry.modelData.text && !entry.modelData.thereGone
                            flat: true
                            text: qsTr("Compare")
                            onClicked: { view.host.close(); view.git.openConflict(entry.modelData.path) }
                        }
                        Button {
                            objectName: "gitKeepMine"
                            flat: true
                            text: entry.modelData.hereGone ? qsTr("Leave it deleted") : qsTr("Keep mine")
                            onClicked: view.git.chooseSide(entry.modelData.path, false)
                        }
                        Button {
                            objectName: "gitKeepTheirs"
                            flat: true
                            text: entry.modelData.thereGone ? qsTr("Delete it here, too") : qsTr("Keep the server's")
                            onClicked: view.git.chooseSide(entry.modelData.path, true)
                        }
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                Button {
                    flat: true
                    visible: view.conflicts.some(function(c) { return c.chosen })
                    text: qsTr("Choose again")
                    onClicked: view.git.forgetChoices()
                }
                Button {
                    objectName: "gitFinishMerge"
                    highlighted: true
                    enabled: view.repo.chosen === true && !view.blocked
                    text: qsTr("Finish and send")
                    onClicked: view.git.finishMerge()
                }
            }
        }
    }

    // --- files ---
    RowLayout {
        Layout.fillWidth: true
        visible: view.files.length > 0
        CheckBox {
            objectName: "gitTickAll"
            tristate: true
            checkState: view.ticked.length === 0 ? Qt.Unchecked : view.ticked.length === view.files.length ? Qt.Checked : Qt.PartiallyChecked
            nextCheckState: function() { return checkState }
            onClicked: view.tick(view.files.map(function(f) { return f.path }), view.ticked.length < view.files.length)
            text: qsTr("%1 of %2 files").arg(view.ticked.length).arg(view.files.length)
        }
        Item { Layout.fillWidth: true }
    }
    ListView {
        id: list
        objectName: "gitFiles"
        Layout.fillWidth: true
        Layout.fillHeight: true
        visible: view.files.length > 0
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: view.files
        ScrollBar.vertical: ScrollBar {}
        TouchpadMomentum { flickable: list }
        delegate: GitFileRow {
            id: fileRow
            required property var modelData
            objectName: "gitFile_" + modelData.path
            width: list.width - 10
            kind: modelData.kind
            name: modelData.name
            folder: modelData.folder
            onClicked: { view.git.showUncommitted(modelData.path); view.host.push("compare", { path: modelData.path, commit: "", title: modelData.name, kind: modelData.kind }) }
            before: CheckBox {
                objectName: "gitTick"
                checked: view.isTicked(fileRow.modelData)
                padding: 4
                onClicked: view.tick([fileRow.modelData.path], checked)
            }
            after: [IconButton {
                objectName: "gitIgnore"
                visible: fileRow.modelData.kind === "new"
                implicitWidth: win.adaptive.minTarget; implicitHeight: win.adaptive.minTarget
                icon.width: 18; icon.height: 18
                enabled: !view.blocked
                iconName: "xqt-eye-off"
                label: qsTr("Ignore…")
                tip: qsTr("Ignore: never show or commit it")
                onClicked: { ignoreMenu.file = fileRow.modelData; ignoreMenu.openMenu(mapToItem(view, 0, height), view) }
            }, IconButton {
                objectName: "gitDiscard"
                implicitWidth: win.adaptive.minTarget; implicitHeight: win.adaptive.minTarget
                icon.width: 18; icon.height: 18
                enabled: !view.blocked
                iconName: "xopp-edit-undo"
                label: qsTr("Discard the changes")
                tip: label
                onClicked: view.asks.askDiscard([fileRow.modelData])
            }]
        }
    }
    // (not in the row, and not belonging to its button: the rows are made anew when a file changes)
    AdaptiveMenu {
        id: ignoreMenu
        objectName: "gitIgnoreMenu"
        property var file: ({ path: "", name: "", suffix: "", folder: "" })
        title: qsTr("Ignore")
        AdaptiveMenuItem {
            objectName: "gitIgnoreFile"
            text: qsTr("Ignore %1").arg(ignoreMenu.file.name)
            onTriggered: view.git.ignore(ignoreMenu.file.path, "file")
        }
        AdaptiveMenuItem {
            objectName: "gitIgnoreKind"
            offered: ignoreMenu.file.suffix !== ""
            text: qsTr("Ignore all .%1 files").arg(ignoreMenu.file.suffix)
            detail: qsTr("In every folder")
            onTriggered: view.git.ignore(ignoreMenu.file.path, "kind")
        }
        AdaptiveMenuItem {
            objectName: "gitIgnoreFolder"
            offered: ignoreMenu.file.folder !== ""
            text: qsTr("Ignore the folder %1").arg(ignoreMenu.file.folder)
            onTriggered: view.git.ignore(ignoreMenu.file.path, "folder")
        }
    }
    Label {
        objectName: "gitNothing"
        Layout.fillWidth: true
        Layout.fillHeight: true
        visible: view.files.length === 0
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        wrapMode: Text.Wrap
        color: "#5f6368"
        text: view.conflicts.length > 0 ? "" : qsTr("Everything is committed.")
    }

    // --- message and buttons ---
    TextArea {
        id: message
        objectName: "gitMessage"
        property bool edited: false
        Layout.fillWidth: true
        Layout.maximumHeight: 110
        visible: view.ticked.length > 0
        wrapMode: TextArea.Wrap
        placeholderText: qsTr("What was changed")
        Binding on text { when: !message.edited; value: view.suggested }
        onTextChanged: if (activeFocus && text !== view.suggested) edited = true
        Keys.onPressed: function(event) {
            if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && event.modifiers & Qt.ControlModifier) {
                event.accepted = true
                if (commitButton.enabled) view.commit()
            }
        }
    }
    GridLayout {
        Layout.fillWidth: true
        columns: view.width < 560 ? 1 : 2
        columnSpacing: 8
        Label {
            objectName: "gitServerText"
            Layout.fillWidth: true
            elide: Text.ElideRight
            font.pixelSize: 12
            color: "#5f6368"
            text: view.host.serverText
        }
        RowLayout {
            Layout.alignment: Qt.AlignRight
            Button {
                objectName: "gitAddServer"
                visible: !view.online
                flat: true
                text: qsTr("Add a server…")
                onClicked: view.asks.askServer()
            }
            Button {
                id: commitButton
                objectName: "gitCommit"
                visible: view.ticked.length > 0 || !view.online
                enabled: !view.blocked && view.ticked.length > 0 && view.text.trim() !== ""
                highlighted: !view.online
                text: qsTr("Commit")
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: qsTr("Keep this version, on this device (Ctrl+Enter)")
                onClicked: view.commit()
            }
            Button {
                objectName: "gitSync"
                visible: view.online
                enabled: !view.blocked && view.conflicts.length === 0 && (view.ticked.length === 0 || view.text.trim() !== "")
                highlighted: true
                icon.source: app.iconUrl("xqt-sync")
                icon.width: 18; icon.height: 18
                text: view.ticked.length > 0 ? qsTr("Commit and sync") : qsTr("Sync")
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: qsTr("Get what is new on the server, and send your commits")
                onClicked: view.sync()
            }
        }
    }
}
