// The tab of the active collection (qt/docs/features/collections.md): narrow and coloured, always beside Home, also while
// the collection is not open (a click opens it). In the tab strip's list its tab is left out. Closing it ends collecting.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import "Popups.js" as Popups

AbstractButton {
    id: tab
    objectName: "collectionTab"
    readonly property int index: app.collect.tab
    readonly property bool current: index >= 0 && index === app.currentTab && !app.homeVisible
    readonly property bool renaming: rename.active
    signal closeRequested(int index)
    visible: app.collect.active && (index >= 0 || !app.secondaryWindow)
    implicitWidth: renaming ? 260 : row.implicitWidth + 24
    hoverEnabled: true
    onClicked: app.collect.open()
    ToolTip.visible: hovered && !renaming && !menu.visible
    ToolTip.text: qsTr("Collecting in %1").arg(app.collect.name)
    ToolTip.delay: 600
    function startRename() {
        const info = app.tabRenameInfo(index)
        rename.extension = info.extension || ""
        rename.start(info.name || "", info.problem)
    }
    function close() {
        const at = index
        app.collect.stop()
        if (at >= 0) closeRequested(at)
    }
    TapHandler {
        acceptedButtons: Qt.RightButton
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad  // not a finger: touch has no buttons (a touch pad has)
        onTapped: function(point) { Popups.openAt(menu, point.position) }
    }
    TapHandler {
        id: hold
        enabled: !tab.renaming
        acceptedButtons: Qt.LeftButton
        onLongPressed: Popups.openAt(menu, hold.point.position)
    }
    AdaptiveMenu {
        id: menu
        objectName: "collectionTabMenu"
        title: app.collect.name
        titleShown: true
        property bool renameAfter: false
        onClosed: if (renameAfter) { renameAfter = false; tab.startRename() }
        onAboutToShow: tidyItem.offered = app.collect.hasCards(tab.index)
        AdaptiveMenuItem {
            id: tidyItem
            objectName: "collectionTidyItem"
            text: qsTr("Tidy up the cards")
            icon.source: app.iconUrl("xqt-tidy")
            onTriggered: { app.collect.open(); app.collect.tidyUp(tab.index) }
        }
        AdaptiveMenuItem {
            objectName: "collectionRenameItem"
            text: qsTr("Rename…")
            onTriggered: if (app.collect.open()) menu.renameAfter = true
        }
        AdaptiveMenuItem {
            objectName: "collectionStopItem"
            text: qsTr("Stop collecting here")
            onTriggered: app.collect.stop()
        }
        AdaptiveMenuItem {
            objectName: "collectionCloseItem"
            text: qsTr("Close")
            onTriggered: tab.close()
        }
    }
    background: Item {
        Rectangle {
            anchors.fill: parent
            anchors.topMargin: 5
            radius: 10
            color: tab.current ? "#ffffff" : app.collect.color
            opacity: tab.hovered && !tab.current ? 0.85 : 1
            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: parent.radius
                color: parent.color
            }
            Rectangle {  // (shown: white as the other tabs, with its colour along the top)
                visible: tab.current
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.leftMargin: 8
                anchors.rightMargin: 8
                height: 3
                radius: 1.5
                color: app.collect.color
            }
        }
    }
    contentItem: Item {
        RowLayout {
            id: row
            anchors.centerIn: parent
            anchors.verticalCenterOffset: 2
            width: tab.renaming ? parent.width : implicitWidth
            spacing: 4
            ToolButton {  // (an icon in a colour; not pressed itself)
                enabled: false
                background: null
                padding: 0
                implicitWidth: 20
                implicitHeight: 20
                icon.source: app.iconUrl("xqt-collect")
                icon.width: 20
                icon.height: 20
                icon.color: tab.current ? app.collect.color : "#ffffff"
                display: AbstractButton.IconOnly
            }
            Label {
                objectName: "collectionTabTitle"
                visible: tab.current && !tab.renaming
                Layout.maximumWidth: 160
                text: app.collect.name
                elide: Text.ElideMiddle
                color: "#202124"
                font.weight: Font.DemiBold
            }
            InlineRename {
                id: rename
                objectName: "collectionRename"
                visible: active
                Layout.fillWidth: true
                check: function(name) { return app.tabRenameProblem(tab.index, name) }
                onAccepted: function(name) { app.renameTab(tab.index, name) }
            }
            ToolButton {
                objectName: "collectionTabClose"
                visible: tab.current && !tab.renaming
                implicitWidth: win.adaptive.touchProfile ? win.adaptive.minTarget : 36
                implicitHeight: implicitWidth
                icon.source: app.iconUrl("xqt-close")
                icon.width: 16
                icon.height: 16
                icon.color: "#5f6368"
                display: AbstractButton.IconOnly
                onClicked: tab.close()
            }
        }
    }
}
