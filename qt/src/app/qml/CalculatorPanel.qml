// xournal-qt: part of the main window (Main.qml): the calculator (qt/docs/features/calculator.md). Not modal: beside the
// page at the right on a desktop or tablet (moved by its title), a sheet from the bottom on a phone. While it has the
// focus the keyboard's digits and signs are its keys; its edges and lower corners size it, and small it has fewer keys; a click on the page gives the page its keys back.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtQuick.Window
import XournalQt.Canvas 1.0
import "Popups.js" as Popups

Popup {
    id: panel
    objectName: "calculatorPanel"
    readonly property var calc: app.calculator
    readonly property bool sheet: win.layout.phoneLayout
    /// The list shown over the keys: "", "units", "constants", "letters"
    property string list: ""
    /// The history over the whole panel, to look at and to choose from
    property bool pastShown: false
    /// The calculations chosen there (their places in the history)
    property var chosen: []
    /// Where it was moved to (from its place at the right)
    property point moved: Qt.point(0, 0)

    parent: Overlay.overlay
    modal: false
    focus: true
    closePolicy: Popup.NoAutoClose
    padding: 0
    readonly property real roomTop: win.contentItem.y + win.layout.canvasControlsTop
    readonly property real roomBottom: win.contentItem.y + win.layout.canvasControlsBottom
    /// How much of it there is: "full", "simple" (the numbers and signs, where the full one has them) or "mini" (the
    /// display, for the keyboard; not on a phone, which has none); or "pro", the line of the engine's own language
    readonly property string stage: {
        const s = liveStage !== "" ? liveStage : win.layoutChoice("calculator")
        return s === "pro" ? "pro" : s === "simple" || (s === "mini" && sheet) ? "simple" : s === "mini" ? "mini" : "full"
    }
    /// The size of each stage: chosen by hand (remembered, "width,height"), or at first by the screen: keys of the
    /// same size for the finger on every screen, as far as there is room
    readonly property var chosenSize: liveSize || sizeOf(stage)
    property string liveStage: ""  // (while an edge is dragged)
    property var liveSize: null
    function firstSize(stage) {
        const mm = Math.max(1, Screen.pixelDensity)
        const w = Math.min(Math.max(372, 78 * mm), win.width * 0.45)
        return stage === "pro" ? Qt.size(Math.min(Math.max(560, 110 * mm), win.width * 0.55), Math.max(420, 72 * mm))  // (wide: a line of text)
             : stage === "mini" ? Qt.size(Math.max(300, w * 0.85), 190)
             : stage === "simple" ? Qt.size(Math.max(280, w * 0.75), Math.max(400, 78 * mm)) : Qt.size(Math.max(330, w), Math.max(700, 138 * mm))
    }
    function sizeOf(stage) {
        const kept = String(win.layoutChoice("calculatorSize" + stage) || "").split(",").map(Number)
        return kept.length === 2 && kept[0] > 0 && kept[1] > 0 ? Qt.size(kept[0], kept[1]) : firstSize(stage)
    }
    /// This stage was sized by hand: back to its first size
    readonly property bool sized: !sheet && String(win.layoutChoice("calculatorSize" + stage) || "") !== ""
    function firstSizeAgain() { win.chooseLayout("calculatorSize" + stage, "") }
    readonly property int headerButton: width < 400 ? 36 : 40
    readonly property bool pro: stage === "pro" && !pastShown
    function setStage(s) { win.chooseLayout("calculator", s === "full" ? "" : s); list = "" }
    /// An edge dragged by (dx, dy) from `from`: right or left, and down. Small enough, it has fewer keys
    function dragSize(from, dx, dy) {
        const w = Math.max(280, Math.min(win.width - 24, from.width + dx))
        const h = Math.max(150, Math.min(win.height - 24, from.height + dy))
        liveStage = stage === "pro" ? "pro" : h < 250 ? "mini" : h < 480 || w < 300 ? "simple" : "full"
        liveSize = Qt.size(Math.round(w), Math.round(h))
        if (liveStage !== "full") list = ""
    }
    function dragDone() {
        if (liveSize) {
            const s = liveStage
            win.chooseLayout("calculatorSize" + s, liveSize.width + "," + liveSize.height)
            setStage(s)
        }
        liveSize = null
        liveStage = ""
    }
    /// Its letters and formulas grow with it
    readonly property real grown: Math.max(0.9, Math.min(1.6, width / 372, stage === "full" ? height / 640 : 1.6))
    /// Pro's letters have the size of the keys' at their first size: a wider line has room for more, not larger letters
    readonly property real proGrown: Math.max(0.9, Math.min(1.45, firstSize("full").width / 372))
    readonly property real most: Math.max(150, roomBottom - roomTop - 24)
    width: sheet ? win.width : Math.round(Math.min(chosenSize.width, win.width - 24))
    height: Math.round(sheet ? Math.min(pro ? win.insets.sheetBottom - 60 : win.height, win.height * (stage === "simple" && !pastShown ? 0.52 : 0.72), 640 * Math.max(1, win.width / 480))
                             : Math.min(pastShown ? Math.max(380, chosenSize.height) : chosenSize.height, liveSize ? win.height - 24 : most))
    x: sheet ? 0 : Math.round(Math.max(0, Math.min(win.width - width, win.layout.canvasControlsRight - width - 12 + moved.x)))
    y: Math.round(sheet ? (pro ? win.insets.sheetBottom - height - win.insets.sheetBottomPadding : win.height - height - win.insets.bottom) : Math.max(0, Math.min(win.height - 48, roomTop + 12 + moved.y)))
    onOpened: { list = ""; pastShown = false; keysHere.forceActiveFocus() }

    /// In the history: what is defined, instead of the calculations
    property bool definedShown: false
    onPastShownChanged: definedShown = false
    function toggle() { visible ? close() : open() }
    function showPast(at) {
        chosen = at === undefined ? [] : [at]
        list = ""
        pastShown = true
        allPast.positionViewAtEnd()
        if (at !== undefined) allPast.positionViewAtIndex(at, ListView.Contain)
    }
    function choose(at) { chosen = chosen.indexOf(at) >= 0 ? chosen.filter(i => i !== at) : chosen.concat([at]) }

    background: Rectangle {
        color: "#f6f7f9"
        radius: panel.sheet ? 0 : 14
        border.width: 1
        border.color: "#d0d4d9"
    }

    Connections {
        target: panel.calc
        function onListAsked(list) { panel.list = panel.list === list ? "" : list }
        function onCopied() { copiedNote.restart() }
        function onChanged() { blink.shown = true; blink.restart() }
        function onHistoryChanged() { panel.chosen = [] }
    }

    contentItem: Item {
        id: keysHere
        objectName: "calculatorKeys"
        focus: true
        onActiveFocusChanged: if (activeFocus && panel.pro) proLine.takeFocus()  // (the line has the keyboard there)
        // (its keys come before the window's shortcuts)
        Keys.onShortcutOverride: function(event) { event.accepted = event.key === Qt.Key_Escape || panel.calc.takes(event.key, event.text, event.modifiers) }
        Keys.onPressed: function(event) {
            if (event.key === Qt.Key_Escape) {
                if (panel.definedShown) panel.definedShown = false
                else if (panel.pastShown) panel.pastShown = false
                else if (panel.list !== "") panel.list = ""
                else panel.close()
                event.accepted = true
            } else if (panel.pastShown) {
                event.accepted = panel.calc.takes(event.key, event.text, event.modifiers)  // (the formula is not seen)
            } else {
                event.accepted = panel.calc.type(event.key, event.text, event.modifiers)
            }
        }
        Timer {
            id: blink
            property bool shown: true
            interval: 550; repeat: true
            running: panel.visible && keysHere.activeFocus
            onTriggered: shown = !shown
            onRunningChanged: shown = true
        }
        Timer { id: copiedNote; interval: 1500 }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 10
            anchors.topMargin: 4
            anchors.bottomMargin: panel.sheet ? 10 : 16  // (the corners to size it)
            spacing: 6
            RowLayout {
                Layout.fillWidth: true
                spacing: panel.width < 400 ? 0 : 6
                Label {
                    objectName: "calculatorTitle"
                    text: panel.pro ? qsTr("Calculator Pro") : !panel.pastShown ? qsTr("Calculator") : panel.definedShown ? qsTr("Defined") : panel.chosen.length === 0 ? qsTr("History") : qsTr("%n selected", "", panel.chosen.length)
                    font.pixelSize: 15; font.weight: Font.DemiBold
                    elide: Text.ElideRight
                    Layout.fillWidth: true; Layout.maximumWidth: implicitWidth
                }
                // Whose language it is, and where that is explained
                AbstractButton {
                    id: engineName
                    objectName: "calculatorEngine"
                    visible: panel.pro
                    leftPadding: 8; rightPadding: 8
                    implicitHeight: 40
                    focusPolicy: Qt.NoFocus
                    Accessible.name: ToolTip.text
                    ToolTip.text: qsTr("Calculated by Qalculate (libqalculate). Opens its manual in the browser")
                    ToolTip.visible: hovered; ToolTip.delay: 500
                    onClicked: Qt.openUrlExternally("https://qalculate.github.io/manual/index.html")
                    contentItem: Label { text: qsTr("with Qalculate"); font.pixelSize: 12; font.underline: engineName.hovered; color: "#5f6368"; verticalAlignment: Text.AlignVCenter }
                }
                Label {
                    objectName: "calculatorModifier"
                    visible: !panel.pastShown
                    text: panel.pro ? "" : ({ shift: "SHIFT", alpha: "ALPHA", hyp: "HYP", sto: "STO", rcl: "RCL" })[panel.calc.modifier] || ""
                    color: panel.calc.modifier === "shift" ? "#a35f00" : "#6a4fb3"
                    font.pixelSize: 12; font.bold: true
                }
                Label { visible: panel.calc.engineering && !panel.pastShown && !panel.pro; text: "ENG"; font.pixelSize: 12; color: "#5f6368" }
                Item { Layout.fillWidth: true }
                Label { visible: panel.pastShown && copiedNote.running; text: qsTr("Copied"); font.pixelSize: 13; color: "#3c4742" }
                IconButton {
                    objectName: "calculatorForget"
                    visible: panel.pastShown && !panel.definedShown
                    implicitWidth: panel.headerButton; implicitHeight: 40
                    enabled: panel.chosen.length > 0
                    iconName: "xqt-delete"
                    tip: qsTr("Remove from the history")
                    onClicked: panel.calc.forget(panel.chosen)
                }
                // (copy, the history and close keep their places when the history opens)
                IconButton {
                    objectName: "calculatorFirstSize"
                    visible: panel.sized && !panel.pastShown
                    implicitWidth: panel.headerButton; implicitHeight: 40
                    iconName: "xqt-size-reset"
                    tip: qsTr("Back to the original size")
                    onClicked: { panel.firstSizeAgain(); keysHere.forceActiveFocus() }
                }
                IconButton {
                    objectName: "calculatorPro"
                    visible: !panel.pastShown
                    implicitWidth: panel.headerButton; implicitHeight: 40
                    iconName: panel.pro ? "xqt-calculator" : "xqt-code"
                    tip: panel.pro ? qsTr("Back to the keys") : qsTr("Pro: type expressions, with all functions")
                    onClicked: { panel.setStage(panel.pro ? "full" : "pro"); keysHere.forceActiveFocus(); if (panel.pro) proLine.takeFocus() }
                }
                IconButton {
                    objectName: "calculatorStage"
                    visible: !panel.pastShown && !panel.pro
                    implicitWidth: panel.headerButton; implicitHeight: 40
                    // (one button, the stages in turn: full, simple, only the display)
                    iconName: panel.stage === "full" ? "xqt-calculator-simple" : panel.stage === "simple" && !panel.sheet ? "xqt-calculator-mini" : "xqt-calculator"
                    tip: panel.stage === "full" ? qsTr("Fewer keys") : panel.stage === "simple" && !panel.sheet ? qsTr("Only the display (for the keyboard)") : qsTr("All keys")
                    onClicked: { panel.setStage(panel.stage === "full" ? "simple" : panel.stage === "simple" && !panel.sheet ? "mini" : "full"); keysHere.forceActiveFocus() }
                }
                IconButton {
                    objectName: "calculatorPaste"
                    visible: !panel.pastShown && !panel.pro
                    implicitWidth: panel.headerButton; implicitHeight: 40
                    iconName: "xqt-paste"
                    tip: qsTr("Paste a formula (LaTeX, Typst, Qalculate or plain)")
                    onClicked: { panel.list = ""; keysHere.forceActiveFocus(); panel.calc.paste() }
                }
                IconButton {
                    id: copyButton
                    objectName: "calculatorCopy"
                    visible: !panel.pro
                    implicitWidth: panel.headerButton; implicitHeight: 40
                    enabled: panel.pastShown ? panel.chosen.length > 0 && !panel.definedShown : !panel.calc.empty && panel.calc.asking === ""
                    iconName: "xqt-copy"
                    tip: qsTr("Copy as…")
                    onClicked: Popups.openAt(copyMenu)
                    CalculatorCopyMenu {
                        id: copyMenu
                        calc: panel.calc
                        entries: panel.pastShown ? panel.chosen : []
                    }
                }
                IconButton {
                    objectName: "calculatorPastButton"
                    visible: !panel.pro
                    implicitWidth: panel.headerButton; implicitHeight: 40
                    enabled: panel.pastShown || panel.calc.history.length > 0 || panel.calc.pro.cleared || panel.calc.pro.defined.length > 0
                    iconName: panel.pastShown ? "xqt-calculator" : "xqt-history"
                    tip: panel.pastShown ? qsTr("Back to the keys") : qsTr("History")
                    onClicked: { panel.pastShown ? panel.pastShown = false : panel.showPast(); keysHere.forceActiveFocus() }
                }
                IconButton {
                    objectName: "calculatorClose"
                    implicitWidth: panel.headerButton; implicitHeight: 40
                    iconName: "xqt-close"
                    tip: qsTr("Close")
                    onClicked: panel.close()
                }
                DragHandler {
                    enabled: !panel.sheet
                    target: null
                    property point from
                    onActiveChanged: if (active) from = panel.moved
                    onActiveTranslationChanged: if (active) panel.moved = Qt.point(from.x + activeTranslation.x, from.y + activeTranslation.y)
                }
            }

            CalculatorState {
                objectName: "calculatorAllState"
                name: "calculatorAll"
                pro: panel.calc.pro
                visible: panel.pastShown && !panel.definedShown && offered
                Layout.fillWidth: true
                onDefinedAsked: panel.definedShown = true
            }
            CalculatorDefined {
                name: "calculatorAll"
                pro: panel.calc.pro
                visible: panel.definedShown
                Layout.fillWidth: true
                Layout.fillHeight: true
                onChosen: function(insert) {
                    panel.pastShown = false
                    keysHere.forceActiveFocus()
                    panel.calc.act(insert.endsWith("(") ? "own:" + insert.slice(0, -1) : "letter:" + insert)
                }
            }
            // The whole history: a tap chooses a calculation
            Rectangle {
                visible: panel.pastShown && !panel.definedShown
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: 10
                color: "#e6eeea"
                border.width: 1
                border.color: "#c9d4ce"
                clip: true
                Label { anchors.centerIn: parent; visible: allPast.count === 0; text: qsTr("No calculations yet"); color: "#5f6b65" }
                ListView {
                    id: allPast
                    objectName: "calculatorAllPast"
                    anchors.fill: parent
                    anchors.margins: 6
                    model: panel.calc.history
                    spacing: 2
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.vertical: CalculatorScrollBar { objectName: "calculatorAllPastBar" }
                    delegate: ItemDelegate {
                        id: entry
                        required property int index
                        required property var modelData
                        readonly property bool on: panel.chosen.indexOf(index) >= 0
                        readonly property real room: width - 60
                        objectName: "calculatorEntry" + index
                        width: allPast.width - 8
                        height: Math.max(48, entryFormula.height + entryResult.height + 18)
                        topInset: 0; bottomInset: 0; padding: 0
                        focusPolicy: Qt.NoFocus
                        onClicked: panel.choose(index)
                        background: Rectangle { radius: 8; color: entry.on ? "#cfe0fb" : entry.pressed ? "#d5dfda" : "transparent" }
                        contentItem: Item {
                            Rectangle {
                                x: 10; anchors.verticalCenter: parent.verticalCenter
                                width: 20; height: 20; radius: 10
                                color: entry.on ? "#1a73e8" : "transparent"
                                border.width: entry.on ? 0 : 1.5
                                border.color: "#8a958f"
                                Label { anchors.centerIn: parent; visible: entry.on; text: "✓"; color: "white"; font.pixelSize: 13; font.bold: true }
                            }
                            FormulaView {
                                id: entryFormula
                                maxWidth: entry.room
                                x: 42; y: 6
                                tex: entry.modelData.formula; pixelSize: 17; color: "#202124"
                            }
                            FormulaView {
                                id: entryResult
                                maxWidth: entry.room
                                anchors { right: parent.right; rightMargin: 12; bottom: parent.bottom; bottomMargin: 6 }
                                tex: entry.modelData.result; pixelSize: 17; color: "#202124"
                            }
                        }
                    }
                }
            }
            RowLayout {
                visible: panel.pastShown && !panel.definedShown
                Layout.fillWidth: true
                Button {
                    objectName: "calculatorChooseAll"
                    readonly property bool all: panel.chosen.length === allPast.count
                    flat: true
                    focusPolicy: Qt.NoFocus
                    enabled: allPast.count > 0
                    text: all ? qsTr("Select none") : qsTr("Select all")
                    onClicked: panel.chosen = all ? [] : Array.from({ length: allPast.count }, (_, i) => i)
                }
                Item { Layout.fillWidth: true }
                // A Markdown text is being written: the calculations as lines of a cell in it
                Button {
                    objectName: "calculatorIntoCell"
                    visible: app.cells.writing
                    flat: true
                    focusPolicy: Qt.NoFocus
                    enabled: panel.chosen.length > 0
                    text: qsTr("Insert into cell")
                    onClicked: cellAlongDialog.insertPast(panel.chosen, false)
                }
                Button {
                    objectName: "calculatorUseAgain"
                    flat: true
                    focusPolicy: Qt.NoFocus
                    enabled: panel.chosen.length === 1
                    text: qsTr("Use again")
                    onClicked: { const at = panel.chosen[0]; panel.pastShown = false; keysHere.forceActiveFocus(); panel.calc.recall(at) }
                }
            }

            // Whose values: the calculator's own, or a document's (there only when there is a choice)
            ListView {
                id: whose
                objectName: "calculatorSessions"
                visible: count > 1 && !panel.pastShown
                Layout.fillWidth: true
                implicitHeight: 32
                orientation: ListView.Horizontal
                spacing: 6
                clip: true
                model: panel.calc.sessions
                delegate: AbstractButton {
                    id: one
                    required property int index
                    required property string modelData
                    readonly property bool on: panel.calc.session === index
                    objectName: "calculatorSession" + index
                    height: 32
                    width: Math.min(220, implicitContentWidth + 24)
                    leftPadding: 12; rightPadding: 12
                    focusPolicy: Qt.NoFocus
                    text: index === 0 ? qsTr("Own values") : qsTr("Values from %1").arg(modelData)
                    onClicked: panel.calc.useSession(index)
                    background: Rectangle { radius: 16; color: one.on ? "#cfe0fb" : one.pressed ? "#d5dfda" : "transparent"; border.width: one.on ? 0 : 1; border.color: "#c9cfd6" }
                    contentItem: Label { text: one.text; textFormat: Text.PlainText; elide: Text.ElideMiddle; font.pixelSize: 13; font.weight: one.on ? Font.DemiBold : Font.Normal; color: "#202124"; verticalAlignment: Text.AlignVCenter }
                }
            }

            // What was not understood of what was pasted
            Rectangle {
                id: noteBox
                objectName: "calculatorNote"
                visible: !panel.pastShown && !panel.pro && panel.calc.note !== ""
                Layout.fillWidth: true
                implicitHeight: Math.max(36, noteText.implicitHeight + 14)
                radius: 8
                color: "#fff3d6"
                border.width: 1
                border.color: "#ecd9a4"
                Label {
                    id: noteText
                    objectName: "calculatorNoteText"
                    anchors { left: parent.left; leftMargin: 10; right: noteClose.left; verticalCenter: parent.verticalCenter }
                    text: panel.calc.note
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    maximumLineCount: 4
                    elide: Text.ElideRight
                    font.pixelSize: 13
                    color: "#5c4400"
                }
                IconButton {
                    id: noteClose
                    objectName: "calculatorNoteClose"
                    anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                    implicitWidth: 34; implicitHeight: 34
                    iconName: "xqt-close"
                    tip: qsTr("Close")
                    onClicked: panel.calc.dismissNote()
                }
            }

            CalculatorPro {
                id: proLine
                visible: panel.pro
                Layout.fillWidth: true
                Layout.fillHeight: true
                pro: panel.calc.pro
                grown: panel.proGrown
                onCloseAsked: panel.close()
            }

            // The display: the calculations before, the formula being entered, its result
            Rectangle {
                id: display
                visible: !panel.pastShown && !panel.pro
                objectName: "calculatorDisplay"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: pad.leastDisplay
                radius: 10
                color: "#e6eeea"
                border.width: 1
                border.color: "#c9d4ce"
                clip: true
                ListView {
                    id: past
                    objectName: "calculatorHistory"
                    anchors { left: parent.left; right: parent.right; top: parent.top; bottom: now.top; margins: 8 }
                    clip: true
                    verticalLayoutDirection: ListView.BottomToTop
                    ScrollBar.vertical: CalculatorScrollBar { objectName: "calculatorHistoryBar" }
                    // (the newest is the one shown below while its result stands)
                    readonly property var all: panel.calc.history
                    readonly property int hidden: panel.calc.current >= 0 ? 1 : 0
                    model: Math.max(0, all.length - hidden)
                    spacing: 4
                    boundsBehavior: Flickable.StopAtBounds
                    delegate: ItemDelegate {
                        id: line
                        required property int index
                        readonly property int at: past.all.length - past.hidden - 1 - index
                        readonly property var entry: past.all[at] || ({})
                        objectName: "calculatorPast" + at
                        width: past.width - 8  // (beside the scroll bar)
                        padding: 2; topInset: 0; bottomInset: 0; topPadding: 2; bottomPadding: 2
                        focusPolicy: Qt.NoFocus
                        height: old.height + oldResult.height + topPadding + bottomPadding + 2
                        onClicked: panel.calc.recall(at)
                        onPressAndHold: panel.showPast(at)
                        contentItem: Item {
                            FormulaView { id: old; tex: line.entry.formula || ""; maxWidth: line.width - 4; pixelSize: Math.round(15 * panel.grown); color: "#5f6b65" }
                            FormulaView { id: oldResult; tex: line.entry.result || ""; maxWidth: line.width - 4; pixelSize: Math.round(15 * panel.grown); color: "#3c4742"; anchors { right: parent.right; top: old.bottom } }
                        }
                    }
                }
                Column {
                    id: now
                    anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 8 }
                    spacing: 2
                    Rectangle { width: parent.width; height: 1; color: "#c9d4ce"; visible: past.count > 0 }
                    // The formula whose letters are asked for
                    FormulaView {
                        objectName: "calculatorAskedFor"
                        maxWidth: now.width
                        visible: panel.calc.asking !== ""
                        tex: visible ? panel.calc.askedFor : ""
                        pixelSize: Math.round(17 * panel.grown)
                        color: "#5f6b65"
                    }
                    Flickable {
                        id: line
                        width: parent.width
                        height: Math.round(Math.min(Math.max(display.height * 0.55, display.height - 60 * panel.grown), Math.max(34, typed.implicitHeight)))
                        contentWidth: Math.max(width, typed.x + typed.implicitWidth)
                        contentHeight: Math.max(height, typed.implicitHeight)
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds
                        function follow() {
                            const r = typed.cursorRect
                            if (r.width <= 0) return
                            const left = typed.x + r.x, right = left + r.width, top = typed.y + r.y, bottom = top + r.height
                            if (right + 8 > contentX + width) contentX = Math.min(contentWidth - width, right + 8 - width)
                            else if (left - 8 < contentX) contentX = Math.max(0, left - 8)
                            if (bottom > contentY + height) contentY = Math.min(contentHeight - height, bottom - height)
                            else if (top < contentY) contentY = Math.max(0, top)
                        }
                        FormulaView {
                            id: typed
                            objectName: "calculatorFormula"
                            anchors.verticalCenter: parent.verticalCenter
                            x: askedFor.visible ? askedFor.width + 8 : 0
                            tex: panel.calc.formula
                            pixelSize: Math.round(24 * panel.grown)
                            color: "#202124"
                            place: panel.calc.place
                            cursorShown: blink.shown && keysHere.activeFocus
                            onPlaceChanged: Qt.callLater(line.follow)
                        }
                        // Whose value is entered
                        FormulaView {
                            id: askedFor
                            objectName: "calculatorAsking"
                            visible: panel.calc.asking !== ""
                            anchors.verticalCenter: parent.verticalCenter
                            tex: visible ? panel.calc.asking + " =" : ""
                            pixelSize: Math.round(24 * panel.grown)
                            color: "#6a4fb3"
                        }
                        TapHandler {
                            onTapped: function(point) {
                                keysHere.forceActiveFocus()
                                const p = typed.mapFromItem(line.contentItem, point.position.x, point.position.y)
                                const at = typed.placeAt(p.x, p.y)
                                if (at >= 0) panel.calc.setPlace(at)
                            }
                        }
                    }
                    Item {
                        width: parent.width
                        height: Math.round(40 * panel.grown)
                        Label {
                            objectName: "calculatorProblem"
                            anchors { left: parent.left; verticalCenter: parent.verticalCenter }
                            text: copiedNote.running ? qsTr("Copied") : panel.calc.problem !== "" ? panel.calc.problem
                                  : panel.calc.asking !== "" && panel.calc.empty ? (panel.calc.askedValue !== "" ? qsTr("Enter a value, or = to keep:") : qsTr("Enter a value"))
                                  : panel.calc.coming > 0 && panel.calc.result === "" ? qsTr("%n more to come", "", panel.calc.coming) : ""
                            color: copiedNote.running || panel.calc.problem === "" ? "#3c4742" : "#b3261e"
                            font.pixelSize: 13
                        }
                        FormulaView {
                            id: resultView
                            objectName: "calculatorResult"
                            maxWidth: parent.width - 8
                            maxHeight: parent.height
                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                            visible: !copiedNote.running && panel.calc.problem === ""
                            tex: panel.calc.asking !== "" && panel.calc.empty ? panel.calc.askedValue : panel.calc.result !== "" ? panel.calc.relation + " " + panel.calc.result : ""
                            pixelSize: Math.round((panel.calc.look ? 19 : 26) * panel.grown)
                            color: panel.calc.look ? "#7d8a83" : "#202124"
                        }
                    }
                }
            }

            // The keys
            Item {
                id: pad
                visible: !panel.pastShown && !panel.pro && panel.stage !== "mini"
                Layout.fillWidth: true
                // The display has a formula, its result and a little of what was before; the keys have the rest
                readonly property real leastDisplay: Math.round(90 * panel.grown)
                readonly property real share: panel.stage === "simple" ? 0.33 : panel.sheet ? 0.285 : 0.3
                readonly property real room: keysHere.height - (panel.sheet ? 14 : 20) - 40 - 12 - (noteBox.visible ? noteBox.height + 6 : 0) - (whose.visible ? 38 : 0)
                Layout.preferredHeight: Math.round(room - Math.max(leastDisplay, panel.height * share - 54))
                readonly property bool full: panel.stage === "full"
                readonly property var allRows: panel.calc.keys()
                // The simple one: the lower four rows as they are, and what else one mostly needs above them
                readonly property var rows: {
                    if (full) return allRows
                    const all = {}
                    allRows.forEach(r => r.forEach(k => all[k.id] = k))
                    return [["fraction", "square", "open", "close", "form"].map(id => all[id])].concat(allRows.slice(5))
                }
                readonly property real gap: 5
                // (every key on whole pixels: its place is rounded, not its size)
                // (the rows of the digits are higher than those of the functions)
                readonly property int functions: full ? 5 : 1
                readonly property real rowStep: (height + gap) / Math.max(1, functions + 1.2 * (rows.length - functions))
                function rowTop(row) { return Math.round(rowStep * (Math.min(row, functions) + 1.2 * Math.max(0, row - functions))) }
                Repeater {
                    model: pad.rows.length
                    Item {
                        id: row
                        required property int index
                        readonly property var keys: pad.rows[index]
                        readonly property int columns: pad.full && index < 5 ? 6 : 5
                        readonly property real step: (pad.width + pad.gap) / columns
                        y: pad.rowTop(index)
                        width: pad.width
                        height: pad.rowTop(index + 1) - pad.gap - y
                        Repeater {
                            model: row.keys.length
                            CalculatorKey {
                                required property int index
                                // (the cursor's keys are in the middle of the first two rows)
                                readonly property int column: pad.full && row.index < 2 && index > 1 ? index + 2 : index
                                spec: row.keys[index] || ({})
                                modifier: panel.calc.modifier
                                says: spec.id === "angle" ? panel.calc.angle : ""
                                plain: !pad.full
                                x: Math.round(column * row.step)
                                width: Math.round((column + 1) * row.step) - pad.gap - x
                                height: row.height
                                onPressed: function(shifted) { keysHere.forceActiveFocus(); panel.calc.press(spec.id, shifted) }
                            }
                        }
                    }
                }
                Rectangle {
                    id: arrows
                    visible: pad.full
                    readonly property real step: (pad.width + pad.gap) / 6
                    x: Math.round(2 * step)
                    y: 8
                    width: Math.round(4 * step) - pad.gap - x
                    height: Math.round(2 * pad.rowStep - pad.gap) - y
                    radius: 18
                    color: "#d3d8de"
                    component Arrow: AbstractButton {
                        id: arrow
                        property string to
                        property string iconName
                        objectName: "calcMove_" + to
                        focusPolicy: Qt.NoFocus
                        autoRepeat: true
                        width: parent.width / 2.6; height: parent.height / 2.6
                        onClicked: { keysHere.forceActiveFocus(); panel.calc.act("move:" + to) }
                        background: Rectangle { radius: 10; color: arrow.pressed ? "#aab2bb" : "transparent" }
                        contentItem: Item { Image { anchors.centerIn: parent; source: app.iconUrl(arrow.iconName); sourceSize: Qt.size(22, 22) } }
                    }
                    Arrow { to: "up"; iconName: "xqt-chevron-up"; anchors { top: parent.top; horizontalCenter: parent.horizontalCenter } }
                    Arrow { to: "down"; iconName: "xqt-chevron-down"; anchors { bottom: parent.bottom; horizontalCenter: parent.horizontalCenter } }
                    Arrow { to: "left"; iconName: "xqt-chevron-left"; anchors { left: parent.left; verticalCenter: parent.verticalCenter } }
                    Arrow { to: "right"; iconName: "xqt-chevron-right"; anchors { right: parent.right; verticalCenter: parent.verticalCenter } }
                }

                // The units, the constants and the letters, over the keys
                Rectangle {
                    objectName: "calculatorList"
                    anchors { fill: parent; margins: -1 }  // (the keys' edges too)
                    visible: panel.list !== ""
                    color: "#f6f7f9"
                    TapHandler {}  // (the keys below are not pressed)
                    Flickable {
                        anchors.fill: parent
                        contentHeight: groups.height
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: ScrollBar {}
                        Column {
                            id: groups
                            width: parent.width - 8
                            spacing: 6
                            Repeater {
                                model: panel.list === "units" ? panel.calc.units() : panel.list === "constants" ? panel.calc.constants() : panel.list === "letters" ? panel.calc.letters() : []
                                Column {
                                    id: group
                                    required property var modelData
                                    width: groups.width
                                    spacing: 4
                                    Label { visible: text !== ""; text: group.modelData.title; font.pixelSize: 12; color: "#5f6368" }
                                    Flow {
                                        width: parent.width
                                        spacing: 5
                                        Repeater {
                                            model: group.modelData.entries
                                            AbstractButton {
                                                id: entry
                                                required property var modelData
                                                objectName: "calcEntry_" + modelData.action
                                                focusPolicy: Qt.NoFocus
                                                width: modelData.name !== "" ? groups.width : 50
                                                height: modelData.wide ? Math.max(38, sign.height + 8) : 38
                                                onClicked: {
                                                    keysHere.forceActiveFocus()
                                                    panel.calc.act(modelData.action)
                                                    panel.list = ""  // (last: this button goes with the list)
                                                }
                                                background: Rectangle { radius: 8; color: entry.pressed ? "#d3d8de" : "#ffffff"; border.color: "#d5d8dc" }
                                                contentItem: Item {
                                                    FormulaView { id: sign; tex: entry.modelData.tex; pixelSize: 17; display: false; maxWidth: entry.modelData.wide ? entry.width - 24 : 0; anchors.verticalCenter: parent.verticalCenter
                                                                  x: entry.modelData.name !== "" ? 12 : (parent.width - width) / 2 }
                                                    Label { visible: text !== "" && !entry.modelData.wide; text: entry.modelData.name; x: 60; anchors.verticalCenter: parent.verticalCenter; font.pixelSize: 13 }
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        // Its edges and lower corners: drag to size it (a finger takes the corners, which are larger)
        component Grip: Item {
            id: grip
            property int across: 0   // -1: the left edge, 1: the right one
            property bool down: false
            visible: !panel.sheet
            HoverHandler { cursorShape: !grip.down ? Qt.SizeHorCursor : grip.across === 0 ? Qt.SizeVerCursor : grip.across < 0 ? Qt.SizeBDiagCursor : Qt.SizeFDiagCursor }
            DragHandler {
                target: null
                dragThreshold: 2
                property size from
                property point movedFrom
                property point start
                onActiveChanged: {
                    if (active) {
                        from = Qt.size(panel.width, panel.height)
                        movedFrom = panel.moved
                        start = centroid.scenePressPosition
                    } else {
                        panel.dragDone()
                    }
                }
                // (in the window: the grip itself moves with the edge)
                onCentroidChanged: {
                    if (!active) return
                    const dx = grip.across * (centroid.scenePosition.x - start.x)
                    panel.dragSize(from, dx, grip.down ? centroid.scenePosition.y - start.y : 0)
                    if (grip.across > 0) panel.moved = Qt.point(movedFrom.x + panel.width - from.width, movedFrom.y)
                }
            }
        }
        Grip { objectName: "calculatorSizeLeft"; across: -1; width: 8; anchors { left: parent.left; top: parent.top; topMargin: 48; bottom: parent.bottom; bottomMargin: 30 } }
        Grip { objectName: "calculatorSizeRight"; across: 1; width: 8; anchors { right: parent.right; top: parent.top; topMargin: 48; bottom: parent.bottom; bottomMargin: 30 } }
        Grip { objectName: "calculatorSizeDown"; down: true; height: 14; anchors { left: parent.left; right: parent.right; leftMargin: 44; rightMargin: 44; bottom: parent.bottom } }
        component Corner: Grip {
            id: corner
            down: true
            width: 44; height: 16
            anchors.bottom: parent.bottom
            // Two short lines along the corner
            Rectangle { x: corner.across < 0 ? 12 : parent.width - 12 - width; y: parent.height - 6; width: 18; height: 2; radius: 1; color: "#9aa3ad" }
            Rectangle { x: corner.across < 0 ? 12 : parent.width - 12 - width; y: parent.height - 10; width: 10; height: 2; radius: 1; color: "#9aa3ad" }
        }
        Corner { objectName: "calculatorSizeDownLeft"; across: -1; anchors.left: parent.left }
        Corner { objectName: "calculatorSizeDownRight"; across: 1; anchors.right: parent.right }
    }
}
