// Git in the library (qt/docs/features/git.md): what was changed, commits, sync, history, conflicts. One sheet with pages:
// "start" (no repository yet), "changes", "history", "commit" (its files), "compare" (a file's change), "conflict" (the
// places of a text). Its dialogs: GitDialogs.qml. `git` is app.git (GitControl.h).
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import "Popups.js" as Popups

AdaptiveDialog {
    id: sheet
    objectName: "gitSheet"
    readonly property var git: app.git
    readonly property var repo: git.state
    readonly property bool working: git.step !== ""
    readonly property int waiting: git.active ? repo.files.length + repo.conflicts.length : 0
    readonly property bool touch: win.adaptive.touchProfile
    /// The pages one came through; the last one is shown
    property var pages: []
    readonly property var page: pages.length > 0 ? pages[pages.length - 1] : ({ name: "changes" })
    readonly property string shownPage: git.active ? page.name : "start"
    readonly property bool deep: pages.length > 1 && git.active
    property string note: ""
    property bool noteIsError: false
    onWorkingChanged: if (working) note = ""

    title: qsTr("Version control")
    fillBody: true
    closeButton: true
    preferredWidth: 860
    preferredHeight: 760
    bottomPadding: 12

    function show(name, more) {
        note = ""
        pages = [Object.assign({ name: name }, more || {})]
        if (!opened) open()
    }
    function push(name, more) { note = ""; pages = pages.concat([Object.assign({ name: name }, more || {})]) }
    function back() { if (pages.length > 1) pages = pages.slice(0, -1) }
    /// What is not committed and, if it is there, its server
    function showChanges() { git.refresh(); show("changes") }
    /// The commits; only those of a file or a folder (a path in the repository)
    function showHistory(path, isFile) {
        show("history", { file: isFile === true })
        git.showHistory(path || "")
    }
    function askClone() { dialogs.clone.open() }
    function say(text, isError) { note = text; noteIsError = isError }

    /// "5 minutes ago"
    function ago(date) {
        const minutes = Math.floor((Date.now() - date.getTime()) / 60000)
        if (minutes < 1) return qsTr("just now")
        if (minutes < 60) return qsTr("%n minute(s) ago", "", minutes)
        if (minutes < 24 * 60) return qsTr("%n hour(s) ago", "", Math.floor(minutes / 60))
        if (minutes < 7 * 24 * 60) return qsTr("%n day(s) ago", "", Math.floor(minutes / 1440))
        return date.toLocaleDateString(Qt.locale(), Locale.ShortFormat)
    }
    readonly property string serverText: {
        if (!git.active) return ""
        if (repo.server === "") return qsTr("Only on this device")
        const parts = []
        if (repo.ahead > 0) parts.push(qsTr("%n commit(s) to send", "", repo.ahead))
        if (repo.behind > 0) parts.push(qsTr("%n to get", "", repo.behind))
        if (!isNaN(git.lastSynced.getTime())) parts.push(qsTr("synced %1").arg(ago(git.lastSynced)))
        else if (parts.length === 0) parts.push(qsTr("not synced since the app started"))
        return parts.join(" · ")
    }

    component Tool: IconButton {
        implicitWidth: sheet.touch ? 44 : 36
        implicitHeight: sheet.touch ? 44 : 36
        icon.width: 20; icon.height: 20
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            visible: sheet.git.active
            spacing: 4
            Tool {
                objectName: "gitBack"
                visible: sheet.deep
                iconName: "xqt-arrow-left"; label: qsTr("Back"); tip: label
                onClicked: sheet.back()
            }
            Repeater {
                model: sheet.deep ? [] : [{ name: "changes", text: qsTr("Changes") }, { name: "history", text: qsTr("History") }]
                AbstractButton {
                    id: tab
                    required property var modelData
                    objectName: "gitTab_" + modelData.name
                    checked: sheet.shownPage === modelData.name
                    focusPolicy: Qt.TabFocus
                    implicitHeight: sheet.touch ? 40 : 32
                    leftPadding: 14; rightPadding: 14
                    onClicked: modelData.name === "history" ? sheet.showHistory("") : sheet.showChanges()
                    contentItem: Label {
                        verticalAlignment: Text.AlignVCenter
                        font.pixelSize: 14
                        font.weight: tab.checked ? Font.DemiBold : Font.Normal
                        color: tab.checked ? "#174ea6" : "#5f6368"
                        text: tab.modelData.text + (tab.modelData.name === "changes" && sheet.waiting > 0 ? "  " + sheet.waiting : "")
                    }
                    background: Rectangle { radius: height / 2; color: tab.checked ? "#e1ebfd" : tab.hovered ? "#f1f3f4" : "transparent" }
                }
            }
            Item { Layout.fillWidth: true }
            // The branch, and the others
            Button {
                id: branchButton
                objectName: "gitBranchButton"
                flat: true
                enabled: !sheet.working
                Layout.maximumWidth: 260
                icon.source: app.iconUrl("xqt-git-branch")
                icon.width: 18; icon.height: 18
                text: sheet.git.active ? (sheet.repo.branch !== "" ? sheet.repo.branch : qsTr("no branch")) : ""
                font.capitalization: Font.MixedCase
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: qsTr("The branch: switch to another one, or begin one")
                onClicked: { sheet.git.readBranches(); Popups.openAt(branchMenu) }
                AdaptiveMenu {
                    id: branchMenu
                    objectName: "gitBranchMenu"
                    title: qsTr("Branches")
                    AdaptiveMenuItem {
                        objectName: "gitNewBranch"
                        text: qsTr("New branch…")
                        icon.source: app.iconUrl("xqt-plus")
                        enabled: sheet.git.active && !sheet.repo.empty
                        onTriggered: dialogs.branch.open()
                    }
                    Instantiator {
                        model: sheet.git.branches
                        delegate: AdaptiveMenuItem {
                            required property var modelData
                            objectName: "gitBranch_" + modelData.name
                            text: modelData.name
                            detail: modelData.current ? qsTr("This one") : modelData.onlyThere ? qsTr("On the server") : ""
                            font.weight: modelData.current ? Font.DemiBold : Font.Normal
                            enabled: !modelData.current
                            onTriggered: sheet.git.switchTo(modelData.name)
                        }
                        onObjectAdded: function(index, object) { branchMenu.insertItem(index + 1, object) }
                        onObjectRemoved: function(index, object) { branchMenu.removeItem(object) }
                    }
                }
            }
            Tool {
                objectName: "gitMore"
                iconName: "xqt-more"; label: qsTr("More"); tip: label
                enabled: !sheet.working
                onClicked: Popups.openAt(moreMenu)
                AdaptiveMenu {
                    id: moreMenu
                    objectName: "gitMoreMenu"
                    title: qsTr("Version control")
                    readonly property bool online: sheet.git.active && sheet.repo.server !== ""
                    AdaptiveMenuItem {
                        objectName: "gitPull"
                        text: qsTr("Only get what is new (pull)")
                        offered: moreMenu.online
                        onTriggered: sheet.git.pull()
                    }
                    AdaptiveMenuItem {
                        objectName: "gitPush"
                        text: qsTr("Only send the commits (push)")
                        offered: moreMenu.online
                        onTriggered: sheet.git.push()
                    }
                    AdaptiveMenuItem {
                        objectName: "gitUndoLast"
                        text: qsTr("Undo the last commit")
                        detail: qsTr("Its changes stay in the files")
                        offered: sheet.git.active
                        enabled: sheet.git.active && sheet.repo.canUndo
                        onTriggered: sheet.git.undoLast()
                    }
                    AdaptiveMenuItem {
                        objectName: "gitServer"
                        text: moreMenu.online ? qsTr("Server address…") : qsTr("Add a server…")
                        detail: moreMenu.online ? sheet.repo.server : ""
                        offered: sheet.git.active
                        onTriggered: dialogs.askServer()
                    }
                    AdaptiveMenuItem {
                        objectName: "gitLooksForNews"
                        text: qsTr("Look for news when the library opens")
                        readonly property bool webOff: (app.settings.revision, app.settings.get("networkAccess")) === "off"
                        detail: webOff ? qsTr("Not while the web is off in the settings") : qsTr("Only looks; nothing is changed before you sync")
                        enabled: !webOff
                        offered: moreMenu.online
                        checkable: true
                        checked: sheet.git.looksForNews
                        onTriggered: sheet.git.looksForNews = checked
                    }
                    AdaptiveMenuItem {
                        objectName: "gitForgetLogin"
                        text: qsTr("Forget the login")
                        offered: moreMenu.online
                        onTriggered: sheet.git.forgetLogin()
                    }
                    AdaptiveMenuItem {
                        objectName: "gitLfs"
                        text: qsTr("Git LFS for new PDFs and pictures")
                        detail: sheet.git.active && sheet.repo.lfs ? qsTr("On (.gitattributes)") : ""
                        offered: sheet.git.active
                        enabled: sheet.git.active && !sheet.repo.lfs
                        onTriggered: sheet.git.useLfs()
                    }
                }
            }
        }

        // What runs
        RowLayout {
            objectName: "gitWorking"
            Layout.fillWidth: true
            visible: sheet.working
            spacing: 12
            Label { text: sheet.git.step; font.pixelSize: 13; color: "#3c4043" }
            ProgressBar { Layout.fillWidth: true; indeterminate: sheet.git.progress < 0; value: Math.max(0, sheet.git.progress) }
            Button { objectName: "gitStop"; flat: true; text: qsTr("Stop"); onClicked: sheet.git.stop() }
        }
        // What came of it
        Rectangle {
            objectName: "gitNote"
            Layout.fillWidth: true
            visible: sheet.note !== "" && !sheet.working
            implicitHeight: noteText.implicitHeight + 16
            radius: 8
            color: sheet.noteIsError ? "#fdecea" : "#e8f5e9"
            Label {
                id: noteText
                objectName: "gitNoteText"
                anchors { left: parent.left; right: noteClose.left; verticalCenter: parent.verticalCenter; leftMargin: 12 }
                wrapMode: Text.Wrap
                font.pixelSize: 13
                color: sheet.noteIsError ? "#8c1d18" : "#1b5e20"
                text: sheet.note
            }
            Tool {
                id: noteClose
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                implicitHeight: 32
                icon.width: 16; icon.height: 16
                iconName: "xqt-close"; label: qsTr("Close"); tip: label
                onClicked: sheet.note = ""
            }
        }

        Loader {
            id: content
            Layout.fillWidth: true
            Layout.fillHeight: true
            active: sheet.visible
            sourceComponent: ({ start: startPage, changes: changesPage, history: historyPage, commit: commitPage,
                                compare: comparePage, conflict: conflictPage })[sheet.shownPage]
        }
    }

    Component { id: changesPage; GitChanges { host: sheet; asks: dialogs } }
    Component { id: historyPage; GitHistory { host: sheet } }
    Component { id: commitPage; GitCommit { host: sheet; asks: dialogs } }
    Component { id: comparePage; GitCompare { host: sheet; asks: dialogs } }
    Component { id: conflictPage; GitConflict { host: sheet } }
    Component {
        id: startPage
        Flickable {
            contentHeight: start.implicitHeight
            clip: true
            ColumnLayout {
                id: start
                width: parent.width
                spacing: 14
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: sheet.git.canBegin
                          ? qsTr("This library is not in a git repository. With one, every commit keeps a version of its files that you can "
                                 + "look at and bring back, here or with any git program, and a server can share them with your other devices.")
                          : qsTr("This folder cannot be a git repository. Open a library, or get one from a server.")
                }
                Button {
                    objectName: "gitBegin"
                    visible: sheet.git.canBegin
                    enabled: !sheet.working
                    highlighted: true
                    text: qsTr("Begin a repository here…")
                    onClicked: dialogs.begin.open()
                }
                Button {
                    objectName: "gitClone"
                    enabled: !sheet.working
                    text: qsTr("Get a repository from a server…")
                    onClicked: dialogs.clone.open()
                }
            }
        }
    }

    GitDialogs { id: dialogs; git: sheet.git; repo: sheet.repo }
    Connections {
        target: sheet.git
        function onDone(text) { if (sheet.visible) sheet.say(text, false); else home.say(text) }
        function onFailed(text) { if (!sheet.visible) sheet.open(); sheet.say(text, true) }
        function onNews(commits) {
            if (!sheet.visible) home.say(qsTr("%n new commit(s) on the server", "", commits), qsTr("Show"), sheet.showChanges)
        }
        function onLoginWanted(host, user, refused, tokenOnly) { dialogs.askLogin(host, user, refused, tokenOnly) }
        function onPersonWanted(name, email) { dialogs.askPerson(name, email) }
    }
}
