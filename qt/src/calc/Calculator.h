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

#include <vector>

#include <QObject>
#include <QString>
#include <QVariantList>

#include "CalcEngine.h"
#include "CalcFormula.h"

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
    /// It can be shown both ways: as a fraction or root, and as a decimal
    Q_PROPERTY(bool twoForms READ twoForms NOTIFY changed)
    /// What is wrong ("": nothing)
    Q_PROPERTY(QString problem READ problem NOTIFY changed)
    /// "", "shift", "alpha", "hyp", "sto", "rcl"
    Q_PROPERTY(QString modifier READ modifier NOTIFY changed)
    /// "DEG", "RAD", "GRA"
    Q_PROPERTY(QString angle READ angleName NOTIFY changed)
    Q_PROPERTY(bool engineering READ engineering NOTIFY changed)
    /// The calculations before, the oldest first: {formula, result} (TeX)
    Q_PROPERTY(QVariantList history READ history NOTIFY historyChanged)

public:
    explicit Calculator(QObject* parent = nullptr);

    /// The keys: rows of {id, face, tex (the face is TeX), shift, shiftTex, alpha, alphaTex, kind}. Rows 0-4 have six
    /// columns, those of the digits five.
    Q_INVOKABLE static QVariantList keys();
    /// {title, entries: [{tex, name, action}]} of the lists of units and constants
    Q_INVOKABLE static QVariantList units();
    Q_INVOKABLE static QVariantList constants();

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
    /// The result as text, as it is shown now ("": none)
    Q_INVOKABLE QString resultText() const;

    QString formula() const;
    int place() const { return answered ? -1 : entered.place(); }
    bool empty() const { return entered.empty(); }
    QString result() const;
    bool isLook() const { return shown.ok && !answered; }
    bool twoForms() const { return shown.ok && !shown.exactTex.empty(); }
    QString problem() const { return wrong; }
    QString modifier() const { return pending; }
    QString angleName() const;
    bool engineering() const { return inThousands; }
    QVariantList history() const { return past; }

    /// The decimal sign shown ("." or ","; the language's by default)
    void setDecimal(const QString& sign);

    static constexpr int MAX_HISTORY = 100;

Q_SIGNALS:
    void changed();
    void historyChanged();
    /// The lists of the panel: "units", "constants"
    void listAsked(const QString& list);
    /// The result is on the clipboard
    void copied();

private:
    void calculate(bool solve = false, const std::string& store = {}, int addToMemory = 0);
    void lookAhead();
    void edited();
    /// Before something is typed behind a result: a new formula, going on with Ans when it needs a value before it
    void begin(bool needsValue);
    Request request() const;

    Formula entered;
    Result shown;
    bool answered = false;  ///< `shown` is the result of `entered` (=), not a look at it
    bool asDecimal = false;
    bool inThousands = false;
    Angle angle = Angle::Degrees;
    QString pending;
    QString wrong;
    QString decimalSign;
    QVariantList past;
    std::vector<Formula> pastFormulas;
    quint64 asked = 0;  ///< the newest calculation asked for: an older one's answer is not shown
};

}  // namespace xqt::calc
