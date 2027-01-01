#include "CellSuggestions.h"

#include <algorithm>
#include <map>
#include <memory>
#include <mutex>

#include <QCoreApplication>
#include <QRegularExpression>
#include <QSet>

#include "markdown/MdCells.h"
#ifdef XQT_HAVE_CALCULATOR
#include "calc/CalcEngine.h"
#include "calc/CalcPro.h"
#endif

namespace xqt::cellsuggest {
namespace {
constexpr size_t MOST = 12;

#ifdef XQT_HAVE_CALCULATOR
/// The engine's names, once it has listed them (it is asked the first time a cell is written in)
std::shared_ptr<const std::vector<calc::NameInfo>> engineNames() {
    struct State {
        std::mutex mutex;
        bool asked = false;
        std::shared_ptr<const std::vector<calc::NameInfo>> names;
    };
    static const auto state = std::make_shared<State>();
    const std::lock_guard lock(state->mutex);
    if (!state->asked) {
        state->asked = true;
        calc::Engine::instance().names([s = state](const std::vector<calc::NameInfo>& names) {
            const std::lock_guard inner(s->mutex);
            s->names = std::make_shared<const std::vector<calc::NameInfo>>(names);
        });
    }
    return state->names;
}

#endif

QString tr(const char* text) { return QCoreApplication::translate("CellSuggestions", text); }

bool wordSign(QChar c) { return c.isLetterOrNumber() || c == u'_' || c == u'$'; }

/// Whether the end of this line is in a text in quotes or in a comment
bool quietAt(const QString& line, bool script) {
    QChar in;
    for (qsizetype i = 0; i < line.size(); ++i) {
        const QChar c = line[i];
        if (!in.isNull()) {
            if (c == u'\\') {
                ++i;
            } else if (c == in) {
                in = {};
            }
        } else if (c == u'"' || (script && (c == u'\'' || c == u'`'))) {
            in = c;
        } else if ((!script && c == u'#') || (c == u'/' && i + 1 < line.size() && line[i + 1] == u'/')) {
            return true;
        }
    }
    return !in.isNull();
}

struct Own {
    QString name;
    bool function = false;
    QString line;
};
/// What the lines of `calc` cells define
void ownOfCalc(const QString& code, std::vector<Own>& own) {
    static const QRegularExpression line(QStringLiteral("^[ \\t]*(\\p{L}[\\p{L}\\p{N}_]*)[ \\t]*(\\([^)\\n]*\\))?[ \\t]*:?=(?!=).*$"),
                                         QRegularExpression::MultilineOption);
    for (auto it = line.globalMatch(code); it.hasNext();) {
        const auto m = it.next();
        own.push_back({m.captured(1), !m.captured(2).isEmpty(), m.captured(0).trimmed()});
    }
}
void ownOfScript(const QString& code, std::vector<Own>& own) {
    static const QRegularExpression made(QStringLiteral("\\b(const|let|var|function)[ \\t]+([\\p{L}_$][\\w$]*)([^\\n]*)"));
    for (auto it = made.globalMatch(code); it.hasNext();) {
        const auto m = it.next();
        own.push_back({m.captured(2), m.captured(1) == u"function" || m.captured(3).contains(u"=>"), m.captured(0).trimmed()});
    }
}

std::vector<Item> kinds() {
    return {{"plot", tr("Plot a function"), "function", "plot(x => ${Math.sin(x)}, 0, 10)"},
            {"scatter", tr("Points"), "function", "scatter(${[1, 2, 3]}, [2, 4, 3])"},
            {"bar", tr("Bars"), "function", "bar(${['A', 'B', 'C']}, [3, 7, 5])"},
            {"hist", tr("How often values are in a range"), "function", "hist(${[1, 2, 2, 3, 3, 3]})"},
            {"errorbar", tr("Points with their errors"), "function", "errorbar(${[1, 2, 3]}, [2, 4, 3], {yerr: 0.2})"},
            {"fill_between", tr("The area between two curves"), "function", "fill_between(${[0, 1, 2]}, [0, 1, 0], [1, 2, 1])"},
            {"semilogx", tr("Plot, x logarithmic"), "function", "semilogx(x => ${Math.log10(x)}, 1, 1000)"},
            {"semilogy", tr("Plot, y logarithmic"), "function", "semilogy(x => ${Math.exp(x)}, 0, 10)"},
            {"loglog", tr("Plot, both logarithmic"), "function", "loglog(x => ${x ** 2}, 1, 1000)"}};
}
std::vector<Item> snippets() {
    return {{"plot …", tr("Several curves"), "snippet",
             "plot([\n  {y: x => ${Math.sin(x)}, from: 0, to: 10, label: 'a'},\n"
             "  {y: x => Math.cos(x), from: 0, to: 10, label: 'b', linestyle: '--'}\n], {title: 'Title', xlabel: 'x', ylabel: 'y'})"},
            {"table", tr("Print a table"), "snippet", "print([\n  {name: '${a}', value: 1},\n  {name: 'b', value: 2}\n])"},
            {"for", tr("Loop: count"), "snippet", "for (let i = 0; i < ${10}; ++i) {\n  print(i)\n}"},
            {"for … of", tr("Loop: each of a list"), "snippet", "for (const x of ${[1, 2, 3]}) {\n  print(x)\n}"},
            {"while", tr("Loop: as long as"), "snippet", "while (${false}) {\n  \n}"},
            {"if", tr("Only if"), "snippet", "if (${true}) {\n  \n}"},
            {"if … else", tr("One or the other"), "snippet", "if (${true}) {\n  \n} else {\n  \n}"},
            {"function", tr("A function"), "snippet", "function ${name}(x) {\n  return x\n}"},
            {"const … =>", tr("A short function"), "snippet", "const ${f} = x => x ** 2"},
            {"range", tr("A list of numbers"), "snippet", "Array.from({length: ${10}}, (_, i) => i)"},
            {"sum", tr("The sum of a list"), "snippet", "${[1, 2, 3]}.reduce((a, b) => a + b, 0)"}};
}
std::vector<Item> words() {
    std::vector<Item> out{{"print", tr("Write below the cell"), "function", "print(${})"}};
    for (Item& i: kinds()) {
        out.push_back(std::move(i));
    }
    for (Item& i: snippets()) {
        out.push_back(std::move(i));
    }
    out.push_back({"Math", tr("Mathematics"), "type", "Math."});
    for (const char* w: {"const", "let", "return", "else", "break", "continue"}) {
        out.push_back({w, {}, "syntax", QString::fromLatin1(w) + (qstrcmp(w, "break") == 0 || qstrcmp(w, "continue") == 0 ? "" : " ")});
    }
    for (const char* w: {"true", "false", "null", "undefined"}) {
        out.push_back({w, {}, "constant", w});
    }
    return out;
}
std::vector<Item> ofMath() {
    std::vector<Item> out;
    for (const char* f: {"sin", "cos", "tan", "asin", "acos", "atan", "sinh", "cosh", "tanh", "sqrt", "cbrt", "exp", "log", "log10", "log2", "abs",
                         "round", "floor", "ceil", "trunc", "sign"}) {
        out.push_back({f, {}, "function", QString::fromLatin1(f) + "(${x})"});
    }
    out.push_back({"atan2", tr("The angle of a point"), "function", "atan2(${y}, x)"});
    out.push_back({"hypot", tr("The length of a vector"), "function", "hypot(${x}, y)"});
    out.push_back({"pow", {}, "function", "pow(${x}, 2)"});
    out.push_back({"max", tr("Of a list: Math.max(...list)"), "function", "max(${a}, b)"});
    out.push_back({"min", tr("Of a list: Math.min(...list)"), "function", "min(${a}, b)"});
    out.push_back({"random", tr("From 0 to 1, another one each time"), "function", "random()"});
    out.push_back({"PI", "3.14159…", "constant", "PI"});
    out.push_back({"E", "2.71828…", "constant", "E"});
    return out;
}
std::vector<Item> ofLists() {
    return {{"map", tr("Each one changed"), "function", "map(x => ${x})"},
            {"filter", tr("Only those that…"), "function", "filter(x => ${x > 0})"},
            {"reduce", tr("All into one"), "function", "reduce((a, b) => ${a + b}, 0)"},
            {"forEach", tr("Something with each"), "function", "forEach(x => ${print(x)})"},
            {"push", tr("Add at the end"), "function", "push(${x})"},
            {"length", tr("How many"), "constant", "length"},
            {"slice", tr("A part: from, to"), "function", "slice(${0}, 2)"},
            {"sort", tr("By size"), "function", "sort((a, b) => ${a - b})"},
            {"reverse", tr("Backwards"), "function", "reverse()"},
            {"join", tr("As one text"), "function", "join('${, }')"},
            {"split", tr("A text into parts"), "function", "split('${,}')"},
            {"includes", tr("Whether it is in there"), "function", "includes(${x})"},
            {"indexOf", tr("Where it is"), "function", "indexOf(${x})"},
            {"find", tr("The first one that…"), "function", "find(x => ${x > 0})"},
            {"every", tr("Whether all…"), "function", "every(x => ${x > 0})"},
            {"some", tr("Whether one…"), "function", "some(x => ${x > 0})"},
            {"concat", tr("With another list"), "function", "concat(${other})"},
            {"toFixed", tr("With so many decimals"), "function", "toFixed(${2})"}};
}
std::vector<Item> ofPlots() {
    const auto item = [](const char* name, const QString& about, const char* apply) { return Item{name, about, "parameter", apply}; };
    return {item("label", tr("The curve's name"), "label: '${name}'"),
            item("color", "red, #1a73e8, tab:blue", "color: '${red}'"),
            item("linestyle", "-  --  :  -.  none", "linestyle: '${--}'"),
            item("linewidth", {}, "linewidth: ${2}"),
            item("marker", "o  s  ^  x  +", "marker: '${o}'"),
            item("markersize", {}, "markersize: ${6}"),
            item("alpha", tr("From 0 (not seen) to 1"), "alpha: ${0.5}"),
            item("title", {}, "title: '${Title}'"),
            item("xlabel", tr("The name of the x axis"), "xlabel: '${x}'"),
            item("ylabel", tr("The name of the y axis"), "ylabel: '${y}'"),
            item("xlim", tr("From, to"), "xlim: [${0, 10}]"),
            item("ylim", tr("From, to"), "ylim: [${0, 10}]"),
            item("xscale", tr("Logarithmic"), "xscale: 'log'"),
            item("yscale", tr("Logarithmic"), "yscale: 'log'"),
            item("grid", {}, "grid: ${true}"),
            item("legend", {}, "legend: ${true}"),
            item("figsize", tr("Width, height"), "figsize: [${6, 4}]"),
            item("aspect", tr("A circle is round"), "aspect: 'equal'"),
            item("axhline", tr("A line across at this height"), "axhline: ${0}"),
            item("axvline", tr("A line up at this place"), "axvline: ${0}"),
            item("from", tr("Where the function begins"), "from: ${0}"),
            item("to", tr("Where the function ends"), "to: ${10}"),
            item("xerr", {}, "xerr: ${0.1}"),
            item("yerr", {}, "yerr: ${0.1}")};
}

/// JavaScript's functions, the plots' and print: what they take
struct Known {
    QString about;
    std::vector<Argument> arguments;
};
const std::map<QString, Known>& ofScript() {
    static const std::map<QString, Known> all = [] {
        const Argument options{"{options}", tr("title, xlabel, ylabel, xlim, ylim, label, color, linestyle, marker … (Ctrl+Space lists them)"), true};
        const Argument format{"format", tr("as in Matplotlib: 'r--' is red and dashed, 'o' dots"), true};
        const Argument fromHere{"from", tr("where it begins (left out: -10)"), true}, toHere{"to", tr("where it ends (left out: 10)"), true};
        const Argument f{"function", "x => …"};
        const Argument xs{"x", tr("a list of numbers")}, ys{"y", tr("a list of numbers, as many")};
        const Argument number{"x", tr("a number")}, angle{"x", tr("an angle in radians")};
        const Argument each{"function", tr("x => …, called with each value (and its place)")};
        std::map<QString, Known> m{
                {"print", {tr("Write below the cell"), {{"value", tr("a text, a number, a list; a list of rows or objects is a table")}, {"…", tr("more values, on the same line"), true}}}},
                {"plot", {tr("Plot a function"), {{"function", tr("x => …, or a list of them, or of curves {y, from, to, label}")}, fromHere, toHere, options}}},
                {"plot[", {tr("Plot numbers"), {{"x", tr("a list of numbers (alone: they are y)")}, {"y", tr("a list of numbers, as many"), true}, format, options}}},
                {"scatter", {tr("Points"), {xs, ys, options}}},
                {"bar", {tr("Bars"), {{"x", tr("a list of names or numbers")}, {"heights", tr("a list of numbers, as many")}, options}}},
                {"hist", {tr("How often values are in a range"), {{"values", tr("a list of numbers")}, {"{options}", tr("bins: how many, or a list of edges; range: [from, to]; density: true"), true}}}},
                {"errorbar", {tr("Points with their errors"), {xs, ys, {"{options}", tr("yerr, xerr: a number, or a list of them; label, color …"), true}}}},
                {"fill_between", {tr("The area between two curves"), {xs, ys, {"y2", tr("the other curve: a list of numbers (left out: 0)"), true}, options}}},
                {"semilogx", {tr("Plot, x logarithmic"), {f, {"from", tr("above 0")}, {"to", {}}, options}}},
                {"semilogy", {tr("Plot, y logarithmic"), {f, fromHere, toHere, options}}},
                {"loglog", {tr("Plot, both logarithmic"), {f, {"from", tr("above 0")}, {"to", {}}, options}}},
                {"Array.from", {tr("A list"), {{"{length}", tr("{length: 10}, or something to go through")}, {"function", tr("(_, i) => …: the value at place i, from 0"), true}}}},
                {"Number", {tr("A text as a number"), {{"text", {}}}}},
                {"String", {tr("As a text"), {{"value", {}}}}},
                {"Math.atan2", {tr("The angle of a point, in radians"), {{"y", tr("a number")}, number}}},
                {"Math.hypot", {tr("The length of a vector"), {number, {"y", tr("a number")}, {"…", {}, true}}}},
                {"Math.pow", {tr("A power, as x ** y"), {number, {"y", tr("the exponent")}}}},
                {"Math.max", {tr("The largest"), {{"a", tr("a number; of a list: ...list")}, {"…", {}, true}}}},
                {"Math.min", {tr("The smallest"), {{"a", tr("a number; of a list: ...list")}, {"…", {}, true}}}},
                {".map", {tr("Each one changed"), {each}}},
                {".filter", {tr("Only those that…"), {{"function", tr("x => …: true for those that stay")}}}},
                {".forEach", {tr("Something with each"), {each}}},
                {".find", {tr("The first one that…"), {{"function", tr("x => …: true for the one")}}}},
                {".every", {tr("Whether all…"), {{"function", tr("x => …: true or false")}}}},
                {".some", {tr("Whether one…"), {{"function", tr("x => …: true or false")}}}},
                {".reduce", {tr("All into one"), {{"function", tr("(sum, x) => …: the new sum")}, {"start", tr("what it begins with"), true}}}},
                {".push", {tr("Add at the end"), {{"value", {}}, {"…", {}, true}}}},
                {".slice", {tr("A part"), {{"from", tr("the first place, from 0; below 0: from the end"), true}, {"to", tr("the place behind the last"), true}}}},
                {".sort", {tr("In order (it changes the list)"), {{"function", tr("(a, b) => a - b for numbers; left out: as texts"), true}}}},
                {".join", {tr("As one text"), {{"between", tr("the text between them (left out: a comma)"), true}}}},
                {".split", {tr("A text into parts"), {{"at", tr("the text it is cut at")}}}},
                {".includes", {tr("Whether it is in there"), {{"value", {}}}}},
                {".indexOf", {tr("Where it is, from 0 (-1: it is not)"), {{"value", {}}}}},
                {".concat", {tr("With another list"), {{"list", {}}, {"…", {}, true}}}},
                {".toFixed", {tr("A number as a text"), {{"decimals", tr("how many, from 0 to 100"), true}}}}};
        for (const char* n: {"sin", "cos", "tan"}) {
            m.emplace(QStringLiteral("Math.") + n, Known{{}, {angle}});
        }
        for (const char* n: {"asin", "acos", "atan"}) {
            m.emplace(QStringLiteral("Math.") + n, Known{tr("The angle, in radians"), {number}});
        }
        for (const char* n: {"sinh", "cosh", "tanh", "sqrt", "cbrt", "abs", "sign", "exp"}) {
            m.emplace(QStringLiteral("Math.") + n, Known{{}, {number}});
        }
        m.emplace("Math.log", Known{tr("The natural logarithm"), {{"x", tr("a number above 0")}}});
        m.emplace("Math.log10", Known{tr("The logarithm to base 10"), {{"x", tr("a number above 0")}}});
        m.emplace("Math.log2", Known{tr("The logarithm to base 2"), {{"x", tr("a number above 0")}}});
        m.emplace("Math.round", Known{tr("To the nearest whole number"), {number}});
        m.emplace("Math.floor", Known{tr("Down to a whole number"), {number}});
        m.emplace("Math.ceil", Known{tr("Up to a whole number"), {number}});
        m.emplace("Math.trunc", Known{tr("Without its decimals"), {number}});
        return m;
    }();
    return all;
}
QString listOf(const std::vector<Argument>& arguments, const QString& separator) {
    QStringList names;
    for (const Argument& a: arguments) {
        names << (a.optional && a.name != u"…" ? u'[' + a.name + u']' : a.name);
    }
    return u'(' + names.join(separator + u' ') + u')';
}
/// The list's functions with what they take
void withArguments(std::vector<Item>& items, const QString& of) {
    for (Item& i: items) {
        if (const auto k = ofScript().find(of + i.label); i.kind == u"function" && k != ofScript().end()) {
            i.args = listOf(k->second.arguments, QStringLiteral(","));
            if (i.detail.isEmpty()) {
                i.detail = k->second.about;
            }
        }
    }
}

std::vector<Argument> ofCalcPlot() {
    return {{"function", tr("of x, or several: [sin(x); cos(x)]; or a list of numbers")}, {"variable", tr("x, if it is left out"), true},
            {"from", tr("with a unit, if x has one (left out: -10)"), true}, {"to", tr("left out: 10"), true}};
}

/// The calls the end of a code is in, the innermost last
struct Call {
    QString name;  ///< "sqrt", "Math.max", ".map" ("": brackets of a term, or a list: `sign`)
    QChar sign;
    int at = 0;
    std::vector<int> begins;  ///< where its arguments begin
    bool block = false;       ///< a { of statements
};
std::vector<Call> callsAt(const QString& code, bool script) {
    std::vector<Call> open;
    static const QRegularExpression name(QStringLiteral("((?:Math|Array|\\p{L}[\\p{L}\\p{N}_$]*)?\\.)?([\\p{L}_$][\\p{L}\\p{N}_$]*)[ \\t]*$"));
    for (int i = 0; i < code.size(); ++i) {
        const QChar c = code[i];
        const QChar next = i + 1 < code.size() ? code[i + 1] : QChar();
        if (c == u'"' || (script && (c == u'\'' || c == u'`'))) {
            int end = i + 1;
            while (end < code.size() && code[end] != c && (c == u'`' || code[end] != u'\n')) {
                end += code[end] == u'\\' ? 2 : 1;
            }
            i = end;
        } else if ((c == u'/' && next == u'/') || (!script && c == u'#')) {
            const auto end = code.indexOf(u'\n', i);
            if (end < 0) {
                return {};  // (in a comment)
            }
            i = static_cast<int>(end) - 1;
        } else if (script && c == u'/' && next == u'*') {
            const auto end = code.indexOf(QLatin1String("*/"), i + 2);
            if (end < 0) {
                return {};
            }
            i = static_cast<int>(end) + 1;
        } else if (c == u'\n' && !script) {
            open.clear();  // (a line is a calculation of its own)
        } else if (c == u'(' || c == u'[' || c == u'{') {
            Call call{{}, c, i, {i + 1}, false};
            const QString before = code.left(i).trimmed();
            if (c == u'(') {
                if (const auto m = name.match(code.left(i).right(120)); m.hasMatch()) {
                    const QString of = m.captured(1);
                    call.name = !script ? m.captured(2) : of == u"Math." || of == u"Array." ? of + m.captured(2) : of.isEmpty() ? m.captured(2) : u'.' + m.captured(2);
                } else if (script && before.endsWith(u']')) {
                    call.name.clear();
                }
                if (script && call.name.isEmpty()) {  // ([1, 2].map, f(x).map)
                    static const QRegularExpression member(QStringLiteral("[\\])'\"`]\\.([\\w$]+)[ \\t]*$"));
                    if (const auto m = member.match(code.left(i).right(120)); m.hasMatch()) {
                        call.name = u'.' + m.captured(1);
                    }
                }
            } else if (c == u'{') {
                call.block = before.isEmpty() || !QStringLiteral("(,[:=?").contains(before.back()) || before.endsWith(QLatin1String("=>"));
            }
            open.push_back(std::move(call));
        } else if ((c == u')' || c == u']' || c == u'}') && !open.empty()) {
            open.pop_back();
        } else if (!open.empty() && (c == u';' || c == u',')) {
            // (3,5 may be a number in a calculation, not two values)
            const bool decimal = !script && c == u',' && i > 0 && code[i - 1].isDigit() && next.isDigit();
            if (script ? c == u',' : !decimal) {
                open.back().begins.push_back(i + 1);
            }
        }
    }
    return open;
}

/// Whether the end of `code` is where a name of the {…} of a plot is written
bool inPlotOptions(const QString& code) {
    qsizetype i = code.size() - 1;
    while (i >= 0 && code[i].isSpace()) {
        --i;
    }
    if (i < 0 || (code[i] != u'{' && code[i] != u',')) {
        return false;
    }
    bool braced = false;
    for (int depth = 0; i >= 0; --i) {
        const QChar c = code[i];
        if (c == u')' || c == u']' || c == u'}') {
            ++depth;
        } else if (c == u'(' || c == u'[' || c == u'{') {
            if (depth > 0) {
                --depth;
            } else if (c == u'{') {
                if (braced) {
                    return false;
                }
                braced = true;
            } else if (c == u'(') {
                static const QRegularExpression call(QStringLiteral("(?:plot|scatter|bar|hist|errorbar|fill_between|semilogx|semilogy|loglog)\\s*$"));
                return braced && call.match(code.left(i)).hasMatch();
            } else if (!braced) {
                return false;
            }
        }
    }
    return false;
}

/// Those that begin with the word first, in their order
void add(std::vector<Item>& out, const std::vector<Item>& from, const QString& word) {
    for (const Item& i: from) {
        if (out.size() < MOST && i.label.startsWith(word, Qt::CaseInsensitive) && i.apply != word) {
            out.push_back(i);
        }
    }
}
}  // namespace

std::vector<Item> scriptSnippets() {
    std::vector<Item> out = kinds();
    for (Item& i: snippets()) {
        out.push_back(std::move(i));
    }
    return out;
}

std::optional<Found> at(const std::string& markdown, size_t cursor, const QString& composed, bool asked) {
    if (!md::cells::mayContain(markdown)) {
        return std::nullopt;
    }
    const auto cells = md::cells::find(markdown);
    const auto here = std::find_if(cells.begin(), cells.end(), [&](const md::cells::Cell& c) { return cursor >= c.codeBegin && cursor <= c.codeEnd && cursor < c.end; });
    if (here == cells.end()) {
        return std::nullopt;
    }
    const bool script = here->language == "js";
#ifdef XQT_HAVE_CALCULATOR
    const auto names = script ? nullptr : engineNames();
#endif
    const QString code = QString::fromStdString(markdown.substr(here->codeBegin, cursor - here->codeBegin)) + composed;
    const QString line = code.mid(code.lastIndexOf(u'\n') + 1);
    qsizetype from = code.size();
    while (from > 0 && wordSign(code[from - 1])) {
        --from;
    }
    while (!script && from < code.size() && code[from].isNumber()) {
        ++from;  // (2sin)
    }
    Found found{code.mid(from), {}};
    const QString& word = found.word;
    const bool member = script && from > 0 && code[from - 1] == u'.';
    if (quietAt(line, script) || (word.isEmpty() && !asked && !member) || (!word.isEmpty() && word[0].isNumber())) {
        return found;
    }
    if (member) {
        const QString before = code.left(from - 1);
        static const QRegularExpression math(QStringLiteral("(?<![\\w$.])Math$")), number(QStringLiteral("(?<![\\w$])\\d+$"));
        if (!before.endsWith(u'.') && !number.match(before).hasMatch()) {
            const bool ofM = math.match(before).hasMatch();
            add(found.items, ofM ? ofMath() : ofLists(), word);
            withArguments(found.items, ofM ? QStringLiteral("Math.") : QStringLiteral("."));
        }
        return found;
    }
    // What is defined above
    std::vector<Own> own;
    for (auto c = cells.begin(); c != here; ++c) {
        if (c->language == "calc") {
            ownOfCalc(QString::fromStdString(c->code), own);
        } else if (script) {
            ownOfScript(QString::fromStdString(c->code), own);
        }
    }
    const QString above = code.left(code.size() - line.size());
    script ? ownOfScript(above, own) : ownOfCalc(above, own);
    QSet<QString> seen;
    for (auto o = own.rbegin(); o != own.rend(); ++o) {
        if (seen.contains(o->name)) {
            continue;
        }
        seen.insert(o->name);
        if (o->name.startsWith(word) && o->name != word && found.items.size() < MOST) {
            found.items.push_back({o->name, o->line, o->function ? "function" : "value", o->function ? o->name + "(${})" : o->name});
        }
    }
    if (seen.contains(word)) {
        return found;  // (it is written; what else begins so is mostly not meant)
    }
    if (script) {
        if (inPlotOptions(code.left(from))) {
            found.items.clear();
            add(found.items, ofPlots(), word);
            return found;
        }
        if (word.size() >= 2 || asked) {
            add(found.items, words(), word);
            withArguments(found.items, {});
        }
        return found;
    }
    if (word.size() >= 2 || asked) {
        add(found.items,
            {{"plot", tr("Plot a function"), "function", "plot(${sin(x)})", listOf(ofCalcPlot(), QStringLiteral(";"))},
             {"plot …", tr("From, to"), "snippet", "plot(${x^2}; x; 0; 10)"},
             {"plot […]", tr("Several curves"), "snippet", "plot([${sin(x)}; cos(x)]; 0; 10)"},
             {"digits", tr("How many decimals the results have"), "function", "digits(${2})", "(n)"}},
            word);
    }
#ifdef XQT_HAVE_CALCULATOR
    if (word.size() >= 2 && names) {
        for (const auto& [n, name]: calc::namesFor(*names, word, false)) {
            if (found.items.size() >= MOST) {
                break;
            }
            const bool function = n->kind == calc::NameInfo::Kind::Function;
            if (name == u"plot" || name == u"digits") {
                continue;
            }
            found.items.push_back({name, QString::fromStdString(n->title),
                                   function ? "function" : n->kind == calc::NameInfo::Kind::Unit ? "unit" : "constant",
                                   function ? name + "(${})" : name, function ? u'(' + QString::fromStdString(n->arguments) + u')' : QString()});
        }
    }
#endif
    return found;
}

std::optional<Signature> signatureAt(const std::string& markdown, size_t cursor, const QString& composed) {
    if (!md::cells::mayContain(markdown)) {
        return std::nullopt;
    }
    const auto cells = md::cells::find(markdown);
    const auto here = std::find_if(cells.begin(), cells.end(), [&](const md::cells::Cell& c) { return cursor >= c.codeBegin && cursor <= c.codeEnd && cursor < c.end; });
    if (here == cells.end()) {
        return std::nullopt;
    }
    const bool script = here->language == "js";
    const QString code = QString::fromStdString(markdown.substr(here->codeBegin, cursor - here->codeBegin)) + composed;
    const std::vector<Call> calls = callsAt(code, script);
    const auto call = std::find_if(calls.rbegin(), calls.rend(), [](const Call& c) { return c.block || !c.name.isEmpty(); });
    if (call == calls.rend() || call->block) {
        return std::nullopt;
    }
    const auto argument = [&](size_t i) {
        const int from = call->begins[i], to = i + 1 < call->begins.size() ? call->begins[i + 1] - 1 : static_cast<int>(code.size());
        return code.mid(from, to - from).trimmed();
    };
    Signature out;
    out.name = call->name;
    out.separator = script ? QStringLiteral(",") : QStringLiteral(";");
    out.call = call->at;
    out.current = static_cast<int>(call->begins.size()) - 1;
    // The user's own: the last one defined above
    std::vector<Own> own;
    for (auto c = cells.begin(); c != here; ++c) {
        if (script && c->language == "js") {
            ownOfScript(QString::fromStdString(c->code), own);
        } else if (!script && c->language == "calc") {
            ownOfCalc(QString::fromStdString(c->code), own);
        }
    }
    script ? ownOfScript(QString::fromStdString(here->code), own) : ownOfCalc(code.left(code.lastIndexOf(u'\n') + 1), own);
    bool known = false;
    for (auto o = own.rbegin(); o != own.rend() && !known; ++o) {
        if (o->name != call->name || !o->function) {
            continue;
        }
        static const QRegularExpression brackets(QStringLiteral("^[^(=]*(?:=\\s*)?\\(([^)]*)\\)")), bare(QStringLiteral("=\\s*([\\p{L}_$][\\w$]*)\\s*=>"));
        auto m = brackets.match(o->line);
        if (!m.hasMatch()) {
            m = bare.match(o->line);
        }
        const QStringList names = m.captured(1).split(script ? QRegularExpression(QStringLiteral(",")) : QRegularExpression(QStringLiteral("[;,]")), Qt::SkipEmptyParts);
        for (const QString& n: names) {
            const bool preset = n.contains(u'=');
            out.arguments.push_back({n.section(u'=', 0, 0).trimmed(), preset ? tr("left out: %1").arg(n.section(u'=', 1).trimmed()) : QString(), preset});
        }
        out.about = o->line;
        known = true;
    }
    if (!known && script) {
        // (a plot of numbers takes others than one of a function)
        const bool numbers = call->name == u"plot" && (call->begins.size() > 1 || !argument(0).isEmpty()) && argument(0).startsWith(u'[') &&
                             !argument(0).contains(QLatin1String("=>")) && !argument(0).contains(u'{');
        if (const auto k = ofScript().find(numbers ? QStringLiteral("plot[") : call->name); k != ofScript().end()) {
            out.about = k->second.about;
            out.arguments = k->second.arguments;
            known = true;
            if (out.name.startsWith(u'.')) {
                out.name = out.name.mid(1);
            }
            // (the options may come at once, in place of what is left out)
            if (argument(call->begins.size() - 1).startsWith(u'{') && out.arguments.back().name == u"{options}" && out.current > 0) {
                out.current = static_cast<int>(out.arguments.size()) - 1;
            }
        }
    } else if (!known && call->name == u"plot") {
        out.about = tr("Plot a function");
        out.arguments = ofCalcPlot();
        // (plot(sin(x); 0; 10): the variable is left out)
        static const QRegularExpression variable(QStringLiteral("^\\p{L}[\\p{L}\\p{N}_]*$"));
        if (call->begins.size() > 1 && !argument(1).isEmpty() && !variable.match(argument(1)).hasMatch()) {
            out.arguments.erase(out.arguments.begin() + 1);
        }
        known = true;
    } else if (!known && call->name == u"digits") {
        out.about = tr("How many decimals the results have");
        out.arguments = {{"n", tr("from 0 to 10; it counts from here to the next one")}};
        known = true;
    }
#ifdef XQT_HAVE_CALCULATOR
    if (const auto names = script || known ? nullptr : engineNames()) {
        const std::string name = call->name.toStdString();
        const auto f = std::find_if(names->begin(), names->end(), [&](const calc::NameInfo& n) {
            return n.kind == calc::NameInfo::Kind::Function && (n.name == name || std::find(n.others.begin(), n.others.end(), name) != n.others.end());
        });
        if (f != names->end()) {
            out.about = QString::fromStdString(f->title);
            for (const auto& a: f->list) {
                QString about = QString::fromStdString(a.what);
                if (!a.preset.empty()) {
                    about += (about.isEmpty() ? QString() : QStringLiteral(" ")) + QStringLiteral("(") + tr("left out: %1").arg(QString::fromStdString(a.preset)) + u')';
                }
                if (name == "integrate" && (out.arguments.size() == 1 || out.arguments.size() == 2)) {
                    about = tr("without both limits the result is the antiderivative, + C");
                }
                out.arguments.push_back({QString::fromStdString(a.name), about, a.optional});
            }
            if (f->more) {
                out.arguments.push_back({QStringLiteral("…"), {}, true});
            }
            known = true;
        }
    }
#endif
    if (!known) {
        return std::nullopt;
    }
    const int last = static_cast<int>(out.arguments.size()) - 1;
    if (out.current > last) {
        out.current = last >= 0 && out.arguments.back().name == u"…" ? last : -1;
    }
    return out;
}

QVariantMap signatureMap(const std::string& markdown, size_t cursor, const QString& composed) {
    const auto s = signatureAt(markdown, cursor, composed);
    if (!s) {
        return {};
    }
    QVariantList arguments;
    for (const Argument& a: s->arguments) {
        arguments.append(QVariantMap{{"name", a.name}, {"about", a.about}, {"optional", a.optional}});
    }
    return {{"name", s->name}, {"about", s->about}, {"arguments", arguments}, {"separator", s->separator}, {"current", s->current}, {"call", s->call}};
}

}  // namespace xqt::cellsuggest
