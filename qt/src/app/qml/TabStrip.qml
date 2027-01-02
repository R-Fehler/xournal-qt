// Tab strip: the home tab (library, recent documents), one tab per open document (touch sized), close buttons, "+"
// for a new document. A double click with the mouse on the shown tab's title, or "Rename…" in a tab's menu (right
// click, or press and hold), edits its name in place (qt/rename).
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import "Popups.js" as Popups

Rectangle {
    id: strip
    signal closeRequested(int index)
    /// While a tab is dragged off the strip: which one, and how far (the window shows what will happen)
    property int dragIndex: -1
    property real dragDistance: 0
    readonly property real undockDistance: 60
    /// A tab can get a window of its own (not on Android and iOS: one window there)
    property bool undockable: true
    signal overviewRequested()
    /// The tab should get a window of its own (dragged off the strip), or go back to the main window.
    signal undockRequested(int index)
    signal dockRequested(int index)
    signal shareRequested(int index)
    /// A tab's file shown in the library's grid (it is in the library)
    signal showInLibraryRequested(string path)
    /// Room at the top for the system's status bar (Android draws the window under it)
    property real topInset: 0
    /// Room at the sides for a camera cut-out or the navigation bar (a device held sideways)
    property real leftInset: 0
    property real rightInset: 0
    /// Its buttons: a finger's size in the touch profile (48), else 40 (audit F14; qt/docs/features/adaptive-layout.md)
    readonly property bool touch: win.adaptive.touchProfile
    readonly property int target: win.adaptive.minTarget
    implicitHeight: Math.max(46, target + 6) + topInset
    color: "#dfe1e5"

    RowLayout {
        anchors.fill: parent
        anchors.topMargin: strip.topInset
        anchors.leftMargin: 6 + strip.leftInset
        anchors.rightMargin: strip.rightInset
        spacing: 0

        // Back and forward through the places visited (jumps, files, tabs), like a browser's: arrows, unlike the
        // chevrons of the previous / next tab (qt/docs/features/navigation.md)
        IconButton {
            objectName: "historyBack"
            iconName: "xqt-arrow-left"
            tip: qsTr("Back to where you were") + win.keyNote("back")
            enabled: app.canGoBack && !app.homeVisible
            implicitWidth: strip.target
            implicitHeight: strip.target
            icon.width: 20
            icon.height: 20
            Layout.alignment: Qt.AlignVCenter
            onClicked: app.navigateBack()
        }
        IconButton {
            objectName: "historyForward"
            iconName: "xqt-arrow-right"
            tip: qsTr("Forward") + win.keyNote("forward")
            enabled: app.canGoForward && !app.homeVisible
            implicitWidth: strip.target
            implicitHeight: strip.target
            icon.width: 20
            icon.height: 20
            Layout.alignment: Qt.AlignVCenter
            onClicked: app.navigateForward()
        }
        Hairline {
            // (apart from the tabs)
            Layout.preferredWidth: thickness
            Layout.preferredHeight: strip.target * 0.6
            Layout.leftMargin: 4
            Layout.rightMargin: 6
            Layout.alignment: Qt.AlignVCenter
            color: "#9aa0a6"
        }

        // The home screen (library, recent documents): always the first tab (not in a window of its own).
        AbstractButton {
            id: homeTab
            objectName: "homeTab"
            visible: !app.secondaryWindow
            readonly property bool current: app.homeVisible
            Layout.fillHeight: true
            Layout.rightMargin: 4
            implicitWidth: homeRow.implicitWidth + 28
            hoverEnabled: true
            onClicked: app.homeVisible = true
            ToolTip.visible: hovered
            ToolTip.text: app.library.available ? qsTr("Library “%1” and recent documents").arg(app.library.name)
                                                : qsTr("Recent documents")
            ToolTip.delay: 600
            background: Item {
                Rectangle {
                    anchors.fill: parent
                    anchors.topMargin: 5
                    radius: 10
                    color: homeTab.current ? "#ffffff" : (homeTab.hovered ? "#eceef1" : "transparent")
                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        height: parent.radius
                        color: parent.color
                    }
                }
            }
            contentItem: Item {
                RowLayout {
                    id: homeRow
                    anchors.centerIn: parent
                    anchors.verticalCenterOffset: 2
                    spacing: 6
                    Image { source: app.iconUrl("xqt-library"); sourceSize.width: 18; sourceSize.height: 18 }
                    Label {
                        text: app.library.available ? app.library.name : qsTr("Home")
                        elide: Text.ElideRight
                        Layout.maximumWidth: 160
                        color: homeTab.current ? "#202124" : "#5f6368"
                        font.weight: homeTab.current ? Font.DemiBold : Font.Normal
                    }
                }
            }
        }
        // The active collection (qt/docs/features/collections.md): always here, not in the list
        CollectionTab {
            id: collectionTab
            Layout.fillHeight: true
            Layout.rightMargin: 4
            onCloseRequested: function(index) { strip.closeRequested(index) }
        }
        // All open documents: beside the tabs it belongs to
        IconButton {
            objectName: "overviewButton"
            iconName: "xqt-tabs-grid"
            tip: qsTr("All open documents") + win.keyNote("tabOverview")
            implicitWidth: strip.target
            implicitHeight: strip.target
            icon.width: 22
            icon.height: 22
            Layout.rightMargin: 4
            Layout.alignment: Qt.AlignVCenter
            onClicked: strip.overviewRequested()
        }
        // The previous / next document, like Ctrl+PgUp / Ctrl+PgDown (round the ends); only with more than one
        IconButton {
            objectName: "previousTabButton"
            visible: app.tabs.count > 1
            iconName: "xqt-chevron-left"
            tip: qsTr("Previous document") + win.keyNote("previousTab")
            implicitWidth: strip.target
            implicitHeight: strip.target
            icon.width: 22
            icon.height: 22
            Layout.alignment: Qt.AlignVCenter
            onClicked: app.previousTab()
        }
        IconButton {
            objectName: "nextTabButton"
            visible: app.tabs.count > 1
            iconName: "xqt-chevron-right"
            tip: qsTr("Next document") + win.keyNote("nextTab")
            implicitWidth: strip.target
            implicitHeight: strip.target
            icon.width: 22
            icon.height: 22
            Layout.rightMargin: 4
            Layout.alignment: Qt.AlignVCenter
            onClicked: app.nextTab()
        }
        ListView {
            id: list
            objectName: "tabList"
            // As wide as the tabs, up to all the room there is (then it scrolls); the spacer behind it only gets
            // what is left (two fill items would share the room: the tabs would scroll at half the width).
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumWidth: 0
            Layout.preferredWidth: contentWidth
            Layout.maximumWidth: contentWidth
            orientation: ListView.Horizontal
            model: app.tabs
            clip: true
            spacing: 4
            boundsBehavior: Flickable.StopAtBounds
            currentIndex: app.currentTab
            onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)

            delegate: AbstractButton {
                id: tab
                required property int index
                required property string title
                required property bool modified
                required property bool saving
                required property bool current
                /// Shown beside the current document (reference mode)
                required property bool isReference
                required property string location
                readonly property bool shown: current && !app.homeVisible
                /// Its name is edited in place (qt/rename)
                readonly property bool renaming: tabRename.active
                /// The collection's tab is beside Home
                readonly property bool pinned: index === app.collect.tab
                visible: !pinned
                width: pinned ? 0 : renaming ? 280 : Math.min(260, Math.max(140, titleLabel.implicitWidth + 70))
                height: list.height
                hoverEnabled: true
                onClicked: app.currentTab = index
                /// Rename in place: the name selected, the extension stays (Enter renames, Escape cancels)
                function startRename() {
                    const info = app.tabRenameInfo(index)
                    tabRename.extension = info.extension || ""
                    tabRename.start(info.name || "", info.problem)
                }
                TapHandler {
                    acceptedButtons: Qt.RightButton
                    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad  // not a finger: touch has no buttons (a touch pad has)
                    onTapped: function(point) { Popups.openAt(tabMenu, point.position) }
                }
                TapHandler {
                    id: tabLongPress
                    enabled: !tab.renaming
                    acceptedButtons: Qt.LeftButton
                    onLongPressed: Popups.openAt(tabMenu, tabLongPress.point.position)
                }
                // A double click with the mouse on the title of the tab that is shown: its name is edited in place.
                // On another tab the first click shows that one, and the double click does not rename.
                TapHandler {
                    id: titleDoubleClick
                    objectName: "tabTitleDoubleClick"
                    enabled: !tab.renaming
                    acceptedButtons: Qt.LeftButton
                    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                    property bool shownAtPress: false
                    property bool shownAtFirstTap: false
                    onPressedChanged: if (pressed) shownAtPress = tab.shown
                    onTapped: if (tapCount === 1) shownAtFirstTap = shownAtPress
                    onDoubleTapped: function(point) {
                        const p = titleLabel.mapFromItem(tab, point.position)
                        if (shownAtFirstTap && tab.shown && titleLabel.contains(p)) tab.startRename()
                    }
                }
                // Dragged off the strip: a window of its own. The tab follows the finger while it is held.
                // In scene coordinates: the tab moves with the finger, so its own coordinates would not grow
                readonly property real dragOffset: tabDrag.active ? tabDrag.centroid.scenePosition.y
                                                                  - tabDrag.centroid.scenePressPosition.y : 0
                property real lastDragOffset: 0  // where it was let go (the handler forgets it)
                onDragOffsetChanged: if (tabDrag.active) {
                    lastDragOffset = dragOffset
                    strip.dragDistance = Math.abs(dragOffset)
                }
                transform: Translate { y: Math.max(0, tab.dragOffset) }
                opacity: tabDrag.active ? 0.85 : 1
                DragHandler {
                    id: tabDrag
                    enabled: !tab.renaming && strip.undockable
                    target: null
                    onActiveChanged: {
                        if (active) {
                            strip.dragIndex = tab.index
                        } else {
                            strip.dragIndex = -1
                            strip.dragDistance = 0
                            if (Math.abs(tab.lastDragOffset) > strip.undockDistance) {
                                app.secondaryWindow ? strip.dockRequested(tab.index)
                                                    : strip.undockRequested(tab.index)
                            }
                        }
                    }
                }
                AdaptiveMenu {
                    id: tabMenu
                    title: tab.title  // (shown at the top of the sheet on phones)
                    objectName: "tabMenu"
                    property bool renameAfter: false
                    onAboutToShow: {
                        collectHereItem.offered = app.collect.canCollectIn(tab.index)
                        tidyCardsItem.offered = app.collect.hasCards(tab.index)
                    }
                    // (after the menu is gone: it gives the focus back when it closes)
                    onClosed: if (renameAfter) { renameAfter = false; tab.startRename() }
                    AdaptiveMenuItem {
                        objectName: "renameTabItem"
                        text: qsTr("Rename…")
                        onTriggered: {
                            app.currentTab = tab.index
                            app.homeVisible = false
                            tabMenu.renameAfter = true
                        }
                    }
                    AdaptiveMenuItem {
                        objectName: "undockTabItem"
                        offered: strip.undockable
                        text: app.secondaryWindow ? qsTr("Move to the main window")
                                                  : qsTr("Move to a window of its own")
                        onTriggered: app.secondaryWindow ? strip.dockRequested(tab.index)
                                                         : strip.undockRequested(tab.index)
                    }
                    AdaptiveMenuItem {
                        objectName: "openAsReferenceTabItem"
                        // (beside the current document; the current one itself: a second view of it beside it)
                        text: tab.current ? (tab.isReference ? qsTr("Close the view beside")
                                                             : qsTr("Show this document beside"))
                                          : tab.isReference ? qsTr("Close the reference") : qsTr("Open as reference")
                        onTriggered: {
                            if (tab.isReference) {
                                app.reference.close()
                            } else {
                                app.reference.showTab(tab.index)
                                app.homeVisible = false
                            }
                        }
                    }
                    // (qt/docs/features/collections.md)
                    AdaptiveMenuItem {
                        id: collectHereItem
                        objectName: "collectHereTabItem"
                        text: qsTr("Collect here")
                        icon.source: app.iconUrl("xqt-collect")
                        onTriggered: app.collect.collectIn(tab.index)
                    }
                    AdaptiveMenuItem {
                        id: tidyCardsItem
                        objectName: "tidyCardsTabItem"
                        text: qsTr("Tidy up the cards")
                        icon.source: app.iconUrl("xqt-tidy")
                        onTriggered: app.collect.tidyUp(tab.index)
                    }
                    AdaptiveMenuItem {
                        objectName: "shareTabItem"
                        text: qsTr("Share…")
                        onTriggered: strip.shareRequested(tab.index)
                    }
                    AdaptiveMenuItem {
                        objectName: "showInLibraryTabItem"
                        text: qsTr("Show in library")
                        offered: tab.location !== "" && app.library.containsPath(tab.location)
                        onTriggered: strip.showInLibraryRequested(tab.location)
                    }
                    AdaptiveMenuItem {
                        objectName: "showInFileManagerTabItem"
                        text: qsTr("Show in file manager")
                        offered: tab.location !== "" && app.canShowInFileManager
                        onTriggered: app.showInFileManager(tab.location)
                    }
                    AdaptiveMenuItem { text: qsTr("Close"); onTriggered: strip.closeRequested(tab.index) }
                }

                background: Item {
                    Rectangle {
                        anchors.fill: parent
                        anchors.topMargin: 5
                        radius: 10
                        color: tab.shown ? "#ffffff" : (tab.hovered ? "#eceef1" : "transparent")
                        // square bottom corners, so the current tab merges into the tool bar below
                        Rectangle {
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            height: parent.radius
                            color: parent.color
                        }
                    }
                }
                contentItem: RowLayout {
                    spacing: 2
                    Image {  // shown beside the current document as its reference
                        objectName: "referenceBadge"
                        visible: tab.isReference && !app.homeVisible
                        source: app.iconUrl("xqt-reference")
                        sourceSize.width: 16
                        sourceSize.height: 16
                        Layout.leftMargin: 10
                        Layout.topMargin: 4
                        ToolTip.visible: badgeHover.hovered
                        ToolTip.text: qsTr("Shown beside the current document")
                        ToolTip.delay: 600
                        HoverHandler { id: badgeHover }
                    }
                    Label {
                        id: titleLabel
                        objectName: "tabTitle"
                        visible: !tab.renaming
                        Layout.fillWidth: true
                        Layout.leftMargin: tab.isReference && !app.homeVisible ? 4 : 12
                        Layout.topMargin: 4
                        // (the dot stays until the file is written)
                        text: (tab.modified ? "● " : "") + tab.title + (tab.saving ? " — " + qsTr("saving…") : "")
                        elide: Text.ElideMiddle
                        color: tab.shown ? "#202124" : "#5f6368"
                        font.weight: tab.shown ? Font.DemiBold : Font.Normal
                    }
                    InlineRename {
                        id: tabRename
                        objectName: "tabRename"
                        visible: active
                        Layout.fillWidth: true
                        Layout.leftMargin: 8
                        Layout.topMargin: 4
                        check: function(name) { return app.tabRenameProblem(tab.index, name) }
                        onAccepted: function(name) { app.renameTab(tab.index, name) }
                    }
                    ToolButton {
                        objectName: "tabCloseButton"
                        Layout.topMargin: 4
                        implicitWidth: strip.touch ? strip.target : 36
                        implicitHeight: strip.touch ? strip.target : 36
                        icon.source: app.iconUrl("xqt-close")
                        icon.width: 16
                        icon.height: 16
                        icon.color: "#5f6368"
                        display: AbstractButton.IconOnly
                        onClicked: strip.closeRequested(tab.index)
                    }
                }
            }
        }
        ToolButton {
            objectName: "newTabButton"
            Layout.alignment: Qt.AlignVCenter
            implicitWidth: Math.max(44, strip.target)
            implicitHeight: strip.target
            text: "+"
            font.pixelSize: 22
            Material.foreground: "#3c4043"
            onClicked: app.newDocument()
            ToolTip.visible: hovered
            ToolTip.text: qsTr("New document")
            ToolTip.delay: 600
        }
        Item { Layout.fillWidth: true; Layout.preferredWidth: 0 }
    }
}
