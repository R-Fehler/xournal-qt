/*
 * xournal-qt: what the calculator knows (qt/docs/features/calculator.md): the values, the functions, Ans and the calculations
 * done so far. Its keys (Calculator) and Pro (ProLine) both show and change this one.
 *
 * GUI thread.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include <QJsonObject>
#include <QObject>
#include <QString>

#include "CalcEngine.h"
#include "CalcFormula.h"

namespace xqt::calc {

/// A calculation done
struct Past {
    quint64 id = 0;
    std::optional<Formula> formula;  ///< for the keys (nothing: a line of Pro they cannot show)
    Angle angle = Angle::Degrees;    ///< …and its angles
    QString input;                   ///< as typed in Pro ("": it is from the keys)
    QString tex;                     ///< as shown
    QString latex, typst, qalculate;  ///< to paste
    QString latexValues, typstValues;  ///< with its letters' values ("": there are none)
    Form result;    ///< of the keys: bare; of Pro: with its signs, "= 1/3 ≈ 0.333"
    QString value;  ///< of Pro: only the result, as text
    QString problem;  ///< of Pro: why there is none
    bool solved = false;

    [[nodiscard]] bool fromPro() const { return !input.isEmpty(); }
    /// The result behind its sign
    [[nodiscard]] Form withSign() const;
    /// As a line to paste: "latex", "typst", "qalculate" or "result"; `block`: with & where the lines are lined up
    [[nodiscard]] QString written(const QString& format, bool block) const;
};

class Session: public QObject {
    Q_OBJECT

public:
    explicit Session(QObject* parent = nullptr): QObject(parent) {}

    const std::vector<Past>& past() const { return all; }
    quint64 add(Past one);
    void remove(quint64 id);
    /// The result written another way
    void showAs(quint64 id, const Form& result);
    /// All calculations, not the values and functions; they can come back until the next one
    void clear();
    void undoClear();
    bool cleared() const { return !before.empty(); }

    /// With Ans and PreAns
    const std::map<std::string, Memory>& memories() const { return held; }
    /// …without them
    std::map<std::string, Memory> values() const;
    const std::map<std::string, OwnFunction>& functions() const { return own; }
    /// What a calculation left behind
    void tell(const Result& result);
    /// Everything forgotten, by the engine too
    void reset();
    /// Counts the resets: what was asked for before one no longer counts
    quint64 epoch() const { return resets; }

    Angle angle = Angle::Degrees;  ///< of the keys

    /// Reads what was kept in this file, and keeps it there from now on
    void keepIn(const QString& file);
    void save() const;

    static constexpr int MAX_PAST = 200;

Q_SIGNALS:
    void pastChanged();
    void valuesChanged();

private:
    QJsonObject saved() const;
    void load(const QJsonObject& from);

    std::vector<Past> all;
    std::vector<Past> before;  ///< cleared
    std::map<std::string, Memory> held;
    std::map<std::string, OwnFunction> own;
    quint64 newest = 0;
    quint64 resets = 0;
    QString file;
};

QString angleName(Angle angle);

}  // namespace xqt::calc
