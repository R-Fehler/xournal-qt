// What git asks (GitSheet.qml, qt/docs/features/git.md): the login of a server, the name for commits, a repository to get, a
// server's address, a new repository or branch, and before changes are discarded, reverted or a version is restored.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Item {
    id: dialogs
    required property var git
    required property var repo
    readonly property alias begin: beginDialog
    readonly property alias clone: cloneDialog
    readonly property alias branch: branchDialog
    visible: false

    function askLogin(host, user, refused, tokenOnly) {
        loginDialog.host = host
        loginDialog.refused = refused
        loginDialog.tokenOnly = tokenOnly
        loginUser.text = user
        loginPassword.text = ""
        loginKeep.visible = git.canKeepLogin()
        loginDialog.open()
        ;(user === "" ? loginUser : loginPassword).forceActiveFocus()
    }
    function askPerson(name, email) {
        personName.text = name
        personEmail.text = email
        personDialog.open()
        personName.forceActiveFocus()
    }
    function askServer() {
        serverAddress.text = repo.server || ""
        serverDialog.open()
        serverAddress.forceActiveFocus()
    }
    function askDiscard(files, then) {
        const names = files.length === 1 ? files[0].name : qsTr("%n file(s)", "", files.length)
        confirm.ask(qsTr("Discard the changes?"),
                    (files.every(function(f) { return f.kind === "new" })
                     ? qsTr("%1 was never committed: it goes.").arg(names)
                     : qsTr("%1 goes back to the last commit.").arg(names))
                    + " " + (app.library.canTrash ? qsTr("What is there now goes to the trash.")
                                                  : qsTr("There is no trash on this device: what is there now cannot be brought back.")),
                    qsTr("Discard"), function() { git.discard(files.map(function(f) { return f.path })); if (then) then() })
    }
    function askRevert(commit) {
        confirm.ask(qsTr("Revert this commit?"), qsTr("A new commit takes the changes of “%1” back. The commit itself stays in the history.").arg(commit.title),
                    qsTr("Revert"), function() { git.revert(commit.id) })
    }
    function askRestore(commit, path, name, now) {
        confirm.ask(qsTr("Restore this version?"),
                    qsTr("%1 becomes what it was then. That is a change like any other: you can look at it, and commit or discard it. "
                         + "Changes of it that are not committed yet are lost.").arg(name),
                    qsTr("Restore"), function() { git.restore(commit, path, now) })
    }

    component Hint: Label {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        font.pixelSize: 12
        color: "#6b6f75"
    }
    component Problem: Label {
        Layout.fillWidth: true
        visible: text !== ""
        wrapMode: Text.Wrap
        font.pixelSize: 13
        color: "#b3261e"
    }
    component Field: TextField {
        Layout.fillWidth: true
        Layout.topMargin: 8  // (its name lies across the upper edge)
        selectByMouse: true
        inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
    }
    /// The buttons: what it does, and Cancel
    component Buttons: DialogButtonBox {
        id: buttons
        property string does
        property bool ready: true
        property string name
        Button {
            objectName: buttons.name
            text: buttons.does
            enabled: buttons.ready
            highlighted: true
            DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
        }
        Button { text: qsTr("Cancel"); flat: true; DialogButtonBox.buttonRole: DialogButtonBox.RejectRole }
    }

    AdaptiveDialog {
        id: confirm
        objectName: "gitConfirm"
        kind: "question"
        property string words
        property string does
        property var action: null
        function ask(heading, text, button, call) { title = heading; words = text; does = button; action = call; open() }
        preferredWidth: 480
        Label { width: confirm.availableWidth; wrapMode: Text.Wrap; text: confirm.words }
        footer: Buttons { does: confirm.does; name: "gitConfirmYes" }
        onAccepted: { const call = action; action = null; if (call) call() }
    }

    AdaptiveDialog {
        id: loginDialog
        objectName: "gitLogin"
        property string host
        property bool refused
        property bool tokenOnly
        title: qsTr("Login for %1").arg(host)
        preferredWidth: 460
        ColumnLayout {
            width: loginDialog.availableWidth
            spacing: 10
            Problem {
                objectName: "gitLoginRefused"
                text: !loginDialog.refused ? "" : loginDialog.tokenOnly ? qsTr("The server refused it. It takes a token here, not your password.")
                                                                       : qsTr("The server refused it. With two-factor login it takes a token, not your password.")
            }
            Field { id: loginUser; objectName: "gitUser"; placeholderText: qsTr("User name"); KeyNavigation.tab: loginPassword }
            Field {
                id: loginPassword
                objectName: "gitPassword"
                placeholderText: loginDialog.tokenOnly ? qsTr("Token") : qsTr("Password or token")
                echoMode: TextInput.Password
                Keys.onReturnPressed: if (text !== "") loginDialog.accept()
            }
            Button {
                visible: dialogs.git.tokenPage(loginDialog.host) !== ""
                flat: true
                icon.source: app.iconUrl("xqt-external-link")
                icon.width: 18; icon.height: 18
                text: qsTr("Make a token on %1").arg(loginDialog.host)
                onClicked: dialogs.git.openTokenPage(loginDialog.host)
            }
            CheckBox {
                id: loginKeep
                objectName: "gitKeepLogin"
                Layout.fillWidth: true
                leftPadding: 0
                checked: true
                text: qsTr("Keep it in the system's keychain")
            }
            Hint {
                objectName: "gitLoginHint"
                text: loginKeep.visible && loginKeep.checked ? qsTr("The app asks the keychain for it when this server wants a login. “Forget the login” in the menu takes it out.")
                                                             : qsTr("It is kept until the app is closed, and not written anywhere.")
            }
        }
        footer: Buttons { does: qsTr("Log in"); ready: loginPassword.text !== ""; name: "gitLoginYes" }
        onAccepted: { dialogs.git.giveLogin(loginUser.text, loginPassword.text, loginKeep.visible && loginKeep.checked); loginPassword.text = "" }
        onRejected: { dialogs.git.giveUp(); loginPassword.text = "" }
    }

    AdaptiveDialog {
        id: personDialog
        objectName: "gitPerson"
        title: qsTr("Who makes the commits?")
        preferredWidth: 460
        ColumnLayout {
            width: personDialog.availableWidth
            spacing: 10
            Field { id: personName; objectName: "gitPersonName"; placeholderText: qsTr("Name"); inputMethodHints: Qt.ImhNone }
            Field { id: personEmail; objectName: "gitPersonEmail"; placeholderText: qsTr("E-mail"); inputMethodHints: Qt.ImhEmailCharactersOnly }
            Hint { text: qsTr("Both are in every commit, and everybody who can read the repository sees them.") }
        }
        footer: Buttons { does: qsTr("OK"); ready: personName.text.trim() !== "" && personEmail.text.trim() !== ""; name: "gitPersonYes" }
        onAccepted: dialogs.git.givePerson(personName.text, personEmail.text)
        onRejected: dialogs.git.giveUp()
    }

    AdaptiveDialog {
        id: cloneDialog
        objectName: "gitCloneDialog"
        title: qsTr("Get a repository")
        preferredWidth: 520
        onAboutToShow: { cloneAddress.text = ""; cloneName.text = ""; cloneAddress.forceActiveFocus() }
        ColumnLayout {
            width: cloneDialog.availableWidth
            spacing: 10
            Field { id: cloneAddress; objectName: "gitCloneAddress"; placeholderText: "https://example.org/name/notes.git"; inputMethodHints: Qt.ImhUrlCharactersOnly }
            Problem { text: cloneAddress.text.length < 8 ? "" : dialogs.git.problemOf(cloneAddress.text) }
            Field { id: cloneName; objectName: "gitCloneName"; placeholderText: dialogs.git.nameOf(cloneAddress.text) || qsTr("Name of the library") }
            Hint { text: app.libraryWindows ? qsTr("It becomes a library in Documents/Xournal_Libraries, in a new window.")
                                            : qsTr("It becomes a library in Documents/Xournal_Libraries.") }
        }
        footer: Buttons { does: qsTr("Get it"); ready: dialogs.git.problemOf(cloneAddress.text) === ""; name: "gitCloneYes" }
        onAccepted: dialogs.git.clone(cloneAddress.text, cloneName.text)
    }

    AdaptiveDialog {
        id: serverDialog
        objectName: "gitServerDialog"
        title: qsTr("Server")
        preferredWidth: 520
        ColumnLayout {
            width: serverDialog.availableWidth
            spacing: 10
            Field { id: serverAddress; objectName: "gitServerAddress"; placeholderText: "https://example.org/name/notes.git"; inputMethodHints: Qt.ImhUrlCharactersOnly }
            Problem { text: serverAddress.text.length < 8 ? "" : dialogs.git.problemOf(serverAddress.text) }
            Hint { text: qsTr("Make an empty repository on the server first (on GitHub, GitLab or Codeberg: New repository), and put its address here. Sync then sends everything there.") }
        }
        footer: Buttons { does: qsTr("OK"); ready: dialogs.git.problemOf(serverAddress.text) === ""; name: "gitServerYes" }
        onAccepted: dialogs.git.setServer(serverAddress.text)
    }

    AdaptiveDialog {
        id: beginDialog
        objectName: "gitBeginDialog"
        title: qsTr("Begin a repository")
        preferredWidth: 500
        onAboutToShow: beginLfs.checked = false
        ColumnLayout {
            width: beginDialog.availableWidth
            spacing: 10
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("The library's folder gets a hidden folder .git for the versions. Your files stay as they are.") }
            Switch { id: beginLfs; objectName: "gitBeginLfs"; text: qsTr("Git LFS for PDFs and pictures") }
            Hint { text: qsTr("Big files are then kept beside the history. The server has to offer Git LFS (GitHub, GitLab and Codeberg do), and other devices need it, too.") }
        }
        footer: Buttons { does: qsTr("Begin"); name: "gitBeginYes" }
        onAccepted: dialogs.git.begin(beginLfs.checked)
    }

    AdaptiveDialog {
        id: branchDialog
        objectName: "gitBranchDialog"
        title: qsTr("New branch")
        preferredWidth: 420
        onAboutToShow: { branchName.text = ""; branchName.forceActiveFocus() }
        ColumnLayout {
            width: branchDialog.availableWidth
            spacing: 10
            Field { id: branchName; objectName: "gitBranchName"; placeholderText: qsTr("Name"); Keys.onReturnPressed: if (text.trim() !== "") branchDialog.accept() }
            Hint { text: qsTr("It begins at the last commit; what is not committed comes along.") }
        }
        footer: Buttons { does: qsTr("Begin"); ready: branchName.text.trim() !== ""; name: "gitBranchYes" }
        onAccepted: dialogs.git.createBranch(branchName.text)
    }
}
