// xournal-qt: the switch in the home screen's header: the library's name (its documents), Favourites, Bookmarks; and
// the page the library's sidebar opened (Recent, Tags, To-dos: LibrarySidebar.qml), while it is shown.
// Part of HomeView.qml (the home screen, qt/docs/features/library.md), instantiated once there: it reads the home
// screen's state through `home`, and the other parts by their ids (HomeView.qml's context).
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Dialogs
import QtQuick.Layouts
import "Popups.js" as Popups

Rectangle {
    id: switchBox
    // (what the other parts use)
    readonly property alias libraryTab: libraryTab
    parent: homeHeader.switchSlot
    anchors.fill: parent
    radius: height / 2
    color: "#e1e4e8"
    implicitWidth: switchTabs.implicitWidth + 8
    implicitHeight: switchTabs.implicitHeight + 6
    RowLayout {
        id: switchTabs
        anchors.fill: parent
        anchors.leftMargin: 4
        anchors.rightMargin: 4
        anchors.topMargin: 3
        anchors.bottomMargin: 3
        spacing: 2
        PageTab {
            id: libraryTab
            objectName: "libraryPageButton"
            pageIndex: 0
            label: app.library.available ? app.library.name : qsTr("Library")
            // A folder elsewhere opened as library: a folder, and its path in the tip
            iconName: app.library.external ? "xqt-folder" : "xqt-library"
            tip: app.library.external ? qsTr("%1 — a folder in %2").arg(label)
                                            .arg(app.displayPath(app.library.rootPath.substring(0, app.library.rootPath.lastIndexOf("/"))))
                                      : label
            enabled: app.library.available
            // (a phone upright has no room for its name beside the name of the page the sidebar opened)
            compact: home.portraitPhone && sidebarPageTab.visible
        }
        // The page chosen in the sidebar: which one is shown, beside the way back to the documents
        PageTab {
            id: sidebarPageTab
            objectName: "sidebarPageTab"
            visible: home.page === 1 || home.page >= 3
            pageIndex: home.page
            worded: true
            label: home.page === 1 ? qsTr("Recent") : home.page === 3 ? qsTr("To-dos") : home.page === 5 ? qsTr("Memos") : qsTr("Tags")
            iconName: home.page === 1 ? "xqt-history" : home.page === 3 ? "xqt-list-todo" : home.page === 5 ? "xqt-mic" : "xqt-tag"
        }
        // Only the favourites: a filter of the library and of its bookmarks (starred documents of the whole
        // library, combined with Show and the search), not a page of its own, as the chip was. Filled and marked
        // while on; on Recent a tap shows the library's favourites.
        PageTab {
            id: favouritesTab
            objectName: "favouritesChip"
            label: qsTr("Favourites")
            tip: chosen ? qsTr("Only favourites are shown - tap: all documents")
                        : qsTr("Show only favourites (starred documents)")
            iconName: chosen ? "xqt-star-filled" : "xqt-star"
            enabled: app.library.available
            chosen: app.library.favouritesOnly && home.page !== 1
            chosenColor: "#fdf1d0"
            chosenBorder: "#f4b400"
            chosenText: "#8a5a00"
            tapAction: function() {
                if (home.page === 1) {
                    home.page = 0
                    app.library.favouritesOnly = true
                } else {
                    app.library.favouritesOnly = !app.library.favouritesOnly
                }
            }
        }
        PageTab {
            id: bookmarksTab
            objectName: "bookmarksPageButton"
            pageIndex: 2
            label: qsTr("Bookmarks")
            iconName: "xqt-bookmark"
            enabled: app.library.available
            visible: !libraryTab.compact
        }
    }

    // A tab of the switch: the library's name (its icon beside it outside the phones), or the icon of
    // Favourites or Bookmarks, with its word only where the header has room for all words (roomy); an icon alone says
    // its word in a tip on hover and while a finger is held on it
    component PageTab: AbstractButton {
        id: tab
        property int pageIndex: -1
        property string label
        property string iconName
        /// Its tip (default: its word)
        property string tip: label
        /// Shown as chosen: the page shown (the star: only favourites)
        property bool chosen: home.page === pageIndex
        property color chosenColor: "#ffffff"
        property color chosenBorder: "transparent"
        property color chosenText: "#202124"
        /// What a tap does (default: show its page)
        property var tapAction: null
        /// The library's tab: its name
        readonly property bool named: pageIndex === 0
        /// Its word always beside its icon
        property bool worded: false
        /// The library's tab as its icon alone
        property bool compact: false
        readonly property bool iconOnly: compact || (!named && !worded && !home.roomy)
        Layout.fillWidth: (named || worded) && !compact && home.portraitPhone
        Layout.maximumWidth: named && home.shortLayout ? 136 : Number.POSITIVE_INFINITY  // (held sideways: room for the breadcrumbs)
        Layout.fillHeight: true
        implicitHeight: home.touch ? 44 : 40
        implicitWidth: iconOnly ? (home.touch ? 44 : 40) : tabRow.implicitWidth + (named || (worded && home.phoneLayout) ? 20 : 28)
        onClicked: tapAction ? tapAction() : (home.page = pageIndex)
        property bool heldTip: false
        onPressAndHold: heldTip = true
        onReleased: heldTip = false
        onCanceled: heldTip = false
        ToolTip.visible: (iconOnly || tip !== label) && (hovered || heldTip)
        ToolTip.text: tip
        ToolTip.delay: heldTip ? 0 : 600
        Accessible.name: label
        background: Rectangle {
            radius: height / 2
            color: tab.chosen ? tab.chosenColor : (tab.pressed ? "#d5d8dc" : "transparent")
            border.width: tab.chosen && tab.chosenBorder !== Qt.color("transparent") ? 1 : 0
            border.color: tab.chosenBorder
        }
        contentItem: Item {
            RowLayout {
                id: tabRow
                anchors.centerIn: parent
                // (a narrow tab: its word elided)
                width: Math.min(implicitWidth, parent.width)
                spacing: 6
                Image {
                    visible: !(tab.named && home.phoneLayout) || tab.compact
                    source: app.iconUrl(tab.iconName)
                    sourceSize.width: tab.iconOnly ? 22 : 18
                    sourceSize.height: tab.iconOnly ? 22 : 18
                    opacity: tab.enabled ? 1 : 0.4
                }
                Label {
                    visible: !tab.iconOnly
                    text: tab.label
                    font.weight: tab.chosen ? Font.DemiBold : Font.Normal
                    color: !tab.enabled ? "#9aa0a6" : tab.chosen ? tab.chosenText : "#202124"
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                    Layout.maximumWidth: 220
                }
            }
        }
    }
}
