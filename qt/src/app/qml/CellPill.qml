// What can be done with the calculating cell the cursor is in (qt/docs/features/calc-cells.md, app.cells): over the lower edge of
// where the text is written, or the upper one when the cursor is low. Says what is wrong in the cursor's line. No Popup: the text
// keeps the keys, and it goes with the cell.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Rectangle {
    id: pill
    objectName: "cellPill"
    /// The item the text is written in, and its field if it is a source (else the pages)
    property Item region: null
    property Item source: null
    readonly property var cell: app.cells.cell
    readonly property bool there: cell.language !== undefined && (cell.language === "js" || app.cells.available)
    readonly property bool script: there && cell.language === "js"
    readonly property bool running: script && cell.running === true
    readonly property bool altered: there && cell.changed
    readonly property string problem: there ? cell.problem : ""
    readonly property string message: altered ? qsTr("The results were changed by hand: they stay as they are")
                                      : problem !== "" ? (cell.line > 0 ? qsTr("Line %1: %2").arg(cell.line).arg(problem) : problem)
                                      : there && cell.note ? cell.note
                                      : script && cell.outdated && !running ? qsTr("The results are older than the code") : ""
    signal calculatorAsked()

    /// The cursor is in the lower half: the pill is above then, and stays there while the cell is the same one
    property bool above: false
    function choosePlace() { above = source !== null ? source.cursorIsLow() : !!cell.low }
    readonly property string which: there ? cell.language + cell.index : ""
    onWhichChanged: if (which !== "") choosePlace()
    onProblemChanged: choosePlace()

    visible: there && region !== null && region.visible && !win.modes.readOnlyOn && !app.homeVisible && !app.presenting
    readonly property point origin: region ? (region.x, region.y, region.width, region.mapToItem(parent, 0, 0)) : Qt.point(0, 0)
    readonly property real room: region ? region.width : 0
    x: Math.round(origin.x + (room - width) / 2)
    // (above the pills of the pages, and the keyboard)
    readonly property real clearY: region ? win.layout.clearOfPills(pill, Math.min(origin.y + region.height, win.layout.canvasControlsBottom) - height - 14, [viewPill, navPill]) : 0
    y: Math.round(above ? origin.y + 10 : clearY)
    width: Math.min(room - 16, row.implicitWidth + 12)
    height: Math.max(48, row.implicitHeight + 4)
    radius: Math.min(24, height / 2)
    color: "#ffffff"
    border.width: 1
    border.color: problem !== "" ? "#e3b1ac" : "#d5d8dc"

    // (a press beside its buttons does not go to the text)
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: function(w) { w.accepted = true } }

    component Action: ToolButton {
        implicitHeight: 44
        focusPolicy: Qt.NoFocus
        icon.width: 20
        icon.height: 20
        font.pixelSize: 14
        leftPadding: 10
        rightPadding: 12
    }

    RowLayout {
        id: row
        anchors.fill: parent
        anchors.leftMargin: 6
        anchors.rightMargin: 6
        spacing: 0
        Label {
            objectName: "cellMessage"
            visible: text !== ""
            text: pill.message
            textFormat: Text.PlainText
            color: pill.problem !== "" && !pill.altered ? "#b3261e" : "#50555b"
            font.pixelSize: 13
            wrapMode: Text.Wrap
            maximumLineCount: 4
            elide: Text.ElideRight
            Layout.leftMargin: 10
            Layout.topMargin: 6
            Layout.bottomMargin: 6
            Layout.fillWidth: true
            Layout.preferredWidth: Math.min(implicitWidth, 420)
        }
        Action {
            objectName: "cellWriteAnew"
            visible: pill.altered
            text: qsTr("Write new ones")
            onClicked: app.cells.writeAnew()
        }
        // (never by itself: what a file brings along is only run when asked for)
        Action {
            objectName: "cellRun"
            visible: pill.script && !pill.altered
            enabled: !pill.running
            text: pill.running ? qsTr("Running…") : qsTr("Run")
            icon.source: app.iconUrl("xqt-play")
            onClicked: app.cells.run()
        }
        Action {
            objectName: "cellRunAll"
            visible: pill.script && pill.cell.several === true && !pill.running
            text: qsTr("Run all")
            Accessible.description: qsTr("Every js cell of the document, from the top")
            onClicked: app.cells.runAll(false)
        }
        // The decimals of the results from this cell on: a line digits(3) in the text
        Action {
            id: digitsLess
            objectName: "cellDigitsLess"
            readonly property int digits: pill.cell.digits === undefined ? 2 : pill.cell.digits
            visible: !pill.script && !pill.altered && pill.message === ""
            enabled: digits > 0
            text: "−"
            implicitWidth: 44
            Accessible.name: qsTr("Fewer decimals")
            ToolTip.text: qsTr("Fewer decimals in the results. They are only shown so: calculated is with all")
            ToolTip.visible: hovered
            ToolTip.delay: 600
            onClicked: app.cells.setDigits(digits - 1)
        }
        Label {
            objectName: "cellDigits"
            visible: digitsLess.visible
            text: digitsLess.digits === 0 ? "0" : "0" + Qt.locale("C").decimalPoint + "0".repeat(digitsLess.digits)
            font.pixelSize: 13
            color: "#50555b"
            Accessible.name: qsTr("%n decimal(s)", "", digitsLess.digits)
        }
        Action {
            objectName: "cellDigitsMore"
            visible: digitsLess.visible
            enabled: digitsLess.digits < 10
            text: "+"
            implicitWidth: 44
            Accessible.name: qsTr("More decimals")
            ToolTip.text: qsTr("More decimals in the results")
            ToolTip.visible: hovered
            ToolTip.delay: 600
            onClicked: app.cells.setDigits(digitsLess.digits + 1)
        }
        Action {
            objectName: "cellCalculator"
            visible: !pill.script
            readonly property bool alone: !pill.altered && pill.problem === ""
            text: qsTr("Open in calculator")
            icon.source: app.iconUrl("xqt-calculator")
            // (beside a message there is no room for its words)
            display: alone ? AbstractButton.TextBesideIcon : AbstractButton.IconOnly
            implicitWidth: alone ? implicitContentWidth + leftPadding + rightPadding : 44
            Accessible.name: text
            ToolTip.text: qsTr("Try things out with the values of this document: it stays as it is")
            ToolTip.visible: hovered
            ToolTip.delay: 600
            onClicked: if (app.cells.openInCalculator()) pill.calculatorAsked()
        }
    }
}
