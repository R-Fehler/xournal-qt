// The quick switcher (qt/docs/features/library.md, "Going to a document or a library"): one field over the open
// documents, the recent ones, every document of every library and the libraries (app.quickSwitch). Up and Down choose,
// Enter goes there, Esc closes; a tap goes there at once. In the middle of a window, on a phone a sheet from the bottom.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

AdaptiveDialog {
    id: switcher
    objectName: "quickSwitcher"
    title: picking ? pickTitle : qsTr("Go to")
    kind: "question"
    fillBody: true
    preferredWidth: 620
    preferredHeight: 620
    closeButton: true

    /// Asked for a document instead of going to it (pick())
    property var picking: null
    property string pickTitle: ""
    /// The same list to choose a document from: `picked(path)`
    function pick(title, picked) {
        pickTitle = title
        picking = picked
        open()
    }
    onClosed: picking = null
    /// What was chosen with the arrows: it stays chosen when the documents read from the disk come into the list
    property string chosenPath: ""
    onAboutToShow: {
        field.text = ""
        app.prepareQuickSwitch()
        choose(0)
    }
    onOpened: field.forceActiveFocus()

    function choose(row) {
        list.currentIndex = list.count > 0 ? Math.max(0, Math.min(list.count - 1, row)) : -1
        chosenPath = row > 0 ? app.quickSwitch.pathAt(list.currentIndex) : ""
        if (list.currentIndex === 0) list.positionViewAtBeginning()
        else if (list.currentIndex > 0) list.positionViewAtIndex(list.currentIndex, ListView.Contain)
    }
    function goTo(row) {
        if (row < 0 || row >= list.count) return
        if (picking) {
            const picked = picking, path = app.quickSwitch.pathAt(row)
            if (path === "" || app.quickSwitch.isLibrary(row)) return  // (not saved yet, or no document)
            close()
            picked(path)
            return
        }
        // (closed first: the page has the keys again, and a dialog the document asks with is in front)
        close()
        app.openQuickSwitch(row)
    }
    Connections {
        target: app.quickSwitch
        enabled: switcher.visible
        // (filtered anew, or more documents came)
        function onCountChanged() { switcher.choose(Math.max(0, app.quickSwitch.rowOf(switcher.chosenPath))) }
    }

    ColumnLayout {
        width: parent.width
        height: parent.height
        spacing: 8
        TextField {
            id: field
            objectName: "quickSwitcherField"
            Layout.fillWidth: true
            Layout.topMargin: 8  // (the placeholder moves up onto its frame)
            placeholderText: qsTr("Name or folder")
            Accessible.name: switcher.picking ? switcher.pickTitle : qsTr("Go to a document or library")
            selectByMouse: true
            inputMethodHints: Qt.ImhNoPredictiveText
            onTextChanged: {
                switcher.chosenPath = ""  // (the best match is chosen while one types)
                app.quickSwitch.query = text
            }
            onAccepted: switcher.goTo(list.currentIndex)
            Keys.onPressed: function(event) {
                const page = Math.max(1, Math.floor(list.height / switcher.rowHeight) - 1)
                if (event.key === Qt.Key_Down) switcher.choose(list.currentIndex + 1)
                else if (event.key === Qt.Key_Up) switcher.choose(list.currentIndex - 1)
                else if (event.key === Qt.Key_PageDown) switcher.choose(list.currentIndex + page)
                else if (event.key === Qt.Key_PageUp) switcher.choose(list.currentIndex - page)
                else return
                event.accepted = true
            }
        }
        ListView {
            id: list
            objectName: "quickSwitcherList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: app.quickSwitch
            ScrollBar.vertical: ScrollBar {}
            TouchpadMomentum { flickable: list }
            section.property: "group"
            section.delegate: Label {
                required property string section
                objectName: "quickSwitcherSection"
                width: list.width
                topPadding: 10
                bottomPadding: 4
                leftPadding: 8
                elide: Text.ElideRight
                font.pixelSize: 12
                font.weight: Font.DemiBold
                color: "#5f6368"
                text: section === "open" ? qsTr("Open") : section === "recent" ? qsTr("Recent")
                    : section === "document" ? qsTr("In the libraries") : qsTr("Libraries")
            }
            delegate: SwitchRow {}
            Label {
                objectName: "quickSwitcherEmpty"
                visible: list.count === 0
                width: list.width
                topPadding: 24
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                color: "#6b6f75"
                text: app.quickSwitch.reading ? qsTr("Reading the libraries…") : qsTr("Nothing has this name")
            }
        }
    }
    readonly property int rowHeight: Math.max(44, minTarget)

    component SwitchRow: AbstractButton {
        id: row
        required property int index
        required property string group
        required property string name
        required property string place
        required property string kind
        required property bool modified
        objectName: "quickSwitcherRow"
        width: ListView.view ? ListView.view.width : 0
        height: Math.max(switcher.rowHeight, contentItem.implicitHeight + 12)
        focusPolicy: Qt.NoFocus  // (the field keeps the keys)
        readonly property bool chosen: ListView.isCurrentItem
        Accessible.name: place !== "" ? name + ", " + place : name
        onClicked: switcher.goTo(index)
        background: Rectangle {
            radius: 8
            color: row.pressed ? "#d5d8dc" : row.chosen ? "#e0e3f5" : row.hovered ? "#f1f3f4" : "transparent"
        }
        contentItem: RowLayout {
            spacing: 10
            Image {
                Layout.leftMargin: 8
                source: app.iconUrl(row.kind === "library" ? "xqt-library" : row.kind === "folder" ? "xqt-folder"
                                    : row.kind === "md" ? "xqt-markdown" : row.kind === "image" ? "xqt-file-image"
                                    : row.kind === "text" || row.kind === "typst" ? "xqt-file-code" : row.kind === "pdf" ? "xqt-file-text"
                                    : row.kind === "other" ? "xqt-file" : "xqt-notebook-pen")
                sourceSize.width: 18
                sourceSize.height: 18
            }
            // The name has the whole width, its folder is below it
            ColumnLayout {
                Layout.fillWidth: true
                Layout.rightMargin: 8
                spacing: 1
                Label {
                    objectName: "quickSwitcherName"
                    Layout.fillWidth: true
                    // (without the .xopp every note has, as on the cards)
                    text: (row.modified ? "● " : "") + row.name.replace(/\.(xopp|xoj)$/i, "")
                    wrapMode: Text.Wrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                    color: "#202124"
                }
                Label {
                    objectName: "quickSwitcherPlace"
                    Layout.fillWidth: true
                    visible: text !== ""
                    text: row.place
                    elide: Text.ElideLeft
                    font.pixelSize: 12
                    color: "#5f6368"
                }
            }
        }
    }
}
