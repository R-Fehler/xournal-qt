// A page of the library with nothing in it: a picture, what is not there, and what puts something there. What is
// written inside comes below them (buttons).
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: empty
    property string iconName
    property alias text: title.text
    /// The objectName of the text
    property alias textName: title.objectName
    /// "": none
    property alias hint: hintLabel.text
    anchors.horizontalCenter: parent.horizontalCenter
    spacing: 10
    width: Math.min(parent.width - 40, 460)
    Image {
        Layout.alignment: Qt.AlignHCenter
        source: app.iconUrl(empty.iconName)
        sourceSize.width: 56; sourceSize.height: 56
        opacity: 0.5
    }
    Label {
        id: title
        Layout.fillWidth: true
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        font.pixelSize: 16
        color: "#5f6368"
    }
    Label {
        id: hintLabel
        visible: text !== ""
        Layout.fillWidth: true
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        color: "#80868b"
    }
}
