// xournal-qt: the document's mode, one button that cycles ink → text on the page → read only (win.modes.docMode;
// qt/docs/features/zen.md; the author, 2026-12-17: "only have one item in the pill that cycles to save space"). In the
// view pill and, on a phone, in the page pill beside the page number (2026-12-22: "the phone layout needs the mode
// switcher as well, maybe besides the page count in the pill?"). Its ring and icon take the mode's colour.
import QtQuick

IconButton {
    readonly property string mode: win.modes.docMode
    iconName: mode === "ink" ? "xopp-tool-pencil" : mode === "text" || mode === "write" ? "xqt-page-text"
            : mode === "review" ? "xqt-file-pen" : "xqt-eye"
    label: win.modes.docModeName(mode)
    tip: qsTr("%1: a tap, the next mode (also the Zen dot held)").arg(win.modes.docModeName(mode))
    implicitWidth: 40; implicitHeight: 40
    icon.width: 20; icon.height: 20
    icon.color: win.modes.docModeColor(mode)
    background: Rectangle {
        anchors.centerIn: parent
        width: 34; height: 34; radius: 17
        color: "#ffffff"
        border.width: 1
        border.color: win.modes.docModeEdge(parent.mode)
    }
    onClicked: win.modes.cycleDocMode()
}
