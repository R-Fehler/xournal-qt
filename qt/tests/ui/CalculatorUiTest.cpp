/*
 * xournal-qt: the calculator in the real window (qt/docs/features/calculator.md).
 *
 * @license GNU GPLv2 or later
 */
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
