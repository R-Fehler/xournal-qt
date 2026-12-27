// An entry of an AdaptiveMenu (qt/docs/features/adaptive-layout.md, "Menus").
// `offered` says whether the entry is there at all. (Not `visible`: every entry of a closed menu reads as invisible,
// and the sheet of the phone classes asks while the menu itself stays closed.) It is as tall as a finger needs in the
// touch profile (48), else 40. `detail`: a small grey second line under the name (a library's folder), in the menu as
// in the phone's sheet (MenuSheet reads it too).
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

MenuItem {
    id: control
    property bool offered: true
    /// A second line under the name ("": none)
    property string detail: ""
    visible: offered
    height: offered ? implicitHeight : 0
    readonly property int rowHeight: win.adaptive.minTarget
    implicitHeight: Math.max(rowHeight + (detail !== "" ? 14 : 0), implicitContentHeight + topPadding + bottomPadding,
                             implicitIndicatorHeight + topPadding + bottomPadding)
    verticalPadding: 6
    bottomPadding: detail !== "" ? 20 : 6
    Label {
        objectName: control.objectName !== "" ? control.objectName + "Detail" : ""
        visible: control.detail !== ""
        text: control.detail
        // under the name, past the icon
        x: control.leftPadding + (control.icon.source.toString() !== "" ? control.icon.width + control.spacing : 0)
        width: control.width - x - control.rightPadding
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 6
        elide: Text.ElideMiddle
        font.pixelSize: 11
        font.weight: Font.Normal
        color: "#6b6f75"
    }
}
