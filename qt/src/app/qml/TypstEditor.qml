// The source of one Typst file (qt/docs/features/typst.md, "Writing"): the source editor with what Typst has of its own,
// pictures as figures and typst-ide's suggestions.
import QtQuick
import QtQuick.Dialogs

SourceEditor {
    id: editor
    objectName: "typstEditor"
    namePrefix: "typst"
    current: document === app.typst.current
    visible: current
    onFocusedChanged: app.typst.sourceFocused = focused

    ownCommand: function(command) {
        if (command === "figure") { figurePicker.open(); return true }
        // (what may come after the @: the labels and the keys of the bibliography)
        if (command === "reference") Qt.callLater(function() { editor.document.suggest(area.cursorPosition, true) })
        return false
    }
    // A copied picture: a figure, kept in the document's folder
    pasteOwn: function() { return app.typst.pasteFigures(area.textDocument, anchorPosition(), area.cursorPosition) }

    /// Suggestions are asked for after typing # or @ and the name after them, or ( and . in code, and as long as
    /// they are shown (qt/docs/features/typst.md, "Writing help")
    suggestsAfter: function(before, open) {
        if (/[#@][A-Za-z0-9_.:-]*$/.test(before)) return true
        if (/[A-Za-z0-9_)\]]\.$/.test(before) && /#[^\s]*$/.test(before)) return true
        // in a call: its parameters after ( and ,
        if (/#[^\n]*\([^()\n]*$/.test(before) && /[(,]\s*$/.test(before)) return true
        return open && /[A-Za-z0-9_.:-]$/.test(before)
    }
    Connections {
        target: editor.document
        function onDefinitionNotFound() { snackbar.show(qsTr("Defined in Typst itself, or nowhere in this document"), false) }
    }
    FileDialog {
        id: figurePicker
        objectName: "typstFigureDialog"
        title: qsTr("Picture as a figure")
        nameFilters: [qsTr("Pictures (*.png *.jpg *.jpeg *.gif *.svg *.webp *.pdf)"), qsTr("All files (*)")]
        onAccepted: editor.select(app.typst.insertFigure(area.textDocument, editor.anchorPosition(), area.cursorPosition,
                                                         selectedFile))
    }
}
