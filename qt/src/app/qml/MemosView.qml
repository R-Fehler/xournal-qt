// The library's audio memos (home screen, qt/docs/features/audio.md, "Memos"): the recordings of its folders `Memos/`,
// the newest first, grouped by the folder they are in where there are several. A button records a new one; a memo is
// played, renamed (a tap on its name), given a short text, linked to documents and deleted.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

FocusScope {
    id: view
    objectName: "memosView"
    /// Shown now: the list follows the files while it is
    property bool shown: false
    readonly property var memos: app.memos
    property real bottomSpace: 0
    readonly property bool touch: win.adaptive.touchProfile
    readonly property bool canWrite: !win.modes.readOnlyOn

    Binding { target: view.memos; property: "active"; value: view.shown }
    Binding { target: view.memos; property: "recordingFile"; value: app.audio.memoFile }

    /// Record a new one, into the folder shown
    function record() { if (app.audio.available && !app.audio.recording) app.audio.startMemo(view.memos.newFile()) }

    function lengthText(ms) {
        if (ms < 0) return qsTr("cannot be read")
        const s = Math.round(ms / 1000)
        const two = function(n) { return (n < 10 ? "0" : "") + n }
        return s >= 3600 ? Math.floor(s / 3600) + ":" + two(Math.floor(s / 60) % 60) + ":" + two(s % 60)
                         : Math.floor(s / 60) + ":" + two(s % 60)
    }
    function whenText(d) {
        const days = Math.round((new Date().setHours(0, 0, 0, 0) - new Date(d).setHours(0, 0, 0, 0)) / 86400000)
        const day = days === 0 ? qsTr("Today") : days === 1 ? qsTr("Yesterday") : d.toLocaleDateString(Qt.locale(), Locale.ShortFormat)
        return qsTr("%1, %2").arg(day).arg(d.toLocaleTimeString(Qt.locale(), Locale.ShortFormat))
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: 8
        anchors.rightMargin: 8
        spacing: 4
        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            Button {
                objectName: "newMemoButton"
                visible: app.audio.available && view.canWrite
                enabled: !app.audio.recording
                text: qsTr("New memo")
                Material.foreground: "white"
                topInset: 0
                bottomInset: 0
                implicitHeight: win.adaptive.phoneLayout ? 44 : 36
                background: Rectangle {
                    radius: height / 2
                    color: !parent.enabled ? "#dadce0" : parent.pressed ? Qt.darker(Material.accentColor, 1.2) : Material.accentColor
                }
                icon.source: app.iconUrl("xqt-mic")
                icon.color: enabled ? "white" : "#80868b"
                onClicked: view.record()
            }
            FolderOnlyChip {
                objectName: "memosFolderOnly"
                on: view.memos.folderOnly
                onToggled: view.memos.folderOnly = checked
            }
            Item { Layout.fillWidth: true }
        }
        ListView {
            id: list
            objectName: "memosList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            bottomMargin: view.bottomSpace + 72  // (the pills of a recording and of what plays are over its end)
            clip: true
            spacing: 2
            model: view.memos
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            TouchpadMomentum { flickable: list }
            delegate: Loader {
                id: entry
                required property int index
                required property string kind
                required property string path
                required property string name
                required property var when
                required property real duration
                required property string note
                required property string notePath
                required property var links
                width: list.width
                sourceComponent: kind === "folder" ? folderRow : memoRow
                Component {
                    id: folderRow
                    Label {
                        objectName: "memoFolder"
                        topPadding: 14
                        bottomPadding: 4
                        leftPadding: 4
                        text: entry.name
                        elide: Text.ElideMiddle
                        font.pixelSize: 15
                        font.weight: Font.DemiBold
                        color: "#3c4043"
                    }
                }
                Component {
                    id: memoRow
                    Item {
                        id: row
                        objectName: "memoRow"
                        readonly property bool plays: app.audio.playing && app.audio.playFile === entry.path
                        implicitHeight: Math.max(view.touch ? 64 : 56, content.implicitHeight + 12)
                        /// "name" or "note" while it is written ("": not)
                        property string writing: ""
                        function edit(what) {
                            if (!view.canWrite) return
                            // (a text of several lines, written elsewhere, is no matter for a field)
                            if (what === "note" && entry.note.indexOf("\n") >= 0) app.openPath(entry.notePath)
                            else writing = what
                        }
                        function toggle() {
                            if (!plays) app.audio.playMemo(entry.path)
                            else if (app.audio.playPaused) app.audio.resumePlayback()
                            else app.audio.pausePlayback()
                        }
                        Accessible.role: Accessible.ListItem
                        Accessible.name: entry.name
                        Rectangle {
                            anchors.fill: parent
                            radius: 8
                            color: row.plays ? "#e0e3f5" : hover.hovered ? "#e8eaed" : "transparent"
                        }
                        HoverHandler { id: hover }
                        TapHandler {
                            acceptedButtons: Qt.RightButton
                            onTapped: function(point) { memoMenu.openFor(entry, row, point.position) }
                        }
                        TapHandler {
                            enabled: row.writing === ""
                            onTapped: row.toggle()
                            onLongPressed: memoMenu.openFor(entry, row, point.position)
                        }
                        RowLayout {
                            id: content
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.rightMargin: 10  // (clear of the scroll bar)
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 6
                            IconButton {
                                objectName: "memoPlay"
                                iconName: row.plays && !app.audio.playPaused ? "xopp-audio-playback-pause" : "xqt-play"
                                enabled: entry.duration >= 0
                                tip: row.plays && !app.audio.playPaused ? qsTr("Pause") : qsTr("Play")
                                label: tip
                                onClicked: row.toggle()
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    objectName: "memoName"
                                    visible: row.writing !== "name"
                                    Layout.fillWidth: true
                                    text: entry.name
                                    elide: Text.ElideMiddle
                                    font.pixelSize: 14
                                    font.weight: Font.Medium
                                    color: "#202124"
                                }
                                Loader {
                                    active: row.writing === "name"
                                    visible: active
                                    Layout.fillWidth: true
                                    sourceComponent: RowField {
                                        objectName: "memoNameField"
                                        initial: entry.name
                                        onEnded: function(text, changed) {
                                            row.writing = ""
                                            if (changed && text !== "") view.memos.rename(entry.index, text)
                                        }
                                    }
                                }
                                Label {
                                    objectName: "memoDetails"
                                    text: view.whenText(entry.when) + "  ·  " + view.lengthText(entry.duration)
                                    font.pixelSize: 12
                                    color: "#5f6368"
                                }
                                Label {
                                    objectName: "memoNote"
                                    visible: row.writing !== "note" && entry.note !== ""
                                    Layout.fillWidth: true
                                    text: entry.note
                                    wrapMode: Text.Wrap
                                    maximumLineCount: 4
                                    elide: Text.ElideRight
                                    font.pixelSize: 13
                                    color: "#3c4043"
                                }
                                Loader {
                                    active: row.writing === "note"
                                    visible: active
                                    Layout.fillWidth: true
                                    sourceComponent: RowField {
                                        objectName: "memoNoteField"
                                        initial: entry.note
                                        placeholderText: qsTr("A short text")
                                        onEnded: function(text, changed) {
                                            row.writing = ""
                                            if (changed) view.memos.setNote(entry.index, text)
                                        }
                                    }
                                }
                                Flow {
                                    Layout.fillWidth: true
                                    spacing: 4
                                    visible: entry.links.length > 0
                                    Repeater {
                                        model: entry.links
                                        delegate: LinkChip {
                                            required property var modelData
                                            objectName: "memoLink"
                                            text: modelData.title
                                            maximumWidth: content.width - 120
                                            onClicked: app.openLinkOf(entry.notePath, modelData.target)
                                        }
                                    }
                                }
                            }
                            IconButton {
                                id: more
                                objectName: "memoMore"
                                iconName: "xqt-more"
                                icon.width: 20
                                icon.height: 20
                                tip: qsTr("More")
                                label: tip
                                onClicked: memoMenu.openFor(entry, more, null)
                            }
                        }
                    }
                }
            }
        }
    }
    // Nothing there: what comes here
    ColumnLayout {
        anchors.centerIn: parent
        visible: view.memos.count === 0
        width: Math.min(parent.width - 48, 420)
        spacing: 8
        Image {
            Layout.alignment: Qt.AlignHCenter
            source: app.iconUrl("xqt-mic")
            sourceSize.width: 48
            sourceSize.height: 48
            opacity: 0.5
        }
        Label {
            Layout.alignment: Qt.AlignHCenter
            text: qsTr("No memos yet")
            font.pixelSize: 18
        }
        Label {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            color: "#5f6368"
            text: app.audio.available ? qsTr("A memo is a recording that belongs to no page. It is a file in the library's folder Memos.")
                                      : qsTr("This version of the app cannot record. Recordings in the library's folder Memos are listed here.")
        }
    }

    component RowField: TextField {
        id: field
        required property string initial
        signal ended(string text, bool changed)
        property bool over: false
        text: initial
        font.pixelSize: 14
        topPadding: 6
        bottomPadding: 6
        leftPadding: 6
        selectByMouse: true
        Component.onCompleted: { forceActiveFocus(); selectAll() }
        function end(keep) {
            if (over) return
            over = true
            ended(text.trim(), keep && text.trim() !== initial)
        }
        onAccepted: end(true)
        onActiveFocusChanged: if (!activeFocus) end(true)
        Keys.onEscapePressed: end(false)
    }

    AdaptiveMenu {
        id: memoMenu
        objectName: "memoMenu"
        property string path: ""
        property var entry: null
        property var links: []
        property bool noted: false
        function openFor(e, item, pos) {
            entry = e; path = e.path; links = e.links; noted = e.note !== ""
            title = e.name
            openMenu(pos, item)
        }
        AdaptiveMenuItem {
            objectName: "renameMemoItem"
            text: qsTr("Rename")
            offered: view.canWrite
            onTriggered: if (memoMenu.entry) memoMenu.entry.item.edit("name")
        }
        AdaptiveMenuItem {
            objectName: "memoNoteItem"
            text: memoMenu.noted ? qsTr("Edit the text") : qsTr("Add a text")
            offered: view.canWrite
            onTriggered: if (memoMenu.entry) memoMenu.entry.item.edit("note")
        }
        AdaptiveMenuItem {
            objectName: "linkMemoItem"
            text: qsTr("Link to a document…")
            offered: view.canWrite
            onTriggered: { const memo = memoMenu.path; quickSwitcher.pick(qsTr("Link the memo to"), function(path) { view.memos.link(view.memos.rowOf(memo), path) }) }
        }
        Repeater {
            model: view.canWrite ? memoMenu.links : []
            delegate: AdaptiveMenuItem {
                required property var modelData
                text: qsTr("Remove the link to “%1”").arg(modelData.title)
                onTriggered: view.memos.unlink(view.memos.rowOf(memoMenu.path), modelData.target)
            }
        }
        AdaptiveMenuItem {
            objectName: "removeMemoItem"
            text: qsTr("Delete…")
            offered: view.canWrite
            onTriggered: { removeDialog.path = memoMenu.path; removeDialog.open() }
        }
    }
    AdaptiveDialog {
        id: removeDialog
        objectName: "removeMemoDialog"
        property string path: ""
        title: qsTr("Delete this memo?")
        kind: "question"
        standardButtons: Dialog.Ok | Dialog.Cancel
        Label {
            width: removeDialog.availableWidth
            wrapMode: Text.Wrap
            text: app.library.canTrash ? qsTr("The recording and its text go to the trash.")
                                       : qsTr("The recording and its text are deleted. There is no trash here.")
        }
        onAccepted: {
            if (app.audio.playFile === path) app.audio.stopPlayback()
            view.memos.remove(view.memos.rowOf(path))
        }
    }
}
