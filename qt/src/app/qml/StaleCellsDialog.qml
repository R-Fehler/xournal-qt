// Before a document is saved, exported, printed or shared while outputs of its js cells are older than their code
// (qt/docs/features/calc-cells.md): run them all first, go on as it is, or not at all. Nothing is written and nothing runs before
// the answer. Autosaves do not come here.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

AdaptiveDialog {
    id: dlg
    objectName: "staleCellsDialog"
    kind: "question"
    preferredWidth: 540
    /// What is waiting: "save", "export", "print" or "share", and how it goes on
    property string doing: "save"
    property var action: null
    property string words: ""
    property bool running: false
    /// Why running them all did not work: nothing was written
    property string problem: ""

    function ask(what, then) {
        const old = app.cells.staleToAsk()
        if (old.words === undefined) {
            then()
            return
        }
        doing = what
        action = then
        words = old.words
        running = false
        problem = ""
        open()
    }
    function goOn() {
        const then = action
        action = null
        close()
        if (then) then()
    }
    function runAll() {
        if (running) return
        problem = ""
        running = true
        app.cells.runAll(true)
    }
    function asItIs() {
        app.cells.acceptStale()
        goOn()
    }
    function goToCell() {
        action = null
        close()
        app.cells.goToFailure()
    }
    /// The first button
    function first() { problem !== "" ? goToCell() : runAll() }
    Connections {
        target: app.cells
        enabled: dlg.running
        function onAllRan(ok, why) {
            dlg.running = false
            if (!dlg.opened) return  // (given up meanwhile)
            if (ok) dlg.goOn()
            else dlg.problem = why
        }
    }
    title: problem !== "" ? (doing === "save" ? qsTr("Not saved") : qsTr("A cell did not run")) : qsTr("Results older than the code")
    onRejected: {
        action = null
        if (running) app.cells.giveUpAll()
    }
    onClosed: running = false
    Shortcut {
        sequences: ["Return", "Enter"]
        enabled: dlg.opened && !dlg.running
        onActivated: dlg.first()
    }
    ColumnLayout {
        width: dlg.availableWidth
        spacing: 8
        Label {
            objectName: "staleCellsWords"
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: dlg.problem !== "" ? dlg.problem : dlg.words + "."
            color: dlg.problem !== "" ? "#b3261e" : "#303030"
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: "#6b6f75"
            font.pixelSize: 13
            text: dlg.running ? qsTr("Running…")
                  : dlg.problem !== "" ? qsTr("No result was changed.")
                                       : qsTr("Running all executes the js cells of this document from the top and writes the old results anew.")
        }
    }
    footer: DialogButtonBox {
        // (one button for both: the box keeps the room of a hidden one)
        Button {
            objectName: "staleRunAll"
            enabled: !dlg.running
            highlighted: true
            text: dlg.problem !== "" ? qsTr("Go to the cell")
                  : dlg.doing === "save" ? qsTr("Run all and save") : dlg.doing === "print" ? qsTr("Run all and print")
                  : dlg.doing === "share" ? qsTr("Run all and share") : qsTr("Run all and export")
            DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
            onClicked: dlg.first()
        }
        Button {
            objectName: "staleAsItIs"
            enabled: !dlg.running
            text: dlg.doing === "save" ? qsTr("Save as it is") : dlg.doing === "print" ? qsTr("Print as it is")
                  : dlg.doing === "share" ? qsTr("Share as it is") : qsTr("Export as it is")
            DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
            onClicked: dlg.asItIs()
        }
        Button {
            objectName: "staleCancel"
            text: qsTr("Cancel")
            DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
        }
    }
}
