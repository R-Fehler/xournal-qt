#include "EditorSettings.h"

#include <QFontDatabase>
#include <QVariantMap>
#include <algorithm>

#include "control/settings/Settings.h"

namespace xqt {

namespace {
constexpr const char* CUSTOM = "xournalQt";
constexpr int MOST_LETTERS = 400, MOST_INDENT = 8;
}  // namespace

EditorSettings::EditorSettings(Settings& settings, QObject* parent): QObject(parent), settings(settings) {
    auto& part = settings.getCustomElement(CUSTOM);
    part.getInt("editorFontSize", size);
    size = std::clamp(size, LEAST, MOST);
    if (std::string name; part.getString("editorFont", name) && !name.empty()) {
        family = QString::fromStdString(name);
    }
    part.getBool("editorLineNumbers", numbers);
    part.getBool("editorWrap", wrapped);
    part.getInt("editorLineWidth", width);
    width = std::clamp(width, 0, MOST_LETTERS);
    part.getInt("editorIndent", step);
    step = std::clamp(step, 1, MOST_INDENT);
    part.getBool("editorSuggestions", suggesting);
}

void EditorSettings::store() {
    auto& part = settings.getCustomElement(CUSTOM);
    part.setInt("editorFontSize", size);
    part.setString("editorFont", family.toStdString());
    part.setBool("editorLineNumbers", numbers);
    part.setBool("editorWrap", wrapped);
    part.setInt("editorLineWidth", width);
    part.setInt("editorIndent", step);
    part.setBool("editorSuggestions", suggesting);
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

void EditorSettings::reset() {
    size = FONT_SIZE;
    family = QStringLiteral("monospace");
    numbers = wrapped = suggesting = true;
    width = 0;
    step = 2;
    store();
}

}  // namespace xqt
