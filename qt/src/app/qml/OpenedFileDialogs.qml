// xournal-qt: what is asked before a file from outside the libraries is opened (qt/docs/features/library.md, "Files
// opened from elsewhere"; AppOpenedCopies.cpp): once, whether such files are copied into the library. The question is
// app.openQuestion, kept there until it is answered; it waits for the questions of the first start.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: openedFiles
    visible: false
    /// The window's StartupFlow
    required property var startup

    function show() {
        const q = app.openQuestion
        if (startup.asking || copyDialog.visible) return  // (shown when that one is closed)
        if (q.kind === "copy") {
            copyDialog.name = q.name
            copyDialog.open()
        }
    }
    // (later: a dialog says that it closed before it says how it was answered)
    function showLater() { Qt.callLater(show) }

    Component.onCompleted: showLater()
    Connections {
        target: app
        function onOpenQuestionChanged() { openedFiles.showLater() }
    }
    Connections {
        target: openedFiles.startup
        function onAskingChanged() { openedFiles.showLater() }
    }

    AdaptiveDialog {
        id: copyDialog
        objectName: "copyOpenedDialog"
        kind: "question"
        property string name: ""
        preferredWidth: 520
        title: qsTr("Copy files you open into the library?")
        Label {
            objectName: "copyOpenedText"
            width: copyDialog.availableWidth
            wrapMode: Text.Wrap
            text: qsTr("“%1” is outside your libraries. It can be opened where it is: changes are saved into it. Or "
                       + "it is copied into the folder “Imported” of the library “Default” and the copy is opened: "
                       + "the file itself is not changed.").arg(copyDialog.name) + "\n\n"
                  + qsTr("Your answer holds for all files you open from elsewhere. To change it: Settings → Documents → "
                         + "“Copy files I open into the library”.")
        }
        footer: DialogButtonBox {
            Button {
                objectName: "copyOpenedHere"
                text: qsTr("Open where it is")
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
            }
            Button {
                objectName: "copyOpenedCopy"
                text: qsTr("Copy into the library")
                DialogButtonBox.buttonRole: DialogButtonBox.ApplyRole
                onClicked: { copyDialog.close(); app.answerOpenQuestion("copy") }
            }
        }
        onAccepted: app.answerOpenQuestion("here")
        onRejected: app.answerOpenQuestion("here")  // (Esc: as before, and not asked again)
        onClosed: openedFiles.showLater()
    }
}
