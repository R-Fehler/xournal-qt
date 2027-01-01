// A text changed here and on the server: each place where both differ, with Mine, Server's or Both (GitSheet.qml). What only
// one side changed is taken already.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ColumnLayout {
    id: view
    required property var host
    readonly property var git: host.git
    readonly property var pieces: git.pieces
    /// The choice for each piece: "mine", "theirs", "both"
    property var choices: ({})
    readonly property int open: pieces.filter(function(p, i) { return p.conflict && choices[i] === undefined }).length
    onPiecesChanged: choices = ({})
    function choose(i, what) {
        const now = Object.assign({}, choices)
        now[i] = what
        choices = now
    }
    function result() {
        let all = ""
        for (let i = 0; i < pieces.length; ++i) {
            const p = pieces[i]
            if (!p.conflict) { all += p.same; continue }
            const mine = choices[i] !== "theirs" ? p.mine : ""
            const theirs = choices[i] !== "mine" ? p.theirs : ""
            all += mine + (mine !== "" && theirs !== "" && !mine.endsWith("\n") ? "\n" : "") + theirs
        }
        return all
    }
    /// The first and last lines of a longer text
    function shortened(text) {
        const lines = text.replace(/\n$/, "").split("\n")
        return lines.length <= 7 ? lines.join("\n") : lines.slice(0, 3).concat(["⋯  " + qsTr("%1 lines").arg(lines.length - 6)], lines.slice(-3)).join("\n")
    }
    spacing: 8
    Label { Layout.fillWidth: true; elide: Text.ElideMiddle; font.pixelSize: 16; font.weight: Font.DemiBold; text: view.host.page.title || "" }
    Label {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        font.pixelSize: 13
        color: "#5f6368"
        text: qsTr("What was changed in one place only is put together already. Choose for the others; the text can be edited afterwards as always.")
    }
    component Words: Text {
        font.family: app.editor.font
        font.pixelSize: app.editor.fontSize
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        color: "#202124"
    }
    component Side: Rectangle {
        id: side
        property string heading
        property string words
        property bool taken
        property bool dropped
        property color tint
        Layout.fillWidth: true
        Layout.fillHeight: true
        implicitHeight: sideColumn.implicitHeight + 16
        radius: 6
        color: dropped ? "#f4f5f7" : tint
        border { width: taken ? 2 : 1; color: taken ? "#1a73e8" : "#dfe2e6" }
        ColumnLayout {
            id: sideColumn
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 8 }
            spacing: 4
            Label { font.pixelSize: 11; font.weight: Font.DemiBold; color: "#5f6368"; text: side.heading }
            Words { Layout.fillWidth: true; opacity: side.dropped ? 0.45 : 1; text: side.words === "" ? "" : side.words.replace(/\n$/, "") }
            Label { visible: side.words === ""; font.pixelSize: 12; font.italic: true; color: "#5f6368"; text: qsTr("(removed)") }
        }
    }
    ListView {
        id: list
        objectName: "gitPieces"
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        spacing: 8
        boundsBehavior: Flickable.StopAtBounds
        cacheBuffer: 2000
        model: view.pieces
        ScrollBar.vertical: ScrollBar {}
        TouchpadMomentum { flickable: list }
        delegate: ColumnLayout {
            id: piece
            required property var modelData
            required property int index
            readonly property string choice: view.choices[index] || ""
            width: list.width - 12
            spacing: 6
            Words {
                Layout.fillWidth: true
                Layout.leftMargin: 9
                visible: !piece.modelData.conflict
                color: "#6b6f75"
                text: piece.modelData.conflict ? "" : view.shortened(piece.modelData.same)
            }
            GridLayout {
                Layout.fillWidth: true
                visible: piece.modelData.conflict
                columns: view.width < 560 ? 1 : 2
                uniformCellWidths: true
                Side { heading: qsTr("MINE"); words: piece.modelData.mine || ""; tint: "#eef4fe"; taken: piece.choice === "mine" || piece.choice === "both"; dropped: piece.choice === "theirs" }
                Side { heading: qsTr("THE SERVER'S"); words: piece.modelData.theirs || ""; tint: "#fdf3e7"; taken: piece.choice === "theirs" || piece.choice === "both"; dropped: piece.choice === "mine" }
            }
            Row {
                visible: piece.modelData.conflict
                spacing: 4
                Repeater {
                    model: [["mine", qsTr("Mine")], ["theirs", qsTr("The server's")], ["both", qsTr("Both")]]
                    Button {
                        required property var modelData
                        objectName: "gitPiece" + piece.index + modelData[0]
                        text: modelData[1]
                        flat: piece.choice !== modelData[0]
                        highlighted: piece.choice === modelData[0]
                        onClicked: view.choose(piece.index, modelData[0])
                    }
                }
            }
        }
    }
    RowLayout {
        Layout.fillWidth: true
        Label {
            Layout.fillWidth: true
            color: "#5f6368"
            font.pixelSize: 13
            text: view.open > 0 ? qsTr("%n place(s) left", "", view.open) : ""
        }
        Button {
            objectName: "gitUseResult"
            highlighted: true
            enabled: view.open === 0 && view.pieces.length > 0
            text: qsTr("Use this text")
            onClicked: { view.git.chooseText(view.host.page.path, view.result()); view.host.back() }
        }
    }
}
