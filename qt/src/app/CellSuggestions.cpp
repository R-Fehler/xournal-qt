#include "CellSuggestions.h"

#include <algorithm>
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
            add(found.items, math.match(before).hasMatch() ? ofMath() : ofLists(), word);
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
        }
        return found;
    }
    if (word.size() >= 2 || asked) {
        add(found.items,
            {{"plot", tr("Plot a function"), "function", "plot(${sin(x)})"},
             {"plot …", tr("From, to"), "snippet", "plot(${x^2}; x; 0; 10)"},
             {"plot […]", tr("Several curves"), "snippet", "plot([${sin(x)}; cos(x)]; 0; 10)"},
             {"digits", tr("How many decimals the results have"), "function", "digits(${2})"}},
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
            const QString title = QString::fromStdString(n->title), arguments = QString::fromStdString(n->arguments);
            found.items.push_back({name, function && !arguments.isEmpty() ? title + QStringLiteral(" (") + arguments + u')' : title,
                                   function ? "function" : n->kind == calc::NameInfo::Kind::Unit ? "unit" : "constant",
                                   function ? name + "(${})" : name});
        }
    }
#endif
    return found;
}

}  // namespace xqt::cellsuggest
