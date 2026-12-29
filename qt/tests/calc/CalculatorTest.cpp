/*
 * xournal-qt: the calculator by its keys, with the real engine (libqalculate).
 *
 * @license GNU GPLv2 or later
 */
#include <QClipboard>
#include <QGuiApplication>
#include <QSignalSpy>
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
            EXPECT_NE(result.decimalText, "1") << r.expression;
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
