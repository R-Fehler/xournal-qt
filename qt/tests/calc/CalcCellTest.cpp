/*
 * xournal-qt: `calc` cells (qt/docs/features/calc-cells.md): their language (CalcCell.h) and a document's cells from top to bottom
 * (CalcSheet.h), with the real engine.
 *
 * @license GNU GPLv2 or later
 */
#include <atomic>
#include <map>

#include <QElapsedTimer>
#include <QSignalSpy>
#include <QTest>
#include <gtest/gtest.h>

#include "CalcCell.h"
#include "CalcSession.h"
#include "CalcSheet.h"
#include "Calculator.h"

using namespace xqt::calc;

namespace {

class CalcSheetTest: public ::testing::Test {
protected:
    void set(const std::vector<std::string>& codes) {
        QSignalSpy ready(&sheet, &Sheet::calculated);
        sheet.setCells(codes);
        EXPECT_TRUE(sheet.busy() ? ready.wait(20000) : ready.count() > 0);
        EXPECT_FALSE(sheet.busy());
    }
    /// The rows of one cell with this code, without the block around them
    std::string rows(const std::string& code) {
        set({"digits(10)\n" + code});
        return rowsOf(0);
    }
    std::string rowsOf(size_t cell) const {
        std::string s = sheet.cells().at(cell).output;
        const std::string begin = "$$\n\\begin{aligned}\n", end = "\n\\end{aligned}\n$$";
        if (s.starts_with(begin) && s.ends_with(end)) {
            return s.substr(begin.size(), s.size() - begin.size() - end.size());
        }
        return s;
    }
    /// The last row of a code
    std::string last(const std::string& code) {
        const std::string all = rows(code);
        const size_t at = all.rfind(" \\\\\n");
        return at == std::string::npos ? all : all.substr(at + 4);
    }
    /// The last rows of codes, compared with what they should be
    void check(const std::vector<std::pair<std::string, std::string>>& all) {
        for (const auto& [code, row]: all) {
            EXPECT_EQ(last(code), row) << code;
        }
    }
    std::string trouble(const std::string& code) {
        set({code});
        const auto& all = sheet.cells().at(0).troubles;
        return all.empty() ? "" : std::to_string(all[0].line) + " " + all[0].code;
    }
    Sheet sheet;
};

std::vector<std::string> names(const std::map<std::string, Memory>& of) {
    std::vector<std::string> out;
    for (const auto& [name, m]: of) {
        if (name != "Ans" && name != "PreAns") {
            out.push_back(name);
        }
    }
    return out;
}

}  // namespace

// --- its lines -------------------------------------------------------------------------------------------------------------

TEST(CalcCell, readsLines) {
    const auto all = readCell("F = 12 kN\n\n# only words\nA := 20 mm^2  # the area\nF / A to MPa\nf(x; y) = x*y\n");
    ASSERT_EQ(all.size(), 4U);
    EXPECT_EQ(all[0].name, "F");
    EXPECT_EQ(all[0].expression, "12 kN");
    EXPECT_EQ(all[1].line, 3);
    EXPECT_EQ(all[1].name, "A");
    EXPECT_EQ(all[1].expression, "20 mm^2");
    EXPECT_EQ(all[2].name, "");
    EXPECT_EQ(all[2].expression, "F / A to MPa");
    EXPECT_EQ(all[3].name, "f(x; y)");
    EXPECT_TRUE(readCell("").empty());
    EXPECT_TRUE(readCell("\n  \n# a\n").empty());
}

TEST(CalcCell, readsMatricesOverLines) {
    const auto all = readCell("M = [1 2;\n     3 4]\nb = 3\n");
    ASSERT_EQ(all.size(), 2U);
    EXPECT_EQ(all[0].expression, "[1 2; 3 4]");
    EXPECT_EQ(all[0].lines, 2);
    EXPECT_EQ(all[1].line, 2);
    // A bracket that is never closed takes no other lines
    const auto open = readCell("a = (1 + 2\nb = 3\n");
    ASSERT_EQ(open.size(), 2U);
    EXPECT_EQ(open[1].name, "b");
}

TEST(CalcCell, equalsSignsInOtherPlaces) {
    for (const char* code: {"x^2 = 4", "a = b = 3", "2 = a", "a == 2", "= 3", "f(x = 3", "Länge = 3 m"}) {
        ASSERT_EQ(readCell(code).size(), 1U) << code;
        EXPECT_EQ(readCell(code)[0].error, code == std::string("f(x = 3") ? "" : "assign") << code;
    }
    EXPECT_EQ(readCell("a =")[0].error, "empty");
    EXPECT_EQ(readCell("s = solve(x^2 = 4; x)")[0].error, "");
    EXPECT_EQ(readCell("a <= 3")[0].name, "");
}

TEST(CalcCell, wordsWithoutAValue) {
    const std::map<std::string, bool> units{{"kN", true}, {"N", true}, {"mm", true}, {"m", true}, {"A", true}, {"F", true}, {"s", true}, {"kg", true},
                                            {"K", true}, {"J", true}, {"MPa", true}, {"µm", true}, {"°C", true}, {"Ω", true}, {"kΩ", true}, {"min", true}};
    const std::map<std::string, bool> values{{"m", true}, {"sigma", true}, {"load", true}, {"x", true}};
    const CellNames none{.value = [](const auto&) { return false; },
                         .function = [](const auto&) { return false; },
                         .unit = [&](const auto& w) { return units.contains(w); },
                         .engineFunction = [](const auto& w) { return w == "sin" || w == "load" || w == "min" || w == "integrate" || w == "rand" || w == "solve"; },
                         .constant = [](const auto& w) { return w == "speed_of_light" || w == "c"; }};
    CellNames some = none;
    some.value = [&](const auto& w) { return values.contains(w); };
    const auto alone = [&](const std::string& s) { return checkCell(s, none); };
    // Units behind a number, a bracket, each other
    for (const char* good: {"12 kN", "12kN", "5 kN / m", "5 kg m / s^2", "5 kg*m/s^2", "[3; 4] mm * 2", "(5 ± 0.2) mm", "5 +/- 0.2 mm", "300 J / (kg K)", "300 J/(kg*K)", "1/s", "12e-6/K",
                            "4.7 kΩ", "[1 2; 3 4]", "3 m^-2 * 5", "3 m^(-2)", "20 °C", "5 µm", "3 Ω", "12 N to kN", "2 pi 5 mm", "sin(30) * 2", "integrate(x^2; 0; 3)", "speed_of_light * 2", "2 e", "ans + 1",
                            "3 min", "0xFF", "1.5e3 N", "12 N/A"}) {
        EXPECT_EQ(alone(good), "") << good;
    }
    // …and everything else is a value that is missing: it is never a farad
    EXPECT_EQ(alone("F / A"), "missing:F");
    EXPECT_EQ(alone("12 kN / A"), "missing:A");
    EXPECT_EQ(alone("12 kN * F"), "missing:F");
    EXPECT_EQ(alone("12 / A"), "missing:A");
    EXPECT_EQ(alone("12/A"), "missing:A");
    EXPECT_EQ(alone("2 * m"), "missing:m");
    EXPECT_EQ(alone("m"), "missing:m");
    EXPECT_EQ(alone("c * 2"), "missing:c");
    EXPECT_EQ(alone("5 kN + q"), "missing:q");
    EXPECT_EQ(alone("x + 2"), "missing:x");
    EXPECT_EQ(alone("σ_max * 2"), "missing:sigma_max");
    EXPECT_EQ(alone("sin(alpha)"), "missing:alpha");
    EXPECT_EQ(alone("foo(3)"), "function:foo");
    EXPECT_EQ(alone("rand()"), "chance:rand");
    // Commas are never guessed at
    EXPECT_EQ(alone("3,5"), "comma");
    EXPECT_EQ(alone("min(3, 5)"), "comma");
    EXPECT_EQ(alone("1.2.3"), "number:1.2.3");
    EXPECT_EQ(alone("12e-6 1/K"), "digits:1");
    EXPECT_EQ(alone("1 000 kN"), "digits:000");
    EXPECT_EQ(alone("(1 + 2"), "bracket");
    EXPECT_EQ(alone("1 + 2) * 3"), "bracket");
    EXPECT_EQ(alone("5 *"), "unfinished");
    EXPECT_EQ(alone("[1 2; 3 4]'"), "sign:'");  // (that would be feet)
    // Names of the document
    const auto check = [&](const std::string& s) { return checkCell(s, some); };
    EXPECT_EQ(check("sigma * 2"), "");
    EXPECT_EQ(check("2 sigma"), "");
    EXPECT_EQ(check("load / 2"), "");
    EXPECT_EQ(check("load(3)"), "product:load");
    EXPECT_EQ(check("2 * m"), "");
    EXPECT_EQ(check("12 kN / m"), "");      // (apart: the value, as a name wins)
    // Behind a number or a unit it is the unit, though there is a value
    const auto unitsIn = [&](const std::string& s, const std::vector<std::string>& parameters = {}) {
        std::vector<CellUnit> all;
        EXPECT_EQ(checkCell(s, some, parameters, &all), "") << s;
        std::string out;
        for (const CellUnit& u: all) {
            EXPECT_EQ(s.substr(u.begin, u.end - u.begin), u.name);
            out += (out.empty() ? "" : " ") + u.name + (u.hides ? "!" : "");
        }
        return out;
    };
    EXPECT_EQ(unitsIn("12 kN/m"), "kN m!");
    EXPECT_EQ(unitsIn("3 m"), "m!");
    EXPECT_EQ(unitsIn("9.81 m/s^2"), "m! s");
    EXPECT_EQ(unitsIn("5 kN to m"), "kN m!");
    EXPECT_EQ(unitsIn("300 J/(kg m)"), "J kg m!");
    EXPECT_EQ(unitsIn("12 kN / m"), "kN");
    EXPECT_EQ(unitsIn("3 * m"), "");
    EXPECT_EQ(unitsIn("m * 2"), "");
    EXPECT_EQ(unitsIn("2 sigma"), "");
    EXPECT_EQ(unitsIn("3 A * A", {"A"}), "A!");
    EXPECT_EQ(check("integrate(x^2; 0; 3)"), "unknown:x");
    EXPECT_EQ(checkCell("a * x + b", none, {"a", "x", "b"}), "");
    EXPECT_EQ(checkCell("a * x + b", none, {"x"}), "missing:a");
}

TEST(CalcCell, outputIsDividedForPages) {
    EXPECT_EQ(cellOutput({}), "");
    EXPECT_EQ(cellOutput({"a", "b"}), "$$\n\\begin{aligned}\na \\\\\nb\n\\end{aligned}\n$$");
    const std::string many = cellOutput(std::vector<std::string>(31, "a"));
    EXPECT_EQ(QString::fromStdString(many).count("\\begin{aligned}"), 3);
    EXPECT_EQ(QString::fromStdString(many).count("$$\n\n$$"), 2);
}

// --- calculated ---------------------------------------------------------------------------------------------------------------

TEST_F(CalcSheetTest, valuesWithUnits) {
    EXPECT_EQ(rows("F = 12 kN\nA = 20 mm^2\nsigma = F / A"),
              "F &= 12\\,\\mathrm{kN} \\\\\nA &= 20\\,{\\mathrm{mm}}^{2} \\\\\n\\sigma  &= \\frac{F}{A} = 600\\,\\mathrm{MPa}");
    EXPECT_TRUE(sheet.cells()[0].troubles.empty());
    EXPECT_EQ(names(sheet.cells()[0].values), (std::vector<std::string>{"A", "F", "sigma"}));
}

TEST_F(CalcSheetTest, numbersAndLinesWithoutAName) {
    EXPECT_EQ(rows("1/3"), "\\frac{1}{3} &\\approx 0.3333333333");
    EXPECT_EQ(rows("2 + 3"), "2+3 &= 5");
    EXPECT_EQ(rows("1 + sqrt(2)/2 - 3 + 7*4").substr(0, 28), "1+\\frac{\\sqrt{2}}{2}-3+7\\tim");  // (in the order typed)
    EXPECT_EQ(rows("solve(x^2 = 4; x)").find("textcolor"), std::string::npos);
    EXPECT_EQ(rows("# nothing"), "");
    EXPECT_EQ(rows("g(x) = x^2 + 1\ng(3)"), "g\\left(x\\right) &= {x}^{2}+1 \\\\\ng\\left(3\\right) &= 10");
}

TEST_F(CalcSheetTest, asTyped) {
    EXPECT_EQ(rows("a = 12e-6/K"), "a &= \\frac{0.000012}{\\mathrm{K}}");
    EXPECT_EQ(rows("v = 100 km/h"), "v &= \\frac{100\\,\\mathrm{km}}{\\mathrm{h}}");
    EXPECT_EQ(rows("p = 3 bar\n200 * 5 %"), "p &= 3\\,\\mathrm{bar} \\\\\n200\\times 5\\mathrm{\\%} &= 10");
    // Signs in TeX that every program draws
    EXPECT_EQ(rows("T = 20 °C\nR = 4.7 kΩ\nd = 3 µm"),
              "T &= 20\\,{}^{\\circ}\\mathrm{C} \\\\\nR &= 4.7\\,\\mathrm{k}\\Omega \\\\\nd &= 3\\,\\mu\\mathrm{m}");
}

TEST_F(CalcSheetTest, vectorsAndUncertainties) {
    const std::string vector = rows("v = [3; 4] mm * 2");
    EXPECT_NE(vector.find("\\begin{pmatrix}6"), std::string::npos) << vector;
    EXPECT_NE(rows("M = [1 2; 3 4]\nM * [1; 1]").find("\\begin{pmatrix}3\\\\7\\end{pmatrix}"), std::string::npos) << rowsOf(0);
    EXPECT_NE(rows("l = 5 ± 0.2 mm\nl * 3").find("15.00\\pm 0.60"), std::string::npos) << rowsOf(0);
}

TEST_F(CalcSheetTest, infIsInfinity) {
    const std::string gauss = rows("integrate(exp(-x^2); -inf; inf)");
    EXPECT_NE(gauss.find("\\int_{-\\infty"), std::string::npos) << gauss;
    EXPECT_NE(gauss.find("&= \\sqrt{\\pi }"), std::string::npos) << gauss;
    EXPECT_EQ(gauss.find("erf"), std::string::npos) << gauss;
    // …also when the document has an f, or an n
    set({"digits(10)\nf(x) = x^2\nn = 3", "integrate(exp(-x^2); -inf; inf)"});
    EXPECT_EQ(rowsOf(1), gauss);
    EXPECT_NE(rows("integrate(x^3 / (exp(x) - 1); 0; inf)").find("6.49393940"), std::string::npos) << rowsOf(0);
}

TEST_F(CalcSheetTest, theInverseOfAMatrixStaysOnItsSide) {
    const std::string start = "A = [2 1; 0 1]\nB = [1 0; 3 1]\n";
    const auto last = [&](const std::string& line) {
        const std::string all = rows(start + line);
        return all.substr(all.rfind("\n") + 1);
    };
    EXPECT_TRUE(last("A^-1 * B").starts_with("{A}^{-1}B &= ")) << last("A^-1 * B");
    EXPECT_TRUE(last("B * A^-1").starts_with("B{A}^{-1} &= ")) << last("B * A^-1");
    EXPECT_TRUE(last("B / A").starts_with("B{A}^{-1} &= ")) << last("B / A");
    EXPECT_EQ(last("A^-1 * B").substr(last("A^-1 * B").find("&=")), "&= \\begin{pmatrix}-1&-\\frac{1}{2}\\\\3&1\\end{pmatrix}");
    EXPECT_EQ(last("6 / 4 m"), rows("6 / 4 m")) << "others as before";
}

TEST_F(CalcSheetTest, namesMayBeWords) {
    EXPECT_EQ(rows("load = 3 kN\narea_net = 2 m^2\np = load / area_net"),
              "\\mathrm{load} &= 3\\,\\mathrm{kN} \\\\\n{\\mathrm{area}}_{\\mathrm{net}} &= 2\\,{\\mathrm{m}}^{2} \\\\\np &= "
              "\\frac{\\mathrm{load}}{{\\mathrm{area}}_{\\mathrm{net}}} = 1.5\\,\\mathrm{kPa}");
    // Names that mean something to the engine: the document's win
    EXPECT_EQ(rows("e = 5 mm\n2 * e"), "e &= 5\\,\\mathrm{mm} \\\\\n2\\,e &= 10\\,\\mathrm{mm}");
    EXPECT_EQ(rows("sigma_max = 3 MPa\nx = 2\nx * sigma_max").find("textcolor"), std::string::npos) << rowsOf(0);
    EXPECT_EQ(rows("min = 4\nmin + 1").find("textcolor"), std::string::npos) << rowsOf(0);
    EXPECT_EQ(rows("E = 210 GPa\nm = 3 kg\ng = 9.81 N/kg\nm * g").find("textcolor"), std::string::npos) << rowsOf(0);
}

TEST_F(CalcSheetTest, behindANumberItIsTheUnit) {
    EXPECT_EQ(rows("m = 3 kg\ng = 9.81 m/s^2\nm * g\n3 * m\n3 m"),
              "m &= 3\\,\\mathrm{kg} \\\\\ng &= \\frac{9.81\\,\\mathrm{m}}{{\\mathrm{s}}^{2}} = 9.81\\,\\frac{\\mathrm{m}}{{\\mathrm{s}}^{2}} \\\\\nmg &= 29.43\\,\\mathrm{N} \\\\\n3m &= 9\\,\\mathrm{kg} \\\\\n&3\\,\\mathrm{m}");
    const auto& cell = sheet.cells()[0];
    EXPECT_TRUE(cell.troubles.empty());
    ASSERT_EQ(cell.notes.size(), 2U) << "said, as 3 m g could be meant as a product";
    EXPECT_EQ(cell.notes[0].line, 2);  // (rows() puts a line before them)
    EXPECT_EQ(cell.notes[0].code, "unit:m");
    EXPECT_TRUE(cell.notes[0].words.contains("3 * m"));
    EXPECT_EQ(cell.notes[1].line, 5);
    // Metre-grams, and it says so
    rows("m = 3 kg\ng = 9.81 N/kg\n3 m g");
    ASSERT_EQ(sheet.cells()[0].notes.size(), 1U);
    EXPECT_TRUE(sheet.cells()[0].notes[0].words.contains("m, g")) << sheet.cells()[0].notes[0].words.toStdString();
    // No values of that name: nothing to say
    rows("a = 3 m\nb = 5 kN/m");
    EXPECT_TRUE(sheet.cells()[0].notes.empty());
    EXPECT_NE(rows("m = 3 kg\n5000 mm to m").find("5\\,\\mathrm{m}"), std::string::npos) << rowsOf(0);
}

TEST_F(CalcSheetTest, aFunctionKeepsItsUnits) {
    // The parameter has the unit's name
    EXPECT_EQ(rows("f(m) = 3 m * m\nf(2)"), "f\\left(m\\right) &= 3\\,\\mathrm{m}m \\\\\nf\\left(2\\right) &= 6\\,\\mathrm{m}");
    EXPECT_EQ(sheet.cells()[0].notes.size(), 1U);
    // A value of that name that comes later changes nothing in it
    EXPECT_NE(rows("f(x) = 3 m * x\nm = 5 kg\nf(2)").find("f\\left(2\\right) &= 6\\,\\mathrm{m}"), std::string::npos) << rowsOf(0);
}

TEST_F(CalcSheetTest, whatIsMissingIsSaidAtItsLine) {
    EXPECT_EQ(trouble("F = 12 kN\nsigma = F / A"), "1 missing:A");
    EXPECT_EQ(rowsOf(0), "F &= 12\\,\\mathrm{kN} \\\\\n\\sigma  &= \\textcolor{red}{A=\\,?}");
    EXPECT_TRUE(sheet.cells()[0].troubles[0].words.contains("A"));
    EXPECT_EQ(trouble("12 kN / A"), "0 missing:A");
    EXPECT_EQ(rowsOf(0), "&\\textcolor{red}{A=\\,?}");
    EXPECT_EQ(trouble("a = 3,5"), "0 comma");
    EXPECT_EQ(trouble("to = 3"), "0 taken:to");
    EXPECT_EQ(trouble("pi = 3"), "0 taken:pi");
    EXPECT_EQ(trouble("a = 1/0").substr(0, 2), "0 ");
    EXPECT_EQ(trouble("a = load(\"/etc/passwd\")").substr(0, 2), "0 ");
    EXPECT_EQ(trouble("a = (1 + 2"), "0 bracket");
    EXPECT_EQ(trouble("a = 1 + 2)"), "0 bracket");
    EXPECT_EQ(trouble("a = 3 +"), "0 unfinished");
}

TEST_F(CalcSheetTest, aValueThatFailedIsNotTheOldOne) {
    set({"A = 2\n", "A = 3 +* q\nB = A"});
    ASSERT_EQ(sheet.cells()[1].troubles.size(), 2U);
    EXPECT_EQ(sheet.cells()[1].troubles[1].code, "missing:A");
    set({"A = 2\n", "A =\nB = A"});
    ASSERT_EQ(sheet.cells()[1].troubles.size(), 2U);
}

TEST_F(CalcSheetTest, goesOnFromCellToCell) {
    set({"F = 12 kN", "A = 20 mm^2", "F / A"});
    EXPECT_EQ(rowsOf(2), "\\frac{F}{A} &= 600\\,\\mathrm{MPa}");
    // The first is not calculated again, the others are
    set({"F = 12 kN", "A = 40 mm^2", "F / A"});
    EXPECT_EQ(rowsOf(2), "\\frac{F}{A} &= 300\\,\\mathrm{MPa}");
    set({"F = 24 kN", "A = 40 mm^2", "F / A"});
    EXPECT_EQ(rowsOf(2), "\\frac{F}{A} &= 600\\,\\mathrm{MPa}");
    // A cell gone: what it defined is gone below it
    set({"F = 24 kN", "F / A"});
    EXPECT_EQ(sheet.cells()[1].troubles.at(0).code, "missing:A");
    // …and above it nothing is known of what comes later
    set({"F / A", "F = 24 kN", "A = 40 mm^2"});
    EXPECT_EQ(sheet.cells()[0].troubles.at(0).code, "missing:F");
    set({});
    EXPECT_TRUE(sheet.cells().empty());
}

TEST_F(CalcSheetTest, aNewRoundWhileOneIsCalculated) {
    sheet.setCells({"a = 1", "b = a + 1", "c = b + 1"});
    sheet.setCells({"a = 1", "b = a + 2"});
    set({"a = 5", "b = a + 1", "c = b + 1"});
    EXPECT_EQ(rowsOf(2), "c &= b+1 = 7");
    EXPECT_EQ(sheet.cells().size(), 3U);
}

TEST_F(CalcSheetTest, waitedFor) {
    // Before a file is saved: in the middle of it, without the event loop
    set({"y = 1"});
    sheet.setCells({"y = 1", "y = y + 1\ny = y + 1", "y"});
    EXPECT_TRUE(sheet.busy());
    EXPECT_TRUE(sheet.finish(5000));
    EXPECT_FALSE(sheet.busy());
    EXPECT_EQ(rowsOf(2), "y &= 3");
    // No time: it goes on by itself
    QSignalSpy ready(&sheet, &Sheet::calculated);
    sheet.setCells({"y = 2", "y = y + 1", "y"});
    EXPECT_FALSE(sheet.finish(-1));
    EXPECT_TRUE(ready.wait(5000));
    EXPECT_EQ(rowsOf(2), "y &= 3");
}

/// Saving does not wait for a line that takes long: only as long as it said.
TEST_F(CalcSheetTest, aSlowLineIsNotWaitedFor) {
    set({"y = 1"});
    Request slow;  // (the engine is busy for a while)
    slow.pro = true;
    slow.keep = true;
    slow.expression = "sum(sin(x)/sqrt(x); 1; 3000000; x)";
    std::atomic<bool> through = false;
    Engine::instance().calculate(slow, [&](const Result&) { through = true; });
    sheet.setCells({"y = 1", "y + 1"});
    QElapsedTimer clock;
    clock.start();
    const bool finished = sheet.finish(100);
    EXPECT_LT(clock.elapsed(), 400);
    QSignalSpy ready(&sheet, &Sheet::calculated);
    EXPECT_FALSE(finished) << "the engine was not slow enough for this test";
    EXPECT_TRUE(finished || ready.wait(15000));
    EXPECT_TRUE(through);
    EXPECT_EQ(rowsOf(1), "y+1 &= 2");
}

TEST_F(CalcSheetTest, nothingOfTheCalculatorAndNothingToIt) {
    Session own;
    Request r;
    r.pro = true;
    r.session = own.id();
    r.expression = "A := 5 m^2";
    ASSERT_TRUE(Engine::instance().calculateNow(r).ok);
    EXPECT_EQ(trouble("A * 2"), "0 missing:A");
    // Given to another session, changed there: the document's stay
    set({"F = 12 kN", "A = 2 m^2"});
    QSignalSpy told(&own, &Session::valuesChanged);
    sheet.give(1, &own);
    ASSERT_TRUE(told.wait(5000));
    EXPECT_EQ(names(own.values()), (std::vector<std::string>{"F"}));
    sheet.give(2, &own);
    ASSERT_TRUE(told.wait(5000));
    EXPECT_EQ(names(own.values()), (std::vector<std::string>{"A", "F"}));
    r.expression = "F := 1 kN";
    ASSERT_TRUE(Engine::instance().calculateNow(r).ok);
    set({"F = 12 kN", "A = 2 m^2", "F * 2"});
    EXPECT_EQ(rowsOf(2), "F\\times 2 &= 24\\,\\mathrm{kN}");
}

TEST_F(CalcSheetTest, plainNumbers) {
    set({"F = 12 kN\nv = [3; 4] mm\nM = [1 2; 3 4]\nn = 5\nT = 20 °C"});
    const auto all = sheet.numbers(1);
    ASSERT_TRUE(all.contains("F"));
    EXPECT_DOUBLE_EQ(all.at("F")[0][0], 12000);
    EXPECT_EQ(all.at("n"), (std::vector<std::vector<double>>{{5}}));
    EXPECT_EQ(all.at("M"), (std::vector<std::vector<double>>{{1, 2}, {3, 4}}));
    ASSERT_TRUE(all.contains("v"));
    EXPECT_DOUBLE_EQ(all.at("v")[1][0], 0.004);
    EXPECT_TRUE(sheet.numbers(0).empty());
}

/// Two computers: the same cells in fresh sheets, calculated at once and step by step, are the same to the letter
TEST_F(CalcSheetTest, theSameEverywhere) {
    const std::vector<std::string> cells{"b = 1/3\na = sqrt(2) m", "c = a * b\nd = b c^2 a / (7 c b a) - a * b", "sin(d / (1 m))\nd to mm"};
    set(cells);
    const std::vector<std::string> once{sheet.cells()[0].output, sheet.cells()[1].output, sheet.cells()[2].output};
    set({cells[0], cells[1]});
    set({"a = 5 m", "b = 2", cells[1], cells[2]});
    set(cells);
    for (size_t i = 0; i < 3; ++i) {
        EXPECT_EQ(sheet.cells()[i].output, once[i]);
    }
    Sheet other;
    QSignalSpy ready(&other, &Sheet::calculated);
    other.setCells(cells);
    ASSERT_TRUE(ready.wait(10000));
    for (size_t i = 0; i < 3; ++i) {
        EXPECT_EQ(other.cells()[i].output, once[i]);
    }
}

// --- wrong results that looked right: what a differential test against sympy found --------------------------------------------------

/// Signs the engine makes something else of, without a word
TEST_F(CalcSheetTest, nothingIsReadAsSomethingElse) {
    const std::vector<std::pair<const char*, const char*>> all{
            {"1:3", "sign::"},         // (1 hour 3 minutes: 1.05)
            {"5 ~ 3", "sign:~"},       // (53)
            {"~5", "sign:~"},          // (-6)
            {"5 ^^ 2", "sign:^"},      // (exclusive or: 7)
            {"5 */ 3", "sign:/"},      // (15)
            {"5 *", "unfinished"},
            {"(3 +) 2", "unfinished"},
            {"1e5.2", "number:1e5.2"},  // (10 to the 5.2)
            {"0x1G", "number:0x1G"},   // (1 times the constant G)
            {"0x", "number:0x"},
            {"0b12", "number:0b12"},
            {"()", "unfinished"},      // (0)
            {"5()", "unfinished"},
            {";5", "unfinished"},
            {"to 5", "unfinished"},    // (tonne byte times 5)
            {"5$", "sign:$"},
            {"{1 + 2} * 3", "sign:{"},
            {"5 \xE2\x80\x94 3", "sign:\xE2\x80\x94"},  // (a long dash was a unit)
            {"2\xC2\xBD", "sign:\xC2\xBD"},
    };
    for (const auto& [code, why]: all) {
        EXPECT_EQ(trouble(code), std::string("0 ") + why) << code;
    }
    check({{"2 ** 3", "{2}^{3} &= 8"},
           {"7 // 2", "\\mathrm{trunc}\\left(\\frac{7}{2}\\right) &= 3"},
           {"5 +/- 0.2", "5\\pm 0.2 &= 5.00\\pm 0.20"},
           {"2π", "2\\pi  &\\approx 6.283185307"},  // (was called unfinished)
           {"1/∞", "\\frac{1}{\\infty } &= 0"},
           {"5 Å", "&5\\,\\mathring{A}"},
           {"[1 2] .* [3 4]", "\\mathrm{multiply}\\left(\\begin{pmatrix}1&2\\\\3&4\\end{pmatrix}\\right) &= \\begin{pmatrix}3&8\\end{pmatrix}"}});
}

/// Behind ^ there is never a unit, though a number stands before it
TEST_F(CalcSheetTest, anExponentIsAValue) {
    check({{"m = 3\n2^m", "{2}^{m} &= 8"}, {"a = 2\n5^-a", "\\frac{1}{{5}^{a}} &= \\frac{1}{25} = 0.04"}, {"h = 2\nx = 3\nx^h", "{x}^{h} &= 9"}});
    EXPECT_EQ(trouble("2^m"), "0 missing:m");
    EXPECT_EQ(last("3 m^2 * 5"), "3\\,{\\mathrm{m}}^{2}\\times 5 &= 15\\,{\\mathrm{m}}^{2}");
}

/// The formula drawn is the one calculated: 2·3² is not (2·3)²
TEST_F(CalcSheetTest, theFormulaKeepsItsBrackets) {
    check({{"(2*3)^2", "{\\left(2\\times 3\\right)}^{2} &= 36"},
           {"(3 m)^2", "{\\left(3\\,\\mathrm{m}\\right)}^{2} &= 9\\,{\\mathrm{m}}^{2}"},
           {"(2/3)^2", "{\\left(\\frac{2}{3}\\right)}^{2} &= \\frac{4}{9} \\approx 0.4444444444"},
           {"(2^3)^2", "{\\left({2}^{3}\\right)}^{2} &= 64"},
           {"2^3^2", "{2}^{{3}^{2}} &= 512"},
           {"(2i)^2", "{\\left(2i\\right)}^{2} &= -4"},
           {"(10%)^2", "{\\left(10\\mathrm{\\%}\\right)}^{2} &= \\frac{1}{100} = 0.01"},
           {"5 (3)^2", "5\\times {3}^{2} &= 45"},      // (53²)
           {"2 * (3/4)", "2\\times \\frac{3}{4} &= \\frac{3}{2} = 1.5"},  // (2 ¾)
           {"(5 > 3) * 2", "\\left(5>3\\right)\\times 2 &= 2"},
           {"(5 ± 1) - 3", "\\left(5\\pm 1\\right)-3 &= 2.0\\pm 1.0"},
           {"a = 5\na & 4", "a\\;\\mathrm{\\&}\\;4 &= 4"},
           {"A = [1 2; 3 4]\nB = [0 1; 1 0]\n(A*B)^-1", "{\\left(AB\\right)}^{-1} &= \\begin{pmatrix}\\frac{3}{2}&-\\frac{1}{2}\\\\-2&1\\end{pmatrix}"},
           {"A = [1 2; 3 4]\nB = [0 1; 1 0]\nA/(B*A)", "A{\\left(BA\\right)}^{-1} &= \\begin{pmatrix}0&1\\\\1&0\\end{pmatrix}"}});
}

/// …with its numbers as they were typed, and = only for what is equal
TEST_F(CalcSheetTest, roundedIsNotEqual) {
    check({{"a = 123456789012", "a &= 123456789012"},
           {"10^11 + 1", "{10}^{11}+1 &\\approx 10^{11}"},
           {"1.00000000001", "1.00000000001 &\\approx 1"},
           {"l = 12345678901 m", "l &= 12345678901\\,\\mathrm{m}"},
           {"2 * 12345678901 m", "2\\times 12345678901\\,\\mathrm{m} &\\approx 24691357.8\\,\\mathrm{km}"},
           {"1 bar to psi", "1\\,\\mathrm{bar} &\\approx 14.50377377\\,\\mathrm{psi}"},
           {"1 lb to kg", "1\\,\\mathrm{lb} &= 0.45359237\\,\\mathrm{kg}"},
           {"1/3 to hex", "\\frac{1}{3} &\\approx \\mathrm{0x0.55555555}"},
           {"2.5 to bin", "2.5 &= \\mathrm{0b10.1}"},
           {"255 to hex", "255 &= \\mathrm{0xFF}"},
           {"1.4 * 287 J/(kg K) * 2 K / 0.7", "\\frac{1.4\\times 2\\,\\mathrm{K}\\times 287\\,\\mathrm{J}}{0.7\\,\\mathrm{kg}\\,\\mathrm{K}} &= 1.148\\,\\frac{\\mathrm{J}}{\\mathrm{g}}"},
           {"12/3 m", "\\frac{12\\,\\mathrm{m}}{3} &= 4\\,\\mathrm{m}"}});
}
/// The x of an integral is not the x given to a function
TEST_F(CalcSheetTest, aParameterIsNoUnknown) {
    EXPECT_EQ(trouble("d(x) = diff(x^2)\nd(3)"), "");                  // (0, the derivative of 9)
    EXPECT_EQ(trouble("J(x) = integrate(x^2; 0; x)\nJ(3)"), "1 unknown:x");       // (27)
    EXPECT_EQ(trouble("g(x) = x^2\nd(x) = diff(g(x))\nd(3)"), "");
    EXPECT_EQ(trouble("h(a) = integrate(a * x; 0; 1)\nintegrate(h(x); 0; 2)"), "1 unknown:x");  // (2/3)
    check({{"J(x) = integrate(y^2; 0; x; y)\nJ(3)", "J\\left(3\\right) &= 9"},
           {"K(y) = integrate(x * y; 0; 1)\nK(4)", "K\\left(4\\right) &= 2"},
           {"h(a) = integrate(a * x; 0; 1)\nintegrate(h(y); 0; 2; y)", "\\int_{0}^{2} h\\left(y\\right)\\,dy &= 1"},
           {"g(x) = x^2 + x\ndiff(g(2x))", "\\frac{d}{dx}\\left(g\\left(2x\\right)\\right) &= 8x+2"},
           {"S(n) = sum(x; 1; n)\nS(4)", "S\\left(4\\right) &= 10"}});
}

/// …and what is given is one value wherever it stands
TEST_F(CalcSheetTest, anUncertainParameterIsOneValue) {
    check({{"f(x) = x - x\nf(5 ± 1)", "f\\left(5\\pm 1\\right) &= 0"},        // (0 ± 1.4)
           {"g(x) = x^2 + x\ng(5 ± 1)", "g\\left(5\\pm 1\\right) &= 30\\pm 11"},  // (30 ± 10)
           {"g(x) = x^2 + x\nh(x) = g(x) - x^2\nh(5 ± 1)", "h\\left(5\\pm 1\\right) &= 5.0\\pm 1.0"},
           {"g(x) = x^2 + x\na = 5 ± 1\ng(a)", "g\\left(a\\right) &= 30\\pm 11"}});
}
TEST_F(CalcSheetTest, unitsAreNotMadeUp) {
    EXPECT_EQ(trouble("5 to m"), "0 undefined");  // (5 = 5 m)
    check({{"pi to deg", "\\pi  &\\approx 180\\,{}^{\\circ}"},
           {"5 kN to N", "5\\,\\mathrm{kN} &= 5000\\,\\mathrm{N}"},
           // No doses of radiation
           {"4186 J/(kg K) * 10 K", "\\frac{10\\,\\mathrm{K}\\times 4186\\,\\mathrm{J}}{\\mathrm{kg}\\,\\mathrm{K}} &= 41.86\\,\\frac{\\mathrm{J}}{\\mathrm{g}}"},
           {"5 Gy * 2", "5\\,\\mathrm{Gy}\\times 2 &= 10\\,\\mathrm{Gy}"},
           {"5 J/kg to Gy", "\\frac{5\\,\\mathrm{J}}{\\mathrm{kg}} &= 5\\,\\mathrm{Gy}"}});
    EXPECT_EQ(last("(5 m/s)^2").find("Gy"), std::string::npos) << rowsOf(0);
}
/// The engine repeats the rows of the smaller one, and A⁰ is the number 1 for it
TEST_F(CalcSheetTest, onlyMatricesOfOneSizeAreAdded) {
    const std::string start = "A = [1 2; 3 4]\nv = [1; 2]\nw = [1 2]\nn = 0\nf(M) = M + v\n";
    for (const char* wrong: {"A + v", "A - w", "v + w", "[1;2;3] + [1;2]", "A^0", "A^n + A", "f(A)", "transpose(v) + v", "cross([1;2;3]; [4;5;6]) + [1;2;3]"}) {
        EXPECT_EQ(trouble(start + wrong), "5 undefined") << wrong;
    }
    check({{start + "A*v + v", "Av+v &= \\begin{pmatrix}6\\\\13\\end{pmatrix}"},
           {start + "f(v)", "f\\left(v\\right) &= \\begin{pmatrix}2\\\\4\\end{pmatrix}"},
           {start + "w*v + 3", "wv+3 &= 8"},
           {start + "det(A) + v", "\\mathrm{det}\\left(A\\right)+v &= \\begin{pmatrix}-1\\\\0\\end{pmatrix}"},
           {"cross([1 2 3]; [4 5 6]) + [1 2 3]", "\\mathrm{cross}\\left(\\begin{pmatrix}1&2&3\\end{pmatrix};\\,\\begin{pmatrix}4&5&6\\end{pmatrix}\\right)+\\begin{pmatrix}1&2&3\\end{pmatrix} &= \\begin{pmatrix}-2&8&0\\end{pmatrix}"}});
}

/// Numbers next to signs the engine would take into them
TEST_F(CalcSheetTest, aNumberEndsWhereItEnds) {
    check({{"2e-3²", "{0.002}^{2} &= \\frac{1}{250000} = 0.000004"},  // (2 · 10^(-3²))
           {"2e3³ * 2", "{2000}^{3}\\times 2 &= 1.6\\times 10^{10}"},
           {"3e0!", "\\mathrm{factorial}\\left(3\\right) &= 6"},
           {"3.*(5 - 2)", "3\\left(5-2\\right) &= 9"},                 // (each by each: 3)
           {"3.·4", "3\\times 4 &= 12"},
           {"6./(5 - 2)", "\\frac{6}{5-2} &= 2"}});
}

/// Words the engine knows, but not as what they are here
TEST_F(CalcSheetTest, forgottenNamesHaveNoValue) {
    for (const char* name: {"rho", "phi", "sigma", "alpha", "c_1", "a_0", "sigma_0", "V_m", "m_p", "G_0", "no", "No", "gross", "Min"}) {
        EXPECT_EQ(trouble(std::string("2 * ") + name), std::string("0 missing:") + name);
        EXPECT_EQ(trouble(std::string("5 ") + name + " * 2"), std::string("0 missing:") + name);
    }
    EXPECT_EQ(trouble("2 * ρ"), "0 missing:rho");
    EXPECT_EQ(trouble("1/sin(h)"), "0 missing:h");
    EXPECT_EQ(trouble("2 * Now"), "0 chance:Now");
    EXPECT_EQ(trouble("k_B * N_A * 2 * mu_0 * epsilon_0 * speed_of_light"), "");
}

TEST_F(CalcSheetTest, aPrefixMakesNoOtherUnit) {
    check({{"5 aC * 3", "5\\,\\mathrm{aC}\\times 3 &= 15\\,\\mathrm{aC}"},                                   // (abcoulombs)
           {"3.7e16 S * 2", "3.7\\times 10^{16}\\,\\mathrm{S}\\times 2 &= 7.4\\times 10^{16}\\,\\mathrm{S}"},  // (74 PS, horsepower)
           {"3.7e14 S * 2", "3.7\\times 10^{14}\\,\\mathrm{S}\\times 2 &= 740\\,\\mathrm{TS}"},
           {"1e17 a * 3", "10^{15}\\,\\mathrm{ha}\\times 3 &= 3\\times 10^{15}\\,\\mathrm{ha}"},                // (Pa)
           {"5 µΩ * 3", "5\\,\\mu\\Omega\\times 3 &= 15\\,\\mu\\Omega"},
           {"100 W/kg * 2", "\\frac{2\\times 100\\,\\mathrm{W}}{\\mathrm{kg}} &= 200\\,\\frac{\\mathrm{mW}}{\\mathrm{g}}"}});
}

/// B·A is not A·B: the engine sorts the factors for the formula
TEST_F(CalcSheetTest, matricesStayInTheirOrder) {
    const std::string start = "A = [1 2; 3 4]\nB = [0 1; 5 2]\nv = [1; 2]\nr = [3 4]\n";
    check({{start + "A*B - B*A", "AB-BA &= \\begin{pmatrix}7&1\\\\9&-7\\end{pmatrix}"},
           {start + "det(v*r)", "\\mathrm{det}\\left(vr\\right) &= 0"},
           {start + "r*(v*r)", "r\\left(vr\\right) &= \\begin{pmatrix}33&44\\end{pmatrix}"},
           {start + "f(x) = x*A", "f\\left(x\\right) &= xA"},
           {start + "g(P; Q) = P*Q - Q*P", "g\\left(P;\\,Q\\right) &= PQ-QP"},
           {start + "f(x) = x*A\nf(2)*B - B*f(2)", "f\\left(2\\right)B-Bf\\left(2\\right) &= \\begin{pmatrix}14&2\\\\18&-14\\end{pmatrix}"},
           {start + "h(P) = 3*A*P^-1/2", "h\\left(P\\right) &= \\frac{3A{P}^{-1}}{2}"},
           {start + "A*3*B/2", "\\frac{3AB}{2} &= \\begin{pmatrix}15&\\frac{15}{2}\\\\30&\\frac{33}{2}\\end{pmatrix}"},
           {"q(x; y) = y*x*sin(y)/(x*y^2)", "q\\left(x;\\,y\\right) &= \\frac{yx\\sin\\left(y\\right)}{x{y}^{2}}"}});
    // A vector has no inverse and no powers (v/v was cancelled)
    for (const char* wrong: {"A/v", "(v/v)^-2", "v^2", "3/(A/v)", "transpose(A) + transpose(v)"}) {
        EXPECT_EQ(trouble(start + wrong), "4 undefined") << wrong;
    }
}

/// The engine finds only one of the two for e^x + e^-x
TEST_F(CalcSheetTest, noSolutionIsLeftOut) {
    for (const char* two: {"solve(exp(x) + exp(-x) = 3)", "solve(exp(x) + 4 * exp(-x) = 5)", "2 * solve(3 * exp(x) + exp(-x) = 7)"}) {
        EXPECT_EQ(trouble(two), "0 engine:Not all solutions were found.") << two;
    }
    check({{"solve(exp(x) - exp(-x) = 5)", "\\mathrm{solve}\\left(\\exp\\left(x\\right)-\\exp\\left(-x\\right)=5\\right) &\\approx 1.647231146"},
           {"solve(1/x = 0.5)", "\\mathrm{solve}\\left(\\frac{1}{x}=0.5\\right) &= 2"},
           {"solve(x^3 = 8)", "\\mathrm{solve}\\left({x}^{3}=8\\right) &= 2"},
           {"solve(tan(x) = 1)", "\\mathrm{solve}\\left(\\tan\\left(x\\right)=1\\right) &= \\pi n+\\frac{\\pi }{4}"}});
}

/// What the engine only warns of
TEST_F(CalcSheetTest, ignoredArgumentsAreAnError) {
    EXPECT_EQ(trouble("elements([1 2 3]; 7)").substr(0, 29), "0 engine:Additional arguments");
}

/// After an integral to infinity the engine said nothing any more, for the rest of the session: what was wrong looked right
TEST_F(CalcSheetTest, errorsAreHeardAfterAnIntegralToInfinity) {
    const std::string wrong = "element([1 2; 3 4]; 3; 1)\nelements([1 2 3]; 7)\nsin([1 2]) + abc\n1/0";
    const std::string before = rows(wrong), why = trouble(wrong);
    rows("integrate(x^3 / (exp(x) - 1); 0; inf)\nintegrate(1/x; 1; inf)");
    EXPECT_EQ(rows(wrong), before);
    EXPECT_EQ(trouble(wrong), why);
    EXPECT_NE(trouble("elements([1 2 3]; 7)"), "");
}

TEST_F(CalcSheetTest, theOrderDoesNotDependOnTheMemory) {
    for (int i = 0; i < 40; ++i) {  // (it was "m × 1" now and then)
        EXPECT_EQ(last("sort([3 1 2])\n" + std::string(static_cast<size_t>(i % 7), ' ') + "1/2 m"), "\\frac{1\\,\\mathrm{m}}{2} &= 500\\,\\mathrm{mm}");
    }
}

/// A difference of temperatures is no temperature: with 60 °C of it the engine went on as with 333.15 K
TEST_F(CalcSheetTest, temperaturesAndTheirDifferences) {
    const std::string start = "T1 = 20 °C\nT2 = 80 °C\nq = T2 - T1\n";
    const auto value = [&](const std::string& code) {
        const std::string row = last(start + code);
        return row.substr(std::min(row.size(), row.find('&')));
    };
    for (const auto& [code, result]: std::vector<std::pair<std::string, std::string>>{
                 {"q", "&= 60\\,\\mathrm{K}"},
                 {"q to K", "&= 60\\,\\mathrm{K}"},
                 {"T2 - T1 to K", "&= 60\\,\\mathrm{K}"},
                 {"T1 to K", "&= 293.15\\,\\mathrm{K}"},
                 {"20 °C to °F", "&= 68\\,{}^{\\circ}\\mathrm{F}"},
                 {"4186 J/(kg K) * 2 kg * q", "&= 502.32\\,\\mathrm{kJ}"},
                 {"4186 J/(kg °C) * 2 kg * 60 K", "&= 502.32\\,\\mathrm{kJ}"},  // (1.83 kJ)
                 {"5 W/(m^2 °C) * 2 m^2 * q", "&= 600\\,\\mathrm{W}"},
                 {"1 °C/min to K/s", "&\\approx 0.01666666667\\,\\frac{\\mathrm{K}}{\\mathrm{s}}"},  // (4.57 K/s)
                 {"12e-6/°C * 5 m * q", "&= 3.6\\,\\mathrm{mm}"},
                 {"T1 + 5 K", "&= 298.15\\,\\mathrm{K}"},
                 {"(T1 + T2)/2", "&= 50\\,{}^{\\circ}\\mathrm{C}"},
                 {"8.314 J/(mol K) * T1", "&= 2.4372491\\,\\frac{\\mathrm{kJ}}{\\mathrm{mol}}"},
                 {"100 °F - 32 °F", "&\\approx 37.77777778\\,\\mathrm{K}"},
         }) {
        EXPECT_EQ(value(code), result) << code;
    }
    for (const char* wrong: {"T1/T2", "1 - T1/T2", "T1^2", "1/T1", "sqrt(T1)"}) {
        EXPECT_EQ(trouble(start + wrong), "3 undefined") << wrong;
    }
    EXPECT_EQ(last("v = [1; 2]\nv - [3; 4]"), "v-\\begin{pmatrix}3\\\\4\\end{pmatrix} &= \\begin{pmatrix}-2\\\\-2\\end{pmatrix}");
}

/// 6 times Euler's number less 1 is not written as 6 · 10⁻¹ is: copied and pasted it was 0.6
TEST_F(CalcSheetTest, eulersNumberIsNoExponent) {
    EXPECT_EQ(last("6*e - 1"), "6\\,e-1 &\\approx 15.30969097");
    EXPECT_EQ(last("e * (-4) - 28"), "e\\left(-4\\right)-28 &= -4\\,e-28 \\approx -38.87312731");
}

/// What is too large for a plain number is not handed on as an infinite one
TEST_F(CalcSheetTest, numbersForScriptsAreFinite) {
    set({"big = 1e300 * 1e10\nless = 1e300\nT = 20 °C\nq = 80 °C - T\nw = 72 km/h"});
    const auto numbers = sheet.numbers(1);
    EXPECT_FALSE(numbers.contains("big"));
    EXPECT_TRUE(numbers.contains("less"));
    EXPECT_NEAR(numbers.at("T")[0][0], 293.15, 1e-9);
    EXPECT_NEAR(numbers.at("q")[0][0], 60, 1e-9);
    EXPECT_NEAR(numbers.at("w")[0][0], 20, 1e-9);
}

// --- from the calculator -----------------------------------------------------------------------------------------------------------

TEST(CalcCell, theCalculatorsLinesAsSource) {
    EXPECT_EQ(cellSource("F := 12 kN", "."), "F = 12 kN");
    EXPECT_EQ(cellSource("f(x) := x^2 + 1", "."), "f(x) = x^2 + 1");
    EXPECT_EQ(cellSource("1,5 + 2", ","), "1.5 + 2") << "always a point";
    EXPECT_EQ(namesIn("sigma = F_1 / (A * 2) + sin(x)"), (std::vector<std::string>{"F_1", "A", "sin", "x"}));
}

TEST(CalcCell, valuesOfTheCalculatorGetTheirSign) {
    const std::set<std::string> values{"m", "g", "A", "sigma"};
    const auto source = [&](const std::string& s) { return cellSource(s, ".", values); };
    EXPECT_EQ(source("3 m"), "3 * m");
    EXPECT_EQ(source("3m"), "3 * m");
    EXPECT_EQ(source("3 m g"), "3 * m * g");
    EXPECT_EQ(source("W := 2 kN m^2"), "W = 2 kN * m^2");
    EXPECT_EQ(source("12 kN/m"), "12 kN / m");
    EXPECT_EQ(source("12 / 3 m"), "12 / 3 (m)") << "12/(3m), as the engine reads it";
    EXPECT_EQ(source("3 J/(m kg)"), "3 J/(1 * m kg)");
    EXPECT_EQ(source("m * g / A"), "m * g / A");
    EXPECT_EQ(source("5 kN + 2 mm"), "5 kN + 2 mm");
    EXPECT_EQ(cellSource("3 m", "."), "3 m");
    EXPECT_TRUE(showsValue("3m", "m"));
    EXPECT_FALSE(showsValue("3\\,\\mathrm{m}\\times \\sum", "m"));
    EXPECT_TRUE(showsValue("2\\sigma ", "sigma"));
}

class CellLinesTest: public ::testing::Test {
protected:
    void SetUp() override {
        c.setDecimal(".");
        c.act("reset");
    }
    void pro(const QString& line) {
        auto* p = static_cast<ProLine*>(c.proLine());
        const auto before = c.currentSession()->past().size();
        p->enter(line);
        ASSERT_TRUE(QTest::qWaitFor([&] { return c.currentSession()->past().size() > before; }, 15000));
    }
    /// The same lines in a document of its own give the same
    std::string rows(const std::vector<std::string>& lines) {
        std::string code;
        for (const std::string& l: lines) {
            code += l + "\n";
        }
        Sheet sheet;
        QSignalSpy ready(&sheet, &Sheet::calculated);
        sheet.setCells({code});
        ready.wait(20000);
        return sheet.cells().empty() ? "" : sheet.cells().front().output;
    }
    Calculator c;
};

TEST_F(CellLinesTest, whatTheyNeedComesAlong) {
    pro("F := 12 kN");
    pro("A := 20 mm^2");
    pro("g(x) := x * A");
    pro("s := F / A");
    pro("g(3) + 1 m^2");
    const CellLines all = c.cellLines({4}, {}, true);
    EXPECT_EQ(all.along, (std::vector<std::string>{"A = 20 mm^2", "g(x) = x * A"}));
    EXPECT_EQ(all.lines, std::vector<std::string>{"g(3) + 1 m^2"});
    EXPECT_EQ(c.cellLines({3}, {"A"}, true).along, std::vector<std::string>{"F = 12 kN"}) << "the document has A";
    const CellLines chosen = c.cellLines({0, 1, 3}, {}, true);
    EXPECT_TRUE(chosen.along.empty()) << "chosen as well";
    EXPECT_NE(rows(chosen.lines).find("600\\,\\mathrm{MPa}"), std::string::npos) << rows(chosen.lines);
}

TEST_F(CellLinesTest, ansIsTheCalculationBefore) {
    pro("2 + 3");
    pro("ans * 2");
    const CellLines l = c.cellLines({1}, {}, true);
    EXPECT_EQ(l.lines, std::vector<std::string>{"(2 + 3) * 2"});
    EXPECT_TRUE(l.along.empty());
}

/// In Pro a letter with a value hides the unit, in a cell it is the other way round behind a number: what is put in gives the same
TEST_F(CellLinesTest, valuesStayValues) {
    pro("L := 3 m");
    pro("m := 5 kg");
    pro("g := 2");
    pro("h(x) := 2 m x");
    for (const char* l: {"3 m", "3 m g", "12 / 3 m", "m^2", "12 kN/m", "h(3)", "100/2 m g", "8 / 2 g + 1", "100/2m", "12 kN/m g", "7 / 2 kN m", "3 + 4 m / m", "(1 + 2) m / 3 g"}) {
        pro(l);
    }
    EXPECT_EQ(c.cellLines({0}, {}, true).lines, std::vector<std::string>{"L = 3 m"}) << "it was a unit then";
    EXPECT_EQ(c.cellLines({4}, {}, true).lines, std::vector<std::string>{"3 * m"});
    EXPECT_EQ(c.cellLines({9}, {}, true).along, (std::vector<std::string>{"m = 5 kg", "h(x) = 2 * m x"}));
    Sheet sheet;
    const auto& past = c.currentSession()->past();
    for (int i = 4; i < static_cast<int>(past.size()); ++i) {
        const CellLines l = c.cellLines({i}, {}, true);
        std::string code;
        for (const std::string& one: l.along) {
            code += one + "\n";
        }
        sheet.setCells({code + "r = " + l.lines.front()});
        ASSERT_TRUE(sheet.finish(15000));
        ASSERT_TRUE(sheet.cells()[0].troubles.empty()) << l.lines.front() << ": " << sheet.cells()[0].troubles[0].code;
        EXPECT_TRUE(sheet.cells()[0].notes.empty()) << l.lines.front();
        EXPECT_EQ(sheet.cells()[0].values.at("r").plain, past[static_cast<size_t>(i)].value.toStdString())
                << past[static_cast<size_t>(i)].input.toStdString() << " as " << l.lines.front();
    }
}

// --- plot(…) ----------------------------------------------------------------------------------------------------------------

namespace {
/// Instead of a picture: what is to be drawn, and the functions at some places
class CalcPlotTest: public CalcSheetTest {
protected:
    CalcPlotTest() {
        Engine::setPlotter([this](const PlotAsk& ask, std::string& error) -> std::string {
            asked = ask;
            values.clear();
            for (auto& c: asked.curves) {
                std::vector<double> some;
                for (int i = 0; c.f && i <= 4; ++i) {
                    some.push_back(c.f(ask.from + (ask.to - ask.from) * i / 4));
                }
                c.f = nullptr;
                values.push_back(some);
            }
            if (refuse) {
                error = "no";
                return {};
            }
            return "<svg>" + std::to_string(++drawn) + "</svg>";
        });
    }
    ~CalcPlotTest() override { Engine::setPlotter({}); }
    void expectAt(size_t curve, const std::vector<double>& all) {
        ASSERT_TRUE(sheet.cells().at(0).troubles.empty()) << sheet.cells()[0].code << "\n" << sheet.cells()[0].troubles[0].code;
        ASSERT_GT(values.size(), curve);
        ASSERT_EQ(values[curve].size(), all.size());
        for (size_t i = 0; i < all.size(); ++i) {
            EXPECT_NEAR(values[curve][i], all[i], 1e-9 * (1 + std::abs(all[i]))) << i;
        }
    }
    PlotAsk asked;
    std::vector<std::vector<double>> values;
    int drawn = 0;
    bool refuse = false;
};
}  // namespace

TEST_F(CalcPlotTest, aFunctionOfTheDocumentWithUnits) {
    set({"q = 5 kN/m\nL = 4 m\nM(x) = q*x*(L-x)/2\nplot(M(x); x; 0 m; L)\nM(L/2)"});
    EXPECT_EQ(asked.from, 0);
    EXPECT_NEAR(asked.to, 4, 1e-12);
    EXPECT_EQ(asked.xName, "x in m");
    EXPECT_TRUE(asked.yName == "M(x) in kN·m" || asked.yName == "M(x) in m·kN" || asked.yName == "M(x) in kJ") << asked.yName;
    expectAt(0, {0, 7.5, 10, 7.5, 0});
    const auto& cell = sheet.cells().at(0);
    EXPECT_TRUE(cell.troubles.empty()) << (cell.troubles.empty() ? "" : cell.troubles[0].code);
    ASSERT_EQ(cell.plots.size(), 1u);
    // Between the rows before and after it
    const size_t at = cell.output.find("\n\n" + Sheet::plotPlace(0) + "\n\n");
    ASSERT_NE(at, std::string::npos) << cell.output;
    EXPECT_NE(cell.output.find("10", at), std::string::npos) << "the row after it";
    EXPECT_EQ(cell.values.count("plottedpoint"), 0u);
    EXPECT_EQ(cell.functions.count("plottedcurve"), 0u);
}

TEST_F(CalcPlotTest, howItCanBeWritten) {
    set({"plot(x^2)"});
    EXPECT_EQ(asked.from, -10);
    EXPECT_EQ(asked.xName, "x");
    EXPECT_EQ(asked.yName, "x^2");
    expectAt(0, {100, 25, 0, 25, 100});
    set({"plot(x^2; 0; 4)"});
    expectAt(0, {0, 1, 4, 9, 16});
    set({"plot(2*s; s; 0; 4)"});
    EXPECT_EQ(asked.xName, "s");
    expectAt(0, {0, 2, 4, 6, 8});
    set({"plot([x; 2*x]; 0; 4)"});
    ASSERT_EQ(asked.curves.size(), 2u);
    EXPECT_EQ(asked.curves[1].label, "2*x");
    expectAt(1, {0, 2, 4, 6, 8});
    set({"x = 3\nplot(x; 0; 4)"});
    expectAt(0, {0, 1, 2, 3, 4});  // (the x of a plot is its own, as that of a function)
    set({"plot(diff(y^2; y; 1; x); 0; 4)"});
    expectAt(0, {0, 2, 4, 6, 8});
    set({"plot(integrate(y^2; 0; x; y); 0; 4)"});
    EXPECT_TRUE(!sheet.cells()[0].troubles.empty() || std::abs(values[0][4] - 64.0 / 3) < 1e-9) << "right or an error";
    set({"plot([3; 1; 4])"});
    EXPECT_EQ(asked.curves[0].y, (std::vector<double>{3, 1, 4}));
    set({"t = [0 s; 1 s; 2 s]\nv = [0 m/s; 9.81 m/s; 19.62 m/s]\nplot(t; v)"});
    EXPECT_EQ(asked.curves[0].x, (std::vector<double>{0, 1, 2}));
    EXPECT_NEAR(asked.curves[0].y[1], 9.81, 1e-9);
    EXPECT_EQ(asked.xName, "t in s");
    EXPECT_EQ(asked.yName, "v in m/s");
    set({"plot(sin(x)/x)"});
    EXPECT_EQ(sheet.cells()[0].plots.size(), 1u);
}

TEST_F(CalcPlotTest, unitsAsAskedForAndInTheRightSize) {
    set({"plot(5 kg * 9.81 m/s^2 * h; h; 0 m; 200 cm)"});
    EXPECT_EQ(asked.yName.substr(0, 28), "5 kg * 9.81 m/s^2 * h in J") << asked.yName;
    EXPECT_NEAR(values[0][4], 98.1, 1e-6);
    set({"plot(x * 1 kN to N; 0; 4)"});
    EXPECT_EQ(asked.yName, "x * 1 kN in N");
    expectAt(0, {0, 1000, 2000, 3000, 4000});
    set({"plot(t/(1 s); t; 0 s; 500 us)"});
    EXPECT_EQ(asked.xName, "t in µs");
    EXPECT_NEAR(asked.to, 500, 1e-9);
    set({"plot(x^3; x; 0 mm; 40 mm)"});
    EXPECT_TRUE(asked.yName.find("³") != std::string::npos || asked.yName.find("L") != std::string::npos) << asked.yName;
}

TEST_F(CalcPlotTest, whatIsWrongIsSaid) {
    const auto code = [&](const std::string& line) { return trouble(line).substr(2); };
    EXPECT_EQ(code("plot(x; x; 0 m; 3 s)"), "plot:limits");
    EXPECT_EQ(code("plot(x; 3; 1)"), "plot:limits");
    EXPECT_EQ(code("plot([x; x*1 m]; 1; 3)"), "plot:units");
    EXPECT_EQ(code("plot()"), "plot:arguments");
    EXPECT_EQ(code("plot(3)"), "plot:arguments");
    EXPECT_EQ(code("plot([1; 2]; [1; 2; 3])"), "plot:sizes");
    EXPECT_EQ(code("plot(x*foo; 0; 1)"), "missing:foo");
    EXPECT_EQ(code("p = plot(x)"), "blocked:plot");
    EXPECT_EQ(code("2*plot(x)"), "blocked:plot");
    EXPECT_EQ(code("plot(sqrt(-1-x^2))"), "plot:nothing");
    EXPECT_EQ(sheet.cells()[0].output, "") << "no row with a question mark";
    refuse = true;
    EXPECT_EQ(code("plot(x)"), "plot:nothing");
    for (const char* e: {"plot:limits", "plot:units", "plot:arguments", "plot:nothing", "plot:sizes", "blocked:plot"}) {
        EXPECT_FALSE(Sheet::problemOf(e).contains("plot:")) << e;
    }
}

TEST_F(CalcPlotTest, whatFollowsIsNotChangedByIt) {
    set({"F = 3\nplot(x*F)\nF + 1"});
    EXPECT_NE(sheet.cells()[0].output.find("4"), std::string::npos);
    set({"plot(x)", "G = 2"});
    const int before = drawn;
    set({"plot(x)", "G = 3"});
    EXPECT_EQ(drawn, before) << "a cell that did not change is not drawn again";
}

// --- digits(…) --------------------------------------------------------------------------------------------------------------

TEST_F(CalcSheetTest, resultsHaveTwoDecimals) {
    const auto two = [&](const std::string& code) {
        set({code});
        std::string s = rowsOf(0);
        const size_t at = s.rfind(" \\\\\n");
        return at == std::string::npos ? s : s.substr(at + 4);
    };
    const std::vector<std::pair<std::string, std::string>> all{
            {"14.88095238 mm * 1.0001", "≈ 14.88\\,\\mathrm{mm}"},
            {"1/3", "≈ 0.33"},
            {"1/60 * 1 m to m", "≈ 0.017\\,\\mathrm{m}"},  // below 1: digits that count, never 0.00
            {"0.000423456 * 1", "≈ 0.00042"},
            {"0.999 + 0.0001", "≈ 1"},
            {"1.5 * 3", "= 4.5"},  // no zeros at the end
            {"2 kN * 1.5 m to kN*m", "= 3\\,\\mathrm{kN}\\,\\mathrm{m}"},
            {"15 / 8", "≈ 1.88"},  // (after = 15/8)
            {"2/3 * 10^12 + 0.5", "≈ 6.67\\times 10^{11}"},
            {"pi * 10^-14", "≈ 3.14\\times 10^{-14}"},
            {"-2/3", "≈ -0.67"},
            {"sqrt(-2)", "≈ 1.41i"},
            {"12 ± 0.1", "12.00\\pm 0.10"},
    };
    for (const auto& [code, part]: all) {
        const std::string wanted = QString::fromStdString(part).replace("≈", "\\approx").toStdString();
        EXPECT_NE(two(code).find(wanted), std::string::npos) << code << "\n" << two(code) << "\n" << wanted;
    }
    // What is typed keeps its digits, and is not said again
    EXPECT_EQ(two("L = 1.52567 m"), "L &= 1.52567\\,\\mathrm{m}");
    EXPECT_EQ(two("k = 1.52567"), "k &= 1.52567");
    EXPECT_EQ(two("n = 123456"), "n &= 123456");
    EXPECT_EQ(two("v = [1.23456 -2.34567]").find("approx"), std::string::npos) << two("v = [1.23456 -2.34567]");
    EXPECT_EQ(two("d = 5.123 - 3"), "d &= 5.123-3 = \\frac{2123}{1000} \\approx 2.12");
    EXPECT_EQ(two("f(x) = 1.23456*x"), "f\\left(x\\right) &= 1.23456x");
}

TEST_F(CalcSheetTest, onlyWhatIsShownIsRounded) {
    set({"a = 1/3\nb = a * 3\nc = 0.001234567 * 1\nc * 10^6\nd = sqrt(2)\nd^2"});
    const std::string all = rowsOf(0);
    EXPECT_NE(all.find("b &= a\\times 3 = 1"), std::string::npos) << all;
    EXPECT_NE(all.find("\\approx 1234.57"), std::string::npos) << all;
    EXPECT_NE(all.find("{d}^{2} &= 2"), std::string::npos) << all;
    EXPECT_NEAR(sheet.numbers(1).at("d")[0][0], 1.4142135623730951, 1e-15);
}

TEST_F(CalcSheetTest, digitsAreForTheLinesBelow) {
    set({"1/3\ndigits(4)\n1/3", "2/3\n digits ( 0 )  # whole\n20/3", "20/3"});
    EXPECT_NE(rowsOf(0).find("0.33 \\\\"), std::string::npos) << rowsOf(0);
    EXPECT_NE(rowsOf(0).find("0.3333"), std::string::npos) << rowsOf(0);
    EXPECT_NE(rowsOf(1).find("0.6667"), std::string::npos) << rowsOf(1);
    EXPECT_NE(rowsOf(2).find("\\approx 7"), std::string::npos) << rowsOf(2);
    EXPECT_EQ(sheet.cells()[0].decimals, 4);
    EXPECT_EQ(sheet.cells()[2].decimals, 0);
    // Changed above, those below follow
    set({"1/3\ndigits(3)\n1/3", "2/3\n", "20/3"});
    EXPECT_NE(rowsOf(2).find("6.667"), std::string::npos) << rowsOf(2);
    // Alone in its cell it leaves nothing
    set({"digits(3)"});
    EXPECT_EQ(sheet.cells()[0].output, "");
    EXPECT_EQ(trouble("1+1\ndigits(11)"), "1 places");
    EXPECT_EQ(trouble("digits(x)"), "0 places");
    EXPECT_EQ(trouble("digits()"), "0 places");
    EXPECT_EQ(trouble("digits(x) = x"), "0 taken:digits");
    EXPECT_EQ(trouble("digits = 3"), "0 taken:digits");
    EXPECT_FALSE(Sheet::problemOf("places").isEmpty());
}

/// Without limits: the antiderivative, however they are left out
TEST_F(CalcSheetTest, anIntegralWithoutLimits) {
    const std::string cubed = "\\int {x}^{2}\\,dx &= \\frac{{x}^{3}}{3}+C";
    for (const char* t: {"integrate(x^2)", "integrate(x^2; )", "integrate(x^2;;)", "integrate(x^2;;;x)", "integrate(x^2; x)", "integrate(x^2; undefined; undefined; x)"}) {
        EXPECT_EQ(rows(t), cubed) << t;
        EXPECT_EQ(trouble(t), "") << t;
    }
    EXPECT_EQ(rows("integrate(y^2; y)"), "\\int {y}^{2}\\,dy &= \\frac{{y}^{3}}{3}+C") << "y is no limit";
    EXPECT_EQ(rows("integrate(x*y; y)"), rows("integrate(x*y;;;y)"));
    EXPECT_NE(rows("integrate(integrate(x^2; ))").find("{x}^{4}"), std::string::npos) << rowsOf(0);
    EXPECT_EQ(rows("integrate(x^2; 0; 3)"), "\\int_{0}^{3} {x}^{2}\\,dx &= 9");
    EXPECT_EQ(trouble("integrate(x^2; 0)"), "0 onelimit");
    EXPECT_EQ(trouble("integrate(x^2; 0; )"), "0 onelimit");
    EXPECT_NE(trouble("integrate( ; 0; 3)"), "");
}

/// A(x) = integrate(x): the formula is found before a value is put in
TEST_F(CalcSheetTest, aFunctionOfAnIntegral) {
    EXPECT_EQ(rows("A(x) = integrate(x)\nA(3)"),
              "A\\left(x\\right) &= \\int x\\,dx = \\frac{{x}^{2}}{2}\\quad\\left(C=0\\right) \\\\\nA\\left(3\\right) &= \\frac{9}{2} = 4.5");
    EXPECT_EQ(trouble("A(x) = integrate(x)\nA(3)"), "");
    ASSERT_EQ(sheet.cells()[0].notes.size(), 1U) << "what was taken for C is said";
    EXPECT_EQ(sheet.cells()[0].notes[0].code, "constant");
    EXPECT_EQ(rows("A(x) = diff(x^2)\nA(3)"), "A\\left(x\\right) &= \\frac{d}{dx}\\left({x}^{2}\\right) = 2x \\\\\nA\\left(3\\right) &= 6");
    EXPECT_TRUE(sheet.cells()[0].notes.empty()) << "a derivative has no constant";
    EXPECT_TRUE(rows("A(x) = integrate(y; 0; x; y)\nA(3)").ends_with("= 4.5"));
    EXPECT_TRUE(sheet.cells()[0].notes.empty()) << "nor has an integral with limits";

    const auto last = [&](const std::string& code) {
        const std::string all = rows(code);
        return trouble(code) + all.substr(all.rfind("= ") + 2);
    };
    EXPECT_EQ(last("A(x) = 1 + 2 * integrate(x)\nA(3)"), "10");
    EXPECT_EQ(last("A(x) = integrate(x^2) - diff(x^3)\nA(3)"), "-18");
    EXPECT_EQ(last("A(y) = integrate(y^2; y)\nA(3)"), "9") << "another name";
    EXPECT_EQ(last("A(x; k) = integrate(k * x)\nA(2; 5)"), "10");
    EXPECT_EQ(last("A(x; k) = integrate(k * x)\nB(k) = A(k; k + 1)\nB(2)"), "6") << "in another function";
    EXPECT_EQ(last("f(x) = x^2\nF(x) = integrate(f(x))\nF(3) - F(0)"), "9");
    EXPECT_EQ(last("F(x) = integrate(x)\nG(x) = integrate(F(x))\nG(6)"), "36");
    EXPECT_EQ(last("F(x) = integrate(x^2)\nG(x) = diff(F(x))\nG(5)"), "25") << "and back";
    EXPECT_EQ(last("F(x) = integrate(x)\nintegrate(F(x); 0; 6)"), "36");
    EXPECT_EQ(last("F(x) = integrate(cos(x))\nF(pi/2)"), "1") << "radians";
    EXPECT_EQ(last("F(x) = integrate(1/x)\nF(e)"), "1");
    EXPECT_EQ(last("q = 5 kN/m\nV(x) = integrate(q; x)\nV(2 m)"), "10\\,\\mathrm{kN}");
    EXPECT_EQ(last("q = 5 kN/m\nV(x) = integrate(q; x)\nq = 7 kN/m\nV(2 m)"), "14\\,\\mathrm{kN}") << "the value there is now";
    EXPECT_EQ(last("a = 0.1\nF(x) = integrate(a * x)\nF(2)"), "0.2");
    EXPECT_EQ(last("c = 6 N*m\nF(x) = diff(c / x; x)\nF(2 m)"), "-1.5\\,\\frac{\\mathrm{N}}{\\mathrm{m}}");
    EXPECT_EQ(last("q = 2 kN/m\nM(x) = dsolve(diff(y; x) = q * x; 3 kN m; 0 m)\nM(2 m) to kN*m"), "7\\,\\mathrm{kN}\\,\\mathrm{m}");
    EXPECT_EQ(last("x = 3\nA(x) = integrate(x)\nA(4)"), "8") << "its x is its own";
    EXPECT_NE(trouble("A(x) = integrate(x^x)\nA(3)").find("0 unsolved"), std::string::npos) << trouble("A(x) = integrate(x^x)\nA(3)");
    // What a value would be put into the unknown of: still none
    EXPECT_EQ(trouble("J(x) = integrate(x^2; 0; x)\nJ(3)"), "1 unknown:x");
}

/// The constant from a condition
TEST_F(CalcSheetTest, aDifferentialEquation) {
    EXPECT_EQ(rows("dsolve(diff(y; x) = x; 5; 2)"), "y'=x,\\quad y\\left(2\\right)=5 &\\Rightarrow y=\\frac{{x}^{2}}{2}+3");
    EXPECT_EQ(rows("dsolve(diff(y; x) = x)"), "y'=x &\\Rightarrow y=\\frac{{x}^{2}}{2}+C") << "not known, and said so";
    EXPECT_EQ(rows("A(x) = dsolve(diff(y; x) = x; 5; 2)\nA(4)"),
              "A\\left(x\\right) &= y,\\quad y'=x,\\quad y\\left(2\\right)=5 \\Rightarrow A\\left(x\\right)=\\frac{{x}^{2}}{2}+3 \\\\\nA\\left(4\\right) &= 11");
    EXPECT_TRUE(sheet.cells()[0].notes.empty()) << "nothing was assumed";
    EXPECT_TRUE(rows("A(x) = dsolve(diff(y; x) = -2 y; 3; 0)\nA(0)").ends_with("&= 3")) << rowsOf(0);
    EXPECT_TRUE(rows("A(x) = dsolve(diff(y; x) = x)\nA(4)").ends_with("&= 8")) << rowsOf(0);
    ASSERT_EQ(sheet.cells()[0].notes.size(), 1U);
    EXPECT_EQ(trouble("A(x) = dsolve(diff(y; x) = -2 y)"), "0 constant") << "with 0 it would be 0 everywhere";
}

TEST_F(CalcSheetTest, aFormulaIsNoValue) {
    EXPECT_EQ(rows("A = integrate(x)"), "A &= \\textcolor{red}{A\\left(x\\right)\\,?}");
    ASSERT_EQ(sheet.cells()[0].troubles.size(), 1U);
    EXPECT_TRUE(sheet.cells()[0].troubles[0].words.contains("A(x) =")) << sheet.cells()[0].troubles[0].words.toStdString();
    EXPECT_EQ(trouble("A = diff(x^2)"), "0 notValue:x:A");
}
