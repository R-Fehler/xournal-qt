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

#include <QObject>
#include <QPointer>
#include <QString>
#include <QVariant>

#include "CalcEngine.h"
#include "CalcSession.h"

namespace xqt::calc {

/// The names that fit a word being typed, best first, and how each is written then
std::vector<std::pair<const NameInfo*, QString>> namesFor(const std::vector<NameInfo>& known, const QString& word, bool withRare);

class ProLine: public QObject {
    Q_OBJECT
    /// The session's calculations, those of the keys too, the oldest first: {input, understood, result (TeX, with its = or ≈), problem}
    Q_PROPERTY(QVariantList entries READ entries NOTIFY changed)
    /// One is being calculated
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    /// The engine's names are known (they come a moment after the first look)
    Q_PROPERTY(bool ready READ ready NOTIFY namesChanged)
    /// Rare units and constants are offered too
    Q_PROPERTY(bool rare READ rare WRITE setRare NOTIFY namesChanged)

    /// What the user has defined, values first: {name, tex ("F=12 kN"), insert ("F", "f(")}
    Q_PROPERTY(QVariantList defined READ defined NOTIFY definedChanged)
    /// The results were cleared and can come back (until the next one)
    Q_PROPERTY(bool cleared READ cleared NOTIFY changed)

public:
    explicit ProLine(QObject* parent = nullptr): QObject(parent) {}
    /// Whose values and calculations it shows and changes (always one)
    void setSession(Session* session);

    /// The decimal sign, asked for when needed
    std::function<QString()> decimal;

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
    /// All results, not the values and functions
    Q_INVOKABLE void clear();
    Q_INVOKABLE void undoClear();
    /// A value or function of the user's; "": all of them
    Q_INVOKABLE void forgetDefined(const QString& name);
    /// What is wrong, in words
    static QString problemOf(const Result& result);

    QVariantList entries() const;
    bool busy() const { return waiting > 0; }
    bool ready() const { return !known.empty(); }
    bool rare() const { return withRare; }
    void setRare(bool on);

    QVariantList defined() const;
    bool cleared() const { return session->cleared(); }

    /// The entry as a line of Pro
    QString inputOf(const Past& entry) const;

Q_SIGNALS:
    void changed();
    void namesChanged();
    void definedChanged();

private:
    void look();

    QPointer<Session> session;  ///< (null only while a closed one is replaced)
    std::vector<NameInfo> known;
    bool looking = false;
    bool withRare = false;
    int waiting = 0;
};

}  // namespace xqt::calc
