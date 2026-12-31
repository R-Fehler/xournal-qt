// The arguments of the function the cursor is in the brackets of, in a `calc` or `js` cell: all of them, the one being written
// marked, and what that one is (qt/docs/features/calc-cells.md, "Suggestions"). The page and the source editor place it.
import QtQuick
import QtQuick.Controls

Rectangle {
    id: hint
    /// {name, separator, current (-1: none), about, arguments: [{name, about, optional}]}, or {}
    property var signature: ({})
    property real most: 640
    readonly property bool shown: signature.name !== undefined
    readonly property var one: shown && signature.current >= 0 ? signature.arguments[signature.current] : null

    function plain(text) { return text.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;") }
    function written() {
        if (!shown) return ""
        const list = signature.arguments.map(function(a, i) {
            const name = plain(a.optional && a.name !== "\u2026" ? "[" + a.name + "]" : a.name)
            return i === signature.current ? "<b><u><font color=\"#1a5fd8\">" + name + "</font></u></b>" : name
        })
        return plain(signature.name) + "(" + list.join(signature.separator + " ") + ")"
    }

    width: Math.min(most, Math.max(line.implicitWidth, about.visible ? about.implicitWidth : 0) + 20)
    height: rows.implicitHeight + 12
    radius: 8
    color: "#ffffff"
    border.color: "#d5d8dc"
    border.width: 1

    Column {
        id: rows
        x: 10; y: 6
        width: hint.width - 20
        spacing: 2
        Label {
            id: line
            objectName: "signatureLine"
            width: Math.min(implicitWidth, hint.most - 20)
            text: hint.written()
            textFormat: Text.StyledText
            font.family: "monospace"
            font.pixelSize: 13
            color: "#303030"
            wrapMode: Text.Wrap
        }
        Label {
            id: about
            objectName: "signatureAbout"
            readonly property string says: hint.one ? hint.one.about : ""
            visible: text !== ""
            width: Math.min(implicitWidth, hint.most - 20)
            text: !hint.shown ? "" : says !== "" ? hint.one.name + ": " + says : hint.signature.about
            textFormat: Text.PlainText
            font.pixelSize: 12
            color: "#5f6368"
            wrapMode: Text.Wrap
        }
    }
}
