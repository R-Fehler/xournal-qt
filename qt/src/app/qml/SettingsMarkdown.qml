// xournal-qt: Settings → Markdown: what a text calls its figures, tables, formulas and sections where it refers to them
// and in captions (qt/docs/features/md-references.md). An empty field is the default, which it shows in grey.
// Part of SettingsPage.qml, instantiated once there: it reads the sheet through `sheet` (SettingsPage.qml's
// context: `sheet.s` is app.settings, `sheet.narrow`).
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ScrollView {
    id: page
    contentWidth: availableWidth
    readonly property var names: [
        { title: qsTr("Figure"), one: "refFigure", oneDefault: "fig.", several: "refFigures", severalDefault: "figs.",
          caption: "captionFigure", captionDefault: "Figure" },
        { title: qsTr("Table"), one: "refTable", oneDefault: "tbl.", several: "refTables", severalDefault: "tbls.",
          caption: "captionTable", captionDefault: "Table" },
        { title: qsTr("Equation"), one: "refEquation", oneDefault: "eq.", several: "refEquations",
          severalDefault: "eqs.", caption: "", captionDefault: "" },
        { title: qsTr("Section"), one: "refSection", oneDefault: "sec.", several: "refSections",
          severalDefault: "secs.", caption: "", captionDefault: "" }
    ]
    readonly property var keys: names.reduce(function(all, n) {
        return all.concat([n.one, n.several, n.caption])
    }, []).filter(function(key) { return key !== "" })
    readonly property bool changed: (sheet.s.revision, keys.some(function(key) { return sheet.s.get(key) !== "" }))
    function shown(key, fallback) {
        const v = (sheet.s.revision, sheet.s.get(key))
        return v !== "" ? v : fallback
    }

    component NameField: TextField {
        property string key
        objectName: key + "Field"
        visible: key !== ""
        Layout.fillWidth: true
        Layout.minimumWidth: 60
        Layout.preferredWidth: 100
        text: key !== "" ? (sheet.s.revision, sheet.s.get(key)) : ""
        onEditingFinished: if (key !== "") sheet.s.set(key, text)
    }

    ColumnLayout {
        width: parent.width - 48
        x: 24
        spacing: 10
        SettingsSectionTitle { text: qsTr("Names in references and captions") }
        GridLayout {
            Layout.fillWidth: true
            Layout.maximumWidth: 640
            columns: 4
            columnSpacing: sheet.narrow ? 8 : 16
            rowSpacing: 12  // (a name set moves its default into the field's frame)
            Item { implicitWidth: 1; implicitHeight: 1 }
            Label { text: qsTr("One"); color: "#6b6f75"; font.pixelSize: 13 }
            Label { text: qsTr("Several"); color: "#6b6f75"; font.pixelSize: 13 }
            Label { text: qsTr("Caption"); color: "#6b6f75"; font.pixelSize: 13 }
            Repeater {
                model: page.names
                // (the four cells of a row: a Repeater gives one item, so each is placed by its row and column)
                Label {
                    required property var modelData
                    required property int index
                    Layout.row: index + 1
                    Layout.column: 0
                    text: modelData.title
                }
            }
            Repeater {
                model: page.names
                NameField {
                    required property var modelData
                    required property int index
                    Layout.row: index + 1
                    Layout.column: 1
                    key: modelData.one
                    placeholderText: modelData.oneDefault
                }
            }
            Repeater {
                model: page.names
                NameField {
                    required property var modelData
                    required property int index
                    Layout.row: index + 1
                    Layout.column: 2
                    key: modelData.several
                    placeholderText: modelData.severalDefault
                }
            }
            Repeater {
                model: page.names
                NameField {
                    required property var modelData
                    required property int index
                    Layout.row: index + 1
                    Layout.column: 3
                    key: modelData.caption
                    placeholderText: modelData.captionDefault
                }
            }
        }
        Label {
            objectName: "referenceNamesExample"
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: qsTr("Example: “%1”, “%2”, “%3”")
                  .arg(page.shown("refFigure", "fig.") + " 1").arg(page.shown("refFigures", "figs.") + " 1, 2")
                  .arg(page.shown("captionFigure", "Figure") + " 1: …")
        }
        Button {
            objectName: "referenceNamesReset"
            text: qsTr("Default names")
            flat: true
            enabled: page.changed
            onClicked: page.keys.forEach(function(key) { sheet.s.set(key, "") })
        }
        SettingsHint {
            text: qsTr("What a Markdown text shows for @fig:…, @tbl:…, @eq:… and @sec:…, and before the number of a "
                       + "caption. An empty field is the default, pandoc-crossref's name. The names are this app's: "
                       + "the text itself keeps @fig:…, so another program shows its own names. "
                       + "@Fig:… begins with a capital letter.")
        }
    }
}
