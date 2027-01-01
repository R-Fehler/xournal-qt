// What a commit changed in a file, or what was changed since the last one: a text line by line, as in the source editor's
// list of changes (qt/docs/features/text-changes.md); other files can be opened as they were (GitSheet.qml).
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import XournalQt.Shell

ColumnLayout {
    id: view
    required property var host
    required property var asks
    readonly property var git: host.git
    readonly property var page: host.page
    readonly property string commit: page.commit || ""
    readonly property var two: git.compared
    readonly property bool ready: two.path !== undefined && two.path === page.path && two.commit === commit
    readonly property bool roomForTwo: width >= 700
    spacing: 6

    onReadyChanged: fill()
    Component.onCompleted: fill()
    function fill() { if (ready && two.text) rows.compareTexts(two.before, two.after, two.name) }
    ChangeRows { id: rows; beside: view.roomForTwo && app.editor.changesBeside }

    RowLayout {
        Layout.fillWidth: true
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 0
            Label { objectName: "gitCompareName"; Layout.fillWidth: true; elide: Text.ElideMiddle; font.pixelSize: 16; font.weight: Font.DemiBold; text: view.page.title || "" }
            Label {
                objectName: "gitCompareAbout"
                Layout.fillWidth: true
                elide: Text.ElideRight
                font.pixelSize: 12
                color: "#6b6f75"
                text: view.commit === "" ? qsTr("Since the last commit") : (view.page.about || "") + " · " + view.host.ago(view.page.when)
                                          + (view.ready && view.two.from ? " · " + qsTr("renamed from %1").arg(view.two.from) : "")
            }
        }
        Label {
            objectName: "gitCompareSum"
            visible: view.ready && view.two.text
            textFormat: Text.StyledText
            font.pixelSize: 13
            text: "<font color='#0b6b2c'>+" + rows.added + "</font>&nbsp;&nbsp;<font color='#b3261e'>−" + rows.removed + "</font>"
        }
        IconButton {
            visible: view.roomForTwo && view.ready && view.two.text
            implicitWidth: 40; implicitHeight: 40
            icon.width: 20; icon.height: 20
            iconName: "xqt-columns"
            checked: app.editor.changesBeside
            label: qsTr("Side by side"); tip: qsTr("Old and new side by side")
            onClicked: app.editor.changesBeside = !app.editor.changesBeside
        }
    }
    Flow {
        Layout.fillWidth: true
        spacing: 4
        Button {
            objectName: "gitOpenVersion"
            visible: view.ready && view.commit !== "" && view.two.hasAfter
            flat: true
            text: qsTr("Open this version")
            onClicked: { view.host.close(); view.git.openVersion(view.commit, view.page.path) }
        }
        Button {
            objectName: "gitOpenBefore"
            visible: view.ready && view.two.hadBefore && (!view.two.text || view.commit === "")
            flat: true
            text: view.commit === "" ? qsTr("Open the last commit's version") : qsTr("Open the version before")
            onClicked: { view.host.close(); view.git.openVersion(view.commit === "" ? view.host.repo.head : view.commit, view.page.path, view.commit !== "") }
        }
        Button {
            objectName: "gitRestore"
            visible: view.ready && view.commit !== "" && view.two.hasAfter
            enabled: !view.host.working
            flat: true
            text: qsTr("Restore this version…")
            onClicked: view.asks.askRestore(view.commit, view.page.path, view.page.title, view.page.now || "")
        }
        Button {
            objectName: "gitDiscardOne"
            visible: view.commit === ""
            enabled: !view.host.working
            flat: true
            text: qsTr("Discard the changes…")
            onClicked: view.asks.askDiscard([{ path: view.page.path, name: view.page.title, kind: view.page.kind }], function() { view.host.back() })
        }
    }

    FontMetrics { id: letters; font.family: app.editor.font; font.pixelSize: app.editor.fontSize }
    Rectangle {
        Layout.fillWidth: true
        Layout.fillHeight: true
        border.color: "#dfe2e6"
        ListView {
            id: list
            objectName: "gitCompareList"
            anchors.fill: parent
            anchors.margins: 1
            visible: view.ready && view.two.text
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            cacheBuffer: 400
            model: rows
            ScrollBar.vertical: ScrollBar {}
            TouchpadMomentum { flickable: list }
            delegate: ChangeLine {
                width: list.width
                two: rows.beside
                narrow: view.width < 560
                namePrefix: "git"
                textFont: letters.font
                numberWidth: letters.advanceWidth("0") * 4 + 6
                onUnfolded: rows.unfold(index)
            }
        }
        BusyIndicator { anchors.centerIn: parent; visible: !view.ready; running: visible }
        Label {
            objectName: "gitNotText"
            anchors.centerIn: parent
            width: Math.min(420, parent.width - 40)
            visible: view.ready && (!view.two.text || rows.changes === 0)
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            color: "#5f6368"
            text: view.ready && view.two.text ? qsTr("The text is the same.")
                  : qsTr("This file is not text, so its changes cannot be shown line by line. Open its versions to look at them.")
        }
    }
}
