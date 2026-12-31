// One suggestion of a `calc` or `js` cell: the name with its arguments, and below it what it is.
import QtQuick
import QtQuick.Controls

Column {
    id: row
    /// {label, arguments, detail}
    property string label: ""
    property string args: ""
    property string detail: ""
    /// The width in which all of them are read (at most `most`)
    function widthFor(items, most) {
        let wide = 200
        for (const s of items) {
            wide = Math.max(wide, code.advanceWidth(s.label + s.args), words.advanceWidth(s.detail))
        }
        return Math.min(most, Math.ceil(wide) + 28)
    }
    FontMetrics { id: code; font.family: "monospace"; font.pixelSize: 13 }
    FontMetrics { id: words; font.pixelSize: 12 }
    Row {
        Label { id: name; text: row.label; textFormat: Text.PlainText; font.family: "monospace"; font.pixelSize: 13; color: "#1a5fd8" }
        Label {
            text: row.args; textFormat: Text.PlainText; font.family: "monospace"; font.pixelSize: 13; color: "#5f6368"
            elide: Text.ElideRight; width: Math.min(implicitWidth, Math.max(0, row.width - name.width))
        }
    }
    Label {
        visible: text !== ""; text: row.detail; textFormat: Text.PlainText; font.pixelSize: 12; color: "#80868b"
        width: row.width; elide: Text.ElideRight
    }
}
