// The mark of a page with a recording, at the bottom right of its thumbnail (the page list, the page grid)
import QtQuick

Rectangle {
    anchors.right: parent.right
    anchors.bottom: parent.bottom
    anchors.margins: 4
    width: 22
    height: 22
    radius: 11
    color: "#e6ffffff"
    border.width: 1
    border.color: "#40000000"
    Image {
        anchors.centerIn: parent
        source: app.iconUrl("xqt-volume")
        sourceSize.width: 14
        sourceSize.height: 14
    }
}
