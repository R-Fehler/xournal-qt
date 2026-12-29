/*
 * xournal-qt: how the source editor looks and behaves (qt/docs/features/source-editor.md), one for the whole app: the
 * QML object `app.editor`, Settings → Source editor. Kept in the settings ("xournalQt"), applied at once in every open
 * editor.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>

class Settings;

namespace xqt {

class EditorSettings final: public QObject {
    Q_OBJECT
    /// The text's size in pixels (Ctrl + + / -, Ctrl + the wheel, a pinch)
    Q_PROPERTY(int fontSize READ fontSize WRITE setFontSize NOTIFY changed)
    /// The font's family; "monospace", "sans-serif" and "serif" are the system's
    Q_PROPERTY(QString font READ font WRITE setFont NOTIFY changed)
    Q_PROPERTY(bool lineNumbers READ lineNumbers WRITE setLineNumbers NOTIFY changed)
    /// Long lines are wrapped (else the text scrolls sideways)
    Q_PROPERTY(bool wrap READ wrap WRITE setWrap NOTIFY changed)
    /// The longest line in letters, the text in the middle of the room; 0: as wide as there is room
    Q_PROPERTY(int lineWidth READ lineWidth WRITE setLineWidth NOTIFY changed)
    /// Spaces of a step of indentation
    Q_PROPERTY(int indent READ indent WRITE setIndent NOTIFY changed)
    /// Suggestions come while typing (else with their key only)
    Q_PROPERTY(bool suggestions READ suggestions WRITE setSuggestions NOTIFY changed)

public:
    static constexpr int FONT_SIZE = 14, LEAST = 8, MOST = 48;

    explicit EditorSettings(Settings& settings, QObject* parent = nullptr);

    int fontSize() const { return size; }
    void setFontSize(int pixels);
    /// Larger or smaller by a step (1, -1); 0: the usual size again
    Q_INVOKABLE void zoom(int by);
    QString font() const { return family; }
    void setFont(const QString& name);
    /// The fonts to choose from: {text, value} each, those with letters of one width
    Q_INVOKABLE QVariantList fonts() const;
    bool lineNumbers() const { return numbers; }
    void setLineNumbers(bool on);
    bool wrap() const { return wrapped; }
    void setWrap(bool on);
    int lineWidth() const { return width; }
    void setLineWidth(int letters);
    int indent() const { return step; }
    void setIndent(int spaces);
    bool suggestions() const { return suggesting; }
    void setSuggestions(bool on);
    /// All as they are at first
    Q_INVOKABLE void reset();

Q_SIGNALS:
    void changed();

private:
    void store();

    Settings& settings;
    int size = FONT_SIZE;
    QString family = QStringLiteral("monospace");
    bool numbers = true;
    bool wrapped = true;
    int width = 0;
    int step = 2;
    bool suggesting = true;
};

}  // namespace xqt
