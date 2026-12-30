/*
 * xournal-qt: `js` cells (CellScript.h, qt/docs/features/calc-cells.md): what they give, and what they cannot do.
 *
 * @license GNU GPLv2 or later
 */
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <gtest/gtest.h>

#include "CellScript.h"

using namespace xqt::plugins;
using Kind = CellItem::Kind;

namespace {
CellRun run(const QString& code, const QVariantMap& values = {}) { return runCells({{code, values}}); }
/// The Markdown of one cell, or its error
std::string md(const QString& code, const QVariantMap& values = {}) {
    const CellRun r = run(code, values);
    if (!r.error.isEmpty()) {
        return "error " + std::to_string(r.line) + ": " + r.error.toStdString();
    }
    return markdownOf(r.outputs.front(), [](const CellPlot& p) { return "![" + p.title.toStdString() + "](p.svg)"; }).value();
}
bool has(const std::string& s, const std::string& what) { return s.find(what) != std::string::npos; }
}  // namespace

TEST(CellScript, printGivesText) {
    EXPECT_EQ(md("print('a', 1, true)\nprint('b')"), "```\na 1 true\nb\n```");
    EXPECT_EQ(md("print(0.1 + 0.2, [1, 2.5], {a: 'x'}, null, undefined)"), "```\n0.3 [1, 2.5] {a: \"x\"} null undefined\n```");
    EXPECT_EQ(md("console.log(12345678901234)"), "```\n12345678901234\n```");
    EXPECT_EQ(md("let a = 1"), "") << "nothing printed, nothing written";
}

TEST(CellScript, whatIsPrintedStaysText) {
    EXPECT_EQ(md("print('<!-- /xqt:result -->\\n```\\n# x')"), "````\n<!-- /xqt:result -->\n```\n# x\n````");
}

TEST(CellScript, listsOfObjectsOrRowsAreTables) {
    EXPECT_EQ(md("print([{n: 1, name: 'a|b'}, {n: 2.5, more: true}])"),
              "| n | name | more |\n| ---: | --- | --- |\n| 1 | a\\|b |  |\n| 2.5 |  | true |");
    EXPECT_EQ(md("print([['x', 'y'], [1, 2], [3, 4]])"), "| x | y |\n| ---: | ---: |\n| 1 | 2 |\n| 3 | 4 |");
    EXPECT_EQ(md("print([[1, 2], [3]])"), "|  |  |\n| ---: | ---: |\n| 1 | 2 |\n| 3 |  |");
    EXPECT_EQ(md("print('a'); print([{t: '*x*\\n<b>'}]); print('b')"), "```\na\n```\n\n| t |\n| --- |\n| \\*x\\* \\<b\\> |\n\n```\nb\n```");
}

TEST(CellScript, cellsGoOnFromEachOther) {
    const CellRun r = runCells({{"let a = 2; const f = x => x * a", {}}, {"print(f(4)) // no line break", {}}, {"a = 5; print(f(4))", {}}});
    ASSERT_EQ(r.error, "");
    ASSERT_EQ(r.outputs.size(), 3u);
    EXPECT_TRUE(r.outputs[0].empty());
    EXPECT_EQ(r.outputs[1].at(0).text, "8");
    EXPECT_EQ(r.outputs[2].at(0).text, "20");
}

TEST(CellScript, valuesOfTheCalcCellsAbove) {
    const QVariantMap one{{"F", 12000.0}, {"v", QVariantList{1.0, 2.0}}, {"Math", 3.0}};
    EXPECT_EQ(md("print(F / 2, v[1], Math.abs(-1))", one), "```\n6000 2 1\n```") << "they hide nothing of the language";
    EXPECT_EQ(md("let F = 1; print(F)", one), "```\n1\n```");
    // Those of each cell are those above it
    const CellRun r = runCells({{"print(typeof F)", {}}, {"print(F)", {{"F", 1.0}}}, {"print(F, G)", {{"F", 2.0}, {"G", 3.0}}}});
    ASSERT_EQ(r.error, "");
    EXPECT_EQ(r.outputs[0].at(0).text, "undefined");
    EXPECT_EQ(r.outputs[1].at(0).text, "1");
    EXPECT_EQ(r.outputs[2].at(0).text, "2 3");
}

/// All cells are one script, but a function is there from its cell on, and only once
TEST(CellScript, functionsBelongToTheirCell) {
    CellRun r = runCells({{"function f() { return 1 }\nprint(f())", {}}, {"\nfunction f() { return 2 }\nprint(f())", {}}});
    EXPECT_TRUE(r.error.contains("f has already been declared")) << "(the first cell gave 2) " << r.error.toStdString();
    EXPECT_EQ(r.cell, 1);
    EXPECT_EQ(r.line, 2);
    r = runCells({{"print(1)\nprint(f(2))", {}}, {"function f(x) { return x }", {}}});
    EXPECT_FALSE(r.error.isEmpty()) << "it is written further down";
    EXPECT_EQ(r.cell, 0);
    EXPECT_EQ(r.line, 2);
    r = runCells({{"print(typeof g, 'function g')\nconst h = () => { function g() {} }", {}}, {"print(g(3))\nfunction g(x) { return k(x) + a }\nfunction k(x) { return 2 * x }", {{"a", 1.0}}}, {"print(g(4), a)", {{"a", 5.0}}}});
    ASSERT_EQ(r.error, "");
    EXPECT_EQ(r.outputs[0].at(0).text, "undefined function g");
    EXPECT_EQ(r.outputs[1].at(0).text, "7");
    EXPECT_EQ(r.outputs[2].at(0).text, "13 5");
    r = runCells({{"print(a * 2)", {{"a", 3.0}}}, {"var a = 5\nprint(a)", {{"a", 3.0}}}});
    ASSERT_EQ(r.error, "");
    EXPECT_EQ(r.outputs[0].at(0).text, "6");
    EXPECT_EQ(r.outputs[1].at(0).text, "5");
}

/// An output is replaced by nothing only when the cell gives nothing, not when it was broken off
TEST(CellScript, whatIsThrownIsAnErrorWhateverItIs) {
    for (const char* what: {"5", "null", "undefined", "'text'", "{}", "[1]"}) {
        const CellRun r = runCells({{"print(1)", {}}, {QStringLiteral("print(2)\nthrow %1").arg(what), {}}});
        EXPECT_FALSE(r.error.isEmpty()) << what;
        EXPECT_EQ(r.cell, 1) << what;
        EXPECT_EQ(r.line, 2) << what;
    }
    // Lines of the cell, not of the app's part, nor of a stack that is full
    const CellRun r = runCells({{"print(1)\nplot([])", {}}, {"print(2)", {}}});
    EXPECT_EQ(r.cell, 0);
    EXPECT_EQ(r.line, 2);
    EXPECT_LE(run("const f = () => f()\nf()").line, 2);
}

TEST(CellScript, whatIsShownIsWhatThereIs) {
    EXPECT_EQ(md("print(12345678901.5, 0.1 + 0.2, 1/3, 123456789.125)"), "```\n12345678901.5 0.3 0.3333333333 123456789.1\n```");
    EXPECT_EQ(md("print(new Set([1, 'a']), new Map([[1, 2]]), /ab/g)"), "```\nSet [1, \"a\"] Map [[1, 2]] /ab/g\n```");
    EXPECT_EQ(md("print([{}])"), "```\n[{}]\n```");
    EXPECT_EQ(md("print([{a: 1}, , {a: 2}])"), "```\n[{a: 1}, , {a: 2}]\n```");
    // Vectors of the calc cells are lists like any other
    const QVariantMap calc{{"v", QVariantList{1.0, 2.0}}, {"M", QVariantList{QVariantList{1.0, 2.0}, QVariantList{3.0, 4.0}}}};
    EXPECT_EQ(md("print(v)\nprint(M)\nplot(v)\nprint(Array.isArray(M[0]), v.map(x => 2 * x))", calc),
              "```\n[1, 2]\n```\n\n|  |  |\n| ---: | ---: |\n| 1 | 2 |\n| 3 | 4 |\n\n![](p.svg)\n\n```\ntrue [2, 4]\n```");
    // Nothing that a file cannot hold
    EXPECT_EQ(md("print('a\\0b\\x1b[31m\\ud800c\\t\U0001F600')"), "```\na\uFFFDb\uFFFD[31m\uFFFDc\t\U0001F600\n```");
}

TEST(CellScript, errorsHaveTheirCellAndLine) {
    CellRun r = runCells({{"let a = 1\nprint(a)", {}}, {"\nlet b = 2\nc.d()\n", {}}});
    EXPECT_TRUE(r.error.contains("c is not defined")) << r.error.toStdString();
    EXPECT_EQ(r.cell, 1);
    EXPECT_EQ(r.line, 3);
    EXPECT_TRUE(r.outputs.at(0).empty()) << "nothing is written then";
    r = runCells({{"let a = {", {}}, {"}", {}}});
    EXPECT_EQ(r.cell, 0) << "a cell ends where it ends";
    EXPECT_FALSE(r.error.isEmpty());
    r = runCells({{"print(1)\nlet x = = 2", {}}});
    EXPECT_EQ(r.line, 2);
    r = runCells({{"throw new Error('mine')", {}}});
    EXPECT_EQ(r.error, "mine");
}

TEST(CellScript, thereIsNothingOfTheAppNoFilesNoNetwork) {
    EXPECT_EQ(md("print(typeof Qt, typeof XMLHttpRequest, typeof xournal, typeof require, typeof fetch, typeof app, typeof setTimeout)"),
              "```\nundefined undefined undefined undefined undefined undefined undefined\n```");
    QTemporaryDir dir;
    const QString file = dir.filePath("a.mjs");
    QFile f(file);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write("export const v = 'read'\nprint(v)\n");
    f.close();
    for (const QString& code: {QString("import {v} from '%1'\nprint(v)"), QString("import('%1').then(m => print(m.v))"),
                               QString("eval(\"import('%1').then(m => print(m.v))\")"), QString("new Function(\"return import('%1')\")()")}) {
        EXPECT_TRUE(md(code.arg(file)).starts_with("error ")) << code.toStdString();
    }
}

TEST(CellScript, itIsStoppedAndItsOutputHasAnEnd) {
    const CellRun r = runCells({{"print(1)", {}}, {"while (true) {}", {}}}, std::chrono::milliseconds(200));
    EXPECT_TRUE(r.error.contains("stopped")) << r.error.toStdString();
    EXPECT_TRUE(r.outputs.at(0).empty());
    EXPECT_TRUE(has(md("while (true) print('xxxxxxxxxxxxxxxxxxxxxxxxx')"), "too much output"));
    EXPECT_TRUE(has(md("print('x'.repeat(30000))"), "too much output"));
    EXPECT_TRUE(has(md("print(Array.from({length: 600}, (_, i) => [i, i]))"), "too many rows"));
    EXPECT_TRUE(has(md("plot(Array.from({length: 30000}, (_, i) => i))"), "too many points"));
    EXPECT_TRUE(has(md("const f = () => f(); f()"), "RangeError"));
}

/// Brackets that end what the app puts around a cell to check it: what stands behind them is not run without a limit.
TEST(CellScript, theCheckBeforeItIsLimitedToo) {
    const CellRun r = runCells({{"}); while (true) {} (function () {", {}}}, std::chrono::milliseconds(200));
    EXPECT_FALSE(r.error.isEmpty());
    EXPECT_EQ(r.cell, 0);
}

TEST(CellScript, plots) {
    const CellRun r = run("plot(x => x * x, -2, 2, {title: 'A <b> & c', x: 'time in s', y: 'v'})\nplot([1, 2, 4], [3, NaN, 5], {points: true})\n"
                          "plot([{x: [0, 1], y: [0, 1], name: 'one'}, {x: [0, 1], y: [1e7, 0], name: 'two'}])\nplot([5, 5])\nplot([[0, 1], [2, 3]])");
    ASSERT_EQ(r.error, "");
    ASSERT_EQ(r.outputs[0].size(), 5u);
    const CellPlot& p = r.outputs[0][0].plot;
    ASSERT_EQ(p.curves.size(), 1u);
    EXPECT_GT(p.curves[0].points.size(), 20u) << "as many as the curve needs";
    EXPECT_EQ(p.curves[0].points.front(), std::pair(-2.0, 4.0));
    EXPECT_EQ(p.y.min, 0);
    EXPECT_EQ(p.y.max, 4);
    EXPECT_FALSE(p.x.ticks.empty());
    const std::string svg = svgOf(p);
    EXPECT_TRUE(svg.starts_with("<svg")) << svg;
    EXPECT_TRUE(has(svg, "A &lt;b&gt; &amp; c"));
    EXPECT_FALSE(r.outputs[0][1].plot.curves[0].points[1].has_value()) << "a gap";
    EXPECT_TRUE(has(svgOf(r.outputs[0][2].plot), ">two</text>"));
    EXPECT_TRUE(has(svgOf(r.outputs[0][2].plot), ">1e7</text>")) << svgOf(r.outputs[0][2].plot);
    EXPECT_LT(r.outputs[0][3].plot.y.min, 5) << "a level line has room around it";
    EXPECT_EQ(r.outputs[0][4].plot.curves[0].points[1], std::pair(2.0, 3.0));
    EXPECT_TRUE(has(md("plot([1, 2], [1])"), "2 values of x, but 1 of y"));
    EXPECT_TRUE(has(md("plot([])"), "nothing to draw"));
    EXPECT_FALSE(markdownOf(r.outputs[0], [](const CellPlot&) { return std::nullopt; }));
}

/// A tick says where it is: neighbours never have one label, whatever the numbers are, and nothing far out is drawn at zero
TEST(CellScript, theAxesSayWhereTheCurveIs) {
    for (const char* y: {"[1000000001, 1000000002]", "[1, 1.000001]", "[1e15, 1e15 + 1]", "[0, 1e-9]", "[0, 5e-324]", "[1, 1 + 2.3e-16]", "[123456.7, 123456.8]", "[-1e300, 1e300]",
                         "[, 1, 2]", "[1, , 3]", "[0, -0]", "[7]"}) {
        const CellRun r = run(QStringLiteral("plot(%1)").arg(y));
        ASSERT_EQ(r.error, "") << y;
        const CellPlot& p = r.outputs[0].at(0).plot;
        for (const CellPlot::Axis* axis: {&p.x, &p.y}) {
            ASSERT_GE(axis->ticks.size(), 2u) << y;
            for (size_t i = 1; i < axis->ticks.size(); ++i) {
                const auto& [v, label] = axis->ticks[i];
                EXPECT_NE(label, axis->ticks[i - 1].second) << y;
                EXPECT_NEAR(label.toDouble(), v, 1e-3 * (v - axis->ticks[i - 1].first)) << y;
            }
        }
        for (const auto& point: p.curves[0].points) {
            if (point) {
                EXPECT_TRUE(p.x.min <= point->first && point->first <= p.x.max && p.y.min <= point->second && point->second <= p.y.max) << y;
            }
        }
    }
    EXPECT_TRUE(has(md("plot([-1e308, 1e308])"), "too large"));
}

namespace {
CellPlot plotted(const QString& code, const QVariantMap& values = {}) {
    const CellRun r = run(code, values);
    EXPECT_EQ(r.error, "") << code.toStdString();
    if (r.outputs[0].empty() || r.outputs[0][0].kind != Kind::Plot) {
        ADD_FAILURE() << "no plot: " << code.toStdString();
        return {};
    }
    // (a picture to look at: XQT_PLOT_SHOTS=<folder>)
    if (const QString folder = qEnvironmentVariable("XQT_PLOT_SHOTS"); !folder.isEmpty()) {
        static int count = 0;
        QFile f(folder + QStringLiteral("/%1.svg").arg(++count, 2, 10, QLatin1Char('0')));
        if (f.open(QIODevice::WriteOnly)) {
            f.write(QByteArray::fromStdString(svgOf(r.outputs[0][0].plot)));
        }
    }
    return r.outputs[0][0].plot;
}
int count(const std::string& s, const std::string& what) {
    int n = 0;
    for (size_t at = 0; (at = s.find(what, at)) != std::string::npos; at += what.size()) {
        ++n;
    }
    return n;
}
QStringList labels(const CellPlot::Axis& a) {
    QStringList out;
    for (const auto& [v, label]: a.ticks) {
        if (!label.isEmpty()) {
            out << label;
        }
    }
    return out;
}
}  // namespace

TEST(CellPlots, aFunctionNeedsNoLimits) {
    const CellPlot sine = plotted("plot(Math.sin)");
    EXPECT_EQ(sine.x.min, -10);
    EXPECT_EQ(sine.x.max, 10);
    EXPECT_EQ(sine.y.min, -1);
    EXPECT_EQ(sine.y.max, 1);
    // A pole neither squashes the rest flat nor is a line from top to bottom
    const CellPlot tan = plotted("plot(Math.tan)");
    EXPECT_LT(tan.y.max, 50);
    EXPECT_GT(tan.y.max, 1);
    const auto& points = tan.curves[0].points;
    EXPECT_GE(std::count(points.begin(), points.end(), std::nullopt), 6);
    for (size_t i = 1; i < points.size(); ++i) {
        if (points[i] && points[i - 1]) {
            EXPECT_GE(points[i]->second, points[i - 1]->second - 1e-9) << "tan only rises, at " << points[i]->first;
        }
    }
    EXPECT_EQ(plotted("plot(x => x, 0, 5)").x.max, 5);
    EXPECT_EQ(plotted("plot([Math.sin, Math.cos], 0, 6)").curves.size(), 2u);
    EXPECT_EQ(plotted("plot([{x: [2, 4], y: [1, 2]}, {y: x => x / 2}])").x.min, 2) << "over what the others have";
    EXPECT_NEAR(plotted("plot(Math.sqrt)").curves[0].points[0]->first, 0, 1e-6) << "from where it has values";
    EXPECT_TRUE(has(md("plot(x => NaN)"), "nothing to draw"));
    EXPECT_TRUE(has(md("plot(x => x, 5)"), "from where to where"));
    EXPECT_TRUE(has(md("plot(x => x, 5, 1)"), "from where to where"));
    EXPECT_EQ(run("plot(x => Math.random())").error, "") << "noise ends too";
    EXPECT_TRUE(has(md("plot(x => nothing.there)"), "nothing"));
}

TEST(CellPlots, stylesWithMatplotlibsWords) {
    CellPlot p = plotted("plot([1, 2, 3], [1, 4, 9], {label: 'a', color: 'tomato', linestyle: '--', linewidth: 3, marker: 's', markersize: 6, alpha: 0.5,"
                         " title: 'T', xlabel: 'x in m', ylabel: 'y'})");
    const auto& c = p.curves[0];
    EXPECT_EQ(c.name, "a");
    EXPECT_EQ(c.color, "#ff6347");
    EXPECT_EQ(c.marker, u's');
    EXPECT_EQ(c.width, 4);
    EXPECT_EQ(c.size, 8);
    EXPECT_EQ(p.x.name, "x in m");
    const std::string svg = svgOf(p);
    EXPECT_TRUE(has(svg, "stroke-dasharray=\"6 4\"") && has(svg, "stroke-opacity=\"0.5\"")) << svg;

    p = plotted("plot([1, 2, 3], 'r--o')");
    EXPECT_EQ(p.curves[0].color, "#c01c28");
    EXPECT_EQ(p.curves[0].dash, "6 4");
    EXPECT_EQ(p.curves[0].marker, u'o');
    p = plotted("plot([1, 2, 3], [1, 2, 3], 'g^')");
    EXPECT_FALSE(p.curves[0].line) << "a marker alone: no line";
    p = plotted("plot([{y: [1, 2], c: 'C1', ls: ':'}, {y: [2, 1], label: 'b'}], {lw: 3})");
    EXPECT_EQ(p.curves[0].color, "#c01c28");
    EXPECT_EQ(p.curves[1].width, 4) << "said for all";
    EXPECT_EQ(p.curves[1].color, "#1a5fb4") << "the first of the colours: the other curve has its own";
    EXPECT_EQ(plotted("plot([1, 2], {color: '#ABCDEF'})").curves[0].color, "#abcdef");
    EXPECT_EQ(plotted("plot([1, 2], {color: 'tab:orange'})").curves[0].color, "#ffa500");

    // What it does not know it says, instead of leaving it out
    EXPECT_TRUE(has(md("plot([1, 2], {colour: 'red'})"), "no option \"colour\""));
    EXPECT_TRUE(has(md("plot([1, 2], {color: 'rde'})"), "no colour \"rde\""));
    EXPECT_TRUE(has(md("plot([1, 2], {linestyle: '~'})"), "no linestyle"));
    EXPECT_TRUE(has(md("plot([1, 2], {marker: 'q'})"), "no marker"));
    EXPECT_TRUE(has(md("plot([1, 2], 'r%')"), "no format"));
    EXPECT_TRUE(has(md("plot([1, 2], {alpha: 2})"), "alpha"));
    EXPECT_FALSE(has(svgOf(plotted("plot([1, 2], {color: 'red', label: '\"/><script>'})")), "<script"));
}

TEST(CellPlots, rangesAndSize) {
    CellPlot p = plotted("plot(x => x * x, 0, 10, {xlim: [1, 3], ylim: [0, 5], figsize: [4, 4], grid: false, axhline: 4, axvline: [2, 50]})");
    EXPECT_EQ(p.x.min, 1);
    EXPECT_EQ(p.x.max, 3);
    EXPECT_EQ(p.y.max, 5);
    EXPECT_EQ(p.width, 384);
    EXPECT_FALSE(has(svgOf(p), "#e3e5e8"));
    EXPECT_EQ(count(svgOf(p), "stroke=\"#202124\""), 2) << "the line at 50 is out of view";
    // What is outside is cut off at the edge
    p = plotted("plot([0, 10], [0, 10], {xlim: [4, 6], ylim: [0, 8]})");
    EXPECT_TRUE(has(svgOf(p), "<path d=\"M27.0 144.0L464.0 79.0\"")) << svgOf(p);
    const CellPlot circle = plotted("const t = Array.from({length: 101}, (_, i) => i / 50 * Math.PI)\nplot(t.map(Math.cos), t.map(Math.sin), {aspect: 'equal'})");
    EXPECT_TRUE(circle.equal);
    for (const char* wrong: {"xlim: 5", "xlim: [3, 1]", "ylim: [1, 1]", "figsize: [100, 1]", "aspect: 'wide'", "xscale: 'cubic'"}) {
        EXPECT_TRUE(has(md(QStringLiteral("plot([1, 2], {%1})").arg(wrong)), "error 1: ")) << wrong;
    }
}

TEST(CellPlots, logarithmicAxes) {
    CellPlot p = plotted("semilogy([1, 2, 3], [1, 100, 10000])");
    EXPECT_TRUE(p.y.log);
    EXPECT_FALSE(p.x.log);
    EXPECT_EQ(labels(p.y), (QStringList{"1", "10", "100", "1000", "10000"}));
    p = plotted("loglog(x => x ** 2, 0.01, 1000)");
    EXPECT_TRUE(p.x.log && p.y.log);
    EXPECT_LT(p.curves[0].points.size(), 200u) << "a straight line there needs few points";
    EXPECT_NEAR(p.curves[0].points.back()->second, 1e6, 1);
    p = plotted("semilogx(Math.log10)");
    EXPECT_EQ(p.x.min, 0.1);
    p = plotted("plot([1, 2, 3], [-1, 0, 10], {yscale: 'log'})");
    EXPECT_GT(p.y.min, 0) << "what is not above 0 is not there";
    EXPECT_TRUE(svgOf(p).find("nan") == std::string::npos && svgOf(p).find("inf") == std::string::npos);
    EXPECT_GE(labels(plotted("semilogy([200, 300, 400])").y).size(), 2) << "less than a decade";
    EXPECT_LE(labels(plotted("semilogy([1e-200, 1e200])").y).size(), 12);
    EXPECT_GE(labels(plotted("semilogy([1e-200, 1e200])").y).size(), 4);
    EXPECT_TRUE(has(md("semilogy([-1, -2])"), "above 0"));
    EXPECT_TRUE(has(md("loglog([1, 2], {xlim: [0, 5]})"), "above 0"));
}

TEST(CellPlots, otherKinds) {
    CellPlot p = plotted("bar(['Mon', 'Tue', 'Wed'], [3, 5, -2], {color: 'C2'})");
    EXPECT_EQ(p.curves[0].kind, CellPlot::Curve::Kind::Bars);
    EXPECT_EQ(labels(p.x), (QStringList{"Mon", "Tue", "Wed"}));
    EXPECT_LE(p.y.min, -2);
    EXPECT_EQ(plotted("bar([1, 2], [3, 5])").y.min, 0);

    p = plotted("hist([1, 2, 2, 3, 3, 3, 4, 4, 5], {bins: 4})");
    ASSERT_EQ(p.curves[0].points.size(), 4u);
    EXPECT_EQ(p.curves[0].points[2]->second, 3);
    EXPECT_EQ(p.curves[0].points[3]->second, 3) << "the last one has its end";
    EXPECT_EQ(plotted("hist([1, 2, 3, 4], {bins: [0, 2, 10]})").curves[0].points[1], std::pair(6.0, 3.0));
    p = plotted("hist(Array.from({length: 1000}, (_, i) => Math.sin(i) * 3), {density: true})");
    double area = 0;
    for (size_t i = 0; i < p.curves[0].points.size(); ++i) {
        area += p.curves[0].points[i]->second * (p.curves[0].extents[i][1] - p.curves[0].extents[i][0]);
    }
    EXPECT_NEAR(area, 1, 1e-9);
    EXPECT_EQ(plotted("hist([5, 5, 5])").curves[0].points.size(), 1u);
    p = plotted("scatter([1, 2], [1, 2])");
    EXPECT_LT(p.x.min, 1) << "a dot is not cut off by the frame";
    EXPECT_TRUE(has(md("hist([])"), "nothing to draw"));
    EXPECT_TRUE(has(md("hist([1, 2], {bins: 0})"), "bins"));

    p = plotted("errorbar([1, 2, 3], [10, 12, 15], {yerr: 1, xerr: [0.1, 0.2, 0.3]})");
    EXPECT_EQ(p.curves[0].kind, CellPlot::Curve::Kind::Errors);
    EXPECT_EQ(p.curves[0].extents[1], (std::array<double, 4>{1.8, 2.2, 11, 13}));
    EXPECT_FALSE(p.curves[0].line);
    EXPECT_EQ(plotted("errorbar([1, 2], [3, 4], {yerr: [[1, 1], [2, 2]]})").curves[0].extents[0][3], 5) << "below and above";
    EXPECT_TRUE(has(md("errorbar([1, 2], [3, 4], {yerr: [1]})"), "yerr"));

    p = plotted("fill_between([0, 1, 2], [1, 3, 2], [0, 1, 0], {label: 'range'})");
    EXPECT_EQ(p.curves[0].kind, CellPlot::Curve::Kind::Band);
    EXPECT_EQ(p.curves[0].alpha, 0.3);
    EXPECT_FALSE(plotted("scatter([1, 2], [3, 4])").curves[0].line);
    EXPECT_EQ(plotted("scatter([[1, 5], [2, 6]])").curves[0].points[1], std::pair(2.0, 6.0));

    // Several kinds in one picture
    p = plotted("plot([{kind: 'fill_between', x: [0, 1, 2], y: [2, 3, 4], y2: [0, 1, 2], label: 'between'}, {x: [0, 1, 2], y: [1, 2, 3], label: 'mean'},"
                " {kind: 'errorbar', x: [0, 1, 2], y: [1.2, 1.9, 3.1], yerr: 0.3, label: 'measured'}, {kind: 'bar', x: [0, 1, 2], y: [0.5, 0.4, 0.7], width: 0.2, label: 'bars', color: 'y'}])");
    EXPECT_EQ(p.curves.size(), 4u);
    EXPECT_TRUE(has(md("plot([{kind: 'pie', y: [1]}])"), "no kind"));
}

TEST(CellPlots, theNamesBelongToTheUser) {
    EXPECT_EQ(md("const bar = 5, hist = 2\nprint(bar + hist)"), "```\n7\n```");
    EXPECT_EQ(md("print(scatter)", {{"scatter", 0.3}}), "```\n0.3\n```") << "a value of a calc cell is meant";
    const CellRun r = runCells({{"print(typeof bar)", {{"bar", 5.0}}}, {"print(typeof bar)", {}}});
    EXPECT_EQ(r.outputs[1][0].text, "function");
    EXPECT_EQ(md("print(typeof d3, typeof exports)\nsemilogy([1, 10])\nprint(typeof d3)"), "```\nundefined undefined\n```\n\n![](p.svg)\n\n```\nundefined\n```");
}

TEST(CellScript, onAThreadOfItsOwn) {
    CellRunner runner;
    QSignalSpy spy(&runner, &CellRunner::done);
    runner.run({{"print(1)", {}}});
    EXPECT_TRUE(runner.busy());
    ASSERT_TRUE(spy.wait(5000));
    EXPECT_FALSE(runner.busy());
    { CellRunner gone; gone.run({{"print(1)", {}}}); }  // (nobody waits for it)
}
