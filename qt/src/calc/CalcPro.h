/*
 * xournal-qt: the calculator's Pro line (qt/docs/features/calculator.md): the engine's own language in a line of text, with the
 * results above it.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <functional>
#include <map>
#include <string>
#include <vector>

#include <QJsonArray>
#include <QObject>
#include <QString>
#include <QVariant>

#include "CalcEngine.h"

namespace xqt::calc {

class ProLine: public QObject {
    Q_OBJECT
    /// The calculations, the oldest first: {input, understood, result (TeX, with its = or ≈), problem}
    Q_PROPERTY(QVariantList entries READ entries NOTIFY changed)
    /// One is being calculated
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    /// The engine's names are known (they come a moment after the first look)
    Q_PROPERTY(bool ready READ ready NOTIFY namesChanged)
    /// Rare units and constants are offered too
    Q_PROPERTY(bool rare READ rare WRITE setRare NOTIFY namesChanged)

public:
    explicit ProLine(QObject* parent = nullptr);

    /// The decimal sign and the letters with a value, asked for when needed
    std::function<QString()> decimal;
    std::function<std::vector<std::string>()> letters;

    Q_INVOKABLE void enter(const QString& text);
    /// What the word before `cursor` may become: {insert, name, about}; functions, constants, units, and the letters with a value
    Q_INVOKABLE QVariantList suggestions(const QString& text, int cursor);
    /// The line with a suggestion in place of the word before the cursor: {text, cursor}
    Q_INVOKABLE QVariantMap completed(const QString& text, int cursor, const QString& name) const;
    /// The function whose brackets the cursor is in: "integrate(Function; [Lower limit]; …)" ("": none)
    Q_INVOKABLE QString signatureAt(const QString& text, int cursor);
    /// All "functions", "constants" or "units" whose names, title or category have every word of `search`: {name, insert, title,
    /// category, detail, about}
    Q_INVOKABLE QVariantList names(const QString& kind, const QString& search);
    /// To paste elsewhere: "latex", "typst", "text" (both sides) or "result"
    Q_INVOKABLE QString written(int entry, const QString& format) const;
    Q_INVOKABLE void copy(int entry, const QString& format) const;
    Q_INVOKABLE void forget(int entry);
    Q_INVOKABLE void clear();

    QVariantList entries() const;
    bool busy() const { return waiting > 0; }
    bool ready() const { return !known.empty(); }
    bool rare() const { return withRare; }
    void setRare(bool on);

    QJsonArray saved() const;
    void load(const QJsonArray& from);

    static constexpr int MAX_ENTRIES = 100;

Q_SIGNALS:
    void changed();
    void namesChanged();
    /// Entries to be kept have changed
    void toSave();
    /// `F := 5` gave a letter a value
    void memoriesChanged(const std::map<std::string, xqt::calc::Memory>& memories);

private:
    struct Entry {
        QString input;
        Form understood;
        Form result;  ///< with its relation: "= 1/3 ≈ 0.333"
        QString value;  ///< only the result, as text
        QString problem;
    };
    void look();
    static QString problemOf(const Result& result);

    std::vector<Entry> all;
    std::vector<NameInfo> known;
    bool looking = false;
    bool withRare = false;
    int waiting = 0;
};

}  // namespace xqt::calc
