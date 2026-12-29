// xournal-qt: a key of the calculator (CalculatorPanel.qml): its face, and above it in their colours what SHIFT and ALPHA
// make of it. A tap presses it, holding it is SHIFT with it. Several can be touched at once (typing with two thumbs), and
// none takes the focus.
import QtQuick
import QtQuick.Window
import XournalQt.Canvas 1.0

Item {
    id: key
    /// Its entry of Calculator::keys()
    property var spec: ({})
    property string modifier: ""
    /// Shown instead of the face (the angle's unit)
    property string says: ""
    /// Only its face (the simple calculator): nothing above it, and holding it is a press
    property bool plain: false
    signal pressed(bool shifted)
    objectName: "calcKey_" + spec.id

    readonly property var fills: ({ function: "#e4e7eb", digit: "#ffffff", "delete": "#f5b78a", equals: "#1a73e8", shift: "#f6b93b", alpha: "#9b8bd0" })
    readonly property bool active: (spec.id === "shift" && modifier === "shift") || (spec.id === "alpha" && modifier === "alpha")
                                   || (spec.id === "hyp" && modifier === "hyp") || (spec.id === "rcl" && (modifier === "rcl" || modifier === "sto"))
    readonly property real labelHeight: plain ? 0 : Math.round(Math.min(22, height * 0.3))

    // What the text or the TeX of a face looks like
    component Face: Item {
        property string text
        property bool tex
        property real size
        property color color
        property bool bold
        property real room: 0  // (its height at most, a formula's; 0: any)
        implicitWidth: tex ? formula.implicitWidth : Math.ceil(says.implicitWidth)
        implicitHeight: tex ? formula.implicitHeight : Math.ceil(says.implicitHeight)
        FormulaView { id: formula; visible: parent.tex; tex: parent.tex ? parent.text : ""; pixelSize: parent.size; maxHeight: parent.room; color: parent.color; display: false; anchors.centerIn: parent }
        // (the font's own small sizes are sharper than a scaled one, on a screen of whole pixels)
        Text { id: says; visible: !parent.tex; text: parent.tex ? "" : parent.text; font.pixelSize: Math.max(1, Math.round(parent.size))
               renderType: Screen.devicePixelRatio % 1 === 0 ? Text.NativeRendering : Text.QtRendering; font.bold: parent.bold; color: parent.color; anchors.centerIn: parent }
    }

    Row {
        visible: !key.plain
        x: Math.round((parent.width - width) / 2)
        height: key.labelHeight
        spacing: 6
        Face {
            objectName: "shiftLabel"
            visible: (key.spec.shift || "") !== ""
            text: key.spec.shift || ""; tex: key.spec.shiftTex === true
            size: key.labelHeight * (tex ? 0.95 : 0.74)
            room: key.labelHeight
            color: "#a35f00"
            bold: key.modifier === "shift"
            anchors.verticalCenter: parent.verticalCenter
        }
        Face {
            visible: (key.spec.alpha || "") !== ""
            text: key.spec.alpha || ""; tex: key.spec.alphaTex === true
            size: key.labelHeight * (tex ? 1.0 : 0.78)
            room: key.labelHeight
            color: "#6a4fb3"
            bold: ["alpha", "sto", "rcl"].indexOf(key.modifier) >= 0
            anchors.verticalCenter: parent.verticalCenter
        }
    }
    Rectangle {
        id: face
        y: key.labelHeight
        width: parent.width
        height: parent.height - y
        radius: Math.min(10, height * 0.25)
        color: tap.pressed ? Qt.darker(fill, 1.15) : hover.hovered ? Qt.darker(fill, 1.04) : fill
        readonly property color fill: key.fills[key.spec.kind] || key.fills["function"]
        border.width: key.active ? 2 : 1
        border.color: key.active ? "#202124" : Qt.darker(fill, 1.12)
        Face {
            anchors.centerIn: parent
            text: key.says !== "" ? key.says : key.spec.face || ""
            tex: key.says === "" && key.spec.faceTex === true
            readonly property bool digit: key.spec.kind === "digit" || key.spec.kind === "equals"
            size: Math.min(face.height * (digit ? (tex ? 0.42 : text.length > 2 ? 0.42 : 0.56) : tex ? 0.46 : 0.38),
                           face.width * (text.length > 4 && !tex ? 0.24 : 0.4))
            bold: key.spec.kind === "shift" || key.spec.kind === "alpha"
            color: key.spec.kind === "equals" ? "#ffffff" : "#202124"
        }
    }
    HoverHandler { id: hover; acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad }
    TapHandler {
        id: tap
        gesturePolicy: TapHandler.ReleaseWithinBounds
        onTapped: key.pressed(false)
        onLongPressed: key.pressed(!key.plain)
    }
}
