// The source beside its pages, the source alone, or the pages alone (qt/docs/features/source-editor.md, "Source and
// pages"): one button that goes through them, in the view pill and, where the source covers that, on the source itself.
import QtQuick

IconButton {
    id: button
    readonly property string view: win.modes.shownSourceView
    readonly property string next: win.modes.nextSourceView()
    readonly property var names: ({ both: qsTr("Source and pages"), source: qsTr("Source only"), pages: qsTr("Pages only") })
    visible: win.modes.sourceViewOffered
    iconName: view === "both" ? "xqt-columns" : view === "source" ? "xqt-code" : "xqt-page-text"
    label: names[view]
    tip: qsTr("%1 - tap: %2").arg(names[view]).arg(names[next]) + win.keyNote("sourceView")
    implicitWidth: 40; implicitHeight: 40
    icon.width: 20; icon.height: 20
    focusPolicy: Qt.NoFocus
    onClicked: win.modes.cycleSourceView()
}
