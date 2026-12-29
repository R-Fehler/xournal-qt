#include "Calculator.h"

#include <array>
#include <optional>
#include <string>

#include <QClipboard>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QHash>
#include <QLocale>
#include <QPointer>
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
        {"degrees", "° ′ ″", "dms", "", "", "B", "var:B"},
        {"hyp", "hyp", "hyp", "$|x|", "part:abs", "C", "var:C"},
        {"sin", "sin", "fn:sin", "$\\sin^{-1}", "fn:asin", "D", "var:D"},
        {"cos", "cos", "fn:cos", "$\\cos^{-1}", "fn:acos", "E", "var:E"},
        {"tan", "tan", "fn:tan", "$\\tan^{-1}", "fn:atan", "F", "var:F"},

        {"rcl", "RCL", "rcl", "STO", "sto"},
        {"eng", "ENG", "eng", "$i", "var:i"},
        {"open", "(", "open", "%", "post:%"},
        {"close", ")", "close", ";", "separator", "X", "var:X"},
        {"form", "S⇌D", "form", "", "", "Y", "var:Y"},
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
        {"plus", "+", "op:+", "", "", "", "", "digit"},
        {"minus", "−", "op:-", "", "", "", "", "digit"},

        {"0", "0", "digit:0", "COPY", "copy", "", "", "digit"},
        {"decimal", ".", "digit:.", "Ran#", "random", "", "", "digit"},
        {"exponent", "$\\times 10^x", "exponent", "$\\pi", "var:pi", "$e", "var:e", "digit"},
        {"ans", "Ans", "var:Ans", "", "", "PreAns", "var:PreAns", "digit"},
        {"equals", "=", "equals", "", "", "", "", "equals"},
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
    static const QHash<QString, std::pair<const char*, const char*>> all{
            {"sin", {"\\sin(", "sin("}},          {"cos", {"\\cos(", "cos("}},
            {"tan", {"\\tan(", "tan("}},          {"asin", {"\\sin^{-1}(", "asin("}},
            {"acos", {"\\cos^{-1}(", "acos("}},   {"atan", {"\\tan^{-1}(", "atan("}},
            {"sinh", {"\\sinh(", "sinh("}},       {"cosh", {"\\cosh(", "cosh("}},
            {"tanh", {"\\tanh(", "tanh("}},       {"asinh", {"\\sinh^{-1}(", "asinh("}},
            {"acosh", {"\\cosh^{-1}(", "acosh("}}, {"atanh", {"\\tanh^{-1}(", "atanh("}},
            {"log", {"\\log(", "log10("}},        {"ln", {"\\ln(", "ln("}},
            {"perm", {"\\mathrm{nPr}(", "perm("}}, {"comb", {"\\mathrm{nCr}(", "comb("}},
            {"gcd", {"\\mathrm{GCD}(", "gcd("}},  {"lcm", {"\\mathrm{LCM}(", "lcm("}}};
    const auto it = all.constFind(name);
    return it == all.constEnd() ? std::nullopt : std::optional(symbol(Role::Open, it->first, it->second));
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

QString Calculator::result() const {
    return !shown.ok ? QString() : QString::fromStdString(asDecimal || isLook() || shown.exactTex.empty() ? shown.decimalTex : shown.exactTex);
}

QString Calculator::resultText() const {
    return !shown.ok ? QString() :
                       QString::fromStdString(asDecimal || isLook() || shown.exactText.empty() ? shown.decimalText : shown.exactText);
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
        entered.insert(symbol(Role::Value, "\\mathrm{Ans}", "xqtAns"));
    }
}

void Calculator::edited() {
    answered = false;
    asDecimal = false;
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
        entered.insert(arg == QLatin1String("*") ? symbol(Role::Operator, "\\times ", "*") :
                       arg == QLatin1String("/") ? symbol(Role::Operator, "\\div ", "/") :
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
        entered.insert(arg == QLatin1String("%") ? symbol(Role::Postfix, "\\%", "*0.01") : symbol(Role::Postfix, "!", "!"));
    } else if (what == QLatin1String("dms")) {
        begin(true);
        entered.insert(symbol(Role::Sexagesimal, "^{\\circ}", ""));
    } else if (what == QLatin1String("exponent")) {
        begin(true);
        entered.insert(symbol(Role::Exponent, "{\\times}10", "E"));
    } else if (what == QLatin1String("var")) {
        begin(false);
        const std::string name = arg.toStdString();
        entered.insert(arg == QLatin1String("pi")                               ? symbol(Role::Value, "\\pi ", "pi") :
                       arg == QLatin1String("i") || arg == QLatin1String("e") || arg == QLatin1String("x") ? symbol(Role::Value, name, name) :
                                                                                  symbol(Role::Value, "\\mathrm{" + name + "}", "xqt" + name));
    } else if (what == QLatin1String("random")) {
        begin(false);
        entered.insert(symbol(Role::Value, "\\mathrm{Ran\\#}", "rand()"));
    } else if (what == QLatin1String("unit")) {
        begin(true);
        for (const UnitGroup& g: unitGroups()) {
            for (const Unit& u: g.units) {
                if (arg == QString::fromUtf8(u.expr)) {
                    entered.insert(symbol(Role::Unit, std::string("\\mathrm{") + u.tex + "}", u.expr));
                }
            }
        }
    } else if (what == QLatin1String("const")) {
        begin(false);
        for (const Constant& c: CONSTANTS) {
            if (arg == QLatin1String(c.expr)) {
                entered.insert(symbol(Role::Value, std::string("{") + c.tex + "}", c.expr));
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
    } else if (what == QLatin1String("clear")) {
        entered.clear();
        shown = {};
    } else if (what == QLatin1String("reset")) {
        entered.clear();
        shown = {};
        Engine::instance().reset();
        clearHistory();
    } else if (what == QLatin1String("move")) {
        using Move = Formula::Move;
        if (answered) {
            // Into the formula again, from the side the key points away from
            if (arg == QLatin1String("up") && past.size() > 1) {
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
        if (!entered.move(m) && m == Move::Up && entered.empty() && !past.isEmpty()) {
            recall(static_cast<int>(past.size()) - 1);
            return;
        }
        Q_EMIT changed();
        return;
    } else if (what == QLatin1String("angle")) {
        angle = angle == Angle::Degrees ? Angle::Radians : angle == Angle::Radians ? Angle::Gradians : Angle::Degrees;
        lookAhead();
        Q_EMIT changed();
        return;
    } else if (what == QLatin1String("form")) {
        asDecimal = !asDecimal && twoForms();
        Q_EMIT changed();
        return;
    } else if (what == QLatin1String("eng")) {
        inThousands = !inThousands;
        const bool again = answered;
        lookAhead();
        answered = again;
        asDecimal = true;
        Q_EMIT changed();
        return;
    } else if (what == QLatin1String("list")) {
        Q_EMIT listAsked(arg);
        Q_EMIT changed();
        return;
    } else if (what == QLatin1String("copy")) {
        if (const QString text = resultText(); !text.isEmpty()) {
            QGuiApplication::clipboard()->setText(text);
            Q_EMIT copied();
        }
        Q_EMIT changed();
        return;
    } else if (what == QLatin1String("memory")) {
        calculate(false, {}, arg == QLatin1String("-") ? -1 : 1);
        return;
    } else if (what == QLatin1String("solve")) {
        calculate(true);
        return;
    } else if (what == QLatin1String("equals")) {
        calculate();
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

void Calculator::lookAhead() {
    const quint64 mine = ++asked;
    if (entered.empty() || entered.hasEmptyBox() || entered.broken()) {
        shown = {};
        return;
    }
    Request r = request();
    r.keep = false;
    const QPointer<Calculator> self(this);
    Engine::instance().calculate(r, [self, mine](const Result& result) {
        QMetaObject::invokeMethod(
                qApp,
                [self, mine, result] {
                    if (self && self->asked == mine) {
                        self->shown = result.ok ? result : Result{};
                        Q_EMIT self->changed();
                    }
                },
                Qt::QueuedConnection);
    });
}

void Calculator::calculate(bool solve, const std::string& store, int addToMemory) {
    pending.clear();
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
    const quint64 mine = ++asked;
    Request r = request();
    r.solve = solve;
    r.store = store;
    r.addToMemory = addToMemory;
    const QPointer<Calculator> self(this);
    Engine::instance().calculate(r, [self, mine](const Result& result) {
        QMetaObject::invokeMethod(
                qApp,
                [self, mine, result] {
                    if (!self || self->asked != mine) {
                        return;
                    }
                    self->shown = result;
                    self->answered = result.ok;
                    self->asDecimal = self->inThousands;
                    self->wrong = result.ok      ? QString() :
                                  result.timeout ? tr("This takes too long to calculate") :
                                                   tr("This has no result");
                    if (result.ok) {
                        self->past.append(QVariantMap{{QStringLiteral("formula"),
                                                       QString::fromStdString(self->entered.tex({.decimal = self->decimalSign.toStdString()}))},
                                                      {QStringLiteral("result"), self->result()}});
                        self->pastFormulas.push_back(self->entered);
                        if (self->past.size() > MAX_HISTORY) {
                            self->past.removeFirst();
                            self->pastFormulas.erase(self->pastFormulas.begin());
                        }
                        Q_EMIT self->historyChanged();
                    }
                    Q_EMIT self->changed();
                },
                Qt::QueuedConnection);
    });
}

void Calculator::recall(int index) {
    if (index < 0 || index >= static_cast<int>(pastFormulas.size())) {
        return;
    }
    entered = pastFormulas[static_cast<size_t>(index)];
    entered.move(Formula::Move::End);
    pending.clear();
    edited();
}

void Calculator::clearHistory() {
    past.clear();
    pastFormulas.clear();
    Q_EMIT historyChanged();
}

}  // namespace xqt::calc
