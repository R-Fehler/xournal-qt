/*
 * xournal-qt: the calculator in the real window (qt/docs/features/calculator.md).
 *
 * @license GNU GPLv2 or later
 */
#include <QClipboard>
#include <QGuiApplication>
#include <QTest>

#include "UiFixture.h"

namespace {

class CalculatorUiTest: public xqt::test::UiFixture {
protected:
    void SetUp() override {
        makeController();
        controller->newDocument();
        ASSERT_NO_FATAL_FAILURE(loadWindow({.size = QSize(1200, 860), .activate = true}));
        calc = controller->property("calculator").value<QObject*>();
        ASSERT_TRUE(calc);
        QMetaObject::invokeMethod(calc, "act", Q_ARG(QString, "reset"));  // (it is kept from one test to the next)
        QTest::keyClick(window, Qt::Key_C, Qt::ControlModifier | Qt::AltModifier);
        panel = find("calculatorPanel");
        ASSERT_TRUE(panel && waitOpened(panel, true));
    }
    void click(const QString& name) {
        QQuickItem* item = findInScene(name, true);
        ASSERT_TRUE(item) << name.toStdString();
        QTest::mouseClick(window, Qt::LeftButton, {}, sceneRect(item).center().toPoint());
    }
    QString result() const { return calc->property("place").toInt() < 0 ? calc->property("result").toString() : QString(); }
    QObject* calc = nullptr;
    QObject* panel = nullptr;
};

}  // namespace

TEST_F(CalculatorUiTest, itsKeysTheKeyboardAndATapInTheFormula) {
    for (const char* key: {"1", "plus", "3", "fraction", "4"}) {
        click(QString("calcKey_") + key);
    }
    QTest::keyClick(window, Qt::Key_Return);
    ASSERT_TRUE(until([&] { return result() == "\\frac{7}{4}"; })) << result().toStdString();
    // A tap at the start of the formula, a digit there
    QQuickItem* formula = findInScene("calculatorFormula", true);
    ASSERT_TRUE(formula);
    const QRectF r = sceneRect(formula);
    QTest::mouseClick(window, Qt::LeftButton, {}, QPointF(r.left() + 3, r.center().y()).toPoint());
    EXPECT_EQ(calc->property("place").toInt(), 0);
    QTest::keyClick(window, Qt::Key_2);
    QTest::keyClick(window, Qt::Key_Return);
    ASSERT_TRUE(until([&] { return result() == "\\frac{87}{4}"; })) << result().toStdString();
    if (qEnvironmentVariableIsSet("XQT_CALC_SHOT")) {
        click("calcKey_plus");
        click("calcKey_integral");
        click("calcKey_x");
        nextFrame();
        window->grabWindow().save(qEnvironmentVariable("XQT_CALC_SHOT"));
    }
    // A unit from its list
    click("calcKey_clear");
    click("calcKey_5");
    click("calcKey_units");
    ASSERT_TRUE(until([&] { return findInScene("calcEntry_unit:km", true) != nullptr; }));
    nextFrame();
    click("calcEntry_unit:km");
    EXPECT_FALSE(findInScene("calculatorList", true));
    QTest::keyClick(window, Qt::Key_Return);
    ASSERT_TRUE(until([&] { return result() == "5\\,\\mathrm{km}"; })) << result().toStdString();
    QTest::keyClick(window, Qt::Key_Escape);
    EXPECT_TRUE(waitOpened(panel, false));
}

TEST_F(CalculatorUiTest, theHistoryIsChosenFromAndCopied) {
    const auto calculate = [&](std::initializer_list<const char*> keys) {
        for (const char* k: keys) {
            QMetaObject::invokeMethod(calc, "press", Q_ARG(QString, QString(k)));
        }
        return until([&] { return calc->property("place").toInt() < 0; });
    };
    ASSERT_TRUE(calculate({"1", "fraction", "3", "equals"}));
    ASSERT_TRUE(calculate({"root", "8", "equals"}));
    ASSERT_TRUE(calculate({"2", "times", "ans", "equals"}));
    // The formula being entered
    const auto copyAs = [&](const char* entry) {
        click("calculatorCopy");
        QObject* menu = find("calculatorCopyMenu");
        EXPECT_TRUE(menu && waitOpened(menu, true));
        click(entry);
        EXPECT_TRUE(waitOpened(menu, false));
        return QGuiApplication::clipboard()->text();
    };
    EXPECT_EQ(copyAs("calculatorCopyResult"), QStringLiteral("4 × √(2)"));
    EXPECT_TRUE(copyAs("calculatorCopyTypst").startsWith("$2 times "));
    // The history, chosen from
    click("calculatorPastButton");
    ASSERT_TRUE(until([&] { return findInScene("calculatorEntry0", true) != nullptr; }));
    EXPECT_FALSE(findInScene("calcKey_7", true)) << "the keys give it their room";
    nextFrame();
    click("calculatorEntry0");
    click("calculatorEntry1");
    EXPECT_EQ(findInScene("calculatorTitle", true)->property("text").toString(), "2 selected");
    if (qEnvironmentVariableIsSet("XQT_CALC_PAST_SHOT")) {
        nextFrame();
        window->grabWindow().save(qEnvironmentVariable("XQT_CALC_PAST_SHOT"));
    }
    EXPECT_EQ(copyAs("calculatorCopyTypst"), "$ frac(1, 3) &= frac(1, 3) \\\n  sqrt(8) &= 2 sqrt(2) $");
    EXPECT_FALSE(findInScene("calculatorUseAgain", true)->isEnabled()) << "one at a time";
    click("calculatorEntry0");
    click("calculatorUseAgain");
    EXPECT_TRUE(findInScene("calcKey_7", true));
    EXPECT_TRUE(calc->property("formula").toString().contains("sqrt"));
    // All, removed
    click("calculatorPastButton");
    nextFrame();
    click("calculatorChooseAll");
    click("calculatorForget");
    EXPECT_TRUE(calc->property("history").toList().isEmpty());
    // Escape: first back to the keys, then closed
    QTest::keyClick(window, Qt::Key_Escape);
    EXPECT_TRUE(panel->property("visible").toBool());
    EXPECT_TRUE(findInScene("calcKey_7", true));
}

TEST_F(CalculatorUiTest, aFormulaIsPastedAndItsLettersAskedFor) {
    // By the button; what is not understood is said in the panel
    QGuiApplication::clipboard()->setText("$\\sigma = \\frac{F}{A}$ and $\\foo{3}$");
    click("calculatorPaste");
    QQuickItem* note = findInScene("calculatorNoteText", true);
    ASSERT_TRUE(note);
    EXPECT_TRUE(note->property("text").toString().contains("\\foo")) << note->property("text").toString().toStdString();
    nextFrame();
    EXPECT_TRUE(sceneRect(findInScene("calculatorKeys", true)).contains(sceneRect(note)));
    QTest::keyClick(window, Qt::Key_Return);
    ASSERT_TRUE(until([&] { return findInScene("calculatorAsking", true) != nullptr; }));
    EXPECT_EQ(calc->property("asking").toString(), "F");
    QTest::keyClick(window, Qt::Key_1);
    QTest::keyClick(window, Qt::Key_2);
    QTest::keyClick(window, Qt::Key_Return);
    ASSERT_TRUE(until([&] { return calc->property("asking").toString() == "A"; }));
    if (qEnvironmentVariableIsSet("XQT_CALC_PASTE_SHOT")) {
        nextFrame();
        window->grabWindow().save(qEnvironmentVariable("XQT_CALC_PASTE_SHOT"));
    }
    QTest::keyClick(window, Qt::Key_4);
    QTest::keyClick(window, Qt::Key_Return);
    ASSERT_TRUE(until([&] { return result() == "3"; })) << result().toStdString();
    click("calculatorNoteClose");
    EXPECT_FALSE(findInScene("calculatorNote", true));
    // By the keyboard: into the calculator, not onto the page
    QTest::keyClick(window, Qt::Key_Delete);
    QMetaObject::invokeMethod(calc, "act", Q_ARG(QString, "clear"));
    QGuiApplication::clipboard()->setText("3*4");
    QTest::keyClick(window, Qt::Key_V, Qt::ControlModifier);
    QTest::keyClick(window, Qt::Key_Return);
    ASSERT_TRUE(until([&] { return result() == "12"; })) << result().toStdString();
    // Letters from their list, for a phone
    QMetaObject::invokeMethod(calc, "act", Q_ARG(QString, "clear"));
    click("calcKey_alpha");
    click("calcKey_units");
    ASSERT_TRUE(until([&] { return findInScene("calcEntry_letter:F", true) != nullptr; }));
    nextFrame();
    if (qEnvironmentVariableIsSet("XQT_CALC_LETTERS_SHOT")) {
        window->grabWindow().save(qEnvironmentVariable("XQT_CALC_LETTERS_SHOT"));
    }
    click("calcEntry_letter:F");
    EXPECT_TRUE(calc->property("formula").toString().contains("F"));
    EXPECT_EQ(calc->property("place").toInt(), 1);
}

TEST_F(CalculatorUiTest, calcAsksInTheDisplay) {
    for (const char* k: {"alpha", "negative", "times", "2", "shift", "equals"}) {
        click(QString("calcKey_") + k);
    }
    ASSERT_TRUE(until([&] { return findInScene("calculatorAsking", true) != nullptr; }));
    EXPECT_EQ(findInScene("calculatorAsking", true)->property("tex").toString(), "A =");
    QTest::keyClick(window, Qt::Key_7);
    QTest::keyClick(window, Qt::Key_Return);
    ASSERT_TRUE(until([&] { return result() == "14"; })) << result().toStdString();
}

TEST_F(CalculatorUiTest, allOfItIsInsideItsPanelAlsoOnAPhone) {
    const auto check = [&] {
        const QRectF all = sceneRect(findInScene("calculatorKeys", true));
        for (const char* key: {"shift", "angle", "7", "clear", "equals", "0"}) {
            const QRectF k = sceneRect(findInScene(QString("calcKey_") + key, true));
            EXPECT_TRUE(all.contains(k)) << key;
            EXPECT_GE(k.height(), 32) << key;
        }
        EXPECT_GE(sceneRect(findInScene("calculatorDisplay", true)).height(), 110);
    };
    check();
    window->resize(412, 915);
    ASSERT_TRUE(until([&] { return panel->property("sheet").toBool() || window->width() == 412; }));
    wait(300);
    check();
    if (qEnvironmentVariableIsSet("XQT_CALC_PHONE_SHOT")) {
        click("calcKey_root");
        click("calcKey_2");
        nextFrame();
        window->grabWindow().save(qEnvironmentVariable("XQT_CALC_PHONE_SHOT"));
    }
}
