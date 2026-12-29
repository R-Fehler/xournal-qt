/*
 * xournal-qt: the calculator by its keys, with the real engine (libqalculate).
 *
 * @license GNU GPLv2 or later
 */
#include <cmath>
#include <QSet>
#include <QClipboard>
#include <QGuiApplication>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <gtest/gtest.h>

#include "Calculator.h"
#include "MdMath.h"

using namespace xqt::calc;

class CalculatorTest: public ::testing::Test {
protected:
    void SetUp() override {
        Engine::instance().reset();
        c.setDecimal(".");
    }
    /// Presses keys by their ids, separated by spaces ("s:" before one: held; "right": the arrow).
    void press(const QString& keys) {
        for (const QString& k: keys.split(u' ', Qt::SkipEmptyParts)) {
            k == "right" ? c.act("move:right") : k.startsWith("s:") ? c.press(k.mid(2), true) : c.press(k);
        }
    }
    /// The result of the keys and =
    QString of(const QString& keys) {
        press("clear " + keys + " equals");
        EXPECT_TRUE(QTest::qWaitFor([&] { return c.place() < 0 || !c.problem().isEmpty(); }, 8000)) << keys.toStdString();
        return c.problem().isEmpty() ? c.result() : "! " + c.problem();
    }
    Calculator c;
};

TEST_F(CalculatorTest, everyKeyDoesSomethingInEveryState) {
    for (const QVariant& row: Calculator::keys()) {
        for (const QVariant& key: row.toList()) {
            const QVariantMap k = key.toMap();
            for (const char* first: {"", "shift", "alpha", "hyp"}) {
                Calculator one;
                QSignalSpy changed(&one, &Calculator::changed);
                one.press("7");
                if (*first) {
                    one.press(first);
                }
                const qsizetype before = changed.count();
                one.press(k["id"].toString());
                // (what is calculated answers later)
                EXPECT_TRUE(QTest::qWaitFor([&] { return changed.count() > before; }, 8000)) << first << " " << k["id"].toString().toStdString();
                EXPECT_TRUE(xqt::md::math::formula(one.formula().toStdString(), true)->ok) << one.formula().toStdString();
            }
            for (const char* face: {"face", "shift", "alpha"}) {
                if (k[QString(face) + "Tex"].toBool()) {
                    EXPECT_TRUE(xqt::md::math::formula(k[face].toString().toStdString(), false)->ok) << k[face].toString().toStdString();
                }
            }
        }
    }
}

TEST_F(CalculatorTest, whatASchoolCalculatorSays) {
    EXPECT_EQ(of("1 plus 2 times 3"), "7");
    EXPECT_EQ(of("6 divide 2 open 1 plus 2 close"), "1");
    EXPECT_EQ(of("1 fraction 3 right plus 1 fraction 6"), "\\frac{1}{2}");
    EXPECT_EQ(of("root 8"), "2\\sqrt{2}");
    EXPECT_EQ(of("sin 3 0"), "\\frac{1}{2}");
    EXPECT_EQ(of("s:sin 0 decimal 5"), "30");
    EXPECT_EQ(of("negative 3 square"), "-9");
    EXPECT_EQ(of("5 s:inverse"), "120");
    EXPECT_EQ(of("2 power 1 0"), "1024");
    EXPECT_EQ(of("log 1 0 0 0"), "3");
    EXPECT_EQ(of("s:ln 0"), "1");
    EXPECT_EQ(of("5 0 s:open"), "\\frac{1}{2}");
    EXPECT_EQ(of("1 decimal 5 exponent 3"), "1500");
    EXPECT_EQ(of("1 0 0 times 1 exponent negative 3"), "\\frac{1}{10}");
    EXPECT_EQ(of("5 s:divide 5 s:close 2"), "50") << "a value before a function multiplies";
    EXPECT_EQ(of("s:divide 5 s:close 2"), "10");
    EXPECT_EQ(of("hyp cos 0"), "1");
}

TEST_F(CalculatorTest, theRarerKeys) {
    EXPECT_EQ(of("s:fraction 1 right 1 right 2"), "\\frac{3}{2}") << "a mixed fraction";
    EXPECT_EQ(of("s:root 2 7"), "3");
    EXPECT_EQ(of("s:power 4 right 1 6"), "2");
    EXPECT_EQ(of("logbase 2 right 8"), "3");
    EXPECT_EQ(of("s:logbase x right 1 right 3 right plus 1"), "7");
    EXPECT_EQ(of("alpha logbase x right 1 right 5"), "120");
    EXPECT_EQ(of("s:hyp negative 3"), "3");
    EXPECT_EQ(of("s:log 3"), "1000");
    EXPECT_EQ(of("ln alpha exponent"), "1");
    EXPECT_EQ(of("alpha times 1 2 s:close 1 8"), "6");
    EXPECT_EQ(of("alpha divide 4 s:close 6"), "12");
    EXPECT_EQ(of("s:cos 0 decimal 5"), "60");
    EXPECT_EQ(of("s:tan 1"), "45");
    EXPECT_EQ(of("cos 6 0"), "\\frac{1}{2}");
    EXPECT_EQ(of("sin 4 5"), "\\frac{\\sqrt{2}}{2}") << "no root in the denominator";
    EXPECT_EQ(of("hyp s:sin 0"), "0");
    EXPECT_EQ(of("s:cos 2"), "! This has no real result");
    EXPECT_EQ(of("root negative 4"), "! This has no real result");
    EXPECT_EQ(of("tan 9 0"), "! This has no result");
    EXPECT_EQ(of("0 power 0"), "! This has no result");
    EXPECT_EQ(of("s:eng square"), "-1");
    EXPECT_EQ(of("s:eng plus 1"), "1+i");
    EXPECT_EQ(of("s:plus 3 s:close 4"), "5;\\;53.13010235");
    EXPECT_EQ(of("s:minus 2 s:close 9 0"), "0;\\;2");
    EXPECT_EQ(of("s:plus 3"), "! This cannot be calculated as it is written");
    const double random = of("s:decimal").toDouble();
    EXPECT_TRUE(random >= 0 && random < 1) << random;
}

TEST_F(CalculatorTest, aResultInOtherForms) {
    EXPECT_EQ(of("7 fraction 4"), "\\frac{7}{4}");
    press("s:form");
    EXPECT_EQ(c.result(), "1\\,\\frac{3}{4}");
    press("form");
    EXPECT_EQ(c.result(), "\\frac{7}{4}");
    EXPECT_EQ(of("2 degrees 3 0 degrees 1 5 degrees times 2"), "\\frac{601}{120}");
    press("degrees");
    EXPECT_EQ(c.resultText(), "5°0'30\"");
    EXPECT_EQ(of("3 6 0"), "360");
    press("s:degrees");
    EXPECT_EQ(c.resultText(), "2^3 * 3^2 * 5");
    EXPECT_EQ(c.history().last().toMap()["result"].toString(), "= 2^{3}\\times 3^{2}\\times 5") << "the history as it was shown";
    press("clear 1 2 s:degrees");
    ASSERT_TRUE(QTest::qWaitFor([&] { return c.place() < 0; }, 8000));
    EXPECT_EQ(c.resultText(), "2^2 * 3");
}

TEST_F(CalculatorTest, engKeepsTheResultOfAFormulaWithAns) {
    of("5 0 0 0");
    EXPECT_EQ(of("ans times 1 0"), "50000");
    press("eng");
    ASSERT_TRUE(QTest::qWaitFor([&] { return c.result().contains("times"); }, 8000));
    EXPECT_EQ(c.result(), "50\\times 10^{3}");
    press("angle");
    QTest::qWait(50);
    EXPECT_EQ(c.result(), "50\\times 10^{3}");
}

TEST_F(CalculatorTest, calcAsksForTheValues) {
    press("clear alpha negative square plus alpha degrees s:equals");
    EXPECT_EQ(c.asking(), "A");
    EXPECT_TRUE(c.empty());
    press("3 equals");
    ASSERT_TRUE(QTest::qWaitFor([&] { return c.asking() == "B"; }, 8000));
    press("1 fraction 2 equals");
    ASSERT_TRUE(QTest::qWaitFor([&] { return c.place() < 0; }, 8000));
    EXPECT_EQ(c.asking(), "");
    EXPECT_EQ(c.result(), "\\frac{19}{2}");
    EXPECT_EQ(c.history().size(), 1);
    // Again, with another A and the same B
    press("s:equals 4 equals");
    ASSERT_TRUE(QTest::qWaitFor([&] { return c.asking() == "B"; }, 8000));
    press("equals");
    ASSERT_TRUE(QTest::qWaitFor([&] { return c.place() < 0; }, 8000));
    EXPECT_EQ(c.result(), "\\frac{33}{2}");
    press("s:equals clear");
    EXPECT_EQ(c.asking(), "");
    EXPECT_FALSE(c.empty()) << "AC: back to the formula";
}

TEST_F(CalculatorTest, whatIsCopied) {
    of("1 fraction 3 right times sin 3 0 close");
    EXPECT_EQ(c.written("latex"), "$\\frac{1}{3}\\times \\sin\\left(30\\right) = \\frac{1}{6}$");
    EXPECT_EQ(c.written("typst"), "$frac(1, 3) times sin(30) = frac(1, 6)$");
    EXPECT_EQ(c.written("qalculate"), "(1/3)*sin(30)");
    EXPECT_EQ(c.written("result"), "1/6");
    of("ans plus 1 fraction 7 right");
    press("form");
    EXPECT_EQ(c.written("latex"), "$\\left(\\frac{1}{6}\\right)+\\frac{1}{7} \\approx 0.3095238095$") << "Ans by what it was";
    of("alpha exponent plus root 2");
    of("x square minus 4 alpha x 0");
    EXPECT_EQ(c.written("latex"), "$x^{2}-4=0 \\Rightarrow x=2;\\;-2$");
    EXPECT_EQ(c.written("latex", {3, 0}), "$$\n\\begin{aligned}\n\\frac{1}{3}\\times \\sin\\left(30\\right) &= \\frac{1}{6} \\\\\n"
                                         "x^{2}-4=0 &\\Rightarrow x=2;\\;-2\n\\end{aligned}\n$$");
    EXPECT_EQ(c.written("typst", {0, 3}), "$ frac(1, 3) times sin(30) &= frac(1, 6) \\\n  x^(2) - 4 = 0 &=> x=2; -2 $");
    EXPECT_EQ(c.written("qalculate", {0, 3}), "(1/3)*sin(30)\nsolve((x^2)-4=0; x)");
    press("clear 3 decimal 5");
    c.act("unit:bar");
    c.act("convert");
    c.act("unit:psi");
    EXPECT_EQ(c.written("latex"), "$3.5\\,\\mathrm{bar}$") << "not calculated yet";
    of("s:plus 3 s:close 4");
    EXPECT_EQ(c.written("latex"), "$\\mathrm{Pol}\\left(3;\\,4\\right) \\approx 5;\\;53.13010235$") << "the bracket is closed";
    c.setDecimal(",");
    press("clear 1 decimal 5 plus 1 equals");
    ASSERT_TRUE(QTest::qWaitFor([&] { return c.place() < 0; }, 8000));
    EXPECT_EQ(c.written("typst"), "$\"1,5\" + 1 = frac(5, 2)$");
}

TEST_F(CalculatorTest, allThatCanBeTypedCanBeCopiedAndKept) {
    for (const QVariant& row: Calculator::keys()) {
        for (const QVariant& key: row.toList()) {
            for (const char* first: {"", "shift ", "alpha ", "hyp "}) {
                const QString keys = "7 plus " + QString(first) + key.toMap()["id"].toString() + " 3";
                Calculator one;
                for (const QString& k: keys.split(u' ')) {
                    one.press(k);
                }
                const QString tex = one.written("latex");
                if (!tex.isEmpty()) {
                    EXPECT_TRUE(xqt::md::math::formula(tex.mid(1, tex.size() - 2).toStdString(), true)->ok) << tex.toStdString();
                    EXPECT_FALSE(one.written("typst").isEmpty());
                }
            }
        }
    }
    of("1 plus 1");
    of("root 2");
    const QString block = c.written("latex", {0, 1});
    EXPECT_TRUE(xqt::md::math::formula(block.mid(3, block.size() - 6).toStdString(), true)->ok) << "the app's own Markdown shows the block";
}

TEST_F(CalculatorTest, keptOverARestart) {
    QTemporaryDir dir;
    const QString file = dir.filePath("calculator.json");
    {
        Calculator one;
        one.setDecimal(".");
        one.keepIn(file);
        one.press("angle");
        for (const char* k: {"1", "fraction", "3", "shift", "rcl", "degrees"}) {  // (STO B)
            one.press(k);
        }
        ASSERT_TRUE(QTest::qWaitFor([&] { return one.place() < 0; }, 8000));
    }
    Engine::instance().reset();
    c.keepIn(file);
    EXPECT_EQ(c.property("angle").toString(), "RAD");
    ASSERT_EQ(c.history().size(), 1);
    EXPECT_EQ(of("rcl degrees times 3"), "1") << "the memory, exactly";
    c.recall(0);
    press("equals");
    ASSERT_TRUE(QTest::qWaitFor([&] { return c.place() < 0; }, 8000));
    EXPECT_EQ(c.result(), "\\frac{1}{3}");
    c.forget({0, 1});
    EXPECT_EQ(c.history().size(), 1);
    EXPECT_EQ(c.current(), 0);
    c.forget({0});
    EXPECT_EQ(c.current(), -1);
    EXPECT_EQ(c.result(), "\\frac{1}{3}") << "the result stays";
    // A file that is none
    QFile broken(file);
    ASSERT_TRUE(broken.open(QIODevice::WriteOnly));
    broken.write(R"json({"version":1,"history":[{"formula":"(P1((S0,999:"},{"formula":"(P99)"},7],"memories":{"A":3,"Q":["1"]}})json");
    broken.close();
    Calculator other;
    other.keepIn(file);
    EXPECT_TRUE(other.history().isEmpty());
}

TEST_F(CalculatorTest, aFormulaFromTheNotesWithOtherValues) {
    const auto answered = [&] { return QTest::qWaitFor([&] { return c.place() < 0; }, 8000); };
    const auto asks = [&](const char* letter) { return QTest::qWaitFor([&] { return c.asking() == letter; }, 8000); };
    c.paste("Stress: $\\sigma_{zul} = \\frac{F}{A}$");
    EXPECT_EQ(c.note(), "");
    press("equals");
    ASSERT_TRUE(asks("F"));
    press("equals");
    EXPECT_EQ(c.problem(), "A value is needed here");
    press("1 2");
    c.act("unit:kN");
    press("equals");
    ASSERT_TRUE(asks("A"));
    press("2 0");
    c.act("unit:mm");
    press("square equals");
    ASSERT_TRUE(answered());
    EXPECT_EQ(c.resultText(), "600 MPa");
    const QString copied = c.written("latex");
    EXPECT_EQ(copied, "$\\sigma_{\\mathrm{zul}} = \\frac{F}{A} = \\frac{12\\,\\mathrm{kN}}{20\\,{\\mathrm{mm}}^{2}} = 600\\,\\mathrm{MPa}$");
    // What was copied, pasted: asked again, the values offered
    for (const QString& text: {copied, c.written("typst")}) {
        c.paste(text);
        EXPECT_EQ(c.note(), "") << text.toStdString();
        press("equals");
        ASSERT_TRUE(asks("F")) << text.toStdString();
        EXPECT_EQ(c.askedValue(), "12\\,\\mathrm{kN}");
        press("equals");
        ASSERT_TRUE(asks("A"));
        press("1 0");
        c.act("unit:mm");
        press("square equals");
        ASSERT_TRUE(answered());
        EXPECT_EQ(c.resultText(), "1.2 GPa");
        press("clear 2 0");
        c.act("unit:mm");
        press("square shift rcl negative");  // (A as before)
        ASSERT_TRUE(answered());
    }
    // The result has a name now
    c.paste("2 \\cdot \\sigma_{zul}");
    press("equals");
    ASSERT_TRUE(asks("\\sigma_{\\mathrm{zul}}"));
    press("equals");
    ASSERT_TRUE(answered());
    EXPECT_EQ(c.resultText(), "2.4 GPa");
}

TEST_F(CalculatorTest, aBlockIsCalculatedLineByLine) {
    c.paste("$$\\begin{aligned} b &= 3 \\\\ h &= 4 \\\\ \\foo &= 2 \\\\ A &= b \\cdot h = 99 \\\\ V &= A \\cdot t \\end{aligned}$$");
    EXPECT_EQ(c.note(), "1 of 5 formulas left out. Not understood: \\foo");
    EXPECT_EQ(c.coming(), 3);
    EXPECT_EQ(c.history().size(), 0) << "b = 3 waits for another value";
    press("delete 5 equals");
    ASSERT_TRUE(QTest::qWaitFor([&] { return c.coming() == 2 && c.place() >= 0; }, 8000));
    press("equals");
    // A by itself, then only t is asked for
    ASSERT_TRUE(QTest::qWaitFor([&] { return c.asking() == "t"; }, 8000)) << c.asking().toStdString();
    EXPECT_EQ(c.history().last().toMap()["result"].toString(), "= 20");
    press("2 equals");
    ASSERT_TRUE(QTest::qWaitFor([&] { return c.place() < 0; }, 8000));
    EXPECT_EQ(c.result(), "40");
    EXPECT_EQ(c.written("latex", {0, 1, 2, 3}), "$$\n\\begin{aligned}\nb &= 5 \\\\\nh &= 4 \\\\\nA &= b\\times h = 5\\times 4 = 20 \\\\\n"
                                               "V &= A\\times t = 20\\times 2 = 40\n\\end{aligned}\n$$");
    // …and back again, with nothing changed
    c.paste(c.written("typst", {0, 1, 2, 3}));
    EXPECT_EQ(c.note(), "");
    press("equals");
    ASSERT_TRUE(QTest::qWaitFor([&] { return c.coming() == 2 && c.place() >= 0; }, 8000));
    press("equals");
    ASSERT_TRUE(QTest::qWaitFor([&] { return c.asking() == "t"; }, 8000));
    press("equals");
    ASSERT_TRUE(QTest::qWaitFor([&] { return c.place() < 0; }, 8000));
    EXPECT_EQ(c.result(), "40");
}

TEST_F(CalculatorTest, pastingInOtherWays) {
    c.paste("A_1 = 20\\,\\mathrm{mm}^2");
    press("equals");
    ASSERT_TRUE(QTest::qWaitFor([&] { return c.place() < 0; }, 8000));
    EXPECT_EQ(c.written("latex").count(QLatin1String(" = ")), 1) << "the value once: " << c.written("latex").toStdString();
    EXPECT_EQ(c.written("typst").count(QLatin1String(" = ")), 1) << c.written("typst").toStdString();
    press("clear 2 plus");
    c.paste("3*4");
    press("equals");
    ASSERT_TRUE(QTest::qWaitFor([&] { return c.place() < 0; }, 8000));
    EXPECT_EQ(c.result(), "14") << "to the cursor";
    c.paste("hello world");
    EXPECT_EQ(c.note(), "Not understood: hello");
    EXPECT_EQ(c.result(), "14") << "nothing else changed";
    c.dismissNote();
    EXPECT_EQ(c.note(), "");
    c.paste("x^2 = 9");
    press("equals");
    ASSERT_TRUE(QTest::qWaitFor([&] { return c.place() < 0; }, 8000));
    EXPECT_EQ(c.result(), "x=3;\\;-3");
    c.paste("\\sin\\frac{\\pi}{4}");
    EXPECT_EQ(c.note(), "Its angles have a π, but the calculator is set to DEG.");
    press("angle");
    c.paste("\\sin 30^\\circ");
    EXPECT_EQ(c.property("angle").toString(), "DEG");
    EXPECT_EQ(c.note(), "Its angles are in degrees: changed to DEG.");
    // A letter that usually is a constant: proposed
    press("clear");
    c.paste("m \\cdot g");
    press("equals 2");
    c.act("unit:kg");
    press("equals");
    ASSERT_TRUE(QTest::qWaitFor([&] { return c.asking() == "g"; }, 8000));
    EXPECT_FALSE(c.empty());
    press("equals");
    ASSERT_TRUE(QTest::qWaitFor([&] { return c.place() < 0; }, 8000));
    EXPECT_EQ(c.resultText(), "19.6133 N");
}

/// All that can be copied can be pasted, and comes to the same.
class CalculatorCopies: public CalculatorTest, public testing::WithParamInterface<const char*> {};

TEST_P(CalculatorCopies, canBePasted) {
    QStringList formulas;
    for (const QVariant& row: Calculator::keys()) {
        for (const QVariant& key: row.toList()) {
            const QString id = key.toMap()["id"].toString();
            for (const char* first: {"", "shift ", "alpha ", "hyp "}) {
                formulas << "2 plus " + QString(first) + id + " 0 decimal 5" << QString(first) + id + " 1 2 right 3 right 4" << "7 " + QString(first) + id + " 2 s:close 3";
            }
        }
    }
    formulas << "1 fraction 3 right times 2 fraction 5" << "2 s:fraction 1 right 1 right 2" << "s:root 2 7 right square" << "open 1 plus 2 close square"
             << "2 degrees 3 0 degrees 1 5 degrees" << "1 decimal 5 exponent negative 3" << "integral x square plus x right 0 right 3 right times 2"
             << "s:integral x s:square right 2" << "alpha logbase x right 1 right 5" << "negative 3 square" << "2 power negative 3 right 5" << "root 3 fraction 4";
    int checked = 0;
    const char* const decimal = GetParam();
    QSet<QString> seen;
    for (const QString& keys: formulas) {
        c.act("reset");
        if (c.property("engineering").toBool()) {
            press("eng");
        }
        ASSERT_FALSE(c.property("engineering").toBool());
        c.setDecimal(decimal);
        press(keys);
        if (c.property("asking").toString() != "" || c.empty() || c.formula().contains("Ran") || c.place() < 0) {
            continue;
        }
        if (seen.contains(c.formula())) {
            continue;
        }
        seen.insert(c.formula());
        press("equals");
        if (!c.asking().isEmpty()) {
            press("clear clear");
            continue;
        }
        QTest::qWaitFor([&] { return c.place() < 0 || !c.problem().isEmpty(); }, 8000);
        if (c.place() >= 0) {
            continue;  // (none that can be calculated)
        }
        const QString result = c.result();
        const QString formula = c.history().last().toMap()["formula"].toString();
        for (const char* format: {"latex", "typst", "qalculate"}) {
            const QString text = c.written(format);
            Calculator other;
            other.setDecimal(decimal);
            other.paste(text);
            EXPECT_EQ(other.note(), "") << format << ": " << text.toStdString();
            other.press("equals");
            if (!other.asking().isEmpty()) {
                other.press("equals");  // (M, which is 0)
            }
            EXPECT_TRUE(QTest::qWaitFor([&] { return other.place() < 0 || !other.problem().isEmpty(); }, 3000));
            EXPECT_EQ(other.result(), result) << format << ": " << text.toStdString() << "  of " << formula.toStdString();
            ++checked;
        }
    }
    EXPECT_GT(checked, 200);
}

INSTANTIATE_TEST_SUITE_P(Decimals, CalculatorCopies, testing::Values(".", ","),
                         [](const auto& p) { return std::string(p.param) == "." ? "point" : "comma"; });

TEST_F(CalculatorTest, copiedUnitsAndConstantsCanBePasted) {
    for (const QVariant& group: Calculator::units() + Calculator::constants()) {
        for (const QVariant& entry: group.toMap()["entries"].toList()) {
            press("clear 2");
            c.act(entry.toMap()["action"].toString());
            const QString tex = c.formula();
            for (const char* format: {"latex", "typst", "qalculate"}) {
                Calculator other;
                other.paste(c.written(format));
                EXPECT_EQ(other.note(), "") << c.written(format).toStdString();
                if (entry.toMap()["name"].toString().isEmpty()) {
                    EXPECT_EQ(other.formula(), tex) << format << " " << c.written(format).toStdString();
                }
            }
        }
    }
}

TEST_F(CalculatorTest, clearingAllAlsoCountsForAResultOnItsWay) {
    press("7 shift memory");
    c.act("reset");
    QTest::qWait(200);
    press("2 plus alpha memory");
    press("equals");
    ASSERT_TRUE(QTest::qWaitFor([&] { return c.place() < 0; }, 8000));
    EXPECT_EQ(c.result(), "2") << "not -5";
    EXPECT_FALSE(c.written("latex").contains("7")) << c.written("latex").toStdString();
}

TEST_F(CalculatorTest, zeroInAFileOfTheFirstVersionIsNoValue) {
    QTemporaryDir dir;
    QFile f(dir.filePath("calculator.json"));
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write(R"({"version":1,"angle":"DEG","memories":{"A":["0","0","0"],"B":["5","5","5"]},"history":[]})");
    f.close();
    Calculator other;
    other.keepIn(f.fileName());
    other.paste("A + 1");
    other.act("equals");
    EXPECT_EQ(other.asking(), "A");
    EXPECT_EQ(other.askedValue(), "");
    EXPECT_EQ(other.askedFor().contains("+"), true);
    other.act("clear");  // (back to the formula)
    other.act("clear");
    other.paste("B + 1");
    other.act("equals");
    EXPECT_EQ(other.askedValue(), "5");
}

TEST_F(CalculatorTest, typingLettersAndNames) {
    const auto type = [&](const QString& text) {
        for (const QChar k: text) {
            EXPECT_TRUE(c.type(k == u'=' ? Qt::Key_Equal : 0, QString(k), 0)) << static_cast<int>(k.unicode());
        }
    };
    type("F_max=12");
    EXPECT_TRUE(c.type(Qt::Key_Return, "\r", 0));
    ASSERT_TRUE(QTest::qWaitFor([&] { return c.place() < 0; }, 8000));
    EXPECT_EQ(c.written("latex"), "$F_{\\mathrm{max}} = 12$");
    type("2F_max+sin(30)+sqrt(4");
    EXPECT_EQ(c.written("qalculate"), "(2*(12))+sin(30)+sqrt(4)");
    press("clear");
    for (const char* one: {"f=1", "F=2"}) {
        type(one);
        press("equals");
        ASSERT_TRUE(QTest::qWaitFor([&] { return c.place() < 0; }, 8000));
        press("clear");
    }
    type("f+F=");
    ASSERT_TRUE(QTest::qWaitFor([&] { return c.place() < 0; }, 8000));
    EXPECT_EQ(c.result(), "3") << "f is not F";
    type("2pi");
    EXPECT_EQ(c.written("latex"), "$2\\pi$");
    // STO to any letter
    press("clear 7 shift rcl");
    type("q");
    ASSERT_TRUE(QTest::qWaitFor([&] { return c.place() < 0; }, 8000));
    EXPECT_EQ(of("2 times"), "! This cannot be calculated as it is written");
    press("clear 2");
    type("q");
    EXPECT_EQ(c.written("typst").left(2), "$2");
    press("equals");
    ASSERT_TRUE(QTest::qWaitFor([&] { return c.place() < 0; }, 8000));
    EXPECT_EQ(c.result(), "14");
    EXPECT_EQ(c.written("latex"), "$2q = 2\\left(7\\right) = 14$") << "not 27";
}

TEST_F(CalculatorTest, integralsSumsAndEquations) {
    EXPECT_EQ(of("integral x square right 0 right 3"), "9");
    EXPECT_EQ(of("s:integral x s:square right 2"), "12");
    EXPECT_EQ(of("s:logbase x right 1 right 1 0"), "55");
    press("clear x square minus 2 s:x");
    ASSERT_TRUE(QTest::qWaitFor([&] { return c.place() < 0; }, 8000));
    EXPECT_EQ(c.result(), "x=\\sqrt{2};\\;-\\sqrt{2}");
}

// The arc tangent an integral is found by is no angle: ∫ 1/(1+x²) from 0 to 1 was 45 in DEG
TEST_F(CalculatorTest, anIntegralIsTheSameNumberInDegrees) {
    const auto decimal = [&](const QString& formula) {
        c.act("clear");
        c.paste(formula);
        press("equals");
        EXPECT_TRUE(QTest::qWaitFor([&] { return c.place() < 0 || !c.problem().isEmpty(); }, 8000)) << formula.toStdString();
        if (!c.problem().isEmpty()) {
            return std::nan("");
        }
        bool number = false;
        double value = c.resultText().toDouble(&number);
        if (!number) {
            press("form");
            value = c.resultText().toDouble(&number);
            EXPECT_TRUE(number) << formula.toStdString() << ": " << c.resultText().toStdString();
        }
        return value;
    };
    ASSERT_EQ(c.property("angle").toString(), "DEG");
    const double pi = std::acos(-1.0);
    for (const char* angle: {"DEG", "RAD", "GRA"}) {
        SCOPED_TRACE(angle);
        ASSERT_EQ(c.property("angle").toString(), angle);
        const double turn = std::string(angle) == "DEG" ? 180 : std::string(angle) == "GRA" ? 200 : pi;  // (half a turn)
        const double unit = pi / turn;
        c.act("clear");
        EXPECT_NEAR(decimal("\\int_0^1 \\frac{1}{1+x^2} dx"), pi / 4, 1e-8);
        EXPECT_NEAR(decimal("\\int_0^2 \\frac{1}{x^2+4} dx + 1"), pi / 8 + 1, 1e-8);
        // Angles in it are still in the unit chosen
        EXPECT_NEAR(decimal("\\int_0^1 \\sin(x) dx"), (1 - std::cos(unit)) / unit, 1e-8);
        EXPECT_NEAR(decimal("\\int_0^1 \\sin^{-1}(x) dx"), (pi / 2 - 1) / unit, 1e-6);
        EXPECT_NEAR(decimal("\\int_0^1 x dx + \\sin(\\frac{1}{2}) + \\tan^{-1}(2)"), 0.5 + std::sin(0.5 * unit) + std::atan(2) / unit, 1e-8);
        press("angle");
    }
}

TEST_F(CalculatorTest, infinity) {
    const auto decimal = [&](const QString& formula) {
        c.act("clear");
        c.paste(formula);
        press("equals");
        EXPECT_TRUE(QTest::qWaitFor([&] { return c.place() < 0 || !c.problem().isEmpty(); }, 8000)) << formula.toStdString();
        if (!c.problem().isEmpty()) {
            return std::nan("");
        }
        bool number = false;
        double value = c.resultText().toDouble(&number);
        if (!number) {
            press("form");
            value = c.resultText().toDouble(&number);
            EXPECT_TRUE(number) << formula.toStdString() << ": " << c.resultText().toStdString();
        }
        return value;
    };
    const double pi = std::acos(-1.0);
    EXPECT_NEAR(decimal("\\int_{-\\infty}^{\\infty} e^{-x^2} dx"), std::sqrt(pi), 1e-8);
    EXPECT_NEAR(decimal("\\int_{-\\infty}^{\\infty} \\frac{1}{1+x^2} dx"), pi, 1e-8) << "also in degrees";
    EXPECT_NEAR(decimal("\\int_1^{\\infty} \\frac{1}{x^2} dx + 1"), 2, 1e-8);
    EXPECT_NEAR(decimal("\\int_0^{\\infty} x e^{-2x} dx"), 0.25, 1e-8);
    // Without an antiderivative: by numbers (CalcIntegral)
    EXPECT_NEAR(decimal("\\int_0^{\\infty} e^{-x^4} dx"), std::tgamma(1.25), 1e-8);
    EXPECT_NE(c.written("latex").indexOf("\\approx"), -1) << c.written("latex").toStdString();
    EXPECT_NEAR(decimal("\\int_0^{\\infty} \\frac{e^{-x}}{\\sqrt{x}} dx"), std::sqrt(pi), 1e-8);
    EXPECT_NEAR(decimal("\\int_0^{\\infty} x^2 \\ln(x) e^{-x^2} dx"), std::sqrt(pi) / 8 * (2 - 0.57721566490153286 - 2 * std::log(2)), 1e-8);
    EXPECT_NEAR(decimal("\\int_{-\\infty}^{\\infty} \\frac{1}{1+x^6} dx"), 2 * pi / 3, 1e-8);
    EXPECT_NEAR(decimal("2 \\cdot \\int_0^{\\infty} \\frac{x^3}{e^x-1} dx + 1"), 2 * std::pow(pi, 4) / 15 + 1, 1e-8);
    EXPECT_NEAR(decimal("\\int_{-\\infty}^{\\infty} e^{-x^2} \\cos(\\frac{180}{\\pi} x) dx"), std::sqrt(pi) * std::exp(-0.25), 1e-8) << "in degrees";
    // Not finite: never a number, nor the antiderivative libqalculate gives for some
    for (const char* f: {"\\int_0^{\\infty} e^x dx", "\\int_1^{\\infty} \\frac{1}{x} dx", "\\int_0^{\\infty} 1 dx",
                         "\\int_{-\\infty}^{\\infty} x dx", "\\int_0^{\\infty} \\cos(x) dx", "\\int_0^{\\infty} \\frac{1}{x^2} dx", "\\int_0^{\\infty} \\frac{\\sin(x)}{x} dx",
                         "\\int_2^{\\infty} \\frac{1}{x \\ln(x)} dx", "\\int_0^{\\infty} \\frac{1}{(x-2)^2} dx", "\\int_0^{\\infty} \\frac{e^x}{x} dx",
                         "\\int_0^{\\infty} e^x dx - \\int_0^{\\infty} e^x dx", "0 \\cdot \\int_0^{\\infty} e^x dx",
                         "\\frac{1}{\\int_0^{\\infty} e^x dx}", "\\int_0^1 \\frac{1}{x} dx \\cdot 0", "\\infty - \\infty",
                         "\\frac{\\infty}{\\infty}", "0 \\cdot \\infty", "\\infty", "1 + \\infty"}) {
        EXPECT_TRUE(std::isnan(decimal(f))) << f << " gave " << c.resultText().toStdString();
    }
    EXPECT_EQ(c.problem(), "No result found: it may be infinite, or too hard to calculate here");
    // Its key, and typed
    press("clear shift 9");
    EXPECT_EQ(c.written("latex"), "$\\infty$");
    EXPECT_EQ(c.written("typst"), "$infinity$");
    c.act("clear");
    for (const QChar k: QStringLiteral("1/inf")) {
        c.type(0, QString(k), 0);
    }
    c.type(Qt::Key_Return, "\r", 0);
    ASSERT_TRUE(QTest::qWaitFor([&] { return c.place() < 0; }, 8000));
    EXPECT_EQ(c.resultText(), "0");
}

TEST_F(CalculatorTest, valuesWithAnUncertainty) {
    const auto text = [&](const QString& formula) {
        c.act("clear");
        c.paste(formula);
        press("equals");
        EXPECT_TRUE(QTest::qWaitFor([&] { return c.place() < 0 || !c.problem().isEmpty(); }, 8000)) << formula.toStdString();
        return (c.problem().isEmpty() ? c.resultText() : "! " + c.problem()).toStdString();
    };
    EXPECT_EQ(of("5 s:negative 0 decimal 2 times 3"), "15.00\\pm 0.60");
    EXPECT_EQ(c.relation(), "=");
    EXPECT_EQ(c.written("latex").toStdString(), "$5\\pm 0.2\\times 3 = 15.00\\pm 0.60$");
    // Independent ones add as squares; it belongs to the value beside it
    EXPECT_EQ(text("(5 ± 0.2) * (3 ± 0.1)"), "15.00±0.78");
    EXPECT_EQ(text("2 + 5 ± 0.2"), "7.00±0.20");
    EXPECT_EQ(text("5 ± 2%"), "5.00±0.10");
    // Units: behind both, or at each
    const std::string both = text("$5 \\pm 0.2\\,\\mathrm{mm}$");
    EXPECT_EQ(both, "5.00±0.20 mm");
    EXPECT_EQ(text("$5\\,\\mathrm{mm} \\pm 0.2\\,\\mathrm{mm}$"), both);
    EXPECT_EQ(text("$\\frac{12\\,\\mathrm{kN} \\pm 0.1\\,\\mathrm{kN}}{20\\,\\mathrm{mm}^2 \\pm 0.5\\,\\mathrm{mm}^2}$"), "600±16 MPa");
    EXPECT_EQ(c.result(), "\\left(600\\pm 16\\right)\\,\\mathrm{MPa}");
    // Kept with it; a letter is one value wherever it stands
    for (const char* format: {"latex", "typst", "qalculate"}) {
        text("5 ± 0.2 mm");
        const QString copied = c.written(format);
        EXPECT_EQ(text(copied), "5.00±0.20 mm") << copied.toStdString();
        text("5 ± 2%");
        EXPECT_EQ(text(c.written(format)), "5.00±0.10") << format;
    }
    text("F = 5 ± 0.2");
    c.act("clear");
    c.paste("F - F");
    press("equals");  // (asks for F: it is kept)
    press("equals");
    ASSERT_TRUE(QTest::qWaitFor([&] { return c.place() < 0; }, 8000));
    EXPECT_EQ(c.resultText().toStdString(), "0");
    text("5 ± 0.2");
    EXPECT_EQ(text("2 Ans"), "10.00±0.40");
    EXPECT_EQ(of("s:clear 7 equals"), "7");
    c.act("clear");
    c.paste("5 ± 0.2");
    press("sto A");
    // Without any: as before
    EXPECT_EQ(of("1 fraction 3"), "\\frac{1}{3}");
    // Typed
    c.act("clear");
    for (const QChar k: QStringLiteral("5+/-0.2")) {
        c.type(0, QString(k), 0);
    }
    c.type(Qt::Key_Return, "\r", 0);
    ASSERT_TRUE(QTest::qWaitFor([&] { return c.place() < 0; }, 8000));
    EXPECT_EQ(c.resultText(), "5.00±0.20");
}

TEST_F(CalculatorTest, unitsAndConversions) {
    press("clear 1 2");
    c.act("unit:kN");
    press("fraction 2 0");
    c.act("unit:mm");
    press("square equals");
    ASSERT_TRUE(QTest::qWaitFor([&] { return c.place() < 0; }, 8000));
    EXPECT_EQ(c.result(), "600\\,\\mathrm{MPa}");
    EXPECT_EQ(c.resultText(), "600 MPa");
    press("clear 3 decimal 5");
    c.act("unit:bar");
    c.act("convert");
    c.act("unit:psi");
    press("equals");
    ASSERT_TRUE(QTest::qWaitFor([&] { return c.place() < 0; }, 8000));
    EXPECT_TRUE(c.result().startsWith("50.763")) << c.result().toStdString();
    // Every unit and constant is one the engine knows
    for (const QVariant& group: Calculator::units() + Calculator::constants()) {
        for (const QVariant& entry: group.toMap()["entries"].toList()) {
            const QString action = entry.toMap()["action"].toString();
            Request r;
            r.expression = "1*" + action.mid(action.indexOf(u':') + 1).toStdString();
            const Result result = Engine::instance().calculateNow(r);
            EXPECT_TRUE(result.ok) << r.expression << ": " << result.error;
            EXPECT_NE(result.decimal.text, "1") << r.expression;
        }
    }
}

TEST_F(CalculatorTest, ansTheMemoriesAndTheHistory) {
    EXPECT_EQ(of("4 times 5"), "20");
    press("plus 2 equals");  // (goes on with Ans)
    ASSERT_TRUE(QTest::qWaitFor([&] { return c.place() < 0; }, 8000));
    EXPECT_EQ(c.result(), "22");
    press("clear 7 shift rcl negative");  // (STO A)
    ASSERT_TRUE(QTest::qWaitFor([&] { return c.place() < 0; }, 8000));
    EXPECT_EQ(of("rcl negative times 3"), "21");
    EXPECT_EQ(of("alpha negative plus 1"), "8");
    press("clear 5 memory");
    ASSERT_TRUE(QTest::qWaitFor([&] { return c.place() < 0; }, 8000));
    press("memory");
    ASSERT_TRUE(QTest::qWaitFor([&] { return c.history().size() == 7; }, 8000));
    EXPECT_EQ(of("alpha memory"), "10");
    c.recall(0);
    EXPECT_GE(c.place(), 0) << "to be changed";
    press("equals");
    ASSERT_TRUE(QTest::qWaitFor([&] { return c.place() < 0; }, 8000));
    EXPECT_EQ(c.result(), "20");
}

TEST_F(CalculatorTest, bothFormsAndTheAngle) {
    EXPECT_EQ(of("3 fraction 4"), "\\frac{3}{4}");
    press("form");
    EXPECT_EQ(c.result(), "0.75");
    c.act("copy");
    EXPECT_EQ(QGuiApplication::clipboard()->text(), "0.75");
    press("form");
    EXPECT_EQ(c.result(), "\\frac{3}{4}");
    press("angle");
    EXPECT_EQ(c.property("angle").toString(), "RAD");
    EXPECT_EQ(of("s:sin 1"), "\\frac{\\pi }{2}");
}

TEST_F(CalculatorTest, problemsAreSaidAndTheFormulaStays) {
    EXPECT_EQ(of("1 divide 0"), "! This has no result");
    EXPECT_FALSE(c.empty());
    EXPECT_EQ(of("2 plus"), "! This cannot be calculated as it is written");
    press("clear 1 fraction equals");
    EXPECT_EQ(c.problem(), "Something is still missing here");
    press("2");
    EXPECT_EQ(c.problem(), "");
}

TEST_F(CalculatorTest, theResultShowsWhileTyping) {
    press("clear 2 times 2 1");
    ASSERT_TRUE(QTest::qWaitFor([&] { return c.isLook() && c.result() == "42"; }, 8000));
    EXPECT_TRUE(c.history().isEmpty());
    press("plus");
    EXPECT_EQ(c.result(), "");
    press("clear 1 fraction 4");
    ASSERT_TRUE(QTest::qWaitFor([&] { return c.isLook(); }, 8000));
    EXPECT_EQ(c.result(), "0.25") << "the fraction is seen already";
}

TEST_F(CalculatorTest, theKeyboard) {
    for (const QChar k: QStringLiteral("(1+2)*3")) {
        EXPECT_TRUE(c.type(0, QString(k), 0));
    }
    EXPECT_TRUE(c.type(Qt::Key_Return, "\r", 0));
    ASSERT_TRUE(QTest::qWaitFor([&] { return c.place() < 0; }, 8000));
    EXPECT_EQ(c.result(), "9");
    EXPECT_FALSE(Calculator::takes(Qt::Key_F5, "", 0));
    EXPECT_FALSE(Calculator::takes(Qt::Key_1, "1", Qt::ControlModifier));
}

TEST_F(CalculatorTest, theDecimalSignOfTheLanguage) {
    c.setDecimal(",");
    EXPECT_EQ(of("1 decimal 5 plus 1"), "\\frac{5}{2}");
    press("form");
    EXPECT_EQ(c.result(), "2{,}5");
    EXPECT_EQ(c.resultText(), "2,5");
}
