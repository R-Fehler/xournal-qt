// xournal-qt: what is asked before a file from outside the libraries is opened (qt/docs/features/library.md, "Files
// opened from elsewhere"; AppOpenedCopies.cpp): once, whether such files are copied into the library; and, for a file
// to copy whose name is in the library already, whether that one is opened or the file copied once more. The question
// is app.openQuestion, kept there until it is answered; it waits for the questions of the first start.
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
        if (startup.asking || copyDialog.visible || existsDialog.visible) return  // (shown when that one is closed)
        if (q.kind === "copy") {
            copyDialog.name = q.name
            copyDialog.open()
        } else if (q.kind === "exists") {
            existsDialog.name = q.name
            existsDialog.same = q.same
            existsDialog.place = q.folder === "" ? q.library : q.library + "/" + q.folder
            existsDialog.open()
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
        title: qsTr("Copy into the library?")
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

    AdaptiveDialog {
        id: existsDialog
        objectName: "openedExistsDialog"
        kind: "question"
        property string name: ""
        property string place: ""
        property bool same: false
        preferredWidth: 600  // (its three buttons in a row)
        title: same ? qsTr("Already in the library") : qsTr("An edited version exists")
        Label {
            objectName: "openedExistsText"
            width: existsDialog.availableWidth
            wrapMode: Text.Wrap
            text: (existsDialog.same
                   ? qsTr("“%1” is in “%2”, with the same name and size.")
                   : qsTr("A file named “%1” is in “%2”, with another size: one of the two was edited."))
                      .arg(existsDialog.name).arg(existsDialog.place) + "\n\n"
                  + qsTr("Open the existing one, or import another copy into the folder “Imported”?")
        }
        footer: DialogButtonBox {
            Button {
                objectName: "openedExistsOpen"
                text: qsTr("Open the existing one")
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
            }
            Button {
                objectName: "openedExistsAnother"
                text: qsTr("Import another copy")
                DialogButtonBox.buttonRole: DialogButtonBox.ApplyRole
                onClicked: { existsDialog.close(); app.answerOpenQuestion("another") }
            }
            Button { text: qsTr("Cancel"); DialogButtonBox.buttonRole: DialogButtonBox.RejectRole }
        }
        onAccepted: app.answerOpenQuestion("existing")
        onRejected: app.answerOpenQuestion("cancel")
        onClosed: openedFiles.showLater()
    }
}
