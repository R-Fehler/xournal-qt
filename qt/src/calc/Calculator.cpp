#include "Calculator.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <optional>
#include <string>
#include <utility>

#include <QClipboard>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QFile>
#include <QLocale>
#include <QPointer>
#include <QSaveFile>
#include <QVariantMap>

namespace xqt::calc {

namespace {

struct Key {
    const char* id;
    const char* face;
    const char* action;
    const char* shift = "";
    const char* shiftAction = "";
    const char* alpha = "";
    const char* alphaAction = "";
    const char* kind = "function";
};

// Faces starting with $ are TeX. Actions: see Calculator::act.
constexpr Key KEYS[] = {
        // (the cursor's keys lie over the middle of the first two rows)
        {"shift", "SHIFT", "shift", "", "", "", "", "shift"},
        {"alpha", "ALPHA", "alpha", "", "", "", "", "alpha"},
        {"units", "UNIT", "list:units", "CONST", "list:constants"},
        {"angle", "DEG", "angle"},

        {"x", "$x", "var:x", "SOLVE", "solve", "$=", "op:="},
        {"integral", "$\\int dx", "part:integral", "$\\frac{d}{dx}", "part:derivative"},
        {"inverse", "$x^{-1}", "power:-1", "$x!", "post:!"},
        {"logbase", "$\\log_x y", "part:logbase", "$\\Sigma", "part:sum", "$\\Pi", "part:product"},

        {"fraction", "$\\frac{x}{y}", "part:fraction", "$x\\frac{y}{z}", "part:mixed"},
        {"root", "$\\sqrt{x}", "part:root", "$\\sqrt[3]{x}", "cuberoot"},
        {"square", "$x^2", "power:2", "$x^3", "power:3"},
        {"power", "$x^y", "part:power", "$\\sqrt[x]{y}", "part:nthroot"},
        {"log", "log", "fn:log", "$10^x", "tento"},
        {"ln", "ln", "fn:ln", "$e^x", "eto"},

        {"negative", "(−)", "op:neg", "", "", "A", "var:A"},
        {"degrees", "° ′ ″", "dms", "FACT", "factors", "B", "var:B"},
        {"hyp", "hyp", "hyp", "$|x|", "part:abs", "C", "var:C"},
        {"sin", "sin", "fn:sin", "$\\sin^{-1}", "fn:asin", "D", "var:D"},
        {"cos", "cos", "fn:cos", "$\\cos^{-1}", "fn:acos", "E", "var:E"},
        {"tan", "tan", "fn:tan", "$\\tan^{-1}", "fn:atan", "F", "var:F"},

        {"rcl", "RCL", "rcl", "STO", "sto"},
        {"eng", "ENG", "eng", "$i", "var:i"},
        {"open", "(", "open", "%", "post:%"},
        {"close", ")", "close", ";", "separator", "X", "var:X"},
        {"form", "S⇌D", "form", "$x\\frac{y}{z}", "mixedform", "Y", "var:Y"},
        {"memory", "M+", "memory:+", "M−", "memory:-", "M", "var:M"},

        {"7", "7", "digit:7", "CONST", "list:constants", "", "", "digit"},
        {"8", "8", "digit:8", "CONV", "convert", "", "", "digit"},
        {"9", "9", "digit:9", "", "", "", "", "digit"},
        {"delete", "DEL", "delete", "", "", "", "", "delete"},
        {"clear", "AC", "clear", "CLR ALL", "reset", "", "", "delete"},

        {"4", "4", "digit:4", "", "", "", "", "digit"},
        {"5", "5", "digit:5", "", "", "", "", "digit"},
        {"6", "6", "digit:6", "", "", "", "", "digit"},
        {"times", "×", "op:*", "nPr", "fn:perm", "GCD", "fn:gcd", "digit"},
        {"divide", "÷", "op:/", "nCr", "fn:comb", "LCM", "fn:lcm", "digit"},

        {"1", "1", "digit:1", "", "", "", "", "digit"},
        {"2", "2", "digit:2", "", "", "", "", "digit"},
        {"3", "3", "digit:3", "", "", "", "", "digit"},
        {"plus", "+", "op:+", "Pol", "fn:pol", "", "", "digit"},
        {"minus", "−", "op:-", "Rec", "fn:rec", "", "", "digit"},

        {"0", "0", "digit:0", "COPY", "copy", "", "", "digit"},
        {"decimal", ".", "digit:.", "Ran#", "random", "", "", "digit"},
        {"exponent", "$\\times 10^x", "exponent", "$\\pi", "var:pi", "$e", "var:e", "digit"},
        {"ans", "Ans", "var:Ans", "", "", "PreAns", "var:PreAns", "digit"},
        {"equals", "=", "equals", "CALC", "calc", "", "", "equals"},
};
constexpr std::array<int, 9> ROWS{4, 4, 6, 6, 6, 5, 5, 5, 5};

const Key* keyOf(const QString& id) {
    for (const Key& k: KEYS) {
        if (id == QLatin1String(k.id)) {
            return &k;
        }
    }
    return nullptr;
}

/// A unit: how it is shown and what the engine calls it.
struct Unit {
    const char* tex;
    const char* expr;
};
struct UnitGroup {
    const char* title;
    std::vector<Unit> units;
};
const std::vector<UnitGroup>& unitGroups() {
    static const std::vector<UnitGroup> all{
            {QT_TRANSLATE_NOOP("Calculator", "Length"),
             {{"mm", "mm"}, {"cm", "cm"}, {"m", "m"}, {"km", "km"}, {"\\mu m", "um"}, {"in", "in"}, {"ft", "ft"}, {"mi", "mi"}}},
            {QT_TRANSLATE_NOOP("Calculator", "Mass"),
             {{"mg", "mg"}, {"g", "g"}, {"kg", "kg"}, {"t", "tonne"}, {"lb", "lb"}, {"oz", "oz"}}},
            {QT_TRANSLATE_NOOP("Calculator", "Time"),
             {{"ms", "ms"}, {"s", "s"}, {"min", "min"}, {"h", "h"}, {"d", "day"}, {"Hz", "Hz"}, {"kHz", "kHz"}}},
            {QT_TRANSLATE_NOOP("Calculator", "Force and pressure"),
             {{"N", "N"}, {"kN", "kN"}, {"Pa", "Pa"}, {"kPa", "kPa"}, {"MPa", "MPa"}, {"GPa", "GPa"}, {"bar", "bar"}, {"psi", "psi"}}},
            {QT_TRANSLATE_NOOP("Calculator", "Energy and power"),
             {{"J", "J"}, {"kJ", "kJ"}, {"kWh", "kWh"}, {"eV", "eV"}, {"cal", "cal"}, {"W", "W"}, {"kW", "kW"}, {"MW", "MW"}}},
            {QT_TRANSLATE_NOOP("Calculator", "Electricity"),
             {{"V", "V"}, {"A", "A"}, {"mA", "mA"}, {"\\Omega", "ohm"}, {"k\\Omega", "kohm"}, {"\\mu F", "uF"}, {"H", "H"}, {"T", "T"}, {"C", "C"}}},
            {QT_TRANSLATE_NOOP("Calculator", "Temperature, amount, volume"),
             {{"K", "K"}, {"^\\circ C", "°C"}, {"^\\circ F", "°F"}, {"mol", "mol"}, {"l", "L"}, {"ml", "mL"}}},
    };
    return all;
}

struct Constant {
    const char* tex;
    const char* expr;
    const char* name;
};
constexpr Constant CONSTANTS[] = {
        {"c", "speed_of_light", QT_TRANSLATE_NOOP("Calculator", "Speed of light")},
        {"g", "standard_gravity", QT_TRANSLATE_NOOP("Calculator", "Gravity of Earth")},
        {"G", "newtonian_constant", QT_TRANSLATE_NOOP("Calculator", "Constant of gravitation")},
        {"h", "planck", QT_TRANSLATE_NOOP("Calculator", "Planck constant")},
        {"k_B", "boltzmann", QT_TRANSLATE_NOOP("Calculator", "Boltzmann constant")},
        {"N_A", "avogadro", QT_TRANSLATE_NOOP("Calculator", "Avogadro constant")},
        {"R", "gas_constant", QT_TRANSLATE_NOOP("Calculator", "Gas constant")},
        {"q_e", "elementary_charge", QT_TRANSLATE_NOOP("Calculator", "Elementary charge")},
        {"m_e", "electron_mass", QT_TRANSLATE_NOOP("Calculator", "Mass of the electron")},
        {"m_p", "proton_mass", QT_TRANSLATE_NOOP("Calculator", "Mass of the proton")},
        {"\\varepsilon_0", "electric_constant", QT_TRANSLATE_NOOP("Calculator", "Electric constant")},
        {"\\mu_0", "magnetic_constant", QT_TRANSLATE_NOOP("Calculator", "Magnetic constant")},
        {"\\sigma", "stefan", QT_TRANSLATE_NOOP("Calculator", "Stefan-Boltzmann constant")},
};

QString tr2(const char* s) { return QCoreApplication::translate("Calculator", s); }

/// A function with its bracket: sin( and what the engine calls it.
std::optional<Node> function(const QString& name) {
    struct Name {
        const char* tex;
        const char* expr;
        const char* typst = "";  // ("": as the engine's)
    };
    static const QHash<QString, Name> all{
            {"sin", {"\\sin(", "sin("}},          {"cos", {"\\cos(", "cos("}},
            {"tan", {"\\tan(", "tan("}},          {"asin", {"\\sin^{-1}(", "asin(", "sin^(-1)("}},
            {"acos", {"\\cos^{-1}(", "acos(", "cos^(-1)("}},   {"atan", {"\\tan^{-1}(", "atan(", "tan^(-1)("}},
            {"sinh", {"\\sinh(", "sinh("}},       {"cosh", {"\\cosh(", "cosh("}},
            {"tanh", {"\\tanh(", "tanh("}},       {"asinh", {"\\sinh^{-1}(", "asinh(", "sinh^(-1)("}},
            {"acosh", {"\\cosh^{-1}(", "acosh(", "cosh^(-1)("}}, {"atanh", {"\\tanh^{-1}(", "atanh(", "tanh^(-1)("}},
            {"log", {"\\log(", "log10(", "log("}},        {"ln", {"\\ln(", "ln("}},
            {"perm", {"\\mathrm{nPr}(", "perm(", "\"nPr\"("}}, {"comb", {"\\mathrm{nCr}(", "comb(", "\"nCr\"("}},
            {"gcd", {"\\mathrm{GCD}(", "gcd(", "\"GCD\"("}},  {"lcm", {"\\mathrm{LCM}(", "lcm(", "\"LCM\"("}},
            {"pol", {"\\mathrm{Pol}(", "pol(", "\"Pol\"("}},  {"rec", {"\\mathrm{Rec}(", "rec(", "\"Rec\"("}}};
    const auto it = all.constFind(name);
    return it == all.constEnd() ? std::nullopt : std::optional(symbol(Role::Open, it->tex, it->expr, *it->typst ? it->typst : it->expr));
}

/// \\mu m as "µm"
std::string typstUnit(const char* tex) {
    QString s = QString::fromUtf8(tex);
    s.replace(QLatin1String("\\mu "), QStringLiteral("µ")).replace(QLatin1String("\\Omega"), QStringLiteral("Ω")).replace(QLatin1String("^\\circ "), QStringLiteral("°"));
    return ("\"" + s + "\"").toStdString();
}

std::optional<Part> partOf(const QString& name) {
    static const QHash<QString, Part> all{{"fraction", Part::Fraction},     {"mixed", Part::Mixed},
                                          {"root", Part::Root},             {"nthroot", Part::NthRoot},
                                          {"power", Part::Power},           {"logbase", Part::LogBase},
                                          {"abs", Part::Abs},               {"integral", Part::Integral},
                                          {"derivative", Part::Derivative}, {"sum", Part::Sum},
                                          {"product", Part::Product}};
    const auto it = all.constFind(name);
    return it == all.constEnd() ? std::nullopt : std::optional(*it);
}

/// What a key of the keyboard does ("": nothing here).
QString actionOf(int key, const QString& text, int modifiers) {
    if (modifiers & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) {
        return {};
    }
    switch (key) {
        case Qt::Key_Return:
        case Qt::Key_Enter: return QStringLiteral("equals");
        case Qt::Key_Backspace: return QStringLiteral("delete");
        case Qt::Key_Delete: return QStringLiteral("clear");
        case Qt::Key_Left: return QStringLiteral("move:left");
        case Qt::Key_Right: return QStringLiteral("move:right");
        case Qt::Key_Up: return QStringLiteral("move:up");
        case Qt::Key_Down: return QStringLiteral("move:down");
        case Qt::Key_Home: return QStringLiteral("move:start");
        case Qt::Key_End: return QStringLiteral("move:end");
        default: break;
    }
    if (text.size() != 1) {
        return {};
    }
    const QChar c = text[0];
    if (c >= u'0' && c <= u'9') {
        return QStringLiteral("digit:") + c;
    }
    switch (c.unicode()) {
        case u'.':
        case u',': return QStringLiteral("digit:.");
        case u'+': return QStringLiteral("op:+");
        case u'-': return QStringLiteral("op:-");
        case u'*':
        case u'×': return QStringLiteral("op:*");
        case u'/': return QStringLiteral("part:fraction");
        case u':':
        case u'÷': return QStringLiteral("op:/");
        case u'^': return QStringLiteral("part:power");
        case u'(': return QStringLiteral("open");
        case u')': return QStringLiteral("close");
        case u';': return QStringLiteral("separator");
        case u'!': return QStringLiteral("post:!");
        case u'%': return QStringLiteral("post:%");
        case u'=': return QStringLiteral("equals");
        case u'x': return QStringLiteral("var:x");
        default: return {};
    }
}

}  // namespace

Calculator::Calculator(QObject* parent): QObject(parent) { decimalSign = QLocale().decimalPoint(); }

QVariantList Calculator::keys() {
    QVariantList rows;
    size_t at = 0;
    const auto face = [](QVariantMap& to, const QString& name, const char* text) {
        const QString t = QString::fromUtf8(text);
        to[name] = t.startsWith(u'$') ? t.mid(1) : t;
        to[name + QStringLiteral("Tex")] = t.startsWith(u'$');
    };
    for (const int count: ROWS) {
        QVariantList row;
        for (int i = 0; i < count; ++i) {
            const Key& k = KEYS[at++];
            QVariantMap m{{QStringLiteral("id"), QLatin1String(k.id)}, {QStringLiteral("kind"), QLatin1String(k.kind)}};
            face(m, QStringLiteral("face"), k.face);
            face(m, QStringLiteral("shift"), k.shift);
            face(m, QStringLiteral("alpha"), k.alpha);
            row.append(m);
        }
        rows.append(QVariant(row));
    }
    return rows;
}

QVariantList Calculator::units() {
    QVariantList groups;
    for (const UnitGroup& g: unitGroups()) {
        QVariantList entries;
        for (const Unit& u: g.units) {
            entries.append(QVariantMap{{QStringLiteral("tex"), QStringLiteral("\\mathrm{%1}").arg(QString::fromUtf8(u.tex))},
                                       {QStringLiteral("name"), QString()},
                                       {QStringLiteral("action"), QStringLiteral("unit:") + QString::fromUtf8(u.expr)}});
        }
        groups.append(QVariantMap{{QStringLiteral("title"), tr2(g.title)}, {QStringLiteral("entries"), entries}});
    }
    return groups;
}

QVariantList Calculator::constants() {
    QVariantList entries;
    for (const Constant& c: CONSTANTS) {
        entries.append(QVariantMap{{QStringLiteral("tex"), QString::fromUtf8(c.tex)},
                                   {QStringLiteral("name"), tr2(c.name)},
                                   {QStringLiteral("action"), QStringLiteral("const:") + QLatin1String(c.expr)}});
    }
    return {QVariantMap{{QStringLiteral("title"), tr("Constants")}, {QStringLiteral("entries"), entries}}};
}

void Calculator::setDecimal(const QString& sign) {
    decimalSign = sign;
    Q_EMIT changed();
}

QString Calculator::angleName() const {
    return angle == Angle::Degrees ? QStringLiteral("DEG") : angle == Angle::Radians ? QStringLiteral("RAD") : QStringLiteral("GRA");
}

QString Calculator::formula() const {
    return QString::fromStdString(entered.tex({.decimal = decimalSign.toStdString(), .marks = true}));
}

const Form& Calculator::formOf(As a) const {
    const Form& f = a == As::Exact ? shown.exact : a == As::Mixed ? shown.mixed : a == As::Degrees ? shown.degrees : shown.factors;
    // (a look while typing is a decimal: the fraction is in the formula already)
    return a == As::Decimal || isLook() || f.empty() ? shown.decimal : f;
}

QString Calculator::result() const { return !shown.ok ? QString() : QString::fromStdString(formOf(as).tex); }
QString Calculator::resultText() const { return !shown.ok ? QString() : QString::fromStdString(formOf(as).text); }
QString Calculator::relation() const { return solved && answered ? QString() : QStringLiteral("="); }
QString Calculator::asking() const { return toAsk.empty() ? QString() : QString::fromStdString(toAsk.front()); }

void Calculator::showAs(As a) {
    as = a;
    if (answered && currentKept && !past.empty()) {
        past.back().result = formOf(as);  // (the history has it as it was shown)
        save();
        Q_EMIT historyChanged();
    }
    Q_EMIT changed();
}

QVariantList Calculator::history() const {
    QVariantList all;
    for (const Entry& e: past) {
        all.append(QVariantMap{{QStringLiteral("formula"), e.tex},
                               {QStringLiteral("result"), (e.solved ? QString() : QStringLiteral("= ")) + QString::fromStdString(e.result.tex)}});
    }
    return all;
}

void Calculator::press(const QString& id, bool shifted) {
    const Key* k = keyOf(id);
    if (!k) {
        return;
    }
    const QString before = pending;
    const bool shift = shifted || before == QLatin1String("shift");
    if (before == QLatin1String("sto") || before == QLatin1String("rcl")) {
        // The letter on the key, without ALPHA
        const QString letter = QLatin1String(k->alphaAction);
        pending.clear();
        if (letter.startsWith(QLatin1String("var:")) && letter.size() == 5 && letter[4].isUpper()) {
            if (before == QLatin1String("rcl")) {
                act(letter);
                return;
            }
            calculate(false, letter.mid(4).toStdString());
            return;
        }
        if (before == QLatin1String("sto") || id == QLatin1String("rcl")) {
            Q_EMIT changed();
            return;
        }
    }
    QString action = QLatin1String(k->action);
    if (shift && *k->shiftAction) {
        action = QLatin1String(k->shiftAction);
    } else if (before == QLatin1String("alpha") && *k->alphaAction) {
        action = QLatin1String(k->alphaAction);
    }
    if (before == QLatin1String("hyp") && (id == QLatin1String("sin") || id == QLatin1String("cos") || id == QLatin1String("tan"))) {
        action += u'h';
    }
    if (action == QLatin1String("shift") || action == QLatin1String("alpha") || action == QLatin1String("hyp") ||
        action == QLatin1String("sto") || action == QLatin1String("rcl")) {
        pending = before == action ? QString() : action;
        Q_EMIT changed();
        return;
    }
    // (hyp then SHIFT then sin: sinh⁻¹)
    pending.clear();
    act(action);
}

void Calculator::begin(bool needsValue) {
    if (!answered) {
        return;
    }
    answered = false;
    entered.clear();
    if (needsValue) {
        entered.insert(symbol(Role::Value, "\\mathrm{Ans}", "xqtAns", "\"Ans\""));
    }
}

void Calculator::edited() {
    answered = false;
    solved = false;
    as = As::Exact;
    wrong.clear();
    lookAhead();
    Q_EMIT changed();
}

void Calculator::act(const QString& action) {
    const qsizetype colon = action.indexOf(u':');
    const QString what = colon < 0 ? action : action.left(colon);
    const QString arg = colon < 0 ? QString() : action.mid(colon + 1);
    pending.clear();

    if (what == QLatin1String("digit")) {
        begin(false);
        entered.insert(symbol(Role::Digit, arg.toStdString(), arg.toStdString()));
    } else if (what == QLatin1String("op")) {
        const bool negative = arg == QLatin1String("neg");
        begin(!negative);
        entered.insert(arg == QLatin1String("*") ? symbol(Role::Operator, "\\times ", "*", "times") :
                       arg == QLatin1String("/") ? symbol(Role::Operator, "\\div ", "/", "div") :
                       negative                  ? symbol(Role::Operator, "-", "-") :
                                                   symbol(Role::Operator, arg.toStdString(), arg.toStdString()));
    } else if (what == QLatin1String("fn")) {
        if (const auto f = function(arg)) {
            begin(false);
            entered.insert(*f);
        }
    } else if (what == QLatin1String("part")) {
        if (const auto p = partOf(arg)) {
            begin(*p == Part::Power);
            entered.insertPart(*p, *p == Part::Fraction);
        }
    } else if (what == QLatin1String("power")) {
        begin(true);
        entered.insertPower(arg.toStdString());
    } else if (what == QLatin1String("cuberoot")) {
        begin(false);
        entered.insertPart(Part::NthRoot);
        entered.insert(symbol(Role::Digit, "3", "3"));
        entered.move(Formula::Move::Right);
    } else if (what == QLatin1String("tento") || what == QLatin1String("eto")) {
        begin(false);
        if (what == QLatin1String("eto")) {
            entered.insert(symbol(Role::Value, "e", "e"));
        } else {
            entered.insert(symbol(Role::Digit, "1", "1"));
            entered.insert(symbol(Role::Digit, "0", "0"));
        }
        entered.insertPart(Part::Power);
    } else if (what == QLatin1String("open")) {
        begin(false);
        entered.insert(symbol(Role::Open, "(", "("));
    } else if (what == QLatin1String("close")) {
        begin(true);
        entered.insert(symbol(Role::Close, ")", ")"));
    } else if (what == QLatin1String("separator")) {
        begin(true);
        entered.insert(symbol(Role::Separator, ";\\,", ";"));
    } else if (what == QLatin1String("post")) {
        begin(true);
        entered.insert(arg == QLatin1String("%") ? symbol(Role::Postfix, "\\%", "*0.01", "%") : symbol(Role::Postfix, "!", "!"));
    } else if (what == QLatin1String("dms") && answered) {
        if (!shown.degrees.empty()) {
            showAs(as == As::Degrees ? As::Exact : As::Degrees);
        } else {
            Q_EMIT changed();
        }
        return;
    } else if (what == QLatin1String("dms")) {
        begin(true);
        entered.insert(symbol(Role::Sexagesimal, "^{\\circ}", ""));
    } else if (what == QLatin1String("exponent")) {
        begin(true);
        entered.insert(symbol(Role::Exponent, "{\\times}10", "E"));
    } else if (what == QLatin1String("var")) {
        begin(false);
        const std::string name = arg.toStdString();
        entered.insert(arg == QLatin1String("pi")                               ? symbol(Role::Value, "\\pi ", "pi", "pi") :
                       arg == QLatin1String("i") || arg == QLatin1String("e") || arg == QLatin1String("x") ? symbol(Role::Value, name, name) :
                                                                                  symbol(Role::Value, "\\mathrm{" + name + "}", "xqt" + name, "\"" + name + "\""));
    } else if (what == QLatin1String("random")) {
        begin(false);
        entered.insert(symbol(Role::Value, "\\mathrm{Ran\\#}", "rand()", "\"Ran#\""));
    } else if (what == QLatin1String("unit")) {
        begin(true);
        for (const UnitGroup& g: unitGroups()) {
            for (const Unit& u: g.units) {
                if (arg == QString::fromUtf8(u.expr)) {
                    entered.insert(symbol(Role::Unit, std::string("\\mathrm{") + u.tex + "}", u.expr, typstUnit(u.tex)));
                }
            }
        }
    } else if (what == QLatin1String("const")) {
        begin(false);
        for (const Constant& c: CONSTANTS) {
            if (arg == QLatin1String(c.expr)) {
                entered.insert(symbol(Role::Value, std::string("{") + c.tex + "}", c.expr, QString::fromUtf8(c.tex).remove(u'\\').replace(QLatin1String("varepsilon"), QLatin1String("epsilon")).toStdString()));
            }
        }
    } else if (what == QLatin1String("convert")) {
        // 3.5 bar ▸ psi: what follows is what it is converted to
        begin(true);
        entered.insert(symbol(Role::Operator, "\\blacktriangleright ", " to "));
        Q_EMIT listAsked(QStringLiteral("units"));
    } else if (what == QLatin1String("delete")) {
        if (answered) {
            answered = false;  // (back to the formula, to change it)
        } else {
            entered.backspace();
        }
    } else if (what == QLatin1String("clear") && !toAsk.empty() && entered.empty()) {
        stopAsking();
    } else if (what == QLatin1String("clear")) {
        entered.clear();
        shown = {};
    } else if (what == QLatin1String("reset")) {
        entered.clear();
        shown = {};
        Engine::instance().reset();
        toAsk.clear();
        memories.clear();
        before.clear();
        clearHistory();
    } else if (what == QLatin1String("move")) {
        using Move = Formula::Move;
        if (answered) {
            // Into the formula again, from the side the key points away from
            if (arg == QLatin1String("up") && !past.empty()) {
                recall(static_cast<int>(past.size()) - 1);
                return;
            }
            entered.move(arg == QLatin1String("right") || arg == QLatin1String("start") ? Move::Start : Move::End);
            edited();
            return;
        }
        const Move m = arg == QLatin1String("left")  ? Move::Left :
                       arg == QLatin1String("right") ? Move::Right :
                       arg == QLatin1String("up")    ? Move::Up :
                       arg == QLatin1String("down")  ? Move::Down :
                       arg == QLatin1String("start") ? Move::Start :
                                                       Move::End;
        if (!entered.move(m) && m == Move::Up && entered.empty() && !past.empty()) {
            recall(static_cast<int>(past.size()) - 1);
            return;
        }
        Q_EMIT changed();
        return;
    } else if (what == QLatin1String("angle")) {
        angle = angle == Angle::Degrees ? Angle::Radians : angle == Angle::Radians ? Angle::Gradians : Angle::Degrees;
        if (!answered) {
            lookAhead();
        }
        save();
        Q_EMIT changed();
        return;
    } else if (what == QLatin1String("form")) {
        showAs(as == As::Exact && !shown.exact.empty() ? As::Decimal : As::Exact);
        return;
    } else if (what == QLatin1String("mixedform")) {
        showAs(as == As::Mixed ? As::Exact : As::Mixed);
        return;
    } else if (what == QLatin1String("factors")) {
        if (answered) {
            showAs(as == As::Factors ? As::Exact : As::Factors);
        } else {
            calculate(false, {}, 0, As::Factors);
        }
        return;
    } else if (what == QLatin1String("calc")) {
        startAsking();
        return;
    } else if (what == QLatin1String("eng")) {
        inThousands = !inThousands;
        if (!answered) {
            lookAhead();
        } else if (!solved) {
            // The result written the other way: calculating the formula again would take the new Ans (or another Ran#)
            Request r = request();
            r.expression = "xqtAns";
            r.keep = false;
            ask(r, [this](const Result& result) {
                if (result.ok) {
                    shown = result;
                    showAs(As::Decimal);
                }
            });
        }
        Q_EMIT changed();
        return;
    } else if (what == QLatin1String("list")) {
        Q_EMIT listAsked(arg);
        Q_EMIT changed();
        return;
    } else if (what == QLatin1String("copy")) {
        copy(QStringLiteral("result"));
        Q_EMIT changed();
        return;
    } else if (what == QLatin1String("memory")) {
        calculate(false, {}, arg == QLatin1String("-") ? -1 : 1);
        return;
    } else if (what == QLatin1String("solve")) {
        calculate(true);
        return;
    } else if (what == QLatin1String("equals")) {
        if (!toAsk.empty()) {
            askNext(true);
        } else {
            calculate(entered.equation());
        }
        return;
    } else {
        return;
    }
    edited();
}

bool Calculator::takes(int key, const QString& text, int modifiers) { return !actionOf(key, text, modifiers).isEmpty(); }

bool Calculator::type(int key, const QString& text, int modifiers) {
    const QString action = actionOf(key, text, modifiers);
    if (action.isEmpty()) {
        return false;
    }
    act(action);
    return true;
}

void Calculator::setPlace(int place) {
    const bool was = answered;
    entered.setPlace(place);
    pending.clear();
    if (was) {
        edited();
    } else {
        Q_EMIT changed();
    }
}

Request Calculator::request() const {
    Request r;
    r.expression = entered.expression();
    r.angle = angle;
    r.engineering = inThousands;
    r.decimal = decimalSign.toStdString();
    return r;
}

void Calculator::ask(Request r, std::function<void(const Result&)> then) {
    const quint64 mine = ++asked;
    const QPointer<Calculator> self(this);
    Engine::instance().calculate(r, [self, mine, then = std::move(then)](const Result& result) {
        QMetaObject::invokeMethod(
                qApp,
                [self, mine, then, result] {
                    if (self && !result.memories.empty()) {
                        self->before = std::exchange(self->memories, result.memories);
                    }
                    if (self && self->asked == mine) {
                        then(result);
                    }
                },
                Qt::QueuedConnection);
    });
}

void Calculator::lookAhead() {
    ++asked;
    if (entered.empty() || entered.hasEmptyBox() || entered.broken() || entered.equation()) {
        shown = {};
        return;
    }
    Request r = request();
    r.keep = false;
    ask(r, [this](const Result& result) {
        shown = result.ok ? result : Result{};
        Q_EMIT changed();
    });
}

void Calculator::calculate(bool solve, const std::string& store, int addToMemory, As as_) {
    pending.clear();
    if (!toAsk.empty()) {
        Q_EMIT changed();  // (first the values asked for)
        return;
    }
    if (entered.empty()) {
        Q_EMIT changed();
        return;
    }
    if (entered.hasEmptyBox(true) || entered.broken()) {
        answered = false;
        shown = {};
        wrong = entered.hasEmptyBox() ? tr("Something is still missing here") : tr("This cannot be calculated as it is written");
        Q_EMIT changed();
        return;
    }
    Request r = request();
    r.solve = solve;
    r.store = store;
    r.addToMemory = addToMemory;
    ask(r, [this, solve, as_](const Result& result) {
        using Problem = Result::Problem;
        shown = result;
        answered = result.ok;
        solved = solve;
        as = inThousands ? As::Decimal : as_;
        wrong = result.ok                            ? QString() :
                result.problem == Problem::Timeout   ? tr("This takes too long to calculate") :
                result.problem == Problem::Complex   ? tr("This has no real result") :
                                                       tr("This has no result");
        if (result.ok) {
            Entry e = entryOf(entered, solve);
            e.result = formOf(as);
            past.push_back(std::move(e));
            if (past.size() > MAX_HISTORY) {
                past.erase(past.begin());
            }
            currentKept = true;
            save();
            Q_EMIT historyChanged();
        }
        Q_EMIT changed();
    });
}

// --- CALC -----------------------------------------------------------------------------------------------------------------

void Calculator::startAsking() {
    if (!toAsk.empty() || entered.empty() || entered.hasEmptyBox() || entered.broken() || entered.equation()) {
        calculate(entered.equation());
        return;
    }
    const std::string expression = entered.expression();
    for (const char* name: {"A", "B", "C", "D", "E", "F", "X", "Y", "M"}) {
        // (none of them starts another's name: xqtAns is not xqtA)
        const std::string memory = std::string("xqt") + name;
        for (size_t at = expression.find(memory); at != std::string::npos; at = expression.find(memory, at + 1)) {
            const size_t end = at + memory.size();
            if (end == expression.size() || !std::isalnum(static_cast<unsigned char>(expression[end]))) {
                toAsk.emplace_back(name);
                break;
            }
        }
    }
    if (toAsk.empty()) {
        calculate();
        return;
    }
    calcFormula = entered;
    askNext(false);
}

void Calculator::askNext(bool store) {
    const auto next = [this] {
        entered.clear();
        edited();
        if (toAsk.empty()) {
            entered = calcFormula;
            entered.move(Formula::Move::End);
            calculate();
        }
    };
    if (!store) {
        next();
        return;
    }
    if (entered.empty()) {  // (as it is)
        toAsk.erase(toAsk.begin());
        next();
        return;
    }
    if (entered.hasEmptyBox(true) || entered.broken()) {
        wrong = tr("This cannot be calculated as it is written");
        Q_EMIT changed();
        return;
    }
    Request r = request();
    r.store = toAsk.front();
    r.onlyStore = true;
    ask(r, [this, next](const Result& result) {
        if (!result.ok) {
            wrong = tr("This has no result");
            Q_EMIT changed();
            return;
        }
        toAsk.erase(toAsk.begin());
        next();
    });
}

void Calculator::stopAsking() {
    toAsk.clear();
    entered = calcFormula;
}

// --- The history, and what is pasted elsewhere -----------------------------------------------------------------------------

Calculator::Entry Calculator::entryOf(const Formula& formula, bool isSolved) const {
    Formula::Values latex;
    Formula::Values typst;
    Formula::Values expression;
    for (const auto& [name, memory]: answered ? before : memories) {
        if (isSolved && name == "X") {
            continue;
        }
        latex["xqt" + name] = memory.tex;
        typst["xqt" + name] = memory.typst;
        expression["xqt" + name] = memory.expression;
    }
    const std::string sign = decimalSign.toStdString();
    Entry e;
    e.formula = formula;
    e.solved = isSolved;
    e.tex = QString::fromStdString(formula.tex({.decimal = sign}));
    e.latex = QString::fromStdString(formula.latex(sign, latex));
    e.typst = QString::fromStdString(formula.typst(sign, typst));
    e.qalculate = QString::fromStdString(formula.qalculate(expression));
    if (isSolved) {
        e.qalculate.replace(QLatin1String("xqtX"), QLatin1String("x"));
        if (!formula.equation()) {
            e.latex += QLatin1String("=0");
            e.typst += QLatin1String(" = 0");
        }
        e.qalculate = QStringLiteral("solve(%1; x)").arg(e.qalculate);
    }
    return e;
}

QString Calculator::written(const QString& format, const QVariantList& entries) const {
    const bool latex = format == QLatin1String("latex");
    const bool typst = format == QLatin1String("typst");
    std::vector<Entry> lines;
    if (entries.isEmpty()) {
        if (format == QLatin1String("result")) {
            return resultText();
        }
        if (entered.empty()) {
            return {};
        }
        if (answered && currentKept && !past.empty()) {
            lines.push_back(past.back());
        } else {
            lines.push_back(entryOf(entered, solved));
            lines[0].result = answered ? formOf(as) : Form{};
        }
    } else {
        std::vector<int> at;
        for (const QVariant& v: entries) {
            at.push_back(v.toInt());
        }
        std::sort(at.begin(), at.end());
        for (const int i: at) {
            if (i >= 0 && i < static_cast<int>(past.size())) {
                lines.push_back(past[static_cast<size_t>(i)]);
            }
        }
    }
    const bool block = !entries.isEmpty();
    QStringList out;
    for (const Entry& e: lines) {
        const QString left = latex ? e.latex : typst ? e.typst : e.qalculate;
        const QString right = QString::fromStdString(latex ? e.result.tex : typst ? e.result.typst : e.result.text);
        if (format == QLatin1String("result")) {
            out.append(right);
        } else if (!latex && !typst) {
            out.append(left);
        } else if (right.isEmpty()) {
            out.append(left);
        } else {
            const QString sign = e.solved         ? latex ? QStringLiteral("\\Rightarrow ") : QStringLiteral("=> ") :
                                 e.result.rounded ? latex ? QStringLiteral("\\approx ") : QStringLiteral("approx ") :
                                                    QStringLiteral("= ");
            out.append(left + u' ' + (block ? QStringLiteral("&") : QString()) + sign + right);
        }
    }
    if (out.isEmpty()) {
        return {};
    }
    if (latex) {
        return block ? QStringLiteral("$$\n\\begin{aligned}\n") + out.join(QStringLiteral(" \\\\\n")) + QStringLiteral("\n\\end{aligned}\n$$") :
                       u'$' + out[0] + u'$';
    }
    if (typst) {
        return block ? QStringLiteral("$ ") + out.join(QStringLiteral(" \\\n  ")) + QStringLiteral(" $") : u'$' + out[0] + u'$';
    }
    return out.join(u'\n');
}

void Calculator::copy(const QString& format, const QVariantList& entries) {
    if (const QString text = written(format, entries); !text.isEmpty()) {
        QGuiApplication::clipboard()->setText(text);
        Q_EMIT copied();
    }
}

void Calculator::recall(int index) {
    if (index < 0 || index >= static_cast<int>(past.size())) {
        return;
    }
    toAsk.clear();
    entered = past[static_cast<size_t>(index)].formula;
    entered.move(Formula::Move::End);
    pending.clear();
    edited();
}

void Calculator::forget(const QVariantList& entries) {
    std::vector<int> at;
    for (const QVariant& v: entries) {
        at.push_back(v.toInt());
    }
    std::sort(at.begin(), at.end(), std::greater<>());
    at.erase(std::unique(at.begin(), at.end()), at.end());
    for (const int i: at) {
        if (i >= 0 && i < static_cast<int>(past.size())) {
            currentKept = currentKept && i != static_cast<int>(past.size()) - 1;
            past.erase(past.begin() + i);
        }
    }
    save();
    Q_EMIT historyChanged();
    Q_EMIT changed();
}

void Calculator::clearHistory() {
    past.clear();
    currentKept = false;
    save();
    Q_EMIT historyChanged();
}

// --- Kept over a restart ------------------------------------------------------------------------------------------------------

void Calculator::save() const {
    if (file.isEmpty()) {
        return;
    }
    QJsonObject held;
    for (const auto& [name, m]: memories) {
        held[QString::fromStdString(name)] = QJsonArray{QString::fromStdString(m.expression), QString::fromStdString(m.tex), QString::fromStdString(m.typst)};
    }
    QJsonArray entries;
    for (const Entry& e: past) {
        entries.append(QJsonObject{{"formula", QString::fromStdString(e.formula.saved())}, {"tex", e.tex}, {"latex", e.latex},
                                   {"typst", e.typst}, {"qalculate", e.qalculate}, {"solved", e.solved}, {"rounded", e.result.rounded},
                                   {"result", QJsonArray{QString::fromStdString(e.result.tex), QString::fromStdString(e.result.typst),
                                                         QString::fromStdString(e.result.text)}}});
    }
    const QJsonObject all{{"version", 1}, {"angle", angleName()}, {"memories", held}, {"history", entries}};
    QSaveFile out(file);
    if (out.open(QIODevice::WriteOnly)) {
        out.write(QJsonDocument(all).toJson(QJsonDocument::Compact));
        out.commit();
    }
}

void Calculator::keepIn(const QString& path) {
    file = path;
    QFile in(path);
    if (!in.open(QIODevice::ReadOnly) || in.size() > 4 * 1024 * 1024) {
        return;
    }
    const QJsonObject all = QJsonDocument::fromJson(in.readAll()).object();
    if (all["version"].toInt() != 1) {
        return;
    }
    const QString unit = all["angle"].toString();
    angle = unit == QLatin1String("RAD") ? Angle::Radians : unit == QLatin1String("GRA") ? Angle::Gradians : Angle::Degrees;
    std::map<std::string, std::string> held;
    const QJsonObject kept = all["memories"].toObject();
    for (auto it = kept.begin(); it != kept.end(); ++it) {
        const QJsonArray m = it.value().toArray();
        memories[it.key().toStdString()] = {m[0].toString().toStdString(), m[1].toString().toStdString(), m[2].toString().toStdString()};
        held[it.key().toStdString()] = m[0].toString().toStdString();
    }
    if (!held.empty()) {
        Engine::instance().restore(held);
    }
    past.clear();
    for (const auto& v: all["history"].toArray()) {
        const QJsonObject o = v.toObject();
        const QJsonArray r = o["result"].toArray();
        Entry e;
        if (past.size() >= MAX_HISTORY || !e.formula.load(o["formula"].toString().toStdString())) {
            continue;
        }
        e.tex = o["tex"].toString();
        e.latex = o["latex"].toString();
        e.typst = o["typst"].toString();
        e.qalculate = o["qalculate"].toString();
        e.solved = o["solved"].toBool();
        e.result = {r[0].toString().toStdString(), r[1].toString().toStdString(), r[2].toString().toStdString(), o["rounded"].toBool()};
        past.push_back(std::move(e));
    }
    Q_EMIT historyChanged();
    Q_EMIT changed();
}

}  // namespace xqt::calc
