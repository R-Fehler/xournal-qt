#include "EditorSettings.h"

#include <QFontDatabase>
#include <QVariantMap>
#include <algorithm>

#include "control/settings/Settings.h"

namespace xqt {

namespace {
constexpr const char* CUSTOM = "xournalQt";
constexpr int MOST_LETTERS = 400, MOST_INDENT = 8;

/// The editor's commands (SourceLanguage::run, SourceEditor.qml) and their keys in a keymap.
std::vector<ShortcutsModel::Action> actionsOf(const QString& map) {
    const QString format = EditorSettings::tr("Source editor: marks");
    const QString lines = EditorSettings::tr("Source editor: lines");
    const QString look = EditorSettings::tr("Source editor: view and help");
    const bool jet = map == QLatin1String("jetbrains");
    const auto keys = [jet](const QStringList& standard, const QStringList& jetbrains) {
        return jet ? jetbrains : standard;
    };
    using S = QStringList;
    return {
            {"strong", EditorSettings::tr("Bold"), format, {"Ctrl+B"}},
            {"emphasis", EditorSettings::tr("Italic"), format, {"Ctrl+I"}},
            {"raw", EditorSettings::tr("Code"), format, {"Ctrl+E"}},
            {"formula", EditorSettings::tr("Formula"), format, {}},
            {"link", EditorSettings::tr("Link"), format, {"Ctrl+K"}},
            {"heading1", EditorSettings::tr("Heading 1"), format, {"Ctrl+1"}},
            {"heading2", EditorSettings::tr("Heading 2"), format, {"Ctrl+2"}},
            {"heading3", EditorSettings::tr("Heading 3"), format, {"Ctrl+3"}},
            {"paragraph", EditorSettings::tr("Paragraph (no heading)"), format, {"Ctrl+0"}},
            {"bulletList", EditorSettings::tr("List"), format, {}},
            {"numberedList", EditorSettings::tr("Numbered list"), format, {}},

            {"comment", EditorSettings::tr("Comment, or not"), lines, {"Ctrl+/"}},
            {"indent", EditorSettings::tr("Indent (also Tab)"), lines, {"Ctrl+]"}},
            {"unindent", EditorSettings::tr("Unindent (also Shift+Tab)"), lines, {"Ctrl+["}},
            {"moveLineUp", EditorSettings::tr("Move the line up"), lines, keys(S{"Alt+Up"}, S{"Alt+Shift+Up"})},
            {"moveLineDown", EditorSettings::tr("Move the line down"), lines, keys(S{"Alt+Down"}, S{"Alt+Shift+Down"})},
            {"copyLineUp", EditorSettings::tr("Copy the line up"), lines, keys(S{"Alt+Shift+Up"}, S{})},
            {"copyLineDown", EditorSettings::tr("Copy the line down"), lines, keys(S{"Alt+Shift+Down"}, S{"Ctrl+D"})},
            {"deleteLine", EditorSettings::tr("Delete the line"), lines, keys(S{"Ctrl+Shift+K"}, S{"Ctrl+Y"})},
            {"selectLine", EditorSettings::tr("Select the line"), lines, keys(S{"Ctrl+L"}, S{"Ctrl+W"})},
            {"lineBelow", EditorSettings::tr("New line below"), lines, keys(S{"Ctrl+Return"}, S{"Shift+Return"})},
            {"lineAbove", EditorSettings::tr("New line above"), lines,
             keys(S{"Ctrl+Shift+Return"}, S{"Ctrl+Alt+Return"})},

            {"goToLine", EditorSettings::tr("Go to line…"), look, {"Ctrl+G"}},
            {"outline", EditorSettings::tr("Go to a heading…"), look,
             keys(S{"Ctrl+Shift+O"}, S{"Ctrl+F12", "Ctrl+Shift+O"})},
            {"changes", EditorSettings::tr("Show the changes"), look, {"Ctrl+Alt+D"}},
            {"nextChange", EditorSettings::tr("Next change"), look, keys(S{"Alt+F5"}, S{"Ctrl+Alt+Shift+Down"})},
            {"previousChange", EditorSettings::tr("Previous change"), look,
             keys(S{"Alt+Shift+F5"}, S{"Ctrl+Alt+Shift+Up"})},
            {"peekChange", EditorSettings::tr("Show the change at the cursor"), look, {"Alt+F3"}},
            {"undoChange", EditorSettings::tr("Undo the change at the cursor"), look, {}},
            {"suggest", EditorSettings::tr("Suggestions"), look, {"Ctrl+Space"}},
            {"definition", EditorSettings::tr("Where it is defined"), look, keys(S{"F12"}, S{"F4", "F12"})},
            {"zoomIn", EditorSettings::tr("Larger text"), look, {"Ctrl++", "Ctrl+="}},
            {"zoomOut", EditorSettings::tr("Smaller text"), look, {"Ctrl+-"}},
            {"zoomReset", EditorSettings::tr("The usual text size"), look, {}},
    };
}
}  // namespace

EditorSettings::EditorSettings(Settings& settings, QObject* parent): QObject(parent), settings(settings) {
    auto& part = settings.getCustomElement(CUSTOM);
    part.getInt("editorFontSize", size);
    size = std::clamp(size, LEAST, MOST);
    if (std::string name; part.getString("editorFont", name) && !name.empty()) {
        family = QString::fromStdString(name);
    }
    part.getBool("editorLineNumbers", numbers);
    part.getBool("editorChangeMarks", marking);
    part.getBool("editorChangesBeside", sideBySide);
    part.getBool("editorWrap", wrapped);
    part.getInt("editorLineWidth", width);
    width = std::clamp(width, 0, MOST_LETTERS);
    part.getInt("editorIndent", step);
    step = std::clamp(step, 1, MOST_INDENT);
    part.getBool("editorSuggestions", suggesting);
    part.getBool("editorPairs", pairing);
    if (std::string name; part.getString("editorKeymap", name) && name == "jetbrains") {
        map = QString::fromStdString(name);
    }
    shortcuts = std::make_unique<ShortcutsModel>(settings, actionsOf(map), "editorShortcuts");
    connect(shortcuts.get(), &ShortcutsModel::changed, this, &EditorSettings::readKeys);
    readKeys();
}

EditorSettings::~EditorSettings() = default;

void EditorSettings::readKeys() {
    commands.clear();
    for (const bool own: {true, false}) {  // (the user's own keys win over the keymap's)
        for (int row = 0; row < shortcuts->rowCount(); ++row) {
            const QModelIndex at = shortcuts->index(row);
            const QString id = shortcuts->data(at, ShortcutsModel::IdRole).toString();
            if (shortcuts->data(at, ShortcutsModel::IsDefaultRole).toBool() == own) {
                continue;
            }
            for (const QString& keys: shortcuts->keys(id)) {
                commands.emplace(QKeySequence(keys, QKeySequence::PortableText), id);
            }
        }
    }
}

QString EditorSettings::commandOn(int key, int modifiers) const {
    Qt::KeyboardModifiers m = Qt::KeyboardModifiers(modifiers) & ~Qt::KeypadModifier;
    if (key == Qt::Key_Enter) {
        key = Qt::Key_Return;
    }
    const auto at = [&](Qt::KeyboardModifiers held) {
        const auto it = commands.find(QKeySequence(QKeyCombination(held, static_cast<Qt::Key>(key))));
        return it == commands.end() ? QString() : it->second;
    };
    QString command = at(m);
    if (command.isEmpty() && (m & Qt::ShiftModifier) && key < 0x01000000 && !QChar(key).isLetter()) {
        // A sign that this keyboard writes with Shift ("/" on a German one)
        command = at(m & ~Qt::ShiftModifier);
    }
    return command;
}

void EditorSettings::setKeymap(const QString& name) {
    if (name != map && (name == QLatin1String("standard") || name == QLatin1String("jetbrains"))) {
        map = name;
        shortcuts->setDefaults(actionsOf(map));
        store();
    }
}

void EditorSettings::store() {
    auto& part = settings.getCustomElement(CUSTOM);
    part.setInt("editorFontSize", size);
    part.setString("editorFont", family.toStdString());
    part.setBool("editorLineNumbers", numbers);
    part.setBool("editorChangeMarks", marking);
    part.setBool("editorChangesBeside", sideBySide);
    part.setBool("editorWrap", wrapped);
    part.setInt("editorLineWidth", width);
    part.setInt("editorIndent", step);
    part.setBool("editorSuggestions", suggesting);
    part.setBool("editorPairs", pairing);
    part.setString("editorKeymap", map.toStdString());
    settings.customSettingsChanged();
    Q_EMIT changed();
}

void EditorSettings::setFontSize(int pixels) {
    pixels = std::clamp(pixels, LEAST, MOST);
    if (size != pixels) {
        size = pixels;
        store();
    }
}

void EditorSettings::zoom(int by) { setFontSize(by == 0 ? FONT_SIZE : size + by); }

void EditorSettings::setFont(const QString& name) {
    if (!name.isEmpty() && family != name) {
        family = name;
        store();
    }
}

QVariantList EditorSettings::fonts() const {
    const auto entry = [](const QString& text, const QString& value) {
        return QVariantMap{{"text", text}, {"value", value}};
    };
    QVariantList list{entry(tr("Monospaced (the system's)"), QStringLiteral("monospace")),
                      entry(tr("Sans serif (the system's)"), QStringLiteral("sans-serif")),
                      entry(tr("Serif (the system's)"), QStringLiteral("serif"))};
    QStringList names;
    for (const QString& name: QFontDatabase::families(QFontDatabase::Latin)) {
        if (QFontDatabase::isFixedPitch(name) && !QFontDatabase::isPrivateFamily(name)) {
            names << name;
        }
    }
    if (!names.contains(family) && family != QLatin1String("monospace") && family != QLatin1String("sans-serif") &&
        family != QLatin1String("serif")) {
        names << family;  // (one that was chosen elsewhere)
    }
    for (const QString& name: names) {
        list << entry(name, name);
    }
    return list;
}

void EditorSettings::setLineNumbers(bool on) {
    if (numbers != on) {
        numbers = on;
        store();
    }
}

void EditorSettings::setChangeMarks(bool on) {
    if (marking != on) {
        marking = on;
        store();
    }
}

void EditorSettings::setChangesBeside(bool on) {
    if (sideBySide != on) {
        sideBySide = on;
        store();
    }
}

void EditorSettings::setWrap(bool on) {
    if (wrapped != on) {
        wrapped = on;
        store();
    }
}

void EditorSettings::setLineWidth(int letters) {
    letters = std::clamp(letters, 0, MOST_LETTERS);
    if (width != letters) {
        width = letters;
        store();
    }
}

void EditorSettings::setIndent(int spaces) {
    spaces = std::clamp(spaces, 1, MOST_INDENT);
    if (step != spaces) {
        step = spaces;
        store();
    }
}

void EditorSettings::setSuggestions(bool on) {
    if (suggesting != on) {
        suggesting = on;
        store();
    }
}

void EditorSettings::setPairs(bool on) {
    if (pairing != on) {
        pairing = on;
        store();
    }
}

void EditorSettings::reset() {
    size = FONT_SIZE;
    family = QStringLiteral("monospace");
    numbers = marking = sideBySide = wrapped = suggesting = pairing = true;
    width = 0;
    step = 2;
    map = QStringLiteral("standard");
    shortcuts->setDefaults(actionsOf(map));
    shortcuts->resetAll();
    store();
}

}  // namespace xqt
