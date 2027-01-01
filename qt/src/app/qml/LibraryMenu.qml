// xournal-qt: the menu of the libraries (the library's name in its sidebar, LibrarySidebar.qml): this window's library
// and the others, a new one, a folder as library, sharing and exporting this one (qt/docs/features/library.md).
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

AdaptiveMenu {
    id: libraryMenu
    objectName: "libraryMenu"
    title: app.library.available ? app.library.name : qsTr("Library")
    /// The home screen (its dialogs)
    required property var home
    /// Something takes over that may lead elsewhere (a drawer with this menu closes)
    signal leaving()
    minimumWidth: 300
    property var libraries: []
    onAboutToShow: libraries = app.libraries()
    /// This window's library in the list (its `external` and `kept`)
    readonly property var currentEntry: {
        for (const e of libraries) if (e.current) return e
        return null
    }
    // The quick switcher, which a key opens too: here for a finger
    AdaptiveMenuItem {
        objectName: "goToItem"
        text: qsTr("Go to a document or library…")
        icon.source: app.iconUrl("xqt-search")
        onTriggered: { libraryMenu.leaving(); quickSwitcher.open() }
    }
    Label {
        text: app.libraryWindows ? qsTr("Libraries (another one opens in a new window)")
                                 : qsTr("Libraries (the window switches to another one)")
        leftPadding: 16
        rightPadding: 16
        topPadding: 8
        bottomPadding: 4
        width: libraryMenu.width
        wrapMode: Text.Wrap
        font.pixelSize: 12
        color: "#6b6f75"
    }
    Instantiator {
        id: libraryList
        model: libraryMenu.libraries
        delegate: AdaptiveMenuItem {
            id: libraryItem
            objectName: "libraryMenuEntry"
            required property var modelData
            readonly property bool current: modelData.current
            readonly property string label: modelData.downloads ? qsTr("Downloads folder (quick library)") : modelData.name
            text: label
            font.weight: current ? Font.DemiBold : Font.Normal
            // A folder elsewhere (opened as library, or kept in the list): a folder, and where it is
            icon.source: app.iconUrl(modelData.downloads ? "xqt-download"
                                     : modelData.external ? "xqt-folder" : "xqt-library")
            detail: [current ? qsTr("This window") : "", modelData.external ? app.displayPath(modelData.path) : ""]
                        .filter(function(t) { return t !== "" }).join(" · ")
            icon.color: current ? Material.accentColor : "#566d86"
            background: Rectangle {
                color: libraryItem.current ? "#e8eaf6" : (libraryItem.highlighted ? "#f1f3f4" : "transparent")
            }
            // This library: just the home screen; another: a new window (one library per window)
            // (a path, not "file://" + path: on Windows that makes the drive letter a host)
            onTriggered: current ? (app.homeVisible = true) : app.openLibraryAt(modelData.path)
        }
        // after the first entry and the heading
        onObjectAdded: function(index, object) { libraryMenu.insertItem(index + 2, object) }
        onObjectRemoved: function(index, object) { libraryMenu.removeItem(object) }
    }
    // A folder elsewhere opened as this window's library: kept in the list (it stays there), or out
    AdaptiveMenuItem {
        objectName: "keepLibraryItem"
        text: qsTr("Keep this library in the list")
        icon.source: app.iconUrl("xqt-folder-plus")
        offered: libraryMenu.currentEntry !== null && libraryMenu.currentEntry.external
                 && !libraryMenu.currentEntry.kept
        onTriggered: app.keepLibrary(libraryMenu.currentEntry.path, true)
    }
    AdaptiveMenuItem {
        objectName: "unkeepLibraryItem"
        text: qsTr("Remove this library from the list")
        offered: libraryMenu.currentEntry !== null && libraryMenu.currentEntry.kept
        onTriggered: app.keepLibrary(libraryMenu.currentEntry.path, false)
    }
    MenuSeparator {}
    AdaptiveMenuItem {
        text: app.libraryWindows ? qsTr("New library… (new window)") : qsTr("New library…")
        onTriggered: home.newLibrary()
    }
    AdaptiveMenuItem {
        objectName: "openFolderAsLibraryItem"
        text: app.libraryWindows ? qsTr("Open a folder as library… (new window)") : qsTr("Open a folder as library…")
        onTriggered: home.pickLibraryFolder()
    }
    AdaptiveMenuItem {
        objectName: "cloneLibraryItem"
        text: qsTr("Get a library from a git server…")
        offered: app.git !== null
        onTriggered: { libraryMenu.leaving(); home.gitSheet.show("start"); home.gitSheet.askClone() }
    }
    AdaptiveMenuItem {
        objectName: "gitItem"
        text: qsTr("Version control (git)…")
        icon.source: app.iconUrl("xqt-git-branch")
        offered: app.git !== null && (app.git.active || app.git.canBegin)
        detail: app.git === null || !app.git.active ? ""
                : [app.git.state.files.length > 0 ? qsTr("%n changed file(s)", "", app.git.state.files.length) : "",
                   app.git.state.behind > 0 ? qsTr("%n new commit(s) on the server", "", app.git.state.behind) : ""].filter(function(s) { return s !== "" }).join(" · ")
        onTriggered: { libraryMenu.leaving(); home.gitSheet.showChanges() }
    }
    // (not on Android: there is no file manager the app could show a folder in reliably)
    AdaptiveMenuItem {
        objectName: "libraryShowInFileManagerItem"
        text: qsTr("Show in file manager")
        enabled: app.library.available
        offered: app.canShowInFileManager
        onTriggered: app.showInFileManager(app.library.rootPath)
    }
    AdaptiveMenuItem {
        objectName: "shareLibraryItem"
        text: qsTr("Share library…")
        enabled: app.library.available && !app.libraryShare.running
        onTriggered: home.shareFolder("")
    }
    AdaptiveMenuItem {
        objectName: "shareThisFolderItem"
        text: qsTr("Share this folder…")
        // (the folder the grid shows: beside a document it is not in sight)
        offered: app.homeVisible && app.library.folder !== "" && !app.library.flat
        enabled: app.library.available && !app.libraryShare.running
        onTriggered: home.shareFolder(app.library.folder)
    }
    AdaptiveMenuItem {
        objectName: "exportLibraryArchiveItem"
        text: qsTr("Export library as archive…")
        enabled: app.library.available && !app.libraryArchive.running
        onTriggered: home.exportLibrary()
    }
}
