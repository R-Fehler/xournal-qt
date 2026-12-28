// The recordings of the document in a dialog (RecordingList.qml): from the record button's menu, where the sidebar with its
// Recordings tab may not be there (full screen, a phone).
import QtQuick
import QtQuick.Controls

AdaptiveDialog {
    id: dlg
    objectName: "recordingsDialog"
    title: qsTr("Recordings")
    kind: "form"
    preferredWidth: 460
    closeButton: true
    footer: DialogButtonBox {
        Button { text: qsTr("Close"); flat: true; DialogButtonBox.buttonRole: DialogButtonBox.RejectRole }
    }
    RecordingList {
        objectName: "recordingsDialogList"
        width: dlg.availableWidth
        implicitHeight: Math.max(60, contentHeight)
        active: dlg.visible
        interactive: false  // (the dialog scrolls)
        onPagePicked: dlg.close()
    }
}
