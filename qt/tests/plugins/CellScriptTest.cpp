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
    EXPECT_EQ(p.curves[0].points.size(), 401u);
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

TEST(CellScript, onAThreadOfItsOwn) {
    CellRunner runner;
    QSignalSpy spy(&runner, &CellRunner::done);
    runner.run({{"print(1)", {}}});
    EXPECT_TRUE(runner.busy());
    ASSERT_TRUE(spy.wait(5000));
    EXPECT_FALSE(runner.busy());
    { CellRunner gone; gone.run({{"print(1)", {}}}); }  // (nobody waits for it)
}
