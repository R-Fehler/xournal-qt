/*
 * xournal-qt: the calculator in the real window (qt/docs/features/calculator.md).
 *
 * @license GNU GPLv2 or later
 */
#include <QClipboard>
#include <QFile>
#include <QGuiApplication>
#include <QTemporaryDir>
#include <QTest>

#include "Calculator.h"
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
        QMetaObject::invokeMethod(controller->property("settings").value<QObject*>(), "resetLayoutChoices");
        QTest::keyClick(window, Qt::Key_C, Qt::ControlModifier | Qt::AltModifier);
        panel = find("calculatorPanel");
        ASSERT_TRUE(panel && waitOpened(panel, true));
    }
    void click(const QString& name) {
        QQuickItem* item = findInScene(name, true);
        ASSERT_TRUE(item) << name.toStdString();
        // (what has just been shown gets its place with the next layout)
        for (QRectF at; at != sceneRect(item);) {
            at = sceneRect(item);
            wait(30);
            item = findInScene(name, true);  // (a list may have made it anew)
            ASSERT_TRUE(item) << name.toStdString();
        }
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

TEST_F(CalculatorUiTest, itIsSizedAndHasFewerKeysWhenSmall) {
    const auto stage = [&] { return panel->property("stage").toString(); };
    const auto shot = [&](const char* name) {
        if (qEnvironmentVariableIsSet("XQT_CALC_SIZES")) {
            nextFrame();
            window->grabWindow().save(qEnvironmentVariable("XQT_CALC_SIZES") + name);
        }
    };
    const auto drag = [&](const char* grip, QPoint by) {
        const QPoint from = sceneRect(findInScene(grip, true)).center().toPoint();
        QTest::mousePress(window, Qt::LeftButton, {}, from);
        for (int i = 1; i <= 8; ++i) {
            QTest::mouseMove(window, from + by * i / 8);
            wait(5);
        }
        QTest::mouseRelease(window, Qt::LeftButton, {}, from + by);
        nextFrame();
    };
    EXPECT_EQ(stage(), "full");
    const double width = panel->property("width").toDouble();
    const double first = panel->property("height").toDouble();
    EXPECT_FALSE(findInScene("calculatorFirstSize", true)) << "nothing to go back to";
    const double right = panel->property("x").toDouble() + width;
    drag("calculatorSizeDownLeft", {-120, 0});
    EXPECT_NEAR(panel->property("width").toDouble(), width + 120, 4);
    EXPECT_NEAR(panel->property("x").toDouble() + panel->property("width").toDouble(), right, 2) << "its other side stays";
    EXPECT_EQ(stage(), "full");
    shot("full.png");
    drag("calculatorSizeRight", {-60, 0});
    EXPECT_NEAR(panel->property("x").toDouble() + panel->property("width").toDouble(), right - 60, 4);
    // Every key and every formula on whole pixels
    for (const char* key: {"x", "sin", "7", "times", "equals"}) {
        const QRectF r = sceneRect(findInScene(QString("calcKey_") + key, true));
        EXPECT_EQ(r, QRectF(r.toRect())) << key;
    }
    // Smaller: the numbers, at last only the display
    const double height = panel->property("height").toDouble();
    drag("calculatorSizeDown", {0, static_cast<int>(420 - height)});
    EXPECT_EQ(stage(), "simple");
    EXPECT_FALSE(findInScene("calcKey_sin", true));
    EXPECT_TRUE(findInScene("calcKey_form", true)) << "every key of the simple one is a real key";
    EXPECT_FALSE(findInScene("calcKey_undefined", true));
    for (const char* key: {"1", "divide", "open", "2", "plus", "6", "close", "equals"}) {
        click(QString("calcKey_") + key);
    }
    ASSERT_TRUE(until([&] { return result() == "\\frac{1}{8}"; })) << result().toStdString();
    shot("simple.png");
    drag("calculatorSizeDown", {0, -230});
    EXPECT_EQ(stage(), "mini");
    EXPECT_FALSE(findInScene("calcKey_7", true));
    QTest::keyClick(window, Qt::Key_7);
    QTest::keyClick(window, Qt::Key_Asterisk, Qt::ShiftModifier);
    QTest::keyClick(window, Qt::Key_6);
    QTest::keyClick(window, Qt::Key_Return);
    ASSERT_TRUE(until([&] { return result() == "42"; })) << result().toStdString();
    shot("mini.png");
    // It is kept, and the button goes through the stages
    const double mini = panel->property("height").toDouble();
    QMetaObject::invokeMethod(panel, "close");
    ASSERT_TRUE(waitOpened(panel, false));
    QTest::keyClick(window, Qt::Key_C, Qt::ControlModifier | Qt::AltModifier);
    ASSERT_TRUE(waitOpened(panel, true));
    EXPECT_EQ(stage(), "mini");
    EXPECT_EQ(panel->property("height").toDouble(), mini);
    nextFrame();
    click("calculatorStage");
    EXPECT_EQ(stage(), "full");
    EXPECT_NEAR(panel->property("width").toDouble(), width + 60, 5) << "each stage has its size";
    nextFrame();
    // Back to the first size, each stage by itself
    click("calculatorFirstSize");
    nextFrame();
    EXPECT_EQ(panel->property("width").toDouble(), width);
    EXPECT_EQ(panel->property("height").toDouble(), first);
    EXPECT_FALSE(findInScene("calculatorFirstSize", true));
    click("calculatorStage");
    EXPECT_EQ(stage(), "simple");
    nextFrame();
    const double simple = panel->property("height").toDouble();
    drag("calculatorSizeDownLeft", {200, 10});
    EXPECT_EQ(stage(), "simple");
    ASSERT_NE(panel->property("height").toDouble(), simple);
    for (const char* button: {"calculatorFirstSize", "calculatorClose"}) {
        const QRectF b = sceneRect(findInScene(button, true));
        const double x = panel->property("x").toDouble();
        EXPECT_GE(b.left(), x) << button << " at the smallest width";
        EXPECT_LE(b.right(), x + panel->property("width").toDouble()) << button;
    }
    shot("narrow.png");
    click("calculatorFirstSize");
    nextFrame();
    EXPECT_NEAR(panel->property("height").toDouble(), simple, 80);
    EXPECT_FALSE(findInScene("calculatorFirstSize", true));
}

TEST_F(CalculatorUiTest, itsButtonIsThereInEveryMode) {
    QMetaObject::invokeMethod(panel, "close");
    ASSERT_TRUE(waitOpened(panel, false));
    window->resize(1920, 1200);
    nextFrame();
    const auto opens = [&](const char* mode) {
        ASSERT_TRUE(until([&] { return findInScene("calculatorButton", true) != nullptr; })) << mode;
        nextFrame();
        click("calculatorButton");
        ASSERT_TRUE(waitOpened(panel, true)) << mode;
        click("calculatorButton");
        ASSERT_TRUE(waitOpened(panel, false)) << mode;
    };
    opens("ink");
    QObject* modes = window->property("modes").value<QObject*>();
    ASSERT_TRUE(modes);
    for (const char* mode: {"text", "read", "ink"}) {
        QMetaObject::invokeMethod(modes, "setDocMode", Q_ARG(QVariant, QString(mode)));
        ASSERT_TRUE(until([&] { return modes->property("docMode").toString() == mode; })) << mode;
        opens(mode);
    }
    // A Markdown file, which has no tools beside it while it is written
    QTemporaryDir dir;
    QFile f(dir.filePath("notes.md"));
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write("# Notes\n");
    f.close();
    ASSERT_TRUE(controller->openFile(QUrl::fromLocalFile(f.fileName())));
    ASSERT_TRUE(until([&] { return controller->property("textDocument").toString() == "markdown"; }));
    opens("a text file");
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

TEST_F(CalculatorUiTest, proIsALineOfTextWithItsResultsAndAllFunctions) {
    click("calculatorPro");
    ASSERT_TRUE(until([&] { return findInScene("calculatorProField", true) != nullptr; }));
    EXPECT_FALSE(findInScene("calcKey_7", true));
    QQuickItem* field = findInScene("calculatorProField", true);
    ASSERT_TRUE(until([&] { return field->hasActiveFocus(); }));
    QObject* pro = calc->property("pro").value<QObject*>();
    const auto typed = [&](const QString& text) {
        for (const QChar c: text) {
            QTest::keyClick(window, c.toLatin1());
        }
    };
    // A suggestion, taken with Tab; its values are named
    typed("integ");
    ASSERT_TRUE(until([&] { return findInScene("calculatorProWord_integrate", true) != nullptr; }));
    QTest::keyClick(window, Qt::Key_Tab);
    EXPECT_EQ(field->property("text"), "integrate()");
    ASSERT_TRUE(until([&] { return findInScene("calculatorProSignature", true) && findInScene("calculatorProSignature", true)->property("text").toString().startsWith("integrate("); }));
    typed("x^2");
    QTest::keyClick(window, Qt::Key_Return);
    ASSERT_TRUE(until([&] { return pro->property("entries").toList().size() == 1; }));
    EXPECT_EQ(field->property("text"), "");
    ASSERT_TRUE(until([&] { return findInScene("calculatorProResult0", true) != nullptr; }));
    // The line before again
    QTest::keyClick(window, Qt::Key_Up);
    EXPECT_EQ(field->property("text"), "integrate(x^2)");
    QTest::keyClick(window, Qt::Key_Escape);
    EXPECT_EQ(field->property("text"), "");
    // What was being typed comes back
    typed("12");
    QTest::keyClick(window, Qt::Key_Up);
    QTest::keyClick(window, Qt::Key_Down);
    EXPECT_EQ(field->property("text"), "12");
    // Long: it wraps, and the line grows; the letters are not larger in a wider panel
    const qreal one = field->property("contentHeight").toReal();
    QMetaObject::invokeMethod(field, "insert", Q_ARG(int, 2), Q_ARG(QString, QString(" + 1234567890").repeated(14)));
    ASSERT_TRUE(until([&] { return field->property("contentHeight").toReal() > 1.9 * one; }))
            << one << " " << field->property("contentHeight").toReal() << " " << field->width() << " " << field->property("text").toString().toStdString();
    EXPECT_LE(field->property("contentWidth").toReal(), field->width());
    QTest::keyClick(window, Qt::Key_Up);
    EXPECT_TRUE(field->property("text").toString().startsWith("12 + ")) << "Up inside a text of several lines moves in it";
    if (qEnvironmentVariableIsSet("XQT_CALC_PRO_LONG_SHOT")) {
        wait(300);
        window->grabWindow().save(qEnvironmentVariable("XQT_CALC_PRO_LONG_SHOT"));
    }
    EXPECT_GT(panel->property("width").toReal(), 1.25 * panel->property("height").toReal());
    field->setProperty("text", "");
    // Two lines: one after the other
    typed("k:=3");
    QTest::keyClick(window, Qt::Key_Return, Qt::ShiftModifier);
    typed("2k+1");
    QTest::keyClick(window, Qt::Key_Return);
    ASSERT_TRUE(until([&] { return pro->property("entries").toList().size() == 3; }));
    EXPECT_EQ(pro->property("entries").toList()[2].toMap()["result"], "= 7");
    for (const char* e: {"[1 2; 3 4]^-1", "x^2 - 5x + 6 = 0", "foo(3)+)", "F := 12 kN", "F/(20 mm^2) to MPa"}) {
        QMetaObject::invokeMethod(pro, "enter", Q_ARG(QString, e));
    }
    ASSERT_TRUE(until([&] { return pro->property("entries").toList().size() == 8; }));
    if (qEnvironmentVariableIsSet("XQT_CALC_PRO_SHOT")) {
        wait(400);
        window->grabWindow().save(qEnvironmentVariable("XQT_CALC_PRO_SHOT"));
    }
    // All functions: found by their title, a tap writes one
    click("calculatorProList");
    ASSERT_TRUE(until([&] { return findInScene("calculatorProSearch", true) && findInScene("calculatorProSearch", true)->hasActiveFocus(); }));
    typed("standard dev");
    ASSERT_TRUE(until([&] { return findInScene("calculatorProName_stdev", true) != nullptr; }));
    if (qEnvironmentVariableIsSet("XQT_CALC_PRO_LIST_SHOT")) {
        wait(300);
        window->grabWindow().save(qEnvironmentVariable("XQT_CALC_PRO_LIST_SHOT"));
    }
    click("calculatorProName_stdev");
    EXPECT_EQ(field->property("text"), "stdev()");
    // Units, the rare ones by a switch; apart from the number before
    field->setProperty("text", "5");
    field->setProperty("cursorPosition", 1);
    click("calculatorProList");
    click("calculatorProKind_units");
    findInScene("calculatorProSearch", true)->setProperty("text", "length");
    ASSERT_TRUE(until([&] { return findInScene("calculatorProName_ft", true) != nullptr; }));
    QQuickItem* names = findInScene("calculatorProNames", true);
    const int common = names->property("count").toInt();
    if (qEnvironmentVariableIsSet("XQT_CALC_PRO_UNITS_SHOT")) {
        wait(300);
        window->grabWindow().save(qEnvironmentVariable("XQT_CALC_PRO_UNITS_SHOT"));
    }
    click("calculatorProRare");
    ASSERT_TRUE(until([&] { return names->property("count").toInt() > common; }));
    click("calculatorProRare");
    ASSERT_TRUE(until([&] { return names->property("count").toInt() == common; }));
    click("calculatorProName_ft");
    EXPECT_EQ(field->property("text"), "5 ft");
    // What is defined: named above the results, listed, forgotten; the results cleared and back
    field->setProperty("text", "F := 12 kN\nf(x) := x^2 + 1");
    click("calculatorProEnter");
    ASSERT_TRUE(until([&] { return findInScene("calculatorProDefined", true) && findInScene("calculatorProDefined", true)->property("text").toString().contains("f()"); }));
    if (qEnvironmentVariableIsSet("XQT_CALC_PRO_STATE_SHOT")) {
        wait(300);
        window->grabWindow().save(qEnvironmentVariable("XQT_CALC_PRO_STATE_SHOT"));
    }
    click("calculatorProDefined");
    ASSERT_TRUE(until([&] { return findInScene("calculatorProDefined_F", true) != nullptr; }));
    if (qEnvironmentVariableIsSet("XQT_CALC_PRO_DEFINED_SHOT")) {
        wait(300);
        window->grabWindow().save(qEnvironmentVariable("XQT_CALC_PRO_DEFINED_SHOT"));
    }
    QQuickItem* list = findInScene("calculatorProDefinedList", true);  // (hidden once it is empty)
    const int defined = list->property("count").toInt();
    click("calculatorProForget_F");
    ASSERT_TRUE(until([&] { return list->property("count").toInt() == defined - 1; }));
    click("calculatorProForgetAll");
    wait(100);
    EXPECT_EQ(list->property("count").toInt(), defined - 1) << "asks once more";
    click("calculatorProForgetAll");
    ASSERT_TRUE(until([&] { return list->property("count").toInt() == 0; }));
    click("calculatorProList");
    QQuickItem* results = findInScene("calculatorProResults", true);
    const int before = results->property("count").toInt();
    ASSERT_GT(before, 1);
    click("calculatorProClear");
    ASSERT_TRUE(until([&] { return results->property("count").toInt() == 0; }));
    click("calculatorProClear");
    ASSERT_TRUE(until([&] { return results->property("count").toInt() == before; }));
    // Back to the keys; it is remembered
    click("calculatorPro");
    ASSERT_TRUE(until([&] { return findInScene("calcKey_7", true) != nullptr; }));
}

TEST_F(CalculatorUiTest, theKeysAndProShareTheirHistoryAndWhatIsDefined) {
    auto* pro = calc->property("pro").value<QObject*>();
    for (const char* text: {"F := 12 kN", "f(x) := x^2 + 1", "mean(1; 2; 6)", "foo(1)"}) {
        QMetaObject::invokeMethod(pro, "enter", Q_ARG(QString, QString(text)));
    }
    ASSERT_TRUE(until([&] { return pro->property("entries").toList().size() == 4 && !pro->property("busy").toBool(); }));
    // On the keys: all that has a result, what is defined above it
    click("calculatorPastButton");
    ASSERT_TRUE(until([&] { return findInScene("calculatorEntry2", true) != nullptr; }));
    EXPECT_EQ(findInScene("calculatorEntry3", true), nullptr);
    QQuickItem* names = findInScene("calculatorAllDefined", true);
    ASSERT_NE(names, nullptr);
    EXPECT_TRUE(names->property("text").toString().contains("F, f()")) << names->property("text").toString().toStdString();
    if (qEnvironmentVariableIsSet("XQT_CALC_SHARED_SHOT")) {
        window->grabWindow().save(qEnvironmentVariable("XQT_CALC_SHARED_SHOT") + "history.png");
    }
    click("calculatorAllDefined");
    ASSERT_TRUE(until([&] { return findInScene("calculatorAllDefined_f", true) != nullptr; }));
    if (qEnvironmentVariableIsSet("XQT_CALC_SHARED_SHOT")) {
        window->grabWindow().save(qEnvironmentVariable("XQT_CALC_SHARED_SHOT") + "defined.png");
    }
    // A tap puts it in the formula
    click("calculatorAllDefined_f");
    ASSERT_TRUE(until([&] { return findInScene("calcKey_3", true) != nullptr; }));
    QMetaObject::invokeMethod(calc, "act", Q_ARG(QString, "digit:3"));
    QMetaObject::invokeMethod(calc, "act", Q_ARG(QString, "close"));
    QMetaObject::invokeMethod(calc, "act", Q_ARG(QString, "equals"));
    ASSERT_TRUE(until([&] { return calc->property("result").toString() == "10" && calc->property("place").toInt() < 0; }));
    // The letters: what is defined first
    QMetaObject::invokeMethod(calc, "act", Q_ARG(QString, "list:letters"));
    ASSERT_TRUE(until([&] { return findInScene("calcEntry_own:f", true) != nullptr; }));
    if (qEnvironmentVariableIsSet("XQT_CALC_SHARED_SHOT")) {
        QTest::qWait(100);
        window->grabWindow().save(qEnvironmentVariable("XQT_CALC_SHARED_SHOT") + "letters.png");
    }
    click("calcEntry_letter:F");
    // In Pro: the keys' calculation as a line of Pro
    click("calculatorPro");
    ASSERT_TRUE(until([&] { return findInScene("calculatorProResult4", true) != nullptr; }));
    click("calculatorProEntry4");
    ASSERT_TRUE(until([&] { return findInScene("calculatorProField", true)->property("text").toString() == "f(3)"; }));
    // Cleared in one, cleared in both; it comes back in the other
    click("calculatorProClear");
    click("calculatorPro");
    ASSERT_TRUE(until([&] { return calc->property("history").toList().isEmpty(); }));
    click("calculatorPastButton");
    click("calculatorAllClear");
    EXPECT_TRUE(until([&] { return calc->property("history").toList().size() == 4; }));
    // A bar beside it as soon as there is more than fits
    EXPECT_FALSE(find("calculatorAllPastBar")->property("visible").toBool());
    for (int i = 0; i < 16; ++i) {
        QMetaObject::invokeMethod(pro, "enter", Q_ARG(QString, QString("%1 + 1").arg(i)));
    }
    ASSERT_TRUE(until([&] { return calc->property("history").toList().size() == 20; }));
    EXPECT_TRUE(until([&] { return find("calculatorAllPastBar")->property("visible").toBool(); }));
    if (qEnvironmentVariableIsSet("XQT_CALC_SHARED_SHOT")) {
        wait(200);
        window->grabWindow().save(qEnvironmentVariable("XQT_CALC_SHARED_SHOT") + "long.png");
    }
    click("calculatorPastButton");
    EXPECT_TRUE(until([&] { return find("calculatorHistoryBar")->property("visible").toBool(); }));
    if (qEnvironmentVariableIsSet("XQT_CALC_SHARED_SHOT")) {
        wait(200);
        window->grabWindow().save(qEnvironmentVariable("XQT_CALC_SHARED_SHOT") + "bar.png");
    }
}

TEST_F(CalculatorUiTest, aDocumentsValuesAreChosenAboveTheDisplay) {
    auto* calculator = qobject_cast<xqt::calc::Calculator*>(calc);
    EXPECT_EQ(findInScene("calculatorSession0", true), nullptr) << "nothing to choose";
    auto notes = std::make_unique<xqt::calc::Session>("notes.md");
    calculator->offer(notes.get());
    ASSERT_TRUE(until([&] { return findInScene("calculatorSession1", true) != nullptr; }));
    click("calculatorSession1");
    EXPECT_EQ(calculator->currentSession(), notes.get());
    if (qEnvironmentVariableIsSet("XQT_CALC_SHARED_SHOT")) {
        wait(200);
        window->grabWindow().save(qEnvironmentVariable("XQT_CALC_SHARED_SHOT") + "sessions.png");
    }
    // (the keys are still inside the panel)
    QQuickItem* equals = findInScene("calcKey_equals", true);
    QQuickItem* pad = findInScene("calculatorKeys", true);
    ASSERT_TRUE(equals && pad);
    EXPECT_LE(sceneRect(equals).bottom(), sceneRect(pad).bottom());
    notes.reset();
    EXPECT_TRUE(until([&] { return findInScene("calculatorSession0", true) == nullptr; }));
}
