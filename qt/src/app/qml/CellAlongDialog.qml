// "Insert into cell" (qt/docs/features/calc-cells.md): the calculations chosen in the calculator use values the document does not
// have: which of them are written along with them.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

AdaptiveDialog {
    id: dlg
    objectName: "cellAlongDialog"
    kind: "question"
    preferredWidth: 420
    title: qsTr("Insert these values too?")
    property var lines: []
    property var along: []
    property var left: []
    signal inserted()

    /// Calculations of the history (`ofPro`: of Pro's) into the cell at the cursor
    function insertPast(entries, ofPro) {
        const what = app.cells.linesOf(entries, ofPro)
        if (!what.lines || what.lines.length === 0) return
        lines = what.lines
        along = what.along
        left = []
        if (along.length > 0) open()
        else put([])
    }
    function put(before) {
        app.cells.insertLines(before.concat(lines))
        inserted()
    }
    onAccepted: put(along.filter((_, i) => left.indexOf(i) < 0))

    ColumnLayout {
        width: dlg.availableWidth
        spacing: 2
        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: "#50555b"
            text: qsTr("The document does not have them at this place. They come from the calculator:")
        }
        Repeater {
            model: dlg.along
            CheckBox {
                required property string modelData
                required property int index
                objectName: "cellAlong" + index
                Layout.fillWidth: true
                text: modelData
                font.family: "monospace"
                font.pixelSize: 14
                checked: true
                onToggled: dlg.left = checked ? dlg.left.filter(i => i !== index) : dlg.left.concat([index])
            }
        }
    }
    footer: DialogButtonBox {
        Button { flat: true; text: qsTr("Cancel"); DialogButtonBox.buttonRole: DialogButtonBox.RejectRole }
        Button { objectName: "cellAlongInsert"; flat: true; text: qsTr("Insert"); DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole }
    }
}
