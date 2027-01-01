// xournal-qt: Settings → Source editor (qt/docs/features/source-editor.md): how the text looks and what typing does.
// Part of SettingsPage.qml, instantiated once there: it reads the sheet through `sheet` (SettingsPage.qml's
// context: `sheet.narrow`); its values are those of app.editor (EditorSettings).
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ScrollView {
    id: page
    contentWidth: availableWidth

    component OnOff: RowLayout {
        property alias text: words.text
        property alias name: box.objectName
        property bool on
        signal toggled(bool on)
        Layout.fillWidth: true
        Label { id: words; Layout.fillWidth: true; wrapMode: Text.WordWrap }
        Switch { id: box; checked: parent.on; onToggled: parent.toggled(checked) }
    }
    component Number: RowLayout {
        id: number
        property alias text: words.text
        property alias name: box.objectName
        property alias from: box.from
        property alias to: box.to
        property int now
        signal chosen(int value)
        Layout.fillWidth: true
        Label { id: words; Layout.fillWidth: true; wrapMode: Text.WordWrap }
        SpinBox { id: box; editable: true; value: number.now; onValueModified: number.chosen(value) }
    }

    ColumnLayout {
        width: parent.width - 48
        x: 24
        spacing: 10
        SettingsHint {
            Layout.topMargin: 12
            text: qsTr("For texts shown as their source: Typst, Markdown source, text and code files.")
        }
        SettingsSectionTitle { text: qsTr("Text") }
        GridLayout {
            Layout.fillWidth: true
            columns: sheet.narrow ? 1 : 2
            rowSpacing: 0
            Label { Layout.fillWidth: true; text: qsTr("Font") }
            ComboBox {
                objectName: "editorFontCombo"
                Layout.fillWidth: sheet.narrow
                Layout.preferredWidth: sheet.narrow ? -1 : 300
                model: app.editor.fonts()
                textRole: "text"
                valueRole: "value"
                currentIndex: (count, indexOfValue(app.editor.font))
                onActivated: app.editor.font = currentValue
            }
        }
        Number {
            name: "editorFontSizeBox"
            text: qsTr("Size (in the editor: Ctrl + + and Ctrl + -, Ctrl + the wheel, or two fingers)")
            from: 8; to: 48
            now: app.editor.fontSize
            onChosen: function(value) { app.editor.fontSize = value }
        }
        OnOff {
            name: "editorLineNumbersSwitch"
            text: qsTr("Line numbers")
            on: app.editor.lineNumbers
            onToggled: function(on) { app.editor.lineNumbers = on }
        }
        OnOff {
            name: "editorChangeMarksSwitch"
            text: qsTr("Mark changed lines: orange are not saved yet, green are saved but not committed (without git: saved since the file was opened)")
            on: app.editor.changeMarks
            onToggled: function(on) { app.editor.changeMarks = on }
        }
        OnOff {
            name: "editorWrapSwitch"
            text: qsTr("Wrap long lines")
            on: app.editor.wrap
            onToggled: function(on) { app.editor.wrap = on }
        }
        GridLayout {
            Layout.fillWidth: true
            enabled: app.editor.wrap
            columns: sheet.narrow ? 1 : 2
            rowSpacing: 0
            Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: qsTr("Longest line, easier to read in a wide window") }
            ComboBox {
                objectName: "editorLineWidthCombo"
                Layout.fillWidth: sheet.narrow
                Layout.preferredWidth: sheet.narrow ? -1 : 300
                model: [{ text: qsTr("As wide as there is room"), value: 0 }].concat(
                           [60, 72, 80, 100, 120].map(function(n) { return { text: qsTr("%1 letters").arg(n), value: n } }))
                textRole: "text"
                valueRole: "value"
                currentIndex: (count, indexOfValue(app.editor.lineWidth))
                onActivated: app.editor.lineWidth = currentValue
            }
        }
        SettingsSectionTitle { text: qsTr("Typing") }
        Number {
            name: "editorIndentBox"
            text: qsTr("Spaces of an indentation (Tab)")
            from: 1; to: 8
            now: app.editor.indent
            onChosen: function(value) { app.editor.indent = value }
        }
        OnOff {
            name: "editorPairsSwitch"
            text: qsTr("Close brackets and quotes, and put them around a selection")
            on: app.editor.pairs
            onToggled: function(on) { app.editor.pairs = on }
        }
        OnOff {
            name: "editorSuggestionsSwitch"
            text: qsTr("Suggestions while typing")
            on: app.editor.suggestions
            onToggled: function(on) { app.editor.suggestions = on }
        }
        SettingsSectionTitle { text: qsTr("Keys") }
        GridLayout {
            Layout.fillWidth: true
            columns: sheet.narrow ? 1 : 2
            rowSpacing: 0
            Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: qsTr("Keys as in") }
            ComboBox {
                objectName: "editorKeymapCombo"
                Layout.fillWidth: sheet.narrow
                Layout.preferredWidth: sheet.narrow ? -1 : 300
                model: [{ text: qsTr("VS Code and Overleaf"), value: "standard" }, { text: qsTr("JetBrains"), value: "jetbrains" }]
                textRole: "text"
                valueRole: "value"
                currentIndex: (count, indexOfValue(app.editor.keymap))
                onActivated: app.editor.keymap = currentValue
            }
        }
        RowLayout {
            Layout.fillWidth: true
            SettingsHint {
                text: qsTr("Tap a shortcut and press the keys. They work while the keys are in the text, whatever they do elsewhere.")
            }
            Button {
                objectName: "resetEditorKeysButton"
                flat: true
                text: qsTr("Default keys")
                onClicked: app.editor.keys.resetAll()
            }
        }
        // (the page scrolls, not the list)
        ShortcutList {
            objectName: "editorShortcutList"
            captureName: "editorShortcutCapture"
            Layout.fillWidth: true
            Layout.preferredHeight: contentHeight
            interactive: false
            cacheBuffer: 4000
            model: app.editor.keys
        }
        Item { implicitHeight: 12 }
    }
}
