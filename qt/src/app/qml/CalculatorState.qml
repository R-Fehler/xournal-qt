// xournal-qt: above the calculator's results (qt/docs/features/calculator.md), in Pro and in the history of the keys: what is
// defined, at a glance (a tap: the list), and the results cleared or brought back.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

RowLayout {
    id: state
    /// calc/CalcPro.h
    property var pro
    /// What its parts' names begin with
    property string name
    readonly property int results: pro ? pro.entries.length : 0
    readonly property bool offered: !!pro && (results > 0 || pro.cleared || pro.defined.length > 0)
    signal definedAsked()
    spacing: 6
    AbstractButton {
        id: definedNames
        objectName: state.name + "Defined"
        visible: !!state.pro && state.pro.defined.length > 0
        Layout.fillWidth: true
        implicitHeight: 32
        leftPadding: 10; rightPadding: 10
        focusPolicy: Qt.NoFocus
        text: state.pro ? qsTr("Defined: %1").arg(state.pro.defined.map(one => one.insert.endsWith("(") ? one.name + "()" : one.name).join(", ")) : ""
        ToolTip.text: qsTr("Your values and functions")
        ToolTip.visible: hovered
        ToolTip.delay: 600
        onClicked: state.definedAsked()
        background: Rectangle { radius: 16; color: definedNames.pressed ? "#c3d7f8" : "#e3ecfc" }
        contentItem: Label { text: definedNames.text; textFormat: Text.PlainText; elide: Text.ElideRight; font.pixelSize: 13; color: "#202124"; verticalAlignment: Text.AlignVCenter }
    }
    Item { visible: !definedNames.visible; Layout.fillWidth: true }
    AbstractButton {
        id: clearing
        objectName: state.name + "Clear"
        visible: !!state.pro && (state.results > 0 || state.pro.cleared)
        implicitHeight: 32
        leftPadding: 10; rightPadding: 10
        focusPolicy: Qt.NoFocus
        text: state.pro && state.pro.cleared ? qsTr("Undo clearing") : qsTr("Clear results")
        onClicked: state.pro.cleared ? state.pro.undoClear() : state.pro.clear()
        background: Rectangle { radius: 16; color: clearing.pressed ? "#d5dfda" : "transparent"; border.width: 1; border.color: "#c9cfd6" }
        contentItem: Label { text: clearing.text; font.pixelSize: 13; color: "#202124"; verticalAlignment: Text.AlignVCenter }
    }
}
