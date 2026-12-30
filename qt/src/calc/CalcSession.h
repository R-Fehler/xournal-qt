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
#include <memory>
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
    /// With letters, functions and an Ans of its own (Engine::newSession). `name`: whose it is ("notes.md"; "": the calculator's)
    explicit Session(QString name = {}, QObject* parent = nullptr);
    ~Session() override;
    /// The one kept in this file: read from it, or the one that is open already (another window's)
    static std::shared_ptr<Session> keptIn(const QString& file);

    /// The engine ends with the app (for whoever uses it first)
    static void stopEngineWithApp();

    int id() const { return number; }
    QString name() const { return called; }
    void setName(const QString& name);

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

    void save() const;

    static constexpr int MAX_PAST = 200;

Q_SIGNALS:
    void pastChanged();
    void valuesChanged();
    /// A calculation came to them, with this id
    void added(quint64 id);
    void nameChanged();

private:
    QJsonObject saved() const;
    void load(const QJsonObject& from);

    const int number;
    QString called;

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
