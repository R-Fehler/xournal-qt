// Where something is sent (qt/docs/features/collections.md): the active collection, a new one, one elsewhere, an existing
// PDF, or the clipboard. One per window; SendButton opens it, and the window itself when the active collection is gone.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Dialogs

Item {
    id: sender
    property string what: "text"
    property bool reference: false
    readonly property alias menu: menu
    function openFor(button, what, reference) {
        sender.what = what
        sender.reference = reference
        menu.title = qsTr("Send to")
        menu.openMenu(button.mapToItem(win.contentItem, 0, button.height), win.contentItem)
    }
    /// The key: to the active collection, or the choices ("": nothing is selected)
    function sendOr(what, reference) {
        if (what === "") {
            snackbar.show(qsTr("Select something to send to a collection first"), false)
        } else if (app.collect.active) {
            app.collect.send(what, "active", "", reference)
        } else {
            app.collect.choose(what, reference)
        }
    }
    function send(where, url) { app.collect.send(sender.what, where, url || "", sender.reference) }

    AdaptiveMenu {
        id: menu
        objectName: "sendMenu"
        title: qsTr("Send to")
        titleShown: true
        AdaptiveMenuItem {
            objectName: "sendToActive"
            offered: app.collect.active
            text: app.collect.name
            icon.source: app.iconUrl("xqt-collect")
            icon.color: app.collect.color
            onTriggered: sender.send("active")
        }
        AdaptiveMenuItem {
            objectName: "sendToNew"
            offered: app.library.available
            text: qsTr("New collection")
            detail: qsTr("In the library's folder “Collections”")
            icon.source: app.iconUrl("xqt-file-plus")
            onTriggered: sender.send("new")
        }
        AdaptiveMenuItem {
            objectName: "sendToNewElsewhere"
            text: qsTr("New collection elsewhere…")
            icon.source: app.iconUrl("xqt-file-plus")
            onTriggered: {
                newDialog.currentFolder = app.collect.folder()
                newDialog.open()
            }
        }
        AdaptiveMenuItem {
            objectName: "sendToExisting"
            text: qsTr("Existing PDF…")
            icon.source: app.iconUrl("xqt-file-text")
            onTriggered: {
                existingDialog.currentFolder = app.collect.folder()
                existingDialog.open()
            }
        }
        AdaptiveMenuItem {
            objectName: "sendToClipboard"
            text: qsTr("Copy with source")
            detail: qsTr("To paste where you want it")
            icon.source: app.iconUrl("xopp-edit-copy")
            onTriggered: sender.send("clipboard")
        }
    }
    FileDialog {
        id: newDialog
        objectName: "newCollectionDialog"
        title: qsTr("New collection")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "pdf"
        nameFilters: [qsTr("PDF with notes, editable (*.pdf)")]
        onAccepted: sender.send("file", selectedFile)
    }
    FileDialog {
        id: existingDialog
        objectName: "existingCollectionDialog"
        title: qsTr("Send to an existing PDF")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("PDF files (*.pdf)")]
        onAccepted: sender.send("file", selectedFile)
    }
    // A document never saved: there is no file a link could lead to
    AdaptiveDialog {
        id: noFileDialog
        objectName: "sendWithoutFileDialog"
        kind: "question"
        property string what: ""
        property string where: ""
        property url target: ""
        property bool reference: false
        preferredWidth: 480
        title: qsTr("This document has no file yet")
        Label {
            width: noFileDialog.availableWidth
            wrapMode: Text.Wrap
            text: qsTr("A link back to this place needs a file. Save the document first, or send without a link.")
        }
        function sendOn(withoutLink) {
            app.collect.send(noFileDialog.what, noFileDialog.where, noFileDialog.target, noFileDialog.reference, withoutLink)
        }
        footer: DialogButtonBox {
            Button {
                text: qsTr("Cancel")
                flat: true
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
            }
            Button {
                objectName: "sendWithoutLinkButton"
                text: qsTr("Send without a link")
                flat: true
                DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
                onClicked: { noFileDialog.close(); noFileDialog.sendOn(true) }
            }
            Button {
                objectName: "sendSaveFirstButton"
                // (the document beside is saved in its own tab)
                visible: !noFileDialog.reference
                text: qsTr("Save first…")
                flat: true
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
            }
        }
        onAccepted: win.openSaveDialog(function() { noFileDialog.sendOn(false) })
    }
    Connections {
        target: app.collect
        function onChoicesWanted(why, what, reference) {
            sender.what = what
            sender.reference = reference
            menu.title = why !== "" ? why : qsTr("Send to")
            menu.openMenu(Qt.point(win.width / 2 - 160, win.height / 4), win.contentItem)
        }
        function onSourceWithoutFile(what, where, url, reference) {
            noFileDialog.what = what
            noFileDialog.where = where
            noFileDialog.target = url
            noFileDialog.reference = reference
            noFileDialog.open()
        }
        function onSent(text) {
            snackbar.show(text, false, qsTr("Undo"), function() { app.collect.undoLast() },
                          qsTr("Show"), function() { app.collect.showLast() })
        }
        // A picture was copied (a snip, a page): it can go to the collection too, never by itself
        function onPictureOffered(text) {
            snackbar.show(text, false,
                          app.collect.active ? qsTr("Send to %1").arg(app.collect.name) : qsTr("Send to…"), function() {
                if (app.collect.active) app.collect.send("picture")
                else sender.openFor(snackbar, "picture", false)
            })
        }
        function onTidied(done) {
            snackbar.show(done ? qsTr("Cards tidied up") : qsTr("The cards are tidy already"), false,
                          done ? qsTr("Undo") : "", done ? function() { app.undo() } : null)
        }
    }
}
