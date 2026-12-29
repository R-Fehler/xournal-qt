// xournal-qt: the values and functions the user defined in the calculator (qt/docs/features/calculator.md), each with what it
// is: a tap puts it in what is typed, the bin forgets it. In Pro and in the history of the keys.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import XournalQt.Canvas 1.0

ColumnLayout {
    id: mineAll
    /// calc/CalcPro.h
    property var pro
    /// What its parts' names begin with
    property string name
    property real grown: 1
    /// To be typed: "F", "f("
    signal chosen(string insert)
    spacing: 4
    // Twice: there is no way back
    Button {
        id: forgetting
        objectName: mineAll.name + "ForgetAll"
        property bool sure: false
        visible: definedOnes.count > 0
        onVisibleChanged: sure = false
        flat: true
        implicitHeight: 36
        topInset: 0; bottomInset: 0
        Layout.alignment: Qt.AlignRight
        focusPolicy: Qt.NoFocus
        font.pixelSize: 13
        font.capitalization: Font.MixedCase
        Material.foreground: sure ? "#b3261e" : "#202124"
        text: sure ? qsTr("Really forget all?") : qsTr("Forget all")
        onClicked: { if (sure) mineAll.pro.forgetDefined(""); sure = !sure }
        Timer { running: forgetting.sure; interval: 4000; onTriggered: forgetting.sure = false }
    }
    Label {
        visible: definedOnes.count === 0
        Layout.fillWidth: true
        Layout.fillHeight: true
        padding: 8
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
        font.pixelSize: 13
        color: "#5f6b65"
        text: qsTr("Nothing is defined yet. In Pro, F := 12 kN keeps a value and f(x) := x^2 + 1 a function; on the keys, F = 12 or STO keeps a value.")
    }
    ListView {
        id: definedOnes
        objectName: mineAll.name + "DefinedList"
        visible: count > 0
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: CalculatorScrollBar {}
        model: mineAll.visible && mineAll.pro ? mineAll.pro.defined : []
        delegate: ItemDelegate {
            id: mine
            required property var modelData
            objectName: mineAll.name + "Defined_" + modelData.name
            width: definedOnes.width - 8
            height: Math.max(44, meaning.height + 12)
            padding: 6; topInset: 0; bottomInset: 0
            focusPolicy: Qt.NoFocus
            onClicked: mineAll.chosen(modelData.insert)
            contentItem: Item {
                FormulaView {
                    id: meaning
                    anchors.verticalCenter: parent.verticalCenter
                    tex: mine.modelData.tex
                    maxWidth: mine.width - 60
                    pixelSize: Math.round(16 * mineAll.grown)
                    color: "#202124"
                }
                IconButton {
                    objectName: mineAll.name + "Forget_" + mine.modelData.name
                    anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                    implicitWidth: 36; implicitHeight: 36
                    iconName: "xqt-delete"
                    tip: qsTr("Forget %1").arg(mine.modelData.name)
                    onClicked: mineAll.pro.forgetDefined(mine.modelData.name)
                }
            }
        }
    }
}
