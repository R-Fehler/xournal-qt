// What can be done with a picture of a Markdown text (qt/docs/features/md-images.md, "The menu of a picture"): asked for
// on it with the right mouse button or by holding a finger or the pen on it. Its file (copy its path, open it with the
// system's app, show it), and a changed copy of it. One per canvas, as ContextPill; for reading only: nothing that
// changes the picture or the text.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

AdaptiveMenu {
    id: menu
    objectName: named("pictureMenu")
    property Item canvasItem: canvas
    property var target: app.edit
    property string namePrefix: ""
    function named(n) { return namePrefix === "" ? n : namePrefix + n.charAt(0).toUpperCase() + n.slice(1) }
    title: qsTr("Picture")
    /// The picture (CanvasActions.pictureAt)
    property var picture: ({})
    readonly property string file: picture.file || ""
    readonly property bool reading: canvasItem.readingOnly || picture.reading === true
    signal editRequested(var picture)
    signal showInLibraryRequested(string path)

    /// Opens for the picture drawn there (canvas coordinates); false: there is none
    function openAt(viewPos) {
        const found = target.pictureAt(viewPos.x, viewPos.y)
        if (found.link === undefined) return false
        picture = found
        openMenu(viewPos, canvasItem)
        return true
    }

    AdaptiveMenuItem {
        objectName: menu.named("pictureCopyPath")
        text: menu.file !== "" ? qsTr("Copy path") : qsTr("Copy address")
        icon.source: app.iconUrl("xqt-copy")
        onTriggered: menu.target.copyPath(menu.file !== "" ? menu.file : menu.picture.link)
    }
    AdaptiveMenuItem {
        objectName: menu.named("pictureOpenWith")
        text: qsTr("Open with the system's app")
        icon.source: app.iconUrl("xqt-external-link")
        offered: menu.file !== "" && !menu.reading  // (that app may change it)
        onTriggered: app.openPicture(menu.file, menu.picture.link)
    }
    AdaptiveMenuItem {
        objectName: menu.named("pictureShowInFileManager")
        text: qsTr("Show in file manager")
        icon.source: app.iconUrl("xqt-folder")
        offered: menu.file !== "" && app.canShowInFileManager
        onTriggered: app.showInFileManager(menu.file)
    }
    AdaptiveMenuItem {
        objectName: menu.named("pictureShowInLibrary")
        text: qsTr("Show in library")
        icon.source: app.iconUrl("xqt-library")
        // (a .md's own "name.assets" folder is not shown there: it is part of its card)
        offered: menu.file !== "" && app.library.containsPath(menu.file) && !/\.assets[\\/]/.test(menu.file)
        onTriggered: menu.showInLibraryRequested(menu.file)
    }
    AdaptiveMenuItem {
        objectName: menu.named("pictureEdit")
        text: qsTr("Crop, rotate, resize…")
        icon.source: app.iconUrl("xqt-scaling")
        offered: menu.picture.change === true
        onTriggered: menu.editRequested(menu.picture)
    }
}
