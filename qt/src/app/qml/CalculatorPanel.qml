// xournal-qt: part of the main window (Main.qml): the calculator (qt/docs/features/calculator.md). Not modal: beside the
// page at the right on a desktop or tablet (moved by its title), a sheet from the bottom on a phone. While it has the
// focus the keyboard's digits and signs are its keys; a click on the page gives the page its keys back.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import XournalQt.Canvas 1.0

Popup {
    id: panel
    objectName: "calculatorPanel"
    readonly property var calc: app.calculator
    readonly property bool sheet: win.layout.phoneLayout
    /// The list shown over the keys: "", "units", "constants"
    property string list: ""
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
    onOpened: { list = ""; keysHere.forceActiveFocus() }

    function toggle() { visible ? close() : open() }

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
    }

    contentItem: Item {
        id: keysHere
        objectName: "calculatorKeys"
        focus: true
        // (its keys come before the window's shortcuts)
        Keys.onShortcutOverride: function(event) { event.accepted = event.key === Qt.Key_Escape || panel.calc.takes(event.key, event.text, event.modifiers) }
        Keys.onPressed: function(event) {
            if (event.key === Qt.Key_Escape) {
                if (panel.list !== "") panel.list = ""
                else panel.close()
                event.accepted = true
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
                Label { text: qsTr("Calculator"); font.pixelSize: 15; font.weight: Font.DemiBold }
                Label {
                    objectName: "calculatorModifier"
                    text: ({ shift: "SHIFT", alpha: "ALPHA", hyp: "HYP", sto: "STO", rcl: "RCL" })[panel.calc.modifier] || ""
                    color: panel.calc.modifier === "shift" ? "#a35f00" : "#6a4fb3"
                    font.pixelSize: 12; font.bold: true
                }
                Label { visible: panel.calc.engineering; text: "ENG"; font.pixelSize: 12; color: "#5f6368" }
                Item { Layout.fillWidth: true }
                IconButton {
                    objectName: "calculatorCopy"
                    implicitWidth: 40; implicitHeight: 40
                    enabled: panel.calc.result !== ""
                    iconName: "xqt-copy"
                    tip: qsTr("Copy the result")
                    onClicked: panel.calc.act("copy")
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

            // The display: the calculations before, the formula being entered, its result
            Rectangle {
                id: display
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
                    readonly property int hidden: panel.calc.place < 0 ? 1 : 0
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
                        contentItem: Item {
                            FormulaView { id: old; tex: line.entry.formula || ""; pixelSize: 15; color: "#5f6b65" }
                            FormulaView { id: oldResult; tex: line.entry.result ? "= " + line.entry.result : ""; pixelSize: 15; color: "#3c4742"; anchors { right: parent.right; top: old.bottom } }
                        }
                    }
                }
                Column {
                    id: now
                    anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 8 }
                    spacing: 2
                    Rectangle { width: parent.width; height: 1; color: "#c9d4ce"; visible: past.count > 0 }
                    Flickable {
                        id: line
                        width: parent.width
                        height: Math.min(display.height * 0.55, Math.max(34, typed.implicitHeight))
                        contentWidth: Math.max(width, typed.implicitWidth)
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
                            tex: panel.calc.formula
                            pixelSize: 24
                            color: "#202124"
                            place: panel.calc.place
                            cursorShown: blink.shown && keysHere.activeFocus
                            onPlaceChanged: Qt.callLater(line.follow)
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
                            text: copiedNote.running ? qsTr("Copied") : panel.calc.problem
                            color: copiedNote.running ? "#3c4742" : "#b3261e"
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
                            tex: panel.calc.result !== "" ? "= " + panel.calc.result : ""
                            pixelSize: panel.calc.look ? 19 : 26
                            color: panel.calc.look ? "#7d8a83" : "#202124"
                        }
                    }
                }
            }

            // The keys
            Item {
                id: pad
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

                // The units and the constants, over the keys
                Rectangle {
                    objectName: "calculatorList"
                    anchors.fill: parent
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
                                model: panel.list === "units" ? panel.calc.units() : panel.list === "constants" ? panel.calc.constants() : []
                                Column {
                                    id: group
                                    required property var modelData
                                    width: groups.width
                                    spacing: 4
                                    Label { text: group.modelData.title; font.pixelSize: 12; color: "#5f6368" }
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
