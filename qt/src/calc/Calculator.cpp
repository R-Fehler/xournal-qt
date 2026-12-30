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

#include "CalcReader.h"
#include "CalcSymbols.h"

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
        {"units", "UNIT", "list:units", "CONST", "list:constants", "$F\\,\\sigma", "list:letters"},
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

        {"negative", "(−)", "op:neg", "$\\pm", "op:pm", "A", "var:A"},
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
        {"9", "9", "digit:9", "$\\infty", "var:infinity", "", "", "digit"},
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

QString tr2(const char* s) { return QCoreApplication::translate("Calculator", s); }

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
        case u'±': return QStringLiteral("op:pm");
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

Calculator::Calculator(QObject* parent): QObject(parent), mine(std::make_shared<Session>()), pro(new ProLine(this)) {
    decimalSign = QLocale().decimalPoint();
    pro->decimal = [this] { return decimalSign; };
    show(mine.get());
}

void Calculator::show(Session* to) {
    for (const auto& c: links) {
        disconnect(c);
    }
    session = to;
    links = {
            connect(session, &Session::pastChanged, this, &Calculator::historyChanged),
            connect(session, &Session::valuesChanged, this, &Calculator::changed),
            connect(session, &Session::added, this, [this](quint64) {
                if (!adding && !session->past().empty() && session->past().back().problem.isEmpty()) {
                    calculatedElsewhere();
                }
            }),
    };
    pro->setSession(session);
    // What was typed stays; a result and its letters were the other's
    if (!toAsk.empty()) {
        stopAsking();
    }
    queue.clear();
    kept = 0;
    before.clear();
    if (answered) {
        entered.clear();
    }
    goesOn = false;
    say({});
    edited();
    Q_EMIT historyChanged();
    Q_EMIT sessionsChanged();
}

void Calculator::offer(Session* one) {
    if (one == mine.get() || std::find(others.begin(), others.end(), one) != others.end()) {
        return;
    }
    others.emplace_back(one);
    connect(one, &QObject::destroyed, this, [this, one](QObject*) {
        std::erase_if(others, [](const QPointer<Session>& o) { return o.isNull(); });
        if (session == one) {
            session = nullptr;  // (it is gone already)
            show(mine.get());
        } else {
            Q_EMIT sessionsChanged();
        }
    });
    connect(one, &Session::nameChanged, this, &Calculator::sessionsChanged);
    Q_EMIT sessionsChanged();
}

void Calculator::use(Session* one) {
    Session* to = one ? one : mine.get();
    offer(to);
    if (to != session) {
        show(to);
    }
}

void Calculator::useSession(int index) {
    if (index >= 0 && index <= static_cast<int>(others.size())) {
        use(index == 0 ? nullptr : others[static_cast<size_t>(index - 1)].data());
    }
}

QStringList Calculator::sessions() const {
    QStringList out{QString()};
    for (const auto& one: others) {
        out.append(one ? one->name() : QString());
    }
    return out;
}

int Calculator::sessionIndex() const {
    const auto at = std::find(others.begin(), others.end(), session);
    return at == others.end() ? 0 : static_cast<int>(at - others.begin()) + 1;
}

void Calculator::calculatedElsewhere() {
    if (answered) {
        entered.clear();
        edited();
        goesOn = true;
    } else if (toAsk.empty()) {
        goesOn = entered.empty();
        lookAhead();  // (its Ans is another now)
        Q_EMIT changed();
    }
}

std::vector<const Past*> Calculator::seen() const {
    std::vector<const Past*> out;
    for (const Past& e: session->past()) {
        if (e.problem.isEmpty()) {
            out.push_back(&e);
        }
    }
    return out;
}

int Calculator::current() const {
    const std::vector<const Past*> all = seen();
    return answered && kept != 0 && !all.empty() && all.back()->id == kept ? static_cast<int>(all.size()) - 1 : -1;
}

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
    for (const Constant& c: xqt::calc::constants()) {
        entries.append(QVariantMap{{QStringLiteral("tex"), QString::fromUtf8(c.tex)},
                                   {QStringLiteral("name"), tr2(c.name)},
                                   {QStringLiteral("action"), QStringLiteral("const:") + QLatin1String(c.expr)}});
    }
    return {QVariantMap{{QStringLiteral("title"), tr("Constants")}, {QStringLiteral("entries"), entries}}};
}

QVariantList Calculator::letters() const {
    QVariantList groups;
    // What has a meaning already comes first, with what it is
    QVariantList mine;
    for (const QVariant& v: pro->defined()) {
        const QVariantMap one = v.toMap();
        const QString name = one["name"].toString();
        mine.append(QVariantMap{{"tex", one["tex"]}, {"name", name}, {"wide", true},
                                {"action", (one["insert"].toString().endsWith(u'(') ? QStringLiteral("own:") : QStringLiteral("letter:")) + name}});
    }
    if (!mine.isEmpty()) {
        groups.append(QVariantMap{{"title", tr("Defined")}, {"entries", mine}});
    }
    const auto group = [&](const QString& title, const std::vector<std::string>& names) {
        QVariantList entries;
        for (const std::string& n: names) {
            entries.append(QVariantMap{{QStringLiteral("tex"), QString::fromStdString(letterTex(n))}, {QStringLiteral("name"), QString()},
                                       {QStringLiteral("action"), QStringLiteral("letter:") + QString::fromStdString(n)}});
        }
        groups.append(QVariantMap{{QStringLiteral("title"), title}, {QStringLiteral("entries"), entries}});
    };
    std::vector<std::string> lowerCase;
    std::vector<std::string> large;
    for (char c = 'a'; c <= 'z'; ++c) {
        if (letterNode(std::string(1, c))) {
            lowerCase.emplace_back(1, c);
        }
        large.emplace_back(1, static_cast<char>(c - 'a' + 'A'));
    }
    group(tr("Letters"), large);
    group(QString(), lowerCase);
    group(tr("Greek letters"), greekLetters());
    return groups;
}

void Calculator::setDecimal(const QString& sign) {
    decimalSign = sign;
    Q_EMIT changed();
}

QString Calculator::angleName() const { return calc::angleName(session->angle); }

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
QString Calculator::asking() const {
    return toAsk.empty() ? QString() : toAsk.front() == "X" ? QStringLiteral("x") : QString::fromStdString(letterTex(toAsk.front())).trimmed();
}
QString Calculator::askedFor() const {
    return toAsk.empty() ? QString() : QString::fromStdString(calcFormula.tex({.decimal = decimalSign.toStdString()}));
}
QString Calculator::askedValue() const {
    const auto m = toAsk.empty() ? memories().end() : memories().find(toAsk.front());
    return m == memories().end() ? QString() : QString::fromStdString(m->second.tex);
}

void Calculator::showAs(As a) {
    as = a;
    if (answered && kept != 0) {
        session->showAs(kept, formOf(as));  // (the history has it as it was shown)
    }
    Q_EMIT changed();
}

QVariantList Calculator::history() const {
    QVariantList out;
    for (const Past* e: seen()) {
        const QString result = QString::fromStdString(e->solved ? e->result.tex : e->withSign().tex);
        out.append(QVariantMap{{QStringLiteral("formula"), e->tex}, {QStringLiteral("result"), result}});
    }
    return out;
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
                act(QStringLiteral("letter:") + letter.mid(4));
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
    if (!answered && !(goesOn && entered.empty())) {
        return;
    }
    goesOn = false;
    answered = false;
    entered.clear();
    if (needsValue) {
        entered.insert(*valueNode("Ans"));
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
        entered.insert(operatorNode(negative ? "-" : arg.toStdString()));
    } else if (what == QLatin1String("fn")) {
        if (const auto f = functionNode(arg.toStdString())) {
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
    } else if (what == QLatin1String("var") || what == QLatin1String("letter")) {
        begin(false);
        const std::string name = arg.toStdString();
        const auto value = what == QLatin1String("var") ? valueNode(name) : std::nullopt;
        if (const auto n = value ? value : letterNode(name)) {
            entered.insert(*n);
        }
    } else if (what == QLatin1String("own")) {
        if (session->functions().contains(arg.toStdString())) {
            begin(false);
            entered.insert(ownFunctionNode(arg.toStdString()));
        }
    } else if (what == QLatin1String("random")) {
        begin(false);
        entered.insert(*valueNode("rand"));
    } else if (what == QLatin1String("unit")) {
        begin(true);
        if (const auto u = unitNode(arg.toStdString())) {
            entered.insert(*u);
        }
    } else if (what == QLatin1String("const")) {
        begin(false);
        if (const auto c = constantNode(arg.toStdString())) {
            entered.insert(*c);
        }
    } else if (what == QLatin1String("convert")) {
        // 3.5 bar ▸ psi: what follows is what it is converted to
        begin(true);
        entered.insert(operatorNode("to"));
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
        goesOn = false;
        shown = {};
        pasted = false;
        queue.clear();
        say({});
    } else if (what == QLatin1String("reset")) {
        pasted = false;
        queue.clear();
        say({});
        entered.clear();
        shown = {};
        answered = false;
        ++asked;
        toAsk.clear();
        before.clear();
        session->reset();
    } else if (what == QLatin1String("move")) {
        using Move = Formula::Move;
        if (answered) {
            // Into the formula again, from the side the key points away from
            if (arg == QLatin1String("up") && !seen().empty()) {
                recall(static_cast<int>(seen().size()) - 1);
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
        if (!entered.move(m) && m == Move::Up && entered.empty() && !seen().empty()) {
            recall(static_cast<int>(seen().size()) - 1);
            return;
        }
        Q_EMIT changed();
        return;
    } else if (what == QLatin1String("angle")) {
        Angle& angle = session->angle;
        angle = angle == Angle::Degrees ? Angle::Radians : angle == Angle::Radians ? Angle::Gradians : Angle::Degrees;
        if (!answered) {
            lookAhead();
        }
        session->save();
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
        startAsking(true);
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
            equals();
        }
        return;
    } else if (what == QLatin1String("paste")) {
        paste();
        return;
    } else {
        return;
    }
    edited();
}

namespace {
/// A letter of the keyboard (or _): not a shortcut of the window
bool isLetter(const QString& text, int modifiers) {
    return text.size() == 1 && !(modifiers & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) &&
           ((text[0].unicode() < 0x80 && text[0].isLetter()) || text[0] == u'_' || !greekFromSign(text.toStdString()).empty() || text[0] == u'π' || text[0] == u'∞');
}
}  // namespace

bool Calculator::takes(int key, const QString& text, int modifiers) {
    return !actionOf(key, text, modifiers).isEmpty() || isLetter(text, modifiers) || (key == Qt::Key_V && modifiers == Qt::ControlModifier);
}

bool Calculator::type(int key, const QString& text, int modifiers) {
    if (key == Qt::Key_V && modifiers == Qt::ControlModifier) {
        paste();
        return true;
    }
    const Node* before = answered ? nullptr : entered.before();
    if (before && text == QLatin1String("/") && before->expr == "+") {
        // `+/-`, typed: ±
        entered.backspace();
        act(QStringLiteral("op:pm"));
        return true;
    }
    if (before && text == QLatin1String("-") && before->expr == "+/-") {
        return true;
    }
    if (below && before && !(modifiers & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) && text.size() == 1 &&
        text[0].unicode() < 0x80 && text[0].isLetterOrNumber()) {
        const std::string name = before->expr.substr(before->expr.starts_with("xqt") ? 3 : 0);
        if (const auto longer = letterNode(name + (name.find('_') == std::string::npos ? "_" : "") + text.toStdString())) {
            entered.replaceBefore(1, *longer);
            edited();
        }
        return true;
    }
    if (isLetter(text, modifiers) && typeLetter(text)) {
        return true;
    }
    below = false;
    if (text == QLatin1String("(") && before) {
        // The name of a function before it: sin(
        const Formula was = entered;
        QString word;
        while (const Node* n = entered.before()) {
            const QString one = QString::fromStdString(n->expr.starts_with("xqt") ? n->expr.substr(3) : n->expr);
            if (one.size() != 1 || !one[0].isLetter() || word.size() >= 5) {
                break;
            }
            word.prepend(one);
            entered.backspace();
        }
        for (qsizetype skipped = 0; skipped < word.size(); ++skipped) {
            const QString name = word.mid(skipped);
            const bool root = name == QLatin1String("sqrt");
            if (const auto f = functionNode(name.toStdString()); f || root) {
                entered = was;
                for (qsizetype i = 0; i < name.size(); ++i) {
                    entered.backspace();
                }
                root ? entered.insertPart(Part::Root) : entered.insert(*f);
                edited();
                return true;
            }
        }
        entered = was;
    }
    const QString action = actionOf(key, text, modifiers);
    if (action.isEmpty()) {
        return false;
    }
    // F = … : after a letter alone the sign is part of the formula
    const Row& nodes = entered.nodes();
    if (text == QLatin1String("=") && toAsk.empty() && !answered && nodes.size() == 1 && nodes[0].role == Role::Value &&
        (nodes[0].expr == "x" || !entered.letters().empty())) {
        act(QStringLiteral("op:="));
        return true;
    }
    act(action);
    return true;
}

bool Calculator::typeLetter(const QString& text) {
    const std::string greek = greekFromSign(text.toStdString());
    const bool store = pending == QLatin1String("sto");
    const Node* before = answered ? nullptr : entered.before();
    below = false;
    if (text == QLatin1String("_")) {
        below = before && before->part == Part::Symbol && before->role == Role::Value &&
                letterNode((before->expr.starts_with("xqt") ? before->expr.substr(3) : before->expr) + "_1").has_value();
        Q_EMIT changed();
        return true;
    }
    if (text == QLatin1String("π") || (text == QLatin1String("i") && before && before->expr == "xqtp")) {
        if (text == QLatin1String("i")) {
            entered.backspace();
        }
        act(QStringLiteral("var:pi"));
        return true;
    }
    if (text == QStringLiteral("∞") || (text == QLatin1String("f") && before && before->expr == "xqtn")) {
        // `inf`, typed
        bool typed = text != QLatin1String("f");
        if (!typed) {
            const Formula was = entered;
            entered.backspace();
            typed = entered.before() && entered.before()->expr == "i";
            typed ? entered.backspace() : void(entered = was);
        }
        if (typed) {
            act(QStringLiteral("var:infinity"));
            return true;
        }
    }
    const std::string name = greek.empty() ? text.toStdString() : greek;
    if (store && letterNode(name)) {
        pending.clear();
        calculate(false, name);
        return true;
    }
    act((valueNode(name) ? QStringLiteral("var:") : QStringLiteral("letter:")) + QString::fromStdString(name));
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
    r.session = session->id();
    r.angle = session->angle;
    r.engineering = inThousands;
    r.decimal = decimalSign.toStdString();
    return r;
}

void Calculator::ask(Request r, std::function<void(const Result&)> then) {
    const quint64 mine = ++asked;
    const QPointer<Calculator> self(this);
    Engine::instance().calculate(r, [self, mine, whose = QPointer<Session>(session), epoch = session->epoch(), then = std::move(then)](const Result& result) {
        QMetaObject::invokeMethod(
                qApp,
                [self, mine, whose, epoch, then, result] {
                    if (!self || !whose || epoch != whose->epoch()) {
                        return;
                    }
                    if (result.told) {
                        self->before = whose->memories();
                        whose->tell(result);
                    }
                    if (self->asked == mine) {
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
    for (const std::string& letter: entered.letters()) {
        if (letter != "M" && !memories().contains(letter)) {
            shown = {};  // (it is asked for with =)
            return;
        }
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
    r.store = store.empty() ? entered.target() : store;
    r.addToMemory = addToMemory;
    ask(r, [this, solve, as_](const Result& result) {
        using Problem = Result::Problem;
        shown = result;
        answered = result.ok;
        solved = solve;
        as = inThousands ? As::Decimal : as_;
        const bool known = result.error == "letters" || result.error.starts_with("function:") || result.error.starts_with("gone:") || result.error.starts_with("values:");
        wrong = result.ok                            ? QString() :
                known                                ? ProLine::problemOf(result) :
                result.problem == Problem::Timeout   ? tr("This takes too long to calculate") :
                result.problem == Problem::Complex   ? tr("This has no real result") :
               entered.expression().find("infinity") != std::string::npos ?
                                                       tr("No result found: it may be infinite, or too hard to calculate here") :
                                                       tr("This has no result");
        if (result.ok) {
            Past e = entryOf(entered, solve);
            e.result = formOf(as);
            adding = true;
            kept = session->add(std::move(e));
            adding = false;
            if (const std::string target = entered.target(); !target.empty()) {
                settled.insert(target);
            }
            pasted = false;
            if (!queue.empty()) {
                Q_EMIT changed();
                nextOfQueue();
                return;
            }
        }
        Q_EMIT changed();
    });
}

// --- CALC -----------------------------------------------------------------------------------------------------------------

void Calculator::equals() {
    if (entered.empty() || entered.hasEmptyBox() || entered.broken()) {
        calculate();  // (it says what is wrong)
        return;
    }
    startAsking(false);
}

void Calculator::startAsking(bool all) {
    if (!toAsk.empty() || entered.empty() || entered.hasEmptyBox() || entered.broken()) {
        calculate();
        return;
    }
    const bool equation = entered.equation();
    for (const std::string& letter: entered.letters()) {
        const bool known = memories().contains(letter);
        const bool ask = all ? true : pasted ? !settled.contains(letter) : !known && letter != "M";
        if (ask && !(equation && letter == "X")) {
            toAsk.push_back(letter);
        }
    }
    if (toAsk.empty()) {
        calculate(equation);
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
            calculate(entered.equation());
            return;
        }
        // (a letter that is usually a constant's: proposed)
        for (const Constant& c: xqt::calc::constants()) {
            if (toAsk.front() == c.letter && !memories().contains(toAsk.front())) {
                entered.insert(*constantNode(c.expr));
                edited();
            }
        }
    };
    if (!store) {
        next();
        return;
    }
    if (entered.empty()) {  // (as it is)
        if (!memories().contains(toAsk.front()) && toAsk.front() != "M") {
            wrong = tr("A value is needed here");
            Q_EMIT changed();
            return;
        }
        settled.insert(toAsk.front());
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
    if (const auto own = entered.letters(); std::any_of(own.begin(), own.end(), [this](const std::string& l) { return !memories().contains(l); })) {
        wrong = tr("A value is needed here");
        Q_EMIT changed();
        return;
    }
    r.store = toAsk.front();
    r.onlyStore = true;
    ask(r, [this, next](const Result& result) {
        if (!result.ok) {
            wrong = tr("This has no result");
            Q_EMIT changed();
            return;
        }
        settled.insert(toAsk.front());
        toAsk.erase(toAsk.begin());
        next();
    });
}

void Calculator::stopAsking() {
    toAsk.clear();
    entered = calcFormula;
}

// --- The history, and what is pasted elsewhere -----------------------------------------------------------------------------

Past Calculator::entryOf(const Formula& formula, bool isSolved) const {
    Formula::Values latex;
    Formula::Values typst;
    Formula::Values expression;
    Formula::Values latexAns;
    Formula::Values typstAns;
    for (const auto& [name, memory]: answered ? before : memories()) {
        if (isSolved && name == "X") {
            continue;
        }
        latex["xqt" + name] = memory.tex;
        typst["xqt" + name] = memory.typst;
        expression["xqt" + name] = memory.expression;
        if (name == "Ans" || name == "PreAns") {
            latexAns["xqt" + name] = memory.tex;
            typstAns["xqt" + name] = memory.typst;
        }
    }
    // (these are 0 as long as nothing is in them)
    for (const char* name: {"xqtAns", "xqtPreAns", "xqtM"}) {
        latex.try_emplace(name, "0");
        typst.try_emplace(name, "0");
        expression.try_emplace(name, "0");
        if (name != std::string_view("xqtM")) {
            latexAns.try_emplace(name, "0");
            typstAns.try_emplace(name, "0");
        }
    }
    const std::string sign = decimalSign.toStdString();
    Past e;
    e.formula = formula;
    e.angle = session->angle;
    e.solved = isSolved;
    e.tex = QString::fromStdString(formula.tex({.decimal = sign}));
    // With its letters, so that it can be calculated again with other values, and with the values it has now
    e.latex = QString::fromStdString(formula.latex(sign, isSolved ? latex : latexAns));
    e.typst = QString::fromStdString(formula.typst(sign, isSolved ? typst : typstAns));
    if (!isSolved && !formula.letters().empty()) {
        e.latexValues = QString::fromStdString(formula.latex(sign, latex, true));
        e.typstValues = QString::fromStdString(formula.typst(sign, typst, true));
    }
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
    QStringList out;
    const bool block = !entries.isEmpty();
    if (!block) {
        if (format == QLatin1String("result")) {
            return resultText();
        }
        if (entered.empty()) {
            return {};
        }
        const auto& all = session->past();
        const auto same = std::find_if(all.begin(), all.end(), [this](const Past& e) { return answered && e.id == kept; });
        if (same != all.end()) {
            out.append(same->written(format, false));
        } else {
            Past e = entryOf(entered, solved);
            e.result = answered ? formOf(as) : Form{};
            out.append(e.written(format, false));
        }
    } else {
        const std::vector<const Past*> all = seen();
        std::vector<int> at;
        for (const QVariant& v: entries) {
            at.push_back(v.toInt());
        }
        std::sort(at.begin(), at.end());
        for (const int i: at) {
            if (i >= 0 && i < static_cast<int>(all.size())) {
                out.append(all[static_cast<size_t>(i)]->written(format, true));
            }
        }
    }
    if (out.isEmpty()) {
        return {};
    }
    if (format == QLatin1String("latex")) {
        return block ? QStringLiteral("$$\n\\begin{aligned}\n") + out.join(QStringLiteral(" \\\\\n")) + QStringLiteral("\n\\end{aligned}\n$$") :
                       u'$' + out[0] + u'$';
    }
    if (format == QLatin1String("typst")) {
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

// --- Pasting -----------------------------------------------------------------------------------------------------------------

void Calculator::say(const QString& note) {
    if (said != note) {
        said = note;
        Q_EMIT noteChanged();
    }
}

void Calculator::dismissNote() { say({}); }

void Calculator::paste(const QString& given) {
    const QString text = given.isEmpty() ? QGuiApplication::clipboard()->text() : given;
    pending.clear();
    if (text.trimmed().isEmpty()) {
        say(tr("There is no text to paste"));
        return;
    }
    std::map<std::string, bool> known;
    std::set<std::string> functions;
    for (const auto& [name, f]: session->functions()) {
        functions.insert(name);
    }
    const Reading reading = readFormulas(text.toStdString(), Known([&known](const std::string& unit) {
        if (const auto k = known.find(unit); k != known.end()) {
            return k->second;
        }
        Request r;
        r.expression = "1*" + unit;
        r.keep = false;
        const Result result = Engine::instance().calculateNow(r);
        const std::string& t = result.decimal.typst;
        // (one unit is left: of a word that is none the engine makes several, furlong in g s)
        return known[unit] = result.ok && std::count(t.begin(), t.end(), '"') == 2;
    }, functions));
    QStringList notes;
    QStringList seen;
    for (const Reading::Issue& i: reading.issues) {
        using Problem = Reading::Problem;
        const QString what = QString::fromStdString(i.what).simplified();
        const QString one = i.problem == Problem::Unknown     ? tr("Not understood: %1").arg(what) :
                            i.problem == Problem::Unsupported ? tr("Cannot be calculated here: %1").arg(what) :
                            i.problem == Problem::Incomplete  ? tr("Something is missing at: %1").arg(what) :
                            i.problem == Problem::Number      ? tr("Not clear which number this is: %1").arg(what) :
                                                                tr("Too long");
        if (!seen.contains(one)) {
            seen.append(one);
        }
    }
    if (!reading.issues.empty()) {
        if (!reading.formulas.empty()) {
            notes.append(tr("%1 of %2 formulas left out.").arg(reading.issues.size()).arg(reading.issues.size() + reading.formulas.size()));
        }
        notes.append(seen.mid(0, 3).join(QStringLiteral(" · ")) + (seen.size() > 3 ? QStringLiteral(" …") : QString()));
    } else if (reading.formulas.empty()) {
        notes.append(tr("There is no formula in this text"));
    }
    if (reading.formulas.empty()) {
        say(notes.join(u' '));
        return;
    }
    if (reading.degreesInAngle && session->angle != Angle::Degrees) {
        session->angle = Angle::Degrees;
        session->save();
        notes.append(tr("Its angles are in degrees: changed to DEG."));
    } else if (reading.piInAngle && !reading.degreesInAngle && session->angle != Angle::Radians) {
        notes.append(tr("Its angles have a π, but the calculator is set to %1.").arg(angleName()));
    }
    say(notes.join(u' '));

    const Formula& first = reading.formulas.front();
    const bool whole = reading.formulas.size() > 1 || !first.target().empty() || first.equation();
    if (!toAsk.empty() && whole) {
        stopAsking();
    }
    if (!whole && !answered && !entered.empty()) {
        entered.insert(first.nodes());
        pasted = pasted || !first.letters().empty();
        edited();
        return;
    }
    if (!whole && !toAsk.empty()) {  // (the value asked for)
        entered = first;
        edited();
        return;
    }
    settled.clear();
    queue.assign(reading.formulas.begin(), reading.formulas.end());
    if (queue.size() > 1) {
        nextOfQueue();
        return;
    }
    entered = first;
    queue.clear();
    pasted = true;
    edited();
}

void Calculator::nextOfQueue() {
    entered = queue.front();
    queue.pop_front();
    entered.move(Formula::Move::End);
    pasted = true;
    edited();
    // F = 12 kN waits: this is where another value is entered
    if (entered.target().empty() || !entered.letters().empty()) {
        equals();
    }
}

void Calculator::recall(int index) {
    const std::vector<const Past*> all = seen();
    if (index < 0 || index >= static_cast<int>(all.size())) {
        return;
    }
    const Past e = *all[static_cast<size_t>(index)];
    say({});
    if (!e.formula) {
        // A line only Pro can read: its result can be used
        const Reading value = readFormulas(e.value.toStdString(), {});
        const bool usable = value.issues.empty() && value.formulas.size() == 1 && !value.formulas.front().equation() && value.formulas.front().letters().empty();
        if (usable) {
            begin(false);
            entered.insert(value.formulas.front().nodes());
            edited();
        }
        say(usable ? tr("The keys cannot show this line of Pro: its result was taken") : tr("The keys cannot show this line: it is for Pro"));
        return;
    }
    toAsk.clear();
    queue.clear();
    pasted = false;
    entered = *e.formula;
    entered.move(Formula::Move::End);
    pending.clear();
    if (e.angle != session->angle && e.formula->hasAngles()) {
        session->angle = e.angle;
        session->save();
        say(tr("It was calculated in %1: changed to that").arg(angleName()));
    }
    edited();
}

void Calculator::forget(const QVariantList& entries) {
    const std::vector<const Past*> all = seen();
    std::vector<quint64> ids;
    for (const QVariant& v: entries) {
        if (const int i = v.toInt(); i >= 0 && i < static_cast<int>(all.size())) {
            ids.push_back(all[static_cast<size_t>(i)]->id);
        }
    }
    for (const quint64 id: ids) {
        kept = kept == id ? 0 : kept;
        session->remove(id);
    }
    Q_EMIT changed();
}

void Calculator::clearHistory() {
    session->clear();
    Q_EMIT changed();
}

void Calculator::keepIn(const QString& path) {
    const bool shown = session == mine.get();
    const std::shared_ptr<Session> before = std::exchange(mine, Session::keptIn(path));  // (it goes after the change)
    if (shown) {
        show(mine.get());
    }
}

CellLines Calculator::cellLines(const std::vector<int>& entries, const std::set<std::string>& known, bool ofPro) const {
    std::vector<const Past*> all;  // what gave something, in order: Ans is the one before
    for (const Past& e: session->past()) {
        if (e.problem.isEmpty()) {
            all.push_back(&e);
        }
    }
    const auto sourceOf = [&](const Past& e) {
        // (what was a value then: a line with 3 m is of metres, also when there is an m by now)
        std::set<std::string> values;
        for (const auto& [name, value]: session->values()) {
            if (!e.fromPro() || showsValue(e.tex.toStdString(), name)) {
                values.insert(name);
            }
        }
        return cellSource(static_cast<const ProLine*>(proLine())->inputOf(e).toStdString(), e.fromPro() ? decimalSign.toStdString() : ".", values);
    };
    const auto replaceWord = [](const std::string& s, const std::string& word, const std::string& with) {
        std::string out;
        for (size_t i = 0; i < s.size();) {
            size_t end = i;
            while (end < s.size() && (std::isalnum(static_cast<unsigned char>(s[end])) != 0 || s[end] == '_')) {
                ++end;
            }
            if (end == i) {
                out += s[i++];
                continue;
            }
            const std::string one = s.substr(i, end - i);
            out += one == word ? with : one;
            i = end;
        }
        return out;
    };
    // A line without Ans: the calculation before is in its place
    const std::function<std::string(size_t, int)> lineOf = [&](size_t at, int depth) {
        std::string line = sourceOf(*all[at]);
        const std::vector<std::string> names = namesIn(line);
        for (const char* ans: {"ans", "Ans"}) {
            if (std::find(names.begin(), names.end(), ans) == names.end() || at == 0 || depth > 20 || line.size() > 1000) {
                continue;
            }
            const std::vector<CellLine> before = readCell(lineOf(at - 1, depth + 1));
            if (!before.empty()) {
                line = replaceWord(line, ans, before.front().name.empty() || before.front().name.find('(') != std::string::npos ? "(" + before.front().expression + ")" : before.front().name);
            }
        }
        return line;
    };

    CellLines out;
    std::set<std::string> has = known;
    const std::map<std::string, Memory> values = session->values();
    const std::function<void(const std::string&, int)> along = [&](const std::string& line, int depth) {
        for (const std::string& name: namesIn(line)) {
            if (has.contains(name) || depth > 20) {
                continue;
            }
            std::string one;
            if (const auto f = session->functions().find(name); f != session->functions().end()) {
                std::string parameters;
                for (const std::string& p: f->second.parameters) {
                    parameters += (parameters.empty() ? "" : "; ") + p;
                }
                one = cellSource(name + "(" + parameters + ") := " + f->second.body, f->second.decimal, {f->second.uses.begin(), f->second.uses.end()});
            } else if (const auto v = values.find(name); v != values.end()) {
                one = name + " = " + v->second.plain;
            } else {
                continue;
            }
            has.insert(name);
            along(one, depth + 1);
            out.along.push_back(one);
        }
    };
    const std::vector<Past>& past = session->past();
    const std::vector<const Past*> shown = seen();
    for (const int i: entries) {
        if (i < 0 || i >= static_cast<int>(ofPro ? past.size() : shown.size())) {
            continue;
        }
        const Past* e = ofPro ? &past[static_cast<size_t>(i)] : shown[static_cast<size_t>(i)];
        const auto at = std::find(all.begin(), all.end(), e);
        const std::string line = at == all.end() ? sourceOf(*e) : lineOf(static_cast<size_t>(at - all.begin()), 0);
        along(line, 0);
        if (const std::vector<CellLine> read = readCell(line); !read.empty() && !read.front().name.empty()) {
            has.insert(read.front().name.substr(0, read.front().name.find('(')));
        }
        out.lines.push_back(line);
    }
    return out;
}

}  // namespace xqt::calc
