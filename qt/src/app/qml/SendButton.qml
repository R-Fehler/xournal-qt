// "Send": what is selected or marked goes to the active collection (qt/docs/features/collections.md). Held, right-clicked
// or while no collection is active: the choices (SendMenu, one per window). It has the collection's colour while one is
// active, which on a phone (no tab strip) is what shows it.
import QtQuick
import QtQuick.Controls

IconButton {
    id: button
    /// What is sent (CollectControl::send)
    property string what: "text"
    /// From the document beside
    property bool reference: false
    /// Sent, or the choices are open: a popup it is in closes
    signal done()
    iconName: "xqt-collect"
    icon.color: !enabled ? "#b0b0b0" : app.collect.active ? app.collect.color : "#303030"
    label: app.collect.active ? qsTr("Send to %1").arg(app.collect.name) : qsTr("Send to a collection…")
    tip: app.collect.active ? qsTr("Send to %1%2. Hold: somewhere else").arg(app.collect.name).arg(win.keyNote("collect"))
                            : qsTr("Send to a collection…")
    ownHold: true
    function choose() {
        sendMenu.openFor(button, button.what, button.reference)
        button.done()
    }
    onClicked: {
        if (!app.collect.active) {
            choose()
            return
        }
        app.collect.send(button.what, "active", "", button.reference)
        button.done()
    }
    onPressAndHold: choose()
    TapHandler {
        acceptedButtons: Qt.RightButton
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad  // not a finger: touch has no buttons (a touch pad has)
        onTapped: button.choose()
    }
}
