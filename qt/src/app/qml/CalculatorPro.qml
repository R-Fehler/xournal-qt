// xournal-qt: the calculator's Pro line (qt/docs/features/calculator.md): expressions in the engine's own language, the results
// above it, what a word may become while it is typed, and the list of all functions.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import XournalQt.Canvas 1.0
import "Popups.js" as Popups

Item {
    id: line
    objectName: "calculatorProLine"
    /// calc/CalcPro.h
    property var pro
    property real grown: 1
    /// The list of the functions is shown instead of the results
    property bool listed: false
    /// What the list has: "functions", "constants", "units", "defined" (the user's own values and functions)
    property string kind: "functions"
    /// Rare units and constants are offered too (remembered)
    readonly property bool rare: win.layoutChoice("calculatorRare") === "yes"
    Binding { target: line.pro; property: "rare"; value: line.rare; when: line.pro !== undefined && line.pro !== null }
    /// Which of the lines typed before is shown (Up, Down); -1: the one being typed
    property int again: -1
    /// …and what was being typed
    property string draft: ""
    /// Escape, with nothing left to close
    signal closeAsked()
    function takeFocus() { field.forceActiveFocus() }
    function enter() {
        if (field.text.trim() === "") return
        // (each line by itself, one after the other: they can use the letters of those before)
        field.text.split("\n").forEach(one => pro.enter(one))
        field.text = ""
        again = -1
    }
    function take(name) {
        const done = pro.completed(field.text, field.cursorPosition, name)
        field.text = done.text
        field.cursorPosition = done.cursor
        field.forceActiveFocus()
    }
    /// From the list: "mean(" with its other bracket, "ft" apart from a word before it
    function insert(name) {
        const at = field.cursorPosition
        const apart = !name.endsWith("(") && at > 0 && /[\w)\]]/.test(field.text[at - 1]) ? " " : ""
        field.insert(at, apart + name + (name.endsWith("(") ? ")" : ""))
        field.cursorPosition = at + apart.length + name.length
        listed = false
        field.forceActiveFocus()
    }
    function before(step) {
        const n = pro.entries.length
        if (n === 0 || (again < 0 && step > 0)) return
        if (again < 0) draft = field.text
        again = again < 0 ? (step < 0 ? n - 1 : -1) : again + step >= n ? -1 : Math.max(0, again + step)
        field.text = again < 0 ? draft : pro.entries[again].input
        field.cursorPosition = field.text.length
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 6

        CalculatorState {
            objectName: "calculatorProState"
            name: "calculatorPro"
            pro: line.pro
            visible: !line.listed && offered
            Layout.fillWidth: true
            onDefinedAsked: { line.kind = "defined"; line.listed = true }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: 10
            color: "#e6eeea"
            border.width: 1
            border.color: "#c9d4ce"
            clip: true

            Label {
                objectName: "calculatorProHint"
                visible: !line.listed && results.count === 0
                anchors { fill: parent; margins: 14 }
                wrapMode: Text.Wrap
                color: "#5f6b65"
                font.pixelSize: 13
                textFormat: Text.PlainText
                text: qsTr("Type an expression and press Enter. For example:") + "\n\n"
                      + "diff(x^3 + 2x)\nintegrate(x^2; 0; 1)\nx^2 - 5x + 6 = 0\n[[1; 2]; [3; 4]] * [5; 6]\nF := 12 kN\nF / (20 mm^2) to MPa\nf(x) := x^2 + 1\n255 to hex\n\n"
                      + qsTr("This is the language of Qalculate, which calculates here: its functions, constants and units are behind the magnifier.") + "\n"
                      + qsTr("Shift+Enter starts another line, calculated after the one before.") + "\n"
                      + qsTr("Angles are in radians: write sin(30 deg) for degrees.")
            }
            ListView {
                id: results
                objectName: "calculatorProResults"
                visible: !line.listed
                anchors { fill: parent; margins: 6 }
                clip: true
                spacing: 2
                model: line.pro ? line.pro.entries : []
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: CalculatorScrollBar {}
                onCountChanged: Qt.callLater(positionViewAtEnd)
                delegate: ItemDelegate {
                    id: entry
                    required property int index
                    required property var modelData
                    objectName: "calculatorProEntry" + index
                    width: results.width - 8
                    topInset: 0; bottomInset: 0; padding: 6
                    height: rows.implicitHeight + 12
                    focusPolicy: Qt.NoFocus
                    ToolTip.text: modelData.input
                    ToolTip.visible: hovered && ToolTip.text !== ""
                    ToolTip.delay: 900
                    // A tap: the line again, to change it; held or right-clicked: copy
                    onClicked: { field.text = modelData.input; field.cursorPosition = field.text.length; field.forceActiveFocus() }
                    onPressAndHold: Popups.openAt(menu)
                    TapHandler { acceptedButtons: Qt.RightButton; onTapped: Popups.openAt(menu) }
                    background: Rectangle { radius: 8; color: entry.pressed ? "#d5dfda" : "transparent" }
                    contentItem: Item {
                        Column {
                            id: rows
                            width: parent.width
                            spacing: 3
                            Label {
                                visible: entry.modelData.problem !== ""
                                width: parent.width
                                text: entry.modelData.input
                                textFormat: Text.PlainText
                                wrapMode: Text.WrapAnywhere
                                font.family: "monospace"; font.pixelSize: 13
                                color: "#5f6b65"
                            }
                            FormulaView {
                                visible: entry.modelData.problem === ""
                                tex: entry.modelData.understood
                                maxWidth: rows.width
                                pixelSize: Math.round(15 * line.grown)
                                color: "#5f6b65"
                            }
                            FormulaView {
                                objectName: "calculatorProResult" + entry.index
                                visible: entry.modelData.problem === "" && entry.modelData.result !== ""
                                anchors.right: parent.right
                                tex: entry.modelData.result
                                maxWidth: rows.width
                                pixelSize: Math.round(19 * line.grown)
                                color: "#202124"
                            }
                            Label {
                                objectName: "calculatorProProblem" + entry.index
                                visible: text !== ""
                                width: parent.width
                                text: entry.modelData.problem
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                font.pixelSize: 13
                                color: "#b3261e"
                            }
                        }
                    }
                    AdaptiveMenu {
                        id: menu
                        objectName: "calculatorProMenu"
                        title: qsTr("Copy as")
                        titleShown: true
                        readonly property bool good: entry.modelData.problem === ""
                        AdaptiveMenuItem { objectName: "calculatorProCopyLatex"; offered: menu.good; text: qsTr("LaTeX (Markdown)"); onTriggered: line.pro.copy(entry.index, "latex") }
                        AdaptiveMenuItem { offered: menu.good; text: qsTr("Typst"); onTriggered: line.pro.copy(entry.index, "typst") }
                        AdaptiveMenuItem { text: qsTr("Plain text"); onTriggered: line.pro.copy(entry.index, "text") }
                        AdaptiveMenuItem { offered: menu.good; text: qsTr("Result only"); onTriggered: line.pro.copy(entry.index, "result") }
                        AdaptiveMenuItem { objectName: "calculatorProIntoCell"; offered: menu.good && app.cells.writing; text: qsTr("Insert into cell"); onTriggered: cellAlongDialog.insertPast([entry.index], true) }
                        AdaptiveMenuItem { text: qsTr("Remove"); onTriggered: line.pro.forget(entry.index) }
                    }
                }
            }

            // All functions, constants, units
            ColumnLayout {
                visible: line.listed
                anchors { fill: parent; margins: 6 }
                spacing: 4
                Flow {
                    Layout.fillWidth: true
                    spacing: 4
                    Repeater {
                        model: [{ kind: "functions", text: qsTr("Functions") }, { kind: "constants", text: qsTr("Constants") }, { kind: "units", text: qsTr("Units") }, { kind: "defined", text: qsTr("Defined") }]
                        AbstractButton {
                            id: tab
                            required property var modelData
                            readonly property bool on: line.kind === modelData.kind
                            objectName: "calculatorProKind_" + modelData.kind
                            implicitHeight: 36
                            leftPadding: 12; rightPadding: 12
                            focusPolicy: Qt.NoFocus
                            onClicked: { line.kind = modelData.kind; names.positionViewAtBeginning() }
                            background: Rectangle { radius: 18; color: tab.on ? "#cfe0fb" : tab.pressed ? "#d5dfda" : "transparent" }
                            contentItem: Label { text: tab.modelData.text; font.pixelSize: 13; font.weight: tab.on ? Font.DemiBold : Font.Normal; color: "#202124"; verticalAlignment: Text.AlignVCenter }
                        }
                    }
                    Switch {
                        objectName: "calculatorProRare"
                        visible: line.kind === "constants" || line.kind === "units"
                        implicitHeight: 36
                        focusPolicy: Qt.NoFocus
                        text: qsTr("Also rare ones")
                        font.pixelSize: 13
                        checked: line.rare
                        onToggled: win.chooseLayout("calculatorRare", checked ? "yes" : "")
                    }
                }
                TextField {
                    id: search
                    visible: line.kind !== "defined"
                    objectName: "calculatorProSearch"
                    Layout.fillWidth: true
                    placeholderText: line.kind === "units" ? qsTr("Search the units: pressure, inch…") : line.kind === "constants" ? qsTr("Search the constants: light, mass…") : qsTr("Search the functions: mean, matrix, integral…")
                    font.pixelSize: 14
                    Keys.onEscapePressed: { line.listed = false; field.forceActiveFocus() }
                }
                CalculatorDefined {
                    name: "calculatorPro"
                    pro: line.pro
                    grown: line.grown
                    visible: line.kind === "defined"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    onChosen: function(insert) { line.insert(insert) }
                }
                ListView {
                    id: names
                    objectName: "calculatorProNames"
                    visible: line.kind !== "defined"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.vertical: ScrollBar {}
                    model: line.listed && line.kind !== "defined" && line.pro ? (line.pro.ready, line.pro.rare, line.pro.names(line.kind, search.text)) : []
                    delegate: ItemDelegate {
                        id: one
                        required property var modelData
                        objectName: "calculatorProName_" + modelData.name
                        width: names.width - 8
                        padding: 6; topInset: 0; bottomInset: 0
                        focusPolicy: Qt.NoFocus
                        onClicked: line.insert(modelData.insert)
                        contentItem: Column {
                            spacing: 1
                            Label { width: parent.width; elide: Text.ElideRight; text: one.modelData.title; font.pixelSize: 14; textFormat: Text.PlainText }
                            Label { width: parent.width; elide: Text.ElideRight; text: one.modelData.detail; font.family: "monospace"; font.pixelSize: 12; color: "#3c4742"; textFormat: Text.PlainText }
                            Label { visible: text !== ""; width: parent.width; elide: Text.ElideRight; maximumLineCount: 2; wrapMode: Text.Wrap; text: one.modelData.about; font.pixelSize: 12; color: "#5f6b65"; textFormat: Text.PlainText }
                        }
                    }
                }
            }
        }

        // What the word may become, or the values the function takes
        Item {
            Layout.fillWidth: true
            implicitHeight: 34
            Label {
                objectName: "calculatorProSignature"
                anchors.fill: parent
                verticalAlignment: Text.AlignVCenter
                visible: words.count === 0
                elide: Text.ElideRight
                textFormat: Text.PlainText
                text: line.pro && line.pro.busy ? qsTr("Calculating…") : line.pro ? line.pro.signatureAt(field.text, field.cursorPosition) : ""
                font.pixelSize: 12
                color: "#5f6368"
            }
            ListView {
                id: words
                objectName: "calculatorProWords"
                anchors.fill: parent
                orientation: ListView.Horizontal
                spacing: 6
                clip: true
                model: line.pro && field.text !== "" ? (line.pro.ready, line.pro.rare, line.pro.suggestions(field.text, field.cursorPosition)) : []
                delegate: AbstractButton {
                    id: word
                    required property int index
                    required property var modelData
                    objectName: "calculatorProWord_" + modelData.name
                    height: 34
                    width: Math.min(220, both.implicitWidth + 20)
                    focusPolicy: Qt.NoFocus
                    onClicked: line.take(modelData.insert)
                    background: Rectangle { radius: 8; color: word.pressed ? "#d3d8de" : word.index === 0 ? "#dfe9fb" : "#ffffff"; border.color: "#d5d8dc" }
                    contentItem: Item {
                        Column {
                            id: both
                            anchors { left: parent.left; right: parent.right; margins: 0; verticalCenter: parent.verticalCenter }
                            Label { text: word.modelData.name; font.pixelSize: 13; font.weight: Font.DemiBold; elide: Text.ElideRight; width: parent.width }
                            Label { text: word.modelData.about; font.pixelSize: 10; color: "#5f6368"; elide: Text.ElideRight; width: parent.width; textFormat: Text.PlainText }
                        }
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            IconButton {
                objectName: "calculatorProList"
                implicitWidth: 40; implicitHeight: 44
                iconName: line.listed ? "xqt-close" : "xqt-search"
                tip: line.listed ? qsTr("Back to the results") : qsTr("All functions, constants and units")
                onClicked: { line.listed = !line.listed; line.listed && line.kind !== "defined" ? search.forceActiveFocus() : field.forceActiveFocus() }
            }
            // Wraps and grows with what is typed, up to six lines
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: Math.max(44, Math.min(field.implicitHeight, 6 * lineHeight.height + 16) + 4)
                radius: 8
                color: "#ffffff"
                border.width: field.activeFocus ? 2 : 1
                border.color: field.activeFocus ? "#1a73e8" : "#b9c0c7"
                FontMetrics { id: lineHeight; font: field.font }
                Flickable {
                    id: typing
                    anchors { fill: parent; margins: 2 }
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.vertical: ScrollBar {}
                    TextArea.flickable: TextArea {
                        id: field
                        objectName: "calculatorProField"
                        wrapMode: TextEdit.Wrap
                        textFormat: TextEdit.PlainText
                        font.family: "monospace"
                        font.pixelSize: Math.round(12 * line.grown)
                        topPadding: Math.max(8, (40 - lineHeight.height) / 2); bottomPadding: topPadding
                        leftPadding: 10; rightPadding: 10
                        background: null
                        inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                        selectByMouse: true
                        // (changed: a new line, no longer the one of before)
                        onTextChanged: if (line.again >= 0 && (!line.pro.entries[line.again] || text !== line.pro.entries[line.again].input)) line.again = -1
                        Label { x: field.leftPadding; y: field.topPadding; visible: field.text === "" && field.preeditText === ""; text: qsTr("Expression"); font: field.font; color: "#8a9099" }
                        Keys.onPressed: function(event) {
                            if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && !(event.modifiers & Qt.ShiftModifier)) {
                                line.enter()
                            } else if (event.key === Qt.Key_Tab) {
                                if (words.count > 0) line.take(words.model[0].insert)
                            } else if (event.key === Qt.Key_Up && field.cursorRectangle.y < field.topPadding + 2) {
                                line.before(-1)
                            } else if (event.key === Qt.Key_Down && field.cursorRectangle.y + field.cursorRectangle.height > field.topPadding + field.contentHeight - 2) {
                                line.before(1)
                            } else if (event.key === Qt.Key_Escape) {
                                if (line.listed) line.listed = false
                                else if (field.text !== "") field.text = ""
                                else line.closeAsked()
                            } else {
                                return
                            }
                            event.accepted = true
                        }
                    }
                }
            }
            Button {
                objectName: "calculatorProEnter"
                text: "="
                highlighted: true
                focusPolicy: Qt.NoFocus
                implicitWidth: 52; implicitHeight: 48
                onClicked: { line.enter(); field.forceActiveFocus() }
            }
        }
    }
}
