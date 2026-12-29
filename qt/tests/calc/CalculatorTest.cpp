/*
 * xournal-qt: the calculator by its keys, with the real engine (libqalculate).
 *
 * @license GNU GPLv2 or later
 */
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
    of("alpha negative plus root 2");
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

TEST_F(CalculatorTest, integralsSumsAndEquations) {
    EXPECT_EQ(of("integral x square right 0 right 3"), "9");
    EXPECT_EQ(of("s:integral x s:square right 2"), "12");
    EXPECT_EQ(of("s:logbase x right 1 right 1 0"), "55");
    press("clear x square minus 2 s:x");
    ASSERT_TRUE(QTest::qWaitFor([&] { return c.place() < 0; }, 8000));
    EXPECT_EQ(c.result(), "x=\\sqrt{2};\\;-\\sqrt{2}");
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
    EXPECT_FALSE(Calculator::takes(Qt::Key_Z, "z", 0));
    EXPECT_FALSE(Calculator::takes(Qt::Key_1, "1", Qt::ControlModifier));
}

TEST_F(CalculatorTest, theDecimalSignOfTheLanguage) {
    c.setDecimal(",");
    EXPECT_EQ(of("1 decimal 5 plus 1"), "\\frac{5}{2}");
    press("form");
    EXPECT_EQ(c.result(), "2{,}5");
    EXPECT_EQ(c.resultText(), "2,5");
}
