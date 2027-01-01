// A row of the changes of a source (ChangeRows; qt/docs/features/text-changes.md): a line that is the same, removed or
// added, old and new beside each other, or the lines that are folded. Used by ChangesView.qml and ChangePeek.qml.
import QtQuick
import QtQuick.Controls

Item {
    id: line
    required property int index
    required property int kind
    required property int oldNumber
    required property int newNumber
    required property string oldText
    required property string newText
    required property int hunk
    required property bool begins
    required property int folded
    /// The font, and how wide a number is
    property font textFont
    property real numberWidth: 30
    /// Old and new beside each other, the lines that are the same on both sides
    property bool two: false
    /// Only one number each (a phone)
    property bool narrow: false
    /// Its change is the current one
    property bool current: false
    /// Room at the right for buttons
    property real keepFree: 0
    property string namePrefix: "source"
    signal unfolded()

    // (ChangeRows::Kind)
    readonly property bool isFold: kind === 4
    readonly property bool beside: two && !isFold
    readonly property bool removed: kind === 1
    readonly property bool added: kind === 2

    implicitHeight: isFold ? 28 : Math.max(left.need, beside ? right.need : 0)

    /// One text with its number and sign
    component Side: Rectangle {
        id: side
        property int number: 0
        property int otherNumber: -1  ///< (a second one before it; -1: none)
        property string sign: ""
        property string html: ""
        property bool there: true
        property real free: 0
        readonly property real need: Math.max(words.implicitHeight, metrics.height) + 2
        readonly property color ink: sign === "−" ? "#b3261e" : sign === "+" ? "#0b6b2c" : "#9aa0a6"
        FontMetrics { id: metrics; font: line.textFont }
        Row {
            id: numbers
            y: 1
            Repeater {
                model: side.otherNumber >= 0 ? [side.otherNumber, side.number] : [side.number]
                Label {
                    required property int modelData
                    width: line.numberWidth
                    horizontalAlignment: Text.AlignRight
                    font: line.textFont
                    color: side.ink
                    opacity: 0.85
                    text: side.there && modelData > 0 ? modelData : ""
                }
            }
            Label {
                width: 20
                horizontalAlignment: Text.AlignHCenter
                font: line.textFont
                color: side.ink
                text: side.there ? side.sign : ""
            }
        }
        Text {
            id: words
            y: 1
            x: numbers.width
            width: Math.max(20, side.width - x - 8 - side.free)
            font: line.textFont
            color: "#202124"
            textFormat: Text.RichText
            wrapMode: Text.Wrap
            text: side.html
        }
    }

    Side {
        id: left
        visible: !line.isFold
        width: line.beside ? Math.floor(line.width / 2) : line.width
        height: line.height
        there: !line.beside || line.oldNumber > 0
        number: line.beside || (line.narrow && line.removed) ? line.oldNumber : line.newNumber
        otherNumber: line.beside || line.narrow ? -1 : line.oldNumber
        sign: line.removed || (line.kind === 3 && there) ? "−" : line.added ? "+" : ""
        html: line.removed || line.kind === 3 ? line.oldText : line.newText
        color: !there ? "#f4f5f7" : sign === "−" ? "#ffeceb" : sign === "+" ? "#e8f9ec" : "#ffffff"
        free: line.beside ? 0 : line.keepFree
    }
    Side {
        id: right
        visible: line.beside
        x: left.width
        width: line.width - x
        height: line.height
        there: line.newNumber > 0
        number: line.newNumber
        sign: there && line.kind === 3 ? "+" : ""
        html: line.beside ? line.newText : ""
        color: !there ? "#f4f5f7" : sign === "+" ? "#e8f9ec" : "#ffffff"
        free: line.keepFree
    }
    Rectangle { visible: line.beside; x: left.width; width: 1; height: parent.height; color: "#d5d8dc" }
    Rectangle { visible: line.current && line.hunk >= 0; width: 3; height: parent.height; color: "#1a73e8" }

    Rectangle {
        objectName: line.isFold ? line.namePrefix + "ChangeFold" : ""
        visible: line.isFold
        anchors.fill: parent
        color: foldHover.hovered ? "#e3edfd" : "#f1f5fb"
        HoverHandler { id: foldHover; cursorShape: Qt.PointingHandCursor }
        Label {
            anchors.verticalCenter: parent.verticalCenter
            x: 14
            font.pixelSize: 12
            color: "#5f6b7a"
            text: "⋯  " + qsTr("%1 unchanged lines").arg(line.folded)
        }
        TapHandler { onTapped: line.unfolded() }
    }
}
