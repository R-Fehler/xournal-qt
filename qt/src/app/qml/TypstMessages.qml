// What the compiler says about a Typst file (qt/docs/features/typst.md, "Errors"): how it went in a line, and the errors
// and warnings below it. A tap on one goes to its place in the source. Nothing to say: it is not there.
// Above them, packages that are not on this machine ("Packages"): the list and where they would come from, and nothing
// is downloaded before "Download".
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Rectangle {
    id: messages
    objectName: "typstMessages"
    /// TypstDocument
    property var document
    /// An error or warning was tapped (its place in document.diagnostics)
    signal chosen(int index)

    readonly property string state_: document ? document.state : ""
    readonly property int errors: document ? document.errorCount : 0
    readonly property int warnings: document ? document.warningCount : 0
    readonly property bool bad: state_ === "errors" || state_ === "stopped"
    readonly property string packages_: document ? document.packagesState : ""
    /// There is a line to say about how it went
    readonly property bool said: document !== null && document !== undefined
             && (errors + warnings > 0 || state_ === "stopped" || state_ === "missing" || document.slow)
    visible: said || packages_ !== ""
    /// The list is open (closed by hand: only the line, until it is opened again)
    property bool open: true
    implicitHeight: visible ? column.implicitHeight : 0
    color: state_ === "missing" ? "#f1f3f4" : bad ? "#fdecea" : warnings > 0 ? "#fef7e0" : "#f1f3f4"
    clip: true
    Hairline { width: parent.width; color: "#d5d8dc" }

    ColumnLayout {
        id: column
        anchors.fill: parent
        spacing: 0
        Rectangle {
            id: packages
            objectName: "typstPackages"
            visible: messages.packages_ !== ""
            Layout.fillWidth: true
            implicitHeight: packageColumn.implicitHeight + 16
            color: "#e8f0fe"
            readonly property var d: messages.document
            readonly property var downloadable: d ? d.downloadablePackages : []
            readonly property var others: d ? d.otherPackages : []
            ColumnLayout {
                id: packageColumn
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 8
                anchors.leftMargin: 12
                spacing: 4
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                    color: "#174ea6"
                    text: {
                        if (messages.packages_ === "downloading")
                            return qsTr("Downloading packages… %1 of %2").arg(packages.d.packagesDone).arg(packages.d.packagesTotal)
                        if (messages.packages_ === "failed") return packages.d.packagesMessage
                        const n = packages.downloadable.length + packages.others.length
                        return n === 1 ? qsTr("This document needs a package that is not on this computer.")
                                       : qsTr("This document needs %1 packages that are not on this computer.").arg(n)
                    }
                }
                Label {
                    objectName: "typstPackageList"
                    Layout.fillWidth: true
                    visible: messages.packages_ !== "downloading"
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    font.pixelSize: 13
                    font.family: "monospace"
                    color: "#3c4043"
                    text: packages.downloadable.join("\n")
                }
                Label {
                    Layout.fillWidth: true
                    visible: packages.downloadable.length > 0 && messages.packages_ === "asking"
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    font.pixelSize: 12
                    color: "#5f6368"
                    text: qsTr("From https://packages.typst.org/preview/, Typst's package list, into %1. Packages are code: download only what you expect this document to use.")
                          .arg(packages.d && packages.d.downloadedPackageFolder !== "" ? packages.d.downloadedPackageFolder : qsTr("Typst's package folder"))
                }
                // Others ("@local/…"): from a tag of a Git repository, or by hand
                Label {
                    objectName: "typstOtherPackages"
                    Layout.fillWidth: true
                    Layout.topMargin: packages.downloadable.length > 0 ? 6 : 0
                    visible: packages.others.length > 0 && messages.packages_ !== "downloading"
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    font.pixelSize: 12
                    color: "#5f6368"
                    text: qsTr("Not in Typst's package list. If it is in a public Git repository with a tag for its version (v1.2.3 or 1.2.3), give its address. Or put it by hand into %1/<namespace>/<name>/<version>.")
                          .arg(packages.d ? packages.d.localPackageFolder : "")
                }
                Repeater {
                    model: packages.others
                    ColumnLayout {
                        id: other
                        required property string modelData
                        required property int index
                        visible: messages.packages_ !== "downloading"
                        Layout.fillWidth: true
                        spacing: 2
                        function get() {
                            if (repository.text.trim() !== "")
                                packages.d.downloadFromRepository(modelData, repository.text)
                        }
                        Label {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            font.pixelSize: 13
                            font.family: "monospace"
                            color: "#3c4043"
                            text: other.modelData
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 4
                            TextField {
                                id: repository
                                objectName: "typstPackageRepository" + other.index
                                Layout.fillWidth: true
                                font.pixelSize: 13
                                placeholderText: "https://github.com/owner/name"
                                inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoAutoUppercase
                                selectByMouse: true
                                text: packages.d ? packages.d.rememberedRepository(other.modelData) : ""
                                onAccepted: other.get()
                            }
                            Button {
                                objectName: "typstPackageGet" + other.index
                                enabled: repository.text.trim() !== ""
                                focusPolicy: Qt.NoFocus
                                text: qsTr("Get")
                                onClicked: other.get()
                            }
                        }
                    }
                }
                RowLayout {
                    Layout.alignment: Qt.AlignRight
                    visible: messages.packages_ !== "downloading"
                    spacing: 4
                    Button {
                        objectName: "typstPackagesNotNow"
                        flat: true
                        focusPolicy: Qt.NoFocus
                        text: qsTr("Not now")
                        onClicked: packages.d.dismissPackages()
                    }
                    Button {
                        objectName: "typstPackagesDownload"
                        visible: packages.downloadable.length > 0
                        highlighted: true
                        focusPolicy: Qt.NoFocus
                        text: messages.packages_ === "failed" ? qsTr("Try again")
                              : packages.downloadable.length === 1 ? qsTr("Download") : qsTr("Download all %1").arg(packages.downloadable.length)
                        onClicked: packages.d.downloadPackages()
                    }
                }
            }
        }
        RowLayout {
            visible: messages.said
            Layout.fillWidth: true
            Layout.minimumHeight: 40
            Layout.leftMargin: 12
            Layout.rightMargin: 4
            spacing: 4
            Label {
                objectName: "typstState"
                Layout.fillWidth: true
                Layout.topMargin: 6
                Layout.bottomMargin: 6
                wrapMode: Text.Wrap
                color: messages.bad ? "#8c1d18" : "#3c4043"
                font.pixelSize: 13
                font.weight: Font.DemiBold
                text: {
                    const d = messages.document
                    if (!d) return ""
                    if (d.slow) return qsTr("Making the pages…")
                    if (messages.state_ === "missing") return qsTr("Typst is not available here: the text can be edited, but there are no pages. %1").arg(d.message)
                    if (messages.state_ === "stopped") return d.message
                    const parts = []
                    if (messages.errors > 0) parts.push(messages.errors === 1 ? qsTr("1 error") : qsTr("%1 errors").arg(messages.errors))
                    if (messages.warnings > 0) parts.push(messages.warnings === 1 ? qsTr("1 warning") : qsTr("%1 warnings").arg(messages.warnings))
                    return parts.join(", ")
                }
            }
            Button {
                objectName: "typstStop"
                visible: messages.document ? messages.document.slow : false
                flat: true
                focusPolicy: Qt.NoFocus
                text: qsTr("Stop")
                onClicked: messages.document.stop()
            }
            Button {
                objectName: "typstAgain"
                visible: messages.state_ === "stopped" && !messages.document.slow
                flat: true
                focusPolicy: Qt.NoFocus
                text: qsTr("Try again")
                onClicked: messages.document.refresh()
            }
            IconButton {
                objectName: "typstMessagesOpen"
                visible: messages.errors + messages.warnings > 0
                implicitWidth: 40
                implicitHeight: 40
                focusPolicy: Qt.NoFocus
                iconName: messages.open ? "xqt-chevron-down" : "xqt-chevron-up"
                tip: messages.open ? qsTr("Hide the list") : qsTr("Show the list")
                onClicked: messages.open = !messages.open
            }
        }
        ListView {
            id: list
            objectName: "typstDiagnostics"
            visible: messages.open && count > 0
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: visible ? contentHeight : 0
            implicitHeight: contentHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: messages.document ? messages.document.diagnostics : []
            ScrollBar.vertical: ScrollBar {}
            delegate: ItemDelegate {
                id: row
                required property int index
                required property var modelData
                objectName: "typstDiagnostic" + index
                width: list.width
                focusPolicy: Qt.NoFocus
                topPadding: 6
                bottomPadding: 6
                leftPadding: 12
                rightPadding: 12
                onClicked: messages.chosen(index)
                contentItem: RowLayout {
                    spacing: 8
                    Rectangle {
                        Layout.alignment: Qt.AlignTop
                        Layout.topMargin: 5
                        width: 8; height: 8; radius: 4
                        color: row.modelData.error ? "#d93025" : "#f29900"
                    }
                    Label {
                        Layout.alignment: Qt.AlignTop
                        visible: row.modelData.line > 0
                        text: (row.modelData.file !== "" ? row.modelData.file + " " : "") + row.modelData.line
                        color: "#5f6368"
                        font.pixelSize: 13
                    }
                    Label {
                        Layout.fillWidth: true
                        Layout.alignment: Qt.AlignTop
                        wrapMode: Text.Wrap
                        font.pixelSize: 13
                        textFormat: Text.PlainText
                        text: row.modelData.message + (row.modelData.hints !== "" ? "\n" + row.modelData.hints : "")
                    }
                }
            }
        }
    }
}
