// The size and the colour of a text in Markdown (qt/docs/features/md-editor.md, "Size and colour of a text"): the sizes in
// points (a text on a page: its own font size, all of it; in a .md: the selected words') and the palette's colours, each a tap (`formatRequested`), and "Normal" for the text's own again. It stays
// open, so a text can get both. The text keeps the keys. What is at the cursor (`format`) is ringed. In the phone
// classes it is a bottom sheet, elsewhere it opens below its button.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Popup {
    id: popup
    onOpenedChanged: win.takeBack(opened)
    signal formatRequested(string action, string arg)
    /// The button it opens at, and the edge of the window its bar is at (it opens towards the page)
    property Item owner: null
    property string edge: "top"
    /// What is at the cursor: {color, size, …} (md::format::State)
    property var format: ({})
    /// The names of its items start with this (the bar beside the page: "panel")
    property string namePrefix: ""
    function named(n) { return namePrefix === "" ? n : namePrefix + n.charAt(0).toUpperCase() + n.slice(1) }

    /// The sizes offered (points). Any other can be written into the tag
    readonly property var sizes: (onPage ? [5, 6, 7] : []).concat([8, 9, 10, 11, 12, 14, 16, 18, 20, 24, 28, 36, 48])
    /// A text on a page has a font size of its own (`format.boxSize`); a .md has not
    readonly property bool onPage: format.boxSize !== undefined
    /// Without the sizes (the editor beside the page has a field for the size)
    property bool sizesShown: true
    /// The palette chosen in Settings and in the tools' editors
    readonly property var palette: {
        const ps = app.colorPalettes
        for (let i = 0; i < ps.length; ++i) if (ps[i].id === app.colorPalette) return ps[i]
        return ps.length > 0 ? ps[0] : null
    }
    readonly property string currentSize: format.size
        || (onPage && format.boxSize !== format.normalSize ? String(format.boxSize) : "")
    readonly property string currentColor: format.color || ""

    readonly property bool asSheet: win.layout.phoneLayout
    parent: asSheet ? Overlay.overlay : owner
    modal: false  // (the text goes on being written)
    focus: false
    x: asSheet ? win.insets.sheetX : !owner ? 0 : edge === "right" ? -width - 8 : edge === "left" ? owner.width + 8 : 0
    y: asSheet ? win.insets.sheetBottom - height : !owner ? 0 : edge === "bottom" ? -height - 8 : edge === "top" ? owner.height : 0
    width: asSheet ? win.insets.sheetWidth : 332
    margins: asSheet ? 0 : 8
    padding: 12
    bottomPadding: asSheet ? 12 + win.insets.sheetBottomPadding : 12
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
    background: Rectangle {
        color: "#ffffff"
        radius: popup.asSheet ? 16 : 12
        border.width: 1
        border.color: "#d5d8dc"
    }
    Shortcut { sequence: "Back"; enabled: popup.opened; onActivated: popup.close() }  // (Android's back key)

    component Heading: Label {
        color: "#5f6368"
        font.pixelSize: 13
    }
    /// A size, or "Normal"
    component Choice: AbstractButton {
        id: choice
        property bool current: false
        focusPolicy: Qt.NoFocus
        implicitHeight: win.adaptive.touchProfile ? 40 : 34
        implicitWidth: Math.max(win.adaptive.touchProfile ? 44 : 40, choiceText.implicitWidth + 18)
        contentItem: Label {
            id: choiceText
            text: choice.text
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            color: choice.current ? Material.accentColor : "#303030"
        }
        background: Rectangle {
            radius: 8
            color: choice.pressed ? "#e8e8e8" : choice.current ? "#e0e3f5" : "#f3f4f6"
        }
    }

    contentItem: ColumnLayout {
        spacing: 6
        Heading {
            visible: popup.sizesShown
            text: popup.onPage ? qsTr("Size of the whole text (points)") : qsTr("Size (points)")
        }
        Flow {
            visible: popup.sizesShown
            Layout.fillWidth: true
            spacing: 4
            Choice {
                objectName: popup.named("mdSizeNormal")
                text: qsTr("Normal")
                current: popup.currentSize === ""
                onClicked: popup.formatRequested("textSize", "")
            }
            Repeater {
                model: popup.sizes
                delegate: Choice {
                    required property int modelData
                    objectName: popup.named("mdSize_") + modelData
                    text: modelData
                    current: popup.currentSize === String(modelData)
                    onClicked: popup.formatRequested("textSize", String(modelData))
                }
            }
        }
        Heading { text: qsTr("Color"); Layout.topMargin: 4 }
        Grid {
            id: colors
            Layout.fillWidth: true
            columns: 4
            Repeater {
                model: popup.palette ? popup.palette.roles : []
                delegate: AbstractButton {
                    id: cell
                    required property var modelData
                    objectName: popup.named("mdColor_") + modelData.key
                    readonly property bool current: popup.currentColor !== "" && Qt.colorEqual(popup.currentColor, modelData.ink)
                    width: colors.width / 4
                    height: 52
                    focusPolicy: Qt.NoFocus
                    Accessible.name: modelData.name
                    onClicked: popup.formatRequested("textColor", String(modelData.ink))
                    contentItem: Item {
                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 2
                            width: 34; height: 26; radius: 8
                            color: "#ffffff"
                            border.width: cell.current ? 3 : 1
                            border.color: cell.current ? Material.accentColor : "#c9ccd1"
                            Label {
                                anchors.centerIn: parent
                                text: "A"
                                font.bold: true
                                font.pixelSize: 16
                                color: cell.modelData.ink
                            }
                        }
                        Label {
                            y: 30
                            width: parent.width
                            horizontalAlignment: Text.AlignHCenter
                            text: cell.modelData.name
                            elide: Text.ElideRight
                            font.pixelSize: 10
                            color: cell.current ? Material.accentColor : "#5f6368"
                        }
                    }
                }
            }
        }
        Choice {
            objectName: popup.named("mdColorNormal")
            text: qsTr("Normal")
            current: popup.currentColor === ""
            onClicked: popup.formatRequested("textColor", "")
        }
    }
}
