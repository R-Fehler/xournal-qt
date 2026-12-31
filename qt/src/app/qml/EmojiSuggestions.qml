// The emoji suggested for a shortcode being typed (":smi" -> 😄 smile, 😃 smiley, ...): a list below the cursor
// (above it when there is no room). Up / Down / Enter are handled by the editor; a tap chooses. It never takes the
// focus, so typing goes on. The labels of a Markdown text offered after "@" too (fig. 3, A gear).
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

Rectangle {
    id: list
    /// {emoji, name} each; a label: {emoji: "fig. 3", name: its caption, label: true}
    property var model: []
    property int current: 0
    /// The cursor, in the parent's coordinates: the list goes below it
    property rect cursor: Qt.rect(0, 0, 0, 0)
    signal chosen(int index)

    readonly property bool code: model.length > 0 && model[0].code === true
    readonly property int rowHeight: code ? 42 : 34
    visible: model.length > 0
    z: 100
    width: code ? sizes.widthFor(model.map(function(m) { return { label: m.emoji, args: m.args, detail: m.name } }), Math.min(860, parent.width - 8))
           : model.length > 0 && model[0].label ? Math.min(320, parent.width) : 240
    height: model.length * rowHeight + 8
    x: Math.max(0, Math.min(cursor.x, parent.width - width))
    y: cursor.y + cursor.height + 4 + height <= parent.height ? cursor.y + cursor.height + 4
                                                              : Math.max(0, cursor.y - height - 4)
    radius: 8
    color: "#ffffff"
    border.color: "#d5d8dc"
    border.width: 1

    CodeSuggestionRow { id: sizes; visible: false }
    Column {
        anchors.fill: parent
        anchors.margins: 4
        Repeater {
            model: list.model
            delegate: Rectangle {
                id: row
                required property var modelData
                required property int index
                objectName: "emojiSuggestion" + index
                width: list.width - 8
                height: list.rowHeight
                radius: 6
                color: index === list.current ? "#e0e3f5" : (tap.hovered ? "#f1f3f4" : "transparent")
                CodeSuggestionRow {
                    visible: list.code
                    x: 8
                    width: row.width - 16
                    anchors.verticalCenter: parent.verticalCenter
                    label: row.modelData.emoji
                    args: row.modelData.args || ""
                    detail: row.modelData.name
                }
                Row {
                    visible: !list.code
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.left: parent.left
                    anchors.leftMargin: 8
                    spacing: 10
                    Text {
                        id: sign
                        text: row.modelData.emoji
                        color: row.modelData.label ? "#1a5fd8" : "#303030"
                        // (the app's, EmojiFont.h; elsewhere the system's)
                        font.family: row.modelData.label ? Qt.application.font.family : "Xournal Qt Emoji"
                        font.pixelSize: row.modelData.label ? 14 : 20
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Label {
                        text: row.modelData.label ? row.modelData.name : ":" + row.modelData.name + ":"
                        color: "#303030"
                        elide: Text.ElideRight
                        width: row.width - 16 - parent.spacing - sign.width
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
                HoverHandler { id: tap }
                TapHandler { onTapped: list.chosen(row.index) }
            }
        }
    }
}
