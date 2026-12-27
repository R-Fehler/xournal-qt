// Which page "Add page" adds (qt/docs/features/add-page.md): as the current one, blank, lined, squared, dotted or a
// template's, after the current page. "Use this from now on for this document" makes the one chosen the document's:
// a tap on "Add page" then adds it at once (app.addPage), and this opens from the button's options to change it.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

AdaptiveMenu {
    id: menu
    objectName: "addPageChoiceMenu"
    title: qsTr("Which page?")
    titleShown: true
    /// The document's choice when it opened ("": none, it asks each time)
    property string current: ""
    /// Opened by the key: the first entry is marked, Enter takes it
    property bool byKey: false
    onAboutToShow: {
        current = app.addPageChoice()
        fromNowOn.checked = current !== ""
    }
    onOpened: if (byKey) currentIndex = 0
    onClosed: byKey = false

    component Choice: AdaptiveMenuItem {
        property string kind
        objectName: "addPageChoice_" + kind
        detail: menu.current !== "" && menu.current.split(":")[0] === kind ? qsTr("Added by a tap now") : ""
        onTriggered: {
            const keep = fromNowOn.checked
            if (kind === "template") toolboxMenus.afterMenus(function() { templatePicker.openToAdd(keep) })
            else app.addPageOf(kind, keep)
        }
    }
    Choice { kind: "same"; text: qsTr("Same as this page"); icon.source: app.iconUrl("xqt-duplicate") }
    Choice { kind: "plain"; text: qsTr("Blank"); icon.source: app.iconUrl("xqt-paper-blank") }
    Choice { kind: "ruled"; text: qsTr("Lined"); icon.source: app.iconUrl("xqt-paper-lined") }
    Choice { kind: "graph"; text: qsTr("Squared"); icon.source: app.iconUrl("xqt-paper-squared") }
    Choice { kind: "dotted"; text: qsTr("Dotted"); icon.source: app.iconUrl("xqt-paper-dotted") }
    Choice {
        kind: "template"
        offered: app.canInsertTemplate
        text: qsTr("From a template…")
        icon.source: app.iconUrl("xqt-file-plus")
    }
    MenuSeparator {}
    // (no menu entry: a tap on it leaves the menu open; in an item of its own, which the phone's sheet borrows whole:
    // it takes a bare control with a text for a caption)
    Item {
        width: parent ? parent.width : implicitWidth
        height: implicitHeight
        implicitWidth: fromNowOn.implicitWidth
        implicitHeight: menu.asSheet ? Math.max(48, win.adaptive.minTarget) : win.adaptive.minTarget
        CheckBox {
            id: fromNowOn
            objectName: "addPageFromNowOn"
            anchors.fill: parent
            text: qsTr("Use this from now on for this document")
        }
    }
}
