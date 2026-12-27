// A changed copy of a picture of a Markdown text (qt/docs/features/md-images.md, "The menu of a picture"): the part that
// stays (the frame's corners and sides are dragged, the frame itself moves), quarter turns, and its width in pixels.
// Saved as a new file beside the old one, which the text then shows; one undo step. The changes are made on the file
// (CanvasActions.changePicture), not on what is shown here.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

AdaptiveDialog {
    id: dlg
    objectName: "pictureEditDialog"
    title: qsTr("Edit picture")
    preferredWidth: 680
    preferredHeight: 640
    fillBody: true

    property var target: null
    property var picture: ({})
    /// Quarter turns clockwise
    property int turns: 0
    /// What stays, as fractions of the turned picture
    property rect part: Qt.rect(0, 0, 1, 1)
    /// The width asked for in pixels; 0: as many as the part has
    property int wantedWidth: 0
    readonly property bool sideways: turns % 2 === 1
    readonly property int turnedWidth: (sideways ? picture.height : picture.width) || 1
    readonly property int turnedHeight: (sideways ? picture.width : picture.height) || 1
    readonly property int partWidth: Math.max(1, Math.round(part.width * turnedWidth))
    readonly property int partHeight: Math.max(1, Math.round(part.height * turnedHeight))
    readonly property int newWidth: wantedWidth > 0 ? wantedWidth : partWidth
    readonly property int newHeight: Math.max(1, Math.round(partHeight * newWidth / partWidth))
    readonly property bool changed: turns !== 0 || partWidth !== turnedWidth || partHeight !== turnedHeight
                                    || newWidth !== partWidth

    function openFor(found, actions) {
        picture = found
        target = actions
        turns = 0
        part = Qt.rect(0, 0, 1, 1)
        wantedWidth = 0
        open()
    }
    /// A quarter turn: what stays is the same part of the picture
    function turn(clockwise) {
        const p = part
        part = clockwise ? Qt.rect(1 - p.y - p.height, p.x, p.height, p.width)
                         : Qt.rect(p.y, 1 - p.x - p.width, p.height, p.width)
        turns = (turns + (clockwise ? 1 : 3)) % 4
        wantedWidth = 0
    }
    /// The frame's sides moved by a drag (each by 0 or 1 of it), at least a few pixels of the picture left
    function dragged(from, dx, dy, left, top, right, bottom) {
        const least = 8
        const w = Math.min(1, least / turnedWidth), h = Math.min(1, least / turnedHeight)
        let x0 = from.x, y0 = from.y, x1 = from.x + from.width, y1 = from.y + from.height
        if (left && right) {  // (the whole frame)
            const mx = Math.max(-x0, Math.min(1 - x1, dx)), my = Math.max(-y0, Math.min(1 - y1, dy))
            part = Qt.rect(x0 + mx, y0 + my, from.width, from.height)
            return
        }
        if (left) x0 = Math.max(0, Math.min(x1 - w, x0 + dx))
        if (right) x1 = Math.min(1, Math.max(x0 + w, x1 + dx))
        if (top) y0 = Math.max(0, Math.min(y1 - h, y0 + dy))
        if (bottom) y1 = Math.min(1, Math.max(y0 + h, y1 + dy))
        part = Qt.rect(x0, y0, x1 - x0, y1 - y0)
        wantedWidth = 0
    }
    onAccepted: if (changed) target.changePicture(turns, part, newWidth !== partWidth ? newWidth : 0)

    ColumnLayout {
        anchors.fill: parent
        spacing: 8

        Item {
            id: room
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 120
            readonly property real edge: 14  // (the handles at the picture's edge stay inside)
            readonly property real scaling: Math.min((width - 2 * edge) / dlg.turnedWidth, (height - 2 * edge) / dlg.turnedHeight, 2)

            Item {
                id: stage
                objectName: "pictureEditStage"
                anchors.centerIn: parent
                width: Math.max(1, dlg.turnedWidth * room.scaling)
                height: Math.max(1, dlg.turnedHeight * room.scaling)
                Image {
                    anchors.centerIn: parent
                    width: dlg.sideways ? stage.height : stage.width
                    height: dlg.sideways ? stage.width : stage.height
                    rotation: 90 * dlg.turns
                    source: dlg.visible && dlg.picture.url ? dlg.picture.url : ""
                    sourceSize.width: 1600
                    fillMode: Image.Stretch
                    autoTransform: true
                    asynchronous: true
                    cache: false  // (the file may be another one the next time)
                }
                // What goes, shaded
                Repeater {
                    model: [
                        Qt.rect(0, 0, 1, dlg.part.y),
                        Qt.rect(0, dlg.part.y + dlg.part.height, 1, 1 - dlg.part.y - dlg.part.height),
                        Qt.rect(0, dlg.part.y, dlg.part.x, dlg.part.height),
                        Qt.rect(dlg.part.x + dlg.part.width, dlg.part.y, 1 - dlg.part.x - dlg.part.width, dlg.part.height)
                    ]
                    delegate: Rectangle {
                        required property rect modelData
                        x: modelData.x * stage.width
                        y: modelData.y * stage.height
                        width: modelData.width * stage.width
                        height: modelData.height * stage.height
                        color: "#99202124"
                    }
                }
                Rectangle {
                    id: frame
                    objectName: "pictureEditFrame"
                    x: dlg.part.x * stage.width
                    y: dlg.part.y * stage.height
                    width: dlg.part.width * stage.width
                    height: dlg.part.height * stage.height
                    color: "transparent"
                    border.width: 2
                    border.color: "#1a73e8"
                }
                // The frame itself, then its sides, then its corners (on top)
                Repeater {
                    model: [
                        { id: "Move", cx: 0.5, cy: 0.5, left: true, top: true, right: true, bottom: true },
                        { id: "Left", cx: 0, cy: 0.5, left: true }, { id: "Right", cx: 1, cy: 0.5, right: true },
                        { id: "Top", cx: 0.5, cy: 0, top: true }, { id: "Bottom", cx: 0.5, cy: 1, bottom: true },
                        { id: "TopLeft", cx: 0, cy: 0, left: true, top: true },
                        { id: "TopRight", cx: 1, cy: 0, right: true, top: true },
                        { id: "BottomLeft", cx: 0, cy: 1, left: true, bottom: true },
                        { id: "BottomRight", cx: 1, cy: 1, right: true, bottom: true }
                    ]
                    delegate: MouseArea {
                        id: handle
                        required property var modelData
                        readonly property bool whole: modelData.id === "Move"
                        readonly property real reach: 36
                        objectName: "pictureEdit" + modelData.id
                        width: whole ? frame.width : reach
                        height: whole ? frame.height : reach
                        x: frame.x + modelData.cx * frame.width - width / 2
                        y: frame.y + modelData.cy * frame.height - height / 2
                        preventStealing: true
                        cursorShape: whole ? Qt.SizeAllCursor
                                   : modelData.cx === 0.5 ? Qt.SizeVerCursor : modelData.cy === 0.5 ? Qt.SizeHorCursor
                                   : modelData.cx === modelData.cy ? Qt.SizeFDiagCursor : Qt.SizeBDiagCursor
                        property point start
                        property rect before
                        onPressed: function(m) { start = mapToItem(stage, m.x, m.y); before = dlg.part }
                        onPositionChanged: function(m) {
                            const now = mapToItem(stage, m.x, m.y)
                            dlg.dragged(before, (now.x - start.x) / stage.width, (now.y - start.y) / stage.height,
                                        !!modelData.left, !!modelData.top, !!modelData.right, !!modelData.bottom)
                        }
                        Rectangle {
                            visible: !handle.whole
                            anchors.centerIn: parent
                            width: 12
                            height: 12
                            radius: 6
                            color: "#ffffff"
                            border.width: 2
                            border.color: "#1a73e8"
                        }
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            IconButton {
                objectName: "pictureEditTurnLeft"
                iconName: "xqt-rotate-left"
                tip: qsTr("Turn left")
                onClicked: dlg.turn(false)
            }
            IconButton {
                objectName: "pictureEditTurnRight"
                iconName: "xqt-rotate-right"
                tip: qsTr("Turn right")
                onClicked: dlg.turn(true)
            }
            Item { Layout.fillWidth: true }
            Label { text: qsTr("Width"); Layout.rightMargin: 4 }
            SpinBox {
                id: widthBox
                objectName: "pictureEditWidth"
                from: 1
                to: 10000
                stepSize: 10
                editable: true
                implicitWidth: 140
                value: dlg.newWidth
                onValueModified: {
                    dlg.wantedWidth = value
                    value = Qt.binding(function() { return dlg.newWidth })
                }
            }
            Label {
                objectName: "pictureEditSize"
                text: qsTr("× %1 px").arg(dlg.newHeight)
            }
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            font.pixelSize: 12
            color: "#6b6f75"
            text: qsTr("Saved as a new file beside the old one, which stays.")
        }
    }
    footer: DialogButtonBox {
        Button {
            objectName: "pictureEditCancel"
            text: qsTr("Cancel")
            flat: true
            DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
        }
        Button {
            objectName: "pictureEditSave"
            text: qsTr("Save")
            highlighted: true
            enabled: dlg.changed
            DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
        }
    }
}
