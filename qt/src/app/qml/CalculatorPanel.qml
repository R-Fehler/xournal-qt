// xournal-qt: part of the main window (Main.qml): the calculator (qt/docs/features/calculator.md). Not modal: beside the
// page at the right on a desktop or tablet (moved by its title), a sheet from the bottom on a phone. While it has the
// focus the keyboard's digits and signs are its keys; a click on the page gives the page its keys back.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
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
    width: sheet ? win.width : Math.min(372, win.width - 32)
    height: sheet ? Math.min(win.height * 0.72, 640) : Math.max(420, Math.min(680, roomBottom - roomTop - 24))
    x: sheet ? 0 : Math.max(0, Math.min(win.width - width, win.layout.canvasControlsRight - width - 12 + moved.x))
    y: sheet ? win.height - height - win.insets.bottom : Math.max(0, Math.min(win.height - 48, roomTop + 12 + moved.y))
    onOpened: { list = ""; pastShown = false; keysHere.forceActiveFocus() }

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
        // (its keys come before the window's shortcuts)
        Keys.onShortcutOverride: function(event) { event.accepted = event.key === Qt.Key_Escape || panel.calc.takes(event.key, event.text, event.modifiers) }
        Keys.onPressed: function(event) {
            if (event.key === Qt.Key_Escape) {
                if (panel.pastShown) panel.pastShown = false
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
            spacing: 6
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Label {
                    objectName: "calculatorTitle"
                    text: !panel.pastShown ? qsTr("Calculator") : panel.chosen.length === 0 ? qsTr("History") : qsTr("%n selected", "", panel.chosen.length)
                    font.pixelSize: 15; font.weight: Font.DemiBold
                }
                Label {
                    objectName: "calculatorModifier"
                    visible: !panel.pastShown
                    text: ({ shift: "SHIFT", alpha: "ALPHA", hyp: "HYP", sto: "STO", rcl: "RCL" })[panel.calc.modifier] || ""
                    color: panel.calc.modifier === "shift" ? "#a35f00" : "#6a4fb3"
                    font.pixelSize: 12; font.bold: true
                }
                Label { visible: panel.calc.engineering && !panel.pastShown; text: "ENG"; font.pixelSize: 12; color: "#5f6368" }
                Item { Layout.fillWidth: true }
                Label { visible: panel.pastShown && copiedNote.running; text: qsTr("Copied"); font.pixelSize: 13; color: "#3c4742" }
                IconButton {
                    objectName: "calculatorForget"
                    visible: panel.pastShown
                    implicitWidth: 40; implicitHeight: 40
                    enabled: panel.chosen.length > 0
                    iconName: "xqt-delete"
                    tip: qsTr("Remove from the history")
                    onClicked: panel.calc.forget(panel.chosen)
                }
                IconButton {
                    id: copyButton
                    objectName: "calculatorCopy"
                    implicitWidth: 40; implicitHeight: 40
                    enabled: panel.pastShown ? panel.chosen.length > 0 : !panel.calc.empty && panel.calc.asking === ""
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
                    objectName: "calculatorPaste"
                    visible: !panel.pastShown
                    implicitWidth: 40; implicitHeight: 40
                    iconName: "xqt-paste"
                    tip: qsTr("Paste a formula (LaTeX, Typst, Qalculate or plain)")
                    onClicked: { panel.list = ""; keysHere.forceActiveFocus(); panel.calc.paste() }
                }
                IconButton {
                    objectName: "calculatorPastButton"
                    implicitWidth: 40; implicitHeight: 40
                    enabled: panel.pastShown || panel.calc.history.length > 0
                    iconName: panel.pastShown ? "xqt-calculator" : "xqt-history"
                    tip: panel.pastShown ? qsTr("Back to the keys") : qsTr("History")
                    onClicked: { panel.pastShown ? panel.pastShown = false : panel.showPast(); keysHere.forceActiveFocus() }
                }
                IconButton {
                    objectName: "calculatorClose"
                    implicitWidth: 40; implicitHeight: 40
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

            // The whole history: a tap chooses a calculation
            Rectangle {
                visible: panel.pastShown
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
                    ScrollBar.vertical: ScrollBar {}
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
                                readonly property real fits: Math.min(1, entry.room / Math.max(1, implicitWidth))
                                x: 42; y: 6
                                transformOrigin: Item.TopLeft; scale: fits
                                tex: entry.modelData.formula; pixelSize: 17; color: "#202124"
                            }
                            FormulaView {
                                id: entryResult
                                readonly property real fits: Math.min(1, entry.room / Math.max(1, implicitWidth))
                                anchors { right: parent.right; rightMargin: 12; bottom: parent.bottom; bottomMargin: 6 }
                                transformOrigin: Item.BottomRight; scale: fits
                                tex: entry.modelData.result; pixelSize: 17; color: "#202124"
                            }
                        }
                    }
                }
            }
            RowLayout {
                visible: panel.pastShown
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
                Button {
                    objectName: "calculatorUseAgain"
                    flat: true
                    focusPolicy: Qt.NoFocus
                    enabled: panel.chosen.length === 1
                    text: qsTr("Use again")
                    onClicked: { const at = panel.chosen[0]; panel.pastShown = false; keysHere.forceActiveFocus(); panel.calc.recall(at) }
                }
            }

            // What was not understood of what was pasted
            Rectangle {
                objectName: "calculatorNote"
                visible: !panel.pastShown && panel.calc.note !== ""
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

            // The display: the calculations before, the formula being entered, its result
            Rectangle {
                id: display
                visible: !panel.pastShown
                objectName: "calculatorDisplay"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 120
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
                        width: past.width
                        padding: 2; topInset: 0; bottomInset: 0; topPadding: 2; bottomPadding: 2
                        focusPolicy: Qt.NoFocus
                        height: old.height + oldResult.height + topPadding + bottomPadding + 2
                        onClicked: panel.calc.recall(at)
                        onPressAndHold: panel.showPast(at)
                        contentItem: Item {
                            FormulaView { id: old; tex: line.entry.formula || ""; pixelSize: 15; color: "#5f6b65" }
                            FormulaView { id: oldResult; tex: line.entry.result || ""; pixelSize: 15; color: "#3c4742"; anchors { right: parent.right; top: old.bottom } }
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
                        readonly property real fits: Math.min(1, now.width / Math.max(1, implicitWidth))
                        visible: panel.calc.asking !== ""
                        height: implicitHeight * fits
                        transformOrigin: Item.TopLeft; scale: fits
                        tex: visible ? panel.calc.askedFor : ""
                        pixelSize: 17
                        color: "#5f6b65"
                    }
                    Flickable {
                        id: line
                        width: parent.width
                        height: Math.min(display.height * 0.55, Math.max(34, typed.implicitHeight))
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
                            pixelSize: 24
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
                            pixelSize: 24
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
                        height: 40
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
                            readonly property real fits: Math.min(1, (parent.width - 8) / Math.max(1, implicitWidth), parent.height / Math.max(1, implicitHeight))
                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                            transformOrigin: Item.Right
                            scale: fits
                            visible: !copiedNote.running && panel.calc.problem === ""
                            tex: panel.calc.asking !== "" && panel.calc.empty ? panel.calc.askedValue : panel.calc.result !== "" ? panel.calc.relation + " " + panel.calc.result : ""
                            pixelSize: panel.calc.look ? 19 : 26
                            color: panel.calc.look ? "#7d8a83" : "#202124"
                        }
                    }
                }
            }

            // The keys
            Item {
                id: pad
                visible: !panel.pastShown
                Layout.fillWidth: true
                Layout.preferredHeight: panel.height * (panel.sheet ? 0.62 : 0.6)
                readonly property var rows: panel.calc.keys()
                readonly property real gap: 5
                readonly property real rowHeight: (height - 8 * gap) / 9
                Repeater {
                    model: pad.rows.length
                    Item {
                        id: row
                        required property int index
                        readonly property var keys: pad.rows[index]
                        readonly property int columns: index < 5 ? 6 : 5
                        readonly property real keyWidth: (pad.width - (columns - 1) * pad.gap) / columns
                        y: index * (pad.rowHeight + pad.gap)
                        width: pad.width
                        height: pad.rowHeight
                        Repeater {
                            model: row.keys.length
                            CalculatorKey {
                                required property int index
                                // (the cursor's keys are in the middle of the first two rows)
                                readonly property int column: row.index < 2 && index > 1 ? index + 2 : index
                                spec: row.keys[index]
                                modifier: panel.calc.modifier
                                says: spec.id === "angle" ? panel.calc.angle : ""
                                x: column * (row.keyWidth + pad.gap)
                                width: row.keyWidth
                                height: pad.rowHeight
                                onPressed: function(shifted) { keysHere.forceActiveFocus(); panel.calc.press(spec.id, shifted) }
                            }
                        }
                    }
                }
                Rectangle {
                    id: arrows
                    readonly property real column: (pad.width - 5 * pad.gap) / 6
                    x: 2 * (column + pad.gap)
                    y: 8
                    width: 2 * column + pad.gap
                    height: 2 * pad.rowHeight + pad.gap - y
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
                                                height: 38
                                                onClicked: {
                                                    keysHere.forceActiveFocus()
                                                    panel.calc.act(modelData.action)
                                                    panel.list = ""  // (last: this button goes with the list)
                                                }
                                                background: Rectangle { radius: 8; color: entry.pressed ? "#d3d8de" : "#ffffff"; border.color: "#d5d8dc" }
                                                contentItem: Item {
                                                    FormulaView { id: sign; tex: entry.modelData.tex; pixelSize: 17; display: false; anchors.verticalCenter: parent.verticalCenter
                                                                  x: entry.modelData.name !== "" ? 12 : (parent.width - width) / 2 }
                                                    Label { visible: text !== ""; text: entry.modelData.name; x: 60; anchors.verticalCenter: parent.verticalCenter; font.pixelSize: 13 }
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
    }
}
