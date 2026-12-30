/*
 * xournal-qt: the calculator of a window (qt/docs/features/calculator.md): its keys, what SHIFT, ALPHA, STO and RCL make
 * of the next one, the formula being entered, the result and the calculations before. The panel (CalculatorPanel.qml)
 * shows it and presses its keys; the calculating is the Engine's, on its thread.
 *
 * GUI thread.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <vector>

#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QVariantList>

#include "CalcCell.h"
#include "CalcEngine.h"
#include "CalcPro.h"
#include "CalcFormula.h"
#include "CalcSession.h"

namespace xqt::calc {

class Calculator: public QObject {
    Q_OBJECT
    /// The formula as TeX with the marks of the cursor's places, and the place the cursor is at (-1: none is shown, a
    /// result is)
    Q_PROPERTY(QString formula READ formula NOTIFY changed)
    Q_PROPERTY(int place READ place NOTIFY changed)
    Q_PROPERTY(bool empty READ empty NOTIFY changed)
    /// The result (TeX), or while typing what it would be (`look`: as a decimal)
    Q_PROPERTY(QString result READ result NOTIFY changed)
    Q_PROPERTY(bool look READ isLook NOTIFY changed)
    /// What stands before the result: "=", or "" for "x=…"
    Q_PROPERTY(QString relation READ relation NOTIFY changed)
    /// What is wrong ("": nothing)
    Q_PROPERTY(QString problem READ problem NOTIFY changed)
    /// "", "shift", "alpha", "hyp", "sto", "rcl"
    Q_PROPERTY(QString modifier READ modifier NOTIFY changed)
    /// "DEG", "RAD", "GRA"
    Q_PROPERTY(QString angle READ angleName NOTIFY changed)
    Q_PROPERTY(bool engineering READ engineering NOTIFY changed)
    /// The calculations before, of the keys and of Pro, the oldest first: {formula, result} (TeX; the result with its sign)
    Q_PROPERTY(QVariantList history READ history NOTIFY historyChanged)
    /// The one of them whose result is the one shown (-1: none)
    Q_PROPERTY(int current READ current NOTIFY changed)
    /// The value of this letter is asked for ("": none is; TeX), and what it is now ("": it has none)
    Q_PROPERTY(QString asking READ asking NOTIFY changed)
    Q_PROPERTY(QString askedValue READ askedValue NOTIFY changed)
    /// …and the formula it is in
    Q_PROPERTY(QString askedFor READ askedFor NOTIFY changed)
    /// What was not understood of what was pasted, or how it was meant ("": nothing to say)
    Q_PROPERTY(QString note READ note NOTIFY noteChanged)
    /// Pasted formulas still to come after this one
    Q_PROPERTY(int coming READ coming NOTIFY changed)
    /// Whose values it calculates with: the names of the sessions ("": its own, always the first), and which it is now
    Q_PROPERTY(QStringList sessions READ sessions NOTIFY sessionsChanged)
    Q_PROPERTY(int session READ sessionIndex NOTIFY sessionsChanged)
    /// The line of the engine's own language (CalcPro.h)
    Q_PROPERTY(QObject* pro READ proLine CONSTANT)

public:
    explicit Calculator(QObject* parent = nullptr);

    /// The keys: rows of {id, face, tex (the face is TeX), shift, shiftTex, alpha, alphaTex, kind}. Rows 0-4 have six
    /// columns, those of the digits five.
    Q_INVOKABLE static QVariantList keys();
    /// {title, entries: [{tex, name, action}]} of the lists of units and constants
    Q_INVOKABLE static QVariantList units();
    Q_INVOKABLE static QVariantList constants();
    Q_INVOKABLE QVariantList letters() const;

    /// A key was pressed (`shifted`: held, for what SHIFT makes of it).
    Q_INVOKABLE void press(const QString& key, bool shifted = false);
    /// An entry of the lists, or what a key of the keyboard means.
    Q_INVOKABLE void act(const QString& action);
    /// A key of the keyboard; false when it is none of the calculator's.
    Q_INVOKABLE bool type(int key, const QString& text, int modifiers);
    /// Whether type() would take it
    Q_INVOKABLE static bool takes(int key, const QString& text, int modifiers);
    Q_INVOKABLE void setPlace(int place);
    /// A calculation of the history again, to be changed or calculated.
    Q_INVOKABLE void recall(int index);
    Q_INVOKABLE void clearHistory();
    /// Takes calculations out of the history.
    Q_INVOKABLE void forget(const QVariantList& entries);
    /// To paste elsewhere: "result" (as text), "latex", "typst" or "qalculate". Without entries the formula being entered,
    /// with its result once it is calculated, in the line of a text; entries of the history as one block, below each
    /// other and lined up at their =.
    Q_INVOKABLE QString written(const QString& format, const QVariantList& entries = {}) const;
    Q_INVOKABLE void copy(const QString& format, const QVariantList& entries = {});
    /// Calculations as lines for a cell in Markdown (qt/docs/features/calc-cells.md); `known`: the names it has there. `entries`: places
    /// in the history, or of Pro's when `ofPro`
    CellLines cellLines(const std::vector<int>& entries, const std::set<std::string>& known, bool ofPro = false) const;
    /// Formulas from elsewhere (CalcReader; the clipboard's by default). One without a = goes to the cursor, others take
    /// the place of what is there; several are calculated one after the other, asking for the letters without a value.
    Q_INVOKABLE void paste(const QString& text = {});
    Q_INVOKABLE void dismissNote();
    /// Reads what was kept in this file, and keeps it there from now on: the memories, the history, the angle's unit. Every
    /// calculator with this file has the same.
    void keepIn(const QString& file);
    /// A session of somebody else (a document's), to be chosen here as long as it lives.
    void offer(Session* session);
    /// …and to be used now, or its own again (nullptr)
    void use(Session* session);
    Q_INVOKABLE void useSession(int index);
    QStringList sessions() const;
    int sessionIndex() const;
    Session* currentSession() const { return session; }
    /// The result as text, as it is shown now ("": none)
    Q_INVOKABLE QString resultText() const;

    QString formula() const;
    int place() const { return answered ? -1 : entered.place(); }
    bool empty() const { return entered.empty(); }
    QString result() const;
    bool isLook() const { return shown.ok && !answered; }
    QString relation() const;
    QString problem() const { return wrong; }
    QString modifier() const { return pending; }
    QString angleName() const;
    bool engineering() const { return inThousands; }
    QVariantList history() const;
    int current() const;
    QString asking() const;
    QString askedValue() const;
    QString askedFor() const;
    QString note() const { return said; }
    QObject* proLine() const { return pro; }
    int coming() const { return static_cast<int>(queue.size()); }

    /// The decimal sign shown ("." or ","; the language's by default)
    void setDecimal(const QString& sign);

Q_SIGNALS:
    void changed();
    void historyChanged();
    void noteChanged();
    void sessionsChanged();
    /// The lists of the panel: "units", "constants", "letters"
    void listAsked(const QString& list);
    /// Something is on the clipboard
    void copied();

private:
    /// How a result is shown
    enum class As { Exact, Decimal, Mixed, Degrees, Factors };
    void calculate(bool solve = false, const std::string& store = {}, int addToMemory = 0, As as = As::Exact);
    void ask(Request request, std::function<void(const Result&)> then);
    const Form& formOf(As as) const;
    void showAs(As as);
    /// = : asks for the letters without a value, then calculates
    void equals();
    /// CALC: the letters in the formula, one after the other (`all`: also those with a value)
    void startAsking(bool all);
    void nextOfQueue();
    void say(const QString& note);
    /// A letter of the keyboard, or what it completes: pi, sin(, F_max
    bool typeLetter(const QString& text);
    void askNext(bool store);
    void stopAsking();
    Past entryOf(const Formula& formula, bool solved) const;
    /// Another way in (Pro, another window) calculated something: the result shown is no longer the last one
    void calculatedElsewhere();
    /// Shows this session from now on
    void show(Session* session);
    /// Its calculations the keys show (not those of Pro that failed)
    std::vector<const Past*> seen() const;
    const std::map<std::string, Memory>& memories() const { return session->memories(); }
    void lookAhead();
    void edited();
    /// Before something is typed behind a result: a new formula, going on with Ans when it needs a value before it
    void begin(bool needsValue);
    Request request() const;

    Formula entered;
    Result shown;
    bool answered = false;  ///< `shown` is the result of `entered` (=), not a look at it
    As as = As::Exact;
    bool solved = false;       ///< `shown` are solutions for x
    quint64 kept = 0;          ///< …and this one of the history is it (0: none)
    bool goesOn = false;       ///< the last result is of Pro: an operator typed first goes on with it
    bool inThousands = false;
    QString pending;
    QString wrong;
    QString decimalSign;
    std::map<std::string, Memory> before;    ///< what the letters held before the result shown (what its Ans stood for)
    std::vector<std::string> toAsk;
    std::deque<Formula> queue;      ///< pasted, still to be calculated
    std::set<std::string> settled;  ///< letters asked for or calculated since the paste
    bool pasted = false;            ///< the formula is: its letters are asked for
    bool below = false;             ///< what is typed goes below the letter before (after _)
    QString said;
    Formula calcFormula;  ///< CALC's formula, while its values are asked for
    std::shared_ptr<Session> mine;  ///< its own
    std::vector<QPointer<Session>> others;
    Session* session = nullptr;  ///< the one it shows: `mine` or one of the others
    std::vector<QMetaObject::Connection> links;  ///< to the session it shows
    bool adding = false;
    ProLine* pro = nullptr;      ///< (a child)
    quint64 asked = 0;  ///< the newest calculation asked for: an older one's answer is not shown
};

}  // namespace xqt::calc
