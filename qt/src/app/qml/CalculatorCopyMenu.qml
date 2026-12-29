// xournal-qt: what the calculator copies (qt/docs/features/calculator.md): the formula being entered with its result, or the
// calculations chosen in the history, as one block below each other.
import QtQuick
import QtQuick.Controls

AdaptiveMenu {
    id: menu
    objectName: "calculatorCopyMenu"
    title: qsTr("Copy as")
    titleShown: true
    /// The calculator
    property var calc
    /// Places in its history ([]: the formula being entered)
    property var entries: []
    AdaptiveMenuItem {
        objectName: "calculatorCopyLatex"
        text: qsTr("LaTeX (Markdown)")
        onTriggered: menu.calc.copy("latex", menu.entries)
    }
    AdaptiveMenuItem {
        objectName: "calculatorCopyTypst"
        text: qsTr("Typst")
        onTriggered: menu.calc.copy("typst", menu.entries)
    }
    AdaptiveMenuItem {
        objectName: "calculatorCopyQalculate"
        text: qsTr("Qalculate expression")
        onTriggered: menu.calc.copy("qalculate", menu.entries)
    }
    AdaptiveMenuItem {
        objectName: "calculatorCopyResult"
        offered: menu.entries.length > 0 || menu.calc.result !== ""
        text: menu.entries.length > 1 ? qsTr("Results only") : qsTr("Result only")
        onTriggered: menu.calc.copy("result", menu.entries)
    }
}
