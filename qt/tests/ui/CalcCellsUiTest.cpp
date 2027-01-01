/*
 * xournal-qt: calculating cells in the real window (qt/docs/features/calc-cells.md): `.md` files on their pages and as their
 * source, Markdown boxes, and what goes from and to the calculator. XQT_CELL_SHOTS=<folder>: pictures.
 *
 * @license GNU GPLv2 or later
 */
#include <iostream>
#include <random>

#include <QClipboard>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QTemporaryDir>
#include <QTest>
#include <poppler.h>

#include "Calculator.h"
#include "CalcSession.h"
#include "CalcSheet.h"
#include <QClipboard>
#include <QGuiApplication>

#include <QTextDocument>

#include "CanvasPage.h"
#include "app/CellSuggestions.h"
#include "control/ToolHandler.h"
#include "editor/SourceEdit.h"
#include "plugins/CellScript.h"
#include "CanvasView.h"
#include "CellTexts.h"
#include "CellsControl.h"
#include "MarkdownEditor.h"
#include "MarkdownSession.h"
#include "MdCells.h"
#include "UiFixture.h"
#include "canvas/ViewController.h"
#include "markdown/MdBox.h"
#include "markdown/MdImages.h"
#include "control/layer/LayerController.h"
#include "model/Document.h"
#include "model/Layer.h"
#include "model/Text.h"
#include "model/XojPage.h"
#include "session/AppContext.h"
#include "session/DocumentImages.h"
#include "session/DocumentMode.h"
#include "session/DocumentSession.h"
#include "model/MarkdownText.h"
#include "session/TextDocument.h"
#include "session/TextFile.h"
#include "util/Matrix.h"
#include "shell/TabManager.h"
#include "support/TestSupport.h"

using namespace xqt;

namespace {

const std::string CELL = "```calc\nF = 12 kN\nA = 20 mm^2\nsigma = F / A\n```\n";

class CalcCellsUiTest: public xqt::test::UiFixture {
protected:
    void SetUp() override { ASSERT_TRUE(tmp.isValid()); }
    void open(const std::string& bytes, QSize size = {1200, 860}) {
        file = fs::path(tmp.path().toStdString()) / "Library" / "beam.md";
        test::writeFile(file, bytes);
        makeController();
        controller->setLibraryRoot(file.parent_path());
        ASSERT_NO_FATAL_FAILURE(loadWindow({.size = size, .activate = true}));
        calc = qobject_cast<calc::Calculator*>(controller->property("calculator").value<QObject*>());
        ASSERT_TRUE(calc);
        calc->act("reset");
        ASSERT_TRUE(controller->openPath(test::qstr(file)));
        ASSERT_TRUE(until([&] { return controller->tabManager().currentSession() && session().textFile(); }));
        cells = controller->property("cells").value<QObject*>();
        ASSERT_TRUE(cells);
        wait(100);
    }
    /// Writing on the pages, the cursor behind `after`
    void writeAt(const std::string& after) {
        ASSERT_TRUE(view().ensureTextEditor());
        window->findChild<QQuickItem*>("canvas")->forceActiveFocus();
        const size_t at = editor().text().find(after);
        ASSERT_NE(at, std::string::npos) << editor().text();
        editor().setCursorPosition(at + after.size());
    }
    void source() {
        controller->setProperty("textSource", true);
        ASSERT_TRUE(until([&] { return area() != nullptr; }));
        area()->forceActiveFocus();
    }
    void sourceAt(const std::string& after) {
        const std::string t = text();
        const size_t at = t.find(after);
        ASSERT_NE(at, std::string::npos) << t;
        area()->setProperty("cursorPosition", QString::fromStdString(t.substr(0, at + after.size())).size());
    }
    std::string text() const { return session().currentText(); }
    static bool has(const std::string& s, const std::string& what) { return s.find(what) != std::string::npos; }
    bool comes(const std::string& what) {
        return until([&] { return has(text(), what); }, 15000) || (ADD_FAILURE() << what << "\n---\n" << text(), false);
    }
    /// Nothing is being calculated any more
    void settled() { wait(900); }
    QVariantMap cell() const { return cells->property("cell").toMap(); }
    MarkdownEditor& editor() const { return *view().getMarkdownEditor(); }
    QQuickItem* area() const { return findItem("textArea", true); }
    DocumentSession& session() const { return *controller->tabManager().currentSession(); }
    CanvasView& view() const { return *controller->tabManager().currentView(); }
    void write(const char* words) {
        for (const char* c = words; *c; ++c) {
            *c == '\n' ? key(Qt::Key_Return) : QTest::keyClick(window, *c);
        }
    }
    void clickOn(const QString& name) {
        QQuickItem* item = findInScene(name, true);
        ASSERT_TRUE(item) << name.toStdString();
        nextFrame();
        click(item);
    }
    void shot(const QString& name) {
        if (const QString folder = qEnvironmentVariable("XQT_CELL_SHOTS"); !folder.isEmpty()) {
            wait(500);
            window->grabWindow().save(folder + "/" + name + ".png");
        }
    }
    QTemporaryDir tmp;
    fs::path file;
    calc::Calculator* calc = nullptr;
    QObject* cells = nullptr;
};

}  // namespace

// --- on the pages ----------------------------------------------------------------------------------------------------------

TEST_F(CalcCellsUiTest, resultsStandBelowTheCell) {
    ASSERT_NO_FATAL_FAILURE(open("# Beam\n\n" + CELL + "\nText below.\n"));
    settled();
    EXPECT_FALSE(session().isModified()) << "only looked at";
    EXPECT_FALSE(has(text(), "xqt:result"));
    ASSERT_NO_FATAL_FAILURE(writeAt("sigma = F / A"));
    ASSERT_TRUE(comes("\\frac{F}{A} = 600\\,\\mathrm{MPa}"));
    EXPECT_TRUE(session().isModified());
    EXPECT_EQ(cell()["language"].toString(), "calc");
    EXPECT_EQ(cell()["problem"].toString(), "");
    shot("cell-desktop");
    // The file has them, and opened again there is nothing to do
    ASSERT_TRUE(controller->save());
    const std::string saved = test::readFile(file);
    EXPECT_TRUE(has(saved, "```\n\n<!-- xqt:result ")) << saved;
    EXPECT_TRUE(has(saved, "<!-- /xqt:result -->\n\nText below.\n")) << saved;
    ASSERT_NO_FATAL_FAILURE(writeAt("Text"));
    settled();
    EXPECT_FALSE(session().isModified()) << text();
}

TEST_F(CalcCellsUiTest, typingIsOneStepWithItsResults) {
    ASSERT_NO_FATAL_FAILURE(open(CELL + "\nText below.\n"));
    ASSERT_NO_FATAL_FAILURE(writeAt("F = 12"));
    ASSERT_TRUE(comes("= 600\\,"));
    const std::string before = text();
    const size_t at = editor().cursorPosition();
    write("0");
    ASSERT_TRUE(comes("= 6\\,\\mathrm{GPa}"));
    const std::string after = text();
    EXPECT_EQ(editor().cursorPosition(), at + 1) << "the cursor stays behind what was typed";
    editor().undo();
    EXPECT_EQ(text(), before) << "one step takes both back";
    EXPECT_EQ(editor().cursorPosition(), at);
    settled();
    EXPECT_EQ(text(), before);
    editor().redo();
    EXPECT_EQ(text(), after);
    EXPECT_EQ(editor().cursorPosition(), at + 1);
    editor().undo();
    settled();
    // Still written on: the letters after the results came belong to the same word
    write("3");
    ASSERT_TRUE(comes("= 6.15\\,"));
    write("4");
    ASSERT_TRUE(comes("= 61.7\\,"));
    editor().undo();
    EXPECT_EQ(text(), before);
}

TEST_F(CalcCellsUiTest, aSelectionAndTheViewStay) {
    std::string many;
    for (int i = 0; i < 60; ++i) {
        many += "Line " + std::to_string(i) + "\n\n";
    }
    ASSERT_NO_FATAL_FAILURE(open(CELL + "\n" + many + "```calc\nb = F * 2\n```\n\n" + many));
    ASSERT_NO_FATAL_FAILURE(writeAt("b = F"));
    const std::string t = editor().text();
    const size_t at = t.find("F * 2");
    editor().setCursorPosition(at);
    for (int i = 0; i < 5; ++i) {
        key(Qt::Key_Right, Qt::ShiftModifier);
    }
    auto* canvas = window->findChild<QQuickItem*>("canvas");
    const auto y = [&] { return canvas->inputMethodQuery(Qt::ImCursorRectangle).toRectF().y(); };
    const double before = y();
    // (both cells get their results: the first one's push the second down)
    ASSERT_TRUE(comes("= 24\\,\\mathrm{kN}"));
    ASSERT_TRUE(comes("= 600\\,"));
    const std::string now = editor().text();
    const size_t from = std::min(editor().cursorPosition(), editor().anchorPosition()), to = std::max(editor().cursorPosition(), editor().anchorPosition());
    EXPECT_EQ(now.substr(from, to - from), "F * 2");
    EXPECT_GT(from, at);
    EXPECT_NEAR(y(), before, 2) << "the line is where it was on the screen";
}

TEST_F(CalcCellsUiTest, whatIsWrittenByHandStays) {
    ASSERT_NO_FATAL_FAILURE(open(CELL + "\nMy text.\n"));
    ASSERT_NO_FATAL_FAILURE(writeAt("sigma = F / A"));
    ASSERT_TRUE(comes("= 600\\,"));
    ASSERT_NO_FATAL_FAILURE(writeAt("= 600"));
    write("7");  // …in the output
    EXPECT_TRUE(until([&] { return cell()["changed"].toBool(); }));
    ASSERT_NO_FATAL_FAILURE(writeAt("F = 12"));
    write("0");
    settled();
    EXPECT_TRUE(has(text(), "= 6007\\,")) << text();
    EXPECT_FALSE(has(text(), "GPa"));
    ASSERT_TRUE(findInScene("cellWriteAnew", true));
    shot("cell-changed");
    ASSERT_NO_FATAL_FAILURE(clickOn("cellWriteAnew"));
    ASSERT_TRUE(comes("= 6\\,\\mathrm{GPa}"));
    EXPECT_TRUE(has(text(), "= 6007\\,")) << "now ordinary text";
    EXPECT_FALSE(cell()["changed"].toBool());
    EXPECT_EQ(md::cells::find(text()).at(0).output, md::cells::Cell::Output::Ours);
    EXPECT_LT(text().find("GPa"), text().find("6007"));
}

TEST_F(CalcCellsUiTest, aMistakeIsSaidAtItsLine) {
    ASSERT_NO_FATAL_FAILURE(open("```calc\nF = 12 kN\ns = F / \nb = 2\n```\n"));
    ASSERT_NO_FATAL_FAILURE(writeAt("s = F / "));
    write("Q");
    EXPECT_TRUE(until([&] { return cell()["problem"].toString().contains("Q"); })) << cell()["problem"].toString().toStdString();
    EXPECT_EQ(cell()["line"].toInt(), 2);
    ASSERT_TRUE(comes("\\textcolor{red}{Q=\\,?}"));
    EXPECT_TRUE(findInScene("cellMessage", true));
    shot("cell-problem");
    key(Qt::Key_Backspace);
    write("3");
    ASSERT_TRUE(comes("= 4\\,\\mathrm{kN}"));
    EXPECT_TRUE(until([&] { return cell()["problem"].toString().isEmpty(); }));
}

TEST_F(CalcCellsUiTest, aUnitInPlaceOfAValueIsSaid) {
    ASSERT_NO_FATAL_FAILURE(open("```calc\nm = 5 kg\ng = 9.81 m/s^2\nW = m * g\n```\n"));
    ASSERT_NO_FATAL_FAILURE(writeAt("9.81 m/s^2"));
    ASSERT_TRUE(comes("= 49.05\\,\\mathrm{N}"));
    EXPECT_TRUE(until([&] { return cell()["note"].toString().contains("3 * m"); })) << cell()["note"].toString().toStdString();
    EXPECT_TRUE(cell()["note"].toString().contains("2")) << "the line";
    EXPECT_EQ(cell()["problem"].toString(), "");
    ASSERT_TRUE(findInScene("cellMessage", true));
    shot("cell-unit-note");
}

TEST_F(CalcCellsUiTest, savedAtOnceTheResultsAreInTheFile) {
    ASSERT_NO_FATAL_FAILURE(open(CELL));
    ASSERT_NO_FATAL_FAILURE(writeAt("F = 12"));
    write("0");
    ASSERT_TRUE(controller->save());
    EXPECT_TRUE(has(test::readFile(file), "= 6\\,\\mathrm{GPa}")) << test::readFile(file);
    EXPECT_FALSE(session().isModified());
}

TEST_F(CalcCellsUiTest, toBeReadNothingIsWritten) {
    ASSERT_NO_FATAL_FAILURE(open(CELL));
    window->setProperty("readOnly", true);
    wait(100);
    QTest::mouseClick(window, Qt::LeftButton, {}, onPage(100, 100));
    settled();
    EXPECT_FALSE(session().isModified());
    EXPECT_FALSE(cells->property("writing").toBool());
    EXPECT_FALSE(findInScene("cellPill", true));
}

// --- as its source -----------------------------------------------------------------------------------------------------------

TEST_F(CalcCellsUiTest, inTheSourceToo) {
    ASSERT_NO_FATAL_FAILURE(open("Größe\n\n" + CELL + "\nText below.\n"));
    ASSERT_NO_FATAL_FAILURE(source());
    ASSERT_TRUE(comes("= 600\\,"));
    ASSERT_NO_FATAL_FAILURE(sourceAt("F = 12"));
    const std::string before = text();
    const int at = area()->property("cursorPosition").toInt();
    write("0");
    ASSERT_TRUE(comes("= 6\\,\\mathrm{GPa}"));
    const std::string after = text();
    EXPECT_EQ(area()->property("cursorPosition").toInt(), at + 1);
    EXPECT_TRUE(until([&] { return findInScene("cellPill", true) != nullptr; }));
    shot("cell-source");
    key(Qt::Key_Z, Qt::ControlModifier);
    EXPECT_EQ(text(), before) << "one step takes both back";
    settled();
    EXPECT_EQ(text(), before);
    key(Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
    EXPECT_EQ(text(), after);
    EXPECT_EQ(area()->property("cursorPosition").toInt(), at + 1) << "not at the results";
}

/// The source as the pages (CellTextsUiTest.writtenAtRandom…): the results are right, and taking back all of it is the text from before
TEST_F(CalcCellsUiTest, inTheSourceWrittenAtRandom) {
    const int rounds = std::max(15, qEnvironmentVariableIntValue("XQT_CELL_ROUNDS"));
    const std::string start = "mine 1\r\n\r\n```calc\r\np = 7\r\nq = p^2\r\n```\r\nmine 2\r\n\r\n~~~calc\r\nq + p\r\n~~~\r\n\r\n> ```calc\r\n> mine 3\r\n> ```\r\n\r\n````calc\r\ns = q\r\n````";
    ASSERT_NO_FATAL_FAILURE(open(start));
    ASSERT_NO_FATAL_FAILURE(source());
    settled();
    std::mt19937 random(5);
    const std::vector<std::string> places{"p = 7", "q = p^2", "q + p", "s = q", "mine 1", "mine 2", "mine 3"};
    for (int round = 0; round < rounds; ++round) {
        const std::string& at = places[random() % places.size()];
        if (random() % 3 == 0 && has(text(), at)) {
            ASSERT_NO_FATAL_FAILURE(sourceAt(at));
        }
        switch (random() % 8) {
            case 0: write("1"); break;
            case 1: write("\nk = p"); break;
            case 2: write(" + 2"); break;
            case 3: key(Qt::Key_Z, Qt::ControlModifier); break;
            case 4: key(Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier); break;
            case 5: key(Qt::Key_Backspace); break;
            default: wait(static_cast<int>(random() % 500)); break;
        }
    }
    write("0");
    std::string wrong;
    const auto asCalculated = [&] {
        const auto found = md::cells::find(text());
        std::vector<std::string> codes;
        for (const md::cells::Cell& c: found) {
            codes.push_back(c.code);
        }
        calc::Sheet fresh;
        fresh.setCells(codes);
        wrong = fresh.finish(20000) ? "" : "it takes too long";
        for (size_t i = 0; wrong.empty() && i < found.size(); ++i) {
            // (a changed one: the cursor was in it, it is the user's now)
            if (found[i].output != md::cells::Cell::Output::Changed && found[i].body != fresh.cells()[i].output) {
                wrong = found[i].body + "\n--- and not\n" + fresh.cells()[i].output;
            }
        }
        return wrong.empty();
    };
    EXPECT_TRUE(until(asCalculated, 15000)) << wrong << "\n---\n" << text();
    settled();
    const std::string now = text();
    const auto all = [&](Qt::KeyboardModifiers with) {
        for (std::string before; before != text();) {
            before = text();
            key(Qt::Key_Z, with);
        }
    };
    all(Qt::ControlModifier);
    std::string first = start;
    std::erase(first, '\r');
    EXPECT_EQ(text(), first);
    all(Qt::ControlModifier | Qt::ShiftModifier);
    EXPECT_EQ(text(), now);
    // The line breaks of the file are as they were, those of the results too
    ASSERT_TRUE(controller->save());
    std::string saved = test::readFile(file);
    EXPECT_EQ(std::count(saved.begin(), saved.end(), '\r'), std::count(saved.begin(), saved.end(), '\n'));
    std::erase(saved, '\r');
    EXPECT_EQ(saved, now);
}

TEST_F(CalcCellsUiTest, theCursorRightAtTheEndOfTheCellStays) {
    ASSERT_NO_FATAL_FAILURE(open("Text\n"));
    ASSERT_NO_FATAL_FAILURE(source());
    key(Qt::Key_End, Qt::ControlModifier);
    write("\n```calc\n1 + 1\n```");
    const std::string t = text();
    // (the editor may have closed the fence itself)
    const int at = area()->property("cursorPosition").toInt();
    ASSERT_TRUE(comes("1+1 &= 2"));
    EXPECT_EQ(area()->property("cursorPosition").toInt(), at);
}

TEST_F(CalcCellsUiTest, onThePagesTheCursorAtTheEndOfTheCellStays) {
    ASSERT_NO_FATAL_FAILURE(open("```calc\n1 + 1\n``\n\nafter\n"));
    ASSERT_NO_FATAL_FAILURE(writeAt("1 + 1\n``"));
    write("`");
    ASSERT_TRUE(comes("1+1 &= 2"));
    EXPECT_EQ(editor().text().substr(0, editor().cursorPosition()), "```calc\n1 + 1\n```");
    key(Qt::Key_Return);
    write("x");
    settled();
    EXPECT_TRUE(has(text(), "1 + 1\n```\nx\n")) << text();
    EXPECT_TRUE(has(text(), "\nafter\n"));
}

// --- from and to the calculator -------------------------------------------------------------------------------------------------

TEST_F(CalcCellsUiTest, insertedFromTheFormatBar) {
    ASSERT_NO_FATAL_FAILURE(open("Text\n\n"));
    ASSERT_NO_FATAL_FAILURE(writeAt("Text"));
    QQuickItem* button = findItem("mdCalculation");
    ASSERT_TRUE(button && button->isVisible());
    shot("format-bar");
    click(button);
    ASSERT_TRUE(until([&] { return has(text(), "```calc\n"); }));
    write("2 kN * 3");
    ASSERT_TRUE(comes("= 6\\,\\mathrm{kN}"));
    EXPECT_FALSE(button->isEnabled()) << "in a cell there is nothing to insert";
}

TEST_F(CalcCellsUiTest, openedInTheCalculatorAsACopy) {
    ASSERT_NO_FATAL_FAILURE(open("```calc\nF = 12 kN\n```\n\n```calc\nA = 3 m^2\n```\n"));
    ASSERT_NO_FATAL_FAILURE(writeAt("F = 12"));
    ASSERT_TRUE(until([&] { return findInScene("cellCalculator", true) != nullptr; }));
    ASSERT_NO_FATAL_FAILURE(clickOn("cellCalculator"));
    ASSERT_TRUE(waitOpened(find("calculatorPanel"), true));
    EXPECT_EQ(calc->currentSession()->name(), "beam.md");
    ASSERT_TRUE(until([&] { return calc->currentSession()->values().contains("F"); }));
    EXPECT_FALSE(calc->currentSession()->values().contains("A")) << "defined further down";
    shot("cell-calculator");
    // Another value there changes nothing here
    calc::Request r;
    r.pro = true;
    r.session = calc->currentSession()->id();
    r.expression = "F := 99 kN";
    ASSERT_TRUE(calc::Engine::instance().calculateNow(r).ok);
    writeAt("A = 3 m^2");
    write("\nF * 2");
    ASSERT_TRUE(comes("= 24\\,\\mathrm{kN}"));
}

TEST_F(CalcCellsUiTest, aResultOfProGoesIntoTheCellWithItsValues) {
    ASSERT_NO_FATAL_FAILURE(open("```calc\nF = 12 kN\n```\n"));
    auto* pro = calc->property("pro").value<QObject*>();
    for (const char* line: {"F := 12 kN", "A := 20 mm^2", "sigma := F / A"}) {
        QMetaObject::invokeMethod(pro, "enter", Q_ARG(QString, line));
    }
    ASSERT_TRUE(until([&] { return pro->property("entries").toList().size() == 3; }));
    EXPECT_FALSE(cells->property("writing").toBool()) << "nothing is being written yet";
    ASSERT_NO_FATAL_FAILURE(writeAt("F = 12 kN"));
    EXPECT_TRUE(cells->property("writing").toBool());
    key(Qt::Key_C, Qt::ControlModifier | Qt::AltModifier);
    QObject* panel = find("calculatorPanel");
    ASSERT_TRUE(panel && waitOpened(panel, true));
    ASSERT_NO_FATAL_FAILURE(clickOn("calculatorPro"));
    ASSERT_TRUE(until([&] { return findInScene("calculatorProResult2", true) != nullptr; }));
    ASSERT_NO_FATAL_FAILURE(clickOn("calculatorProEntry1"));  // (its field has the keys now: the text is still being written)
    EXPECT_TRUE(cells->property("writing").toBool());
    QTest::mouseClick(window, Qt::RightButton, {}, sceneRect(findInScene("calculatorProEntry2", true)).center().toPoint());
    ASSERT_TRUE(until([&] { return findInScene("calculatorProIntoCell", true) != nullptr; }));
    shot("calculator-pro-into-cell");
    ASSERT_NO_FATAL_FAILURE(clickOn("calculatorProIntoCell"));
    // A is not in the document
    QObject* dialog = find("cellAlongDialog");
    ASSERT_TRUE(dialog && waitOpened(dialog, true));
    EXPECT_EQ(dialog->property("along").toStringList(), QStringList{"A = 20 mm^2"});
    shot("cell-along");
    ASSERT_NO_FATAL_FAILURE(clickOn("cellAlongInsert"));
    ASSERT_TRUE(comes("```calc\nF = 12 kN\nA = 20 mm^2\nsigma = F / A\n```"));
    ASSERT_TRUE(comes("= 600\\,\\mathrm{MPa}"));
}

TEST_F(CalcCellsUiTest, theHistoryOfTheKeysGoesIntoANewCell) {
    ASSERT_NO_FATAL_FAILURE(open("Text\n\nmore\n"));
    for (const char* sum: {"2 plus 3", "4 fraction 5"}) {
        calc->act("clear");
        calc->press(QString(sum).left(1));
        calc->press(QString(sum).section(' ', 1, 1));
        calc->press(QString(sum).right(1));
        calc->press("equals");
        ASSERT_TRUE(until([&] { return calc->property("place").toInt() < 0; }));
    }
    ASSERT_NO_FATAL_FAILURE(writeAt("Text"));
    key(Qt::Key_C, Qt::ControlModifier | Qt::AltModifier);
    QObject* panel = find("calculatorPanel");
    ASSERT_TRUE(panel && waitOpened(panel, true));
    ASSERT_TRUE(QMetaObject::invokeMethod(panel, "showPast", Q_ARG(QVariant, QVariant())));
    ASSERT_TRUE(until([&] { return findInScene("calculatorIntoCell", true) != nullptr; }));
    EXPECT_FALSE(findInScene("calculatorIntoCell", true)->isEnabled()) << "nothing chosen";
    panel->setProperty("chosen", QVariantList{1, 0});
    shot("calculator-into-cell");
    ASSERT_NO_FATAL_FAILURE(clickOn("calculatorIntoCell"));
    ASSERT_TRUE(comes("\\frac{4}{5} &= 0.8"));
    EXPECT_TRUE(has(text(), "Text\n\n```calc\n2+3\n4/5\n```\n")) << text();
}

TEST_F(CalcCellsUiTest, aPlotFollowsTheValues) {
    ASSERT_NO_FATAL_FAILURE(open("```calc\nL = 4\nplot(x * L; x; 0; 5)\n2 * L\n```\n\nText\n"));
    ASSERT_NO_FATAL_FAILURE(writeAt("L = 4"));
    write("0");
    ASSERT_TRUE(comes("](beam.assets/plot.svg)"));
    ASSERT_TRUE(comes("80"));
    const fs::path picture = file.parent_path() / "beam.assets" / "plot.svg";
    const std::string first = test::readFile(picture);
    EXPECT_TRUE(has(first, ">200</text>")) << first.substr(0, 300);
    EXPECT_TRUE(has(text(), " ran=")) << text();
    EXPECT_TRUE(cell()["problem"].toString().isEmpty()) << cell()["problem"].toString().toStdString();
    shot("calc-plot");
    // Other values: the same file, with another curve
    ASSERT_NO_FATAL_FAILURE(writeAt("\nText"));
    write("!");
    settled();
    ASSERT_NO_FATAL_FAILURE(writeAt("L = 40"));
    write("0");
    ASSERT_TRUE(until([&] { return has(test::readFile(picture), ">2000</text>"); }, 15000));
    settled();
    EXPECT_EQ(std::distance(fs::directory_iterator(picture.parent_path()), fs::directory_iterator()), 1) << "no second file";
    EXPECT_EQ(text().find("plot.svg"), text().rfind("plot.svg"));
    // Undone, its curve comes back as well
    for (int i = 0; i < 5 && !has(text(), "L = 40\n"); ++i) {
        key(Qt::Key_Z, Qt::ControlModifier);
    }
    ASSERT_TRUE(has(text(), "L = 40\n")) << text();
    EXPECT_TRUE(until([&] { return has(test::readFile(picture), ">200</text>"); }, 15000));
    settled();
    EXPECT_EQ(text().find("plot.svg"), text().rfind("plot.svg"));
    // What does not matter to it leaves the file alone
    const auto written = fs::last_write_time(picture);
    ASSERT_NO_FATAL_FAILURE(writeAt("2 * L"));
    write(" + 1");
    ASSERT_TRUE(comes("81"));
    settled();
    EXPECT_EQ(fs::last_write_time(picture), written);
}

TEST_F(CalcCellsUiTest, theMouseSelectsInACell) {
    ASSERT_NO_FATAL_FAILURE(open("Some text above.\n\n```calc\nforce = 12\narea = 20\nstress = force / area\n```\n\nText below.\n"));
    ASSERT_NO_FATAL_FAILURE(writeAt("Some"));
    settled();
    CanvasPage* page = &editor().getPage();
    auto* canvas = window->findChild<QQuickItem*>("canvas");
    // Where a letter is on the screen, as the editor draws it with the cursor there
    const auto at = [&](const std::string& after) {
        editor().setCursorPosition(editor().text().find(after) + after.size());
        const QRectF c = editor().cursorRectOnPage();
        QRectF r;
        QMetaObject::invokeMethod(canvas, "pageRectToItem", Q_RETURN_ARG(QRectF, r), Q_ARG(int, static_cast<int>(*view().indexOf(page))), Q_ARG(QRectF, c));
        return canvas->mapToScene(r.center()).toPoint();
    };
    const auto drag = [&](QPoint from, QPoint to) {
        QTest::mousePress(window, Qt::LeftButton, {}, from);
        for (int i = 1; i <= 8; ++i) {
            QTest::mouseMove(window, from + (to - from) * i / 8);
        }
        QTest::mouseRelease(window, Qt::LeftButton, {}, to);
    };
    const auto selected = [&] {
        QGuiApplication::clipboard()->clear();
        QTest::keyClick(window, Qt::Key_C, Qt::ControlModifier);
        return QGuiApplication::clipboard()->text().toStdString();
    };
    // In the cell being written
    const QPoint from = at("fo"), to = at("area = 2");
    drag(from, to);
    EXPECT_EQ(selected(), "rce = 12\narea = 2");
    shot("cell-selection");
    // The selection is seen: the background of the code does not cover it
    const QImage with = window->grabWindow();
    editor().setCursorPosition(editor().cursorPosition());
    nextFrame();
    const QImage without = window->grabWindow();
    const QPoint inside = (from + QPoint(12, -5)) * with.devicePixelRatio();
    EXPECT_NE(with.pixelColor(inside), without.pixelColor(inside));
    // Nothing beside the line above it, which is not selected
    const QPoint fence = (from + QPoint(200, -20)) * with.devicePixelRatio();
    EXPECT_EQ(with.pixelColor(fence), without.pixelColor(fence));
    // From outside, where it is drawn without its fences (lower by half a line): what is under the pointer
    const QPoint line = at("fo"), end = at("area = 2");
    for (const int lower: {0, 6, 12}) {
        wait(600);
        editor().setCursorPosition(2);
        nextFrame();
        drag(line + QPoint(0, lower), end + QPoint(0, lower));
        EXPECT_EQ(selected(), "rce = 12\narea = 2") << lower;
    }
    // Two clicks: the word; three: the line; with Shift up to there
    wait(600);
    const QPoint word = at("str");
    QTest::mouseClick(window, Qt::LeftButton, {}, word);
    QTest::mouseClick(window, Qt::LeftButton, {}, word);
    EXPECT_EQ(selected(), "stress");
    QTest::mouseClick(window, Qt::LeftButton, {}, word);
    EXPECT_EQ(selected(), "stress = force / area");
    wait(600);
    const QPoint behind = at("stress = force");
    editor().setCursorPosition(editor().text().find("stress"));
    QTest::mouseClick(window, Qt::LeftButton, Qt::ShiftModifier, behind);
    EXPECT_EQ(selected(), "stress = force");
}

TEST_F(CalcCellsUiTest, aCellIsWrittenAsInTheSourceEditor) {
    ASSERT_NO_FATAL_FAILURE(open("```calc\na = 1\nb = 2\n```\n\nText\n\n```js\nif (a)\n```\n"));
    ASSERT_NO_FATAL_FAILURE(writeAt("b = 2"));
    const auto code = [&](const std::string& what) { return has(editor().text(), what); };
    // The other half of a bracket, typed over; an empty pair goes at once
    write("*(3)");
    EXPECT_TRUE(code("b = 2*(3)\n")) << editor().text();
    write("(");
    EXPECT_TRUE(code("b = 2*(3)()\n")) << editor().text();
    key(Qt::Key_Backspace);
    EXPECT_TRUE(code("b = 2*(3)\n")) << editor().text();
    // Comment, move, copy, delete: with the source editor's keys, one step each
    QTest::keyClick(window, Qt::Key_Slash, Qt::ControlModifier);
    EXPECT_TRUE(code("a = 1\n# b = 2*(3)\n")) << editor().text();
    editor().undo();
    EXPECT_TRUE(code("a = 1\nb = 2*(3)\n")) << editor().text();
    QTest::keyClick(window, Qt::Key_Up, Qt::AltModifier);
    EXPECT_TRUE(code("```calc\nb = 2*(3)\na = 1\n```")) << editor().text();
    QTest::keyClick(window, Qt::Key_Up, Qt::AltModifier);
    EXPECT_TRUE(code("```calc\nb = 2*(3)\na = 1\n```")) << "not out of the cell\n" << editor().text();
    QTest::keyClick(window, Qt::Key_Down, Qt::AltModifier | Qt::ShiftModifier);
    EXPECT_TRUE(code("```calc\nb = 2*(3)\nb = 2*(3)\na = 1\n```")) << editor().text();
    QTest::keyClick(window, Qt::Key_K, Qt::ControlModifier | Qt::ShiftModifier);
    EXPECT_TRUE(code("```calc\nb = 2*(3)\na = 1\n```")) << editor().text();
    // Another language: its comments, and Enter goes in between brackets
    ASSERT_NO_FATAL_FAILURE(writeAt("if (a)"));
    write(" {");
    key(Qt::Key_Return);
    write("x");
    EXPECT_TRUE(code("if (a) {\n  x\n}\n```")) << editor().text();
    QTest::keyClick(window, Qt::Key_Slash, Qt::ControlModifier);
    EXPECT_TRUE(code("\n  // x\n")) << editor().text();
    // Not in the text around
    ASSERT_NO_FATAL_FAILURE(writeAt("Text"));
    write("(");
    EXPECT_TRUE(code("Text(\n")) << editor().text();
}

TEST_F(CalcCellsUiTest, suggestionsInTheCellsOnThePage) {
    ASSERT_NO_FATAL_FAILURE(open("Text\n\n```calc\nforce = 12\n\n```\n\n```js\n\n```\n"));
    ASSERT_NO_FATAL_FAILURE(writeAt("force = 12\n"));
    const auto shown = [&] {
        QStringList names;
        for (const auto& s: view().emojiCompletion().suggestions()) {
            names << QString::fromStdString(s.sign);
        }
        return names;
    };
    // A name from above, taken with Tab; Enter is a new line while none is chosen
    write("a = fo");
    ASSERT_TRUE(shown().contains("force")) << shown().join(' ').toStdString();
    shot("cell-suggestions");
    key(Qt::Key_Tab);
    EXPECT_TRUE(has(editor().text(), "a = force\n```")) << editor().text();
    EXPECT_TRUE(shown().isEmpty());
    key(Qt::Key_Return);
    // The engine's: a function with the cursor in its brackets
    ASSERT_TRUE(until([&] { write("sqr"); const bool there = shown().contains("sqrt");
                            if (!there) { for (int i = 0; i < 3; ++i) key(Qt::Key_Backspace); wait(200); }
                            return there; }, 20000));
    while (view().emojiCompletion().selected() < 0 || shown()[view().emojiCompletion().selected()] != "sqrt") {
        key(Qt::Key_Down);
    }
    key(Qt::Key_Return);
    write("4");
    EXPECT_TRUE(has(editor().text(), "a = force\nsqrt(4)\n```")) << editor().text();
    // A unit that is written stays as it is with Enter
    key(Qt::Key_End);
    key(Qt::Key_Return);
    write("b = 20 mm");
    EXPECT_FALSE(shown().contains("mm"));
    key(Qt::Key_Return);
    EXPECT_TRUE(has(editor().text(), "b = 20 mm\n\n```")) << editor().text();
    // Moving through a word shows nothing; asked for it does
    ASSERT_NO_FATAL_FAILURE(writeAt("a = fo"));
    key(Qt::Key_Left);
    key(Qt::Key_Right);
    EXPECT_TRUE(shown().isEmpty()) << shown().join(' ').toStdString();
    // JavaScript: a snippet, its first place to fill in selected; Math's; what a plot takes
    ASSERT_NO_FATAL_FAILURE(writeAt("```js\n"));
    write("plo");
    ASSERT_TRUE(shown().contains("plot")) << shown().join(' ').toStdString();
    key(Qt::Key_Tab);
    write("Math.co");
    ASSERT_TRUE(shown().contains("cos")) << shown().join(' ').toStdString();
    key(Qt::Key_Tab);
    write("x");
    EXPECT_TRUE(has(editor().text(), "plot(x => Math.cos(x), 0, 10)")) << editor().text();
    key(Qt::Key_End);
    key(Qt::Key_Backspace);
    write(", {lab");
    ASSERT_TRUE(shown().contains("label")) << shown().join(' ').toStdString();
    key(Qt::Key_Escape);
    EXPECT_TRUE(shown().isEmpty());
    write("e");
    EXPECT_TRUE(shown().isEmpty()) << "closed for this word";
    QTest::keyClick(window, Qt::Key_Space, Qt::ControlModifier);
    EXPECT_TRUE(shown().contains("label")) << "asked for";
}

TEST_F(CalcCellsUiTest, suggestionsInTheSource) {
    ASSERT_NO_FATAL_FAILURE(open("Text\n\n```js\nconst speed = 3\n\n```\n", {1300, 860}));
    ASSERT_NO_FATAL_FAILURE(source());
    ASSERT_NO_FATAL_FAILURE(sourceAt("speed = 3\n"));
    write("spe");
    const auto offered = [&] { return findInScene("textSuggestions", true) != nullptr; };
    ASSERT_TRUE(until(offered));
    key(Qt::Key_Return);
    EXPECT_TRUE(has(area()->property("text").toString().toStdString(), "spe\n")) << "a new line";
    write("spe");
    ASSERT_TRUE(until(offered));
    key(Qt::Key_Tab);
    EXPECT_TRUE(has(area()->property("text").toString().toStdString(), "spe\nspeed\n"));
}

/// The call the cursor is in, and which argument: where | is
TEST(CellSignatures, theCallAndTheArgument) {
    const auto at = [](const std::string& language, std::string code) {
        std::string text = "```calc\ng(a; b) = a + b\n```\n\n```js\nfunction area(w, h = 2) { return w * h }\nconst twice = x => 2 * x\n```\n\n```" + language + "\n" + code + "\n```\n";
        const size_t cursor = text.find('|');
        text.erase(cursor, 1);
        const auto s = cellsuggest::signatureAt(text, cursor, {});
        return !s ? std::string("-") : (s->name + ' ' + (s->current < 0 ? QStringLiteral("none") : s->arguments[static_cast<size_t>(s->current)].name)).toStdString();
    };
    EXPECT_EQ(at("js", "plot(|"), "plot function");
    EXPECT_EQ(at("js", "plot(x => Math.max(x, 2), |"), "plot from");
    EXPECT_EQ(at("js", "plot(x => Math.max(x, 2|), 1"), "Math.max …");
    EXPECT_EQ(at("js", "plot([1, 2], [3, |"), "plot y");
    EXPECT_EQ(at("js", "plot(x => x, {color: 'a,b', |"), "plot {options}");
    EXPECT_EQ(at("js", "[1, 2].reduce((a, b) => a + b, |"), "reduce start");
    EXPECT_EQ(at("js", "area(3, |"), "area h");
    EXPECT_EQ(at("js", "twice(|"), "twice x");
    EXPECT_EQ(at("js", "twice(1, |"), "twice none");
    EXPECT_EQ(at("js", "print('(', |"), "print …");
    EXPECT_EQ(at("js", "print(1)|"), "-");
    EXPECT_EQ(at("js", "// print(|"), "-");
    EXPECT_EQ(at("js", "[1].forEach(x => {\n  |"), "-") << "in a function's lines";
    EXPECT_EQ(at("js", "nothing(|"), "-");
    EXPECT_EQ(at("calc", "g(1; |"), "g b");
    EXPECT_EQ(at("calc", "plot(x^2; |"), "plot variable");
    EXPECT_EQ(at("calc", "plot(x^2; 0; |"), "plot to");
    EXPECT_EQ(at("calc", "plot(x^2; x; 0; |"), "plot to");
    ASSERT_TRUE(QTest::qWaitFor([&] { return at("calc", "sqrt(|") != "-"; }, 20000));
    EXPECT_EQ(at("calc", "integrate(x^2; |"), "integrate Lower limit");
    EXPECT_EQ(at("calc", "integrate((x + 1) * 2|; 0; 1)"), "integrate Function");
    EXPECT_EQ(at("calc", "log(3,5|"), "log Value") << "a number with a comma";
    EXPECT_EQ(at("calc", "log(8; |"), "log Base");
    EXPECT_EQ(at("calc", "sqrt(1\n|"), "-") << "a line for itself";
}

TEST_F(CalcCellsUiTest, theSignatureWhileAnArgumentIsWritten) {
    ASSERT_NO_FATAL_FAILURE(open("Text\n\nText\n\nText\n\n```calc\n\n```\n", {1300, 860}));
    ASSERT_NO_FATAL_FAILURE(writeAt("```calc\n"));
    write("integ");
    ASSERT_TRUE(until([&] { key(Qt::Key_Backspace); write("g"); wait(100); return view().emojiCompletion().active(); }, 20000));
    ASSERT_EQ(view().emojiCompletion().suggestions().front().sign, "integrate");
    nextFrame();
    shot("signature-list");
    key(Qt::Key_Tab);
    QQuickItem* hint = findItem("signatureHint", true);
    ASSERT_TRUE(until([&] { return hint && hint->isVisible(); }));
    const auto line = [&](QQuickItem* in) { return in->findChild<QObject*>("signatureLine")->property("text").toString(); };
    EXPECT_TRUE(line(hint).contains(">Function</font>")) << line(hint).toStdString();
    write("x^2; ");
    EXPECT_TRUE(line(hint).contains(">[Lower limit]</font>")) << line(hint).toStdString();
    nextFrame();
    shot("signature");
    key(Qt::Key_End);
    EXPECT_FALSE(hint->isVisible()) << "behind the brackets";
    // In the source too
    ASSERT_NO_FATAL_FAILURE(source());
    ASSERT_NO_FATAL_FAILURE(sourceAt("x^2; "));
    ASSERT_TRUE(until([&] { return findInScene("textSignature", true) != nullptr; }));
    EXPECT_TRUE(line(findInScene("textSignature", true)).contains(">[Lower limit]</font>"));
    write("0; 1; ");
    ASSERT_TRUE(until([&] { return line(findInScene("textSignature", true)).contains(">[Variable of integration]</font>"); }));
    // Its box is as large as what is in it, and above the line that is written
    nextFrame();
    shot("signature-source");
    QQuickItem* box = findInScene("textSignature", true);
    auto* text = box->findChild<QQuickItem*>("signatureLine");
    EXPECT_GE(box->width(), text->property("contentWidth").toDouble());
    EXPECT_GE(box->height(), text->property("contentHeight").toDouble());
    const double cursor = area()->mapToScene(area()->property("cursorRectangle").toRectF().topLeft()).y();
    EXPECT_LE(box->mapToScene(QPointF(0, box->height())).y(), cursor + 1);
    key(Qt::Key_End);
    EXPECT_TRUE(until([&] { return findInScene("textSignature", true) == nullptr; }));
}

/// Each snippet is a script that runs
TEST(CellSnippets, run) {
    for (const auto& s: cellsuggest::scriptSnippets()) {
        QTextDocument d;
        source::insertSnippet(d, 0, 0, s.apply);
        const auto r = plugins::runCells({{d.toPlainText(), {}}});
        EXPECT_EQ(r.error.toStdString(), "") << s.label.toStdString() << ": " << d.toPlainText().toStdString();
    }
}

TEST_F(CalcCellsUiTest, theSourceGlidesOnUnderTheTouchpad) {
    std::string many;
    for (int i = 0; i < 600; ++i) {
        many += "Line " + std::to_string(i) + "\n\n";
    }
    ASSERT_NO_FATAL_FAILURE(open(many, {1300, 860}));
    ASSERT_NO_FATAL_FAILURE(source());
    QQuickItem* list = area()->parentItem()->parentItem();
    ASSERT_TRUE(list->property("contentY").isValid());
    static QPointingDevice device("core pointer", 2104, QInputDevice::DeviceType::Mouse, QPointingDevice::PointerType::Generic,
                                  QInputDevice::Capability::Position, 1, 3);
    const QPointF pos = area()->mapToScene(QPointF(200, list->property("contentY").toDouble() + 300));
    const auto wheel = [&](QPoint d, Qt::ScrollPhase phase) {
        QWheelEvent e(pos, window->mapToGlobal(pos), d, d * 12, Qt::NoButton, Qt::NoModifier, phase, false, Qt::MouseEventNotSynthesized, &device);
        QCoreApplication::sendEvent(window, &e);
    };
    wait(200);
    wheel({}, Qt::ScrollBegin);
    for (int i = 0; i < 8; ++i) {
        wheel(QPoint(0, -25), Qt::ScrollUpdate);
        QTest::qWait(8);
    }
    const double atLift = list->property("contentY").toDouble();
    EXPECT_GT(atLift, 100);
    wheel({}, Qt::ScrollEnd);
    EXPECT_TRUE(until([&] { return list->property("contentY").toDouble() > atLift + 300; }, 3000)) << list->property("contentY").toDouble();
}

TEST_F(CalcCellsUiTest, theSourceBesideItsPagesOrAlone) {
    ASSERT_NO_FATAL_FAILURE(open("# Title\n\nText\n", {1300, 860}));
    ASSERT_NO_FATAL_FAILURE(source());
    QQuickItem* panel = findItem("textPanel", true);
    ASSERT_NE(panel, nullptr);
    const qreal split = panel->width();
    ASSERT_NO_FATAL_FAILURE(clickOn("sourceViewButton"));
    ASSERT_TRUE(until([&] { return panel->width() > split + 300; })) << "the source alone";
    shot("source-alone");
    // The way back is on the source, as it covers the pill
    ASSERT_NO_FATAL_FAILURE(clickOn("textPanelSourceView"));
    ASSERT_TRUE(until([&] { return std::abs(panel->width() - split) < 2; })) << "both";
    // (as a keyboard sends it: with Ctrl there is no letter in it, or it would be AltGr, which writes one)
    const auto keys = [&] { QTest::sendKeyEvent(QTest::Click, window, Qt::Key_B, QStringLiteral("\u0002"), Qt::ControlModifier | Qt::AltModifier); };
    keys();
    ASSERT_TRUE(until([&] { return panel->width() > split + 300; })) << "the keys, while writing";
    keys();
    ASSERT_TRUE(until([&] { return std::abs(panel->width() - split) < 2; }));
}

TEST_F(CalcCellsUiTest, decimalsFromThePill) {
    ASSERT_NO_FATAL_FAILURE(open("```calc\nF = 2\nF / 3\n```\n\n```js\nprint(F)\n```\n\n```calc\nF / 7\n```\n"));
    ASSERT_NO_FATAL_FAILURE(writeAt("F / 7"));
    write(" ");
    ASSERT_TRUE(comes("\\approx 0.67"));
    ASSERT_TRUE(comes("\\approx 0.29"));
    ASSERT_NO_FATAL_FAILURE(writeAt("print(F"));
    QMetaObject::invokeMethod(cells, "run");
    ASSERT_TRUE(comes("```\n2\n```"));
    ASSERT_NO_FATAL_FAILURE(writeAt("F / 7"));
    EXPECT_EQ(cell()["digits"].toInt(), 2);
    ASSERT_TRUE(until([&] { return findInScene("cellDigitsMore", true) != nullptr; }));
    EXPECT_EQ(findInScene("cellDigits", true)->property("text").toString(), "0.00");
    ASSERT_NO_FATAL_FAILURE(clickOn("cellDigitsMore"));
    ASSERT_TRUE(comes("\\approx 0.667"));
    ASSERT_TRUE(comes("\\approx 0.286"));
    EXPECT_TRUE(text().starts_with("```calc\ndigits(3)\nF = 2")) << text();
    EXPECT_EQ(editor().text().substr(editor().cursorPosition() - 5, 5), "F / 7") << "the cursor stays";
    settled();
    shot("calc-digits");
    EXPECT_FALSE(has(text(), "Older")) << text();
    EXPECT_TRUE(cells->property("stale").toList().isEmpty()) << "a js cell has the same values";
    // Again: the same line; back again as one step each
    ASSERT_NO_FATAL_FAILURE(clickOn("cellDigitsMore"));
    ASSERT_TRUE(comes("digits(4)\n"));
    ASSERT_TRUE(comes("0.2857"));
    EXPECT_EQ(text().find("digits("), text().rfind("digits("));
    editor().undo();
    EXPECT_TRUE(has(text(), "digits(3)") && has(text(), "\\approx 0.286")) << text();
    ASSERT_NO_FATAL_FAILURE(clickOn("cellDigitsLess"));
    ASSERT_TRUE(comes("digits(2)\n"));
    ASSERT_TRUE(comes("\\approx 0.29"));
    // Pressed faster than it calculates: each counts
    for (int i = 0; i < 3; ++i) {
        ASSERT_NO_FATAL_FAILURE(clickOn("cellDigitsMore"));
    }
    EXPECT_TRUE(has(text(), "digits(5)\n")) << text();
    ASSERT_TRUE(comes("0.28571"));
}

TEST_F(CalcCellsUiTest, aPlotNeedsASavedDocument) {
    makeController();
    controller->newDocument();
    ASSERT_NO_FATAL_FAILURE(loadWindow({.size = QSize(1200, 860), .activate = true}));
    cells = controller->property("cells").value<QObject*>();
    window->findChild<QQuickItem*>("canvas")->forceActiveFocus();
    view().startMarkdown(0, true, 100, 100);
    ASSERT_TRUE(until([&] { return view().getMarkdownEditor() != nullptr; }));
    editor().replaceBeforeCursor(0, "```calc\nplot(x)\n2 + 3\n```\n");
    editor().setCursorPosition(editor().text().find("+ 3") + 3);
    write("0");
    ASSERT_TRUE(until([&] { return has(editor().text(), "= 32"); }, 15000)) << editor().text();
    EXPECT_FALSE(has(editor().text(), "](") || has(editor().text(), "plot0")) << editor().text();
    EXPECT_FALSE(cell()["note"].toString().isEmpty()) << "the pill says why there is no plot";
}

TEST_F(CalcCellsUiTest, onAPhone) {
    ASSERT_NO_FATAL_FAILURE(open("```calc\nF = 12 kN\ns = F / Q\n```\n\nText\n", {412, 915}));
    ASSERT_NO_FATAL_FAILURE(writeAt("F / Q"));
    ASSERT_TRUE(comes("Q=\\,?"));
    ASSERT_TRUE(until([&] { return findInScene("cellCalculator", true) != nullptr; }));
    const QRectF pill = sceneRect(findInScene("cellPill", true)), button = sceneRect(findInScene("cellCalculator", true));
    EXPECT_GE(pill.left(), 0);
    EXPECT_LE(pill.right(), 412);
    EXPECT_GE(button.width(), 40);
    EXPECT_GE(button.height(), 40);
    shot("cell-phone");
}

// --- in a box on a page -------------------------------------------------------------------------------------------------------------

class CalcCellsBoxTest: public CalcCellsUiTest, public ::testing::WithParamInterface<bool> {};
INSTANTIATE_TEST_SUITE_P(TheBoxOrThePagesText, CalcCellsBoxTest, ::testing::Bool());

/// The mouse, the source editor's keys and the suggestions, in a Markdown box as in the page's text
TEST_P(CalcCellsBoxTest, isWrittenAsInTheSourceEditor) {
    makeController();
    controller->newDocument();
    ASSERT_NO_FATAL_FAILURE(loadWindow({.size = QSize(1200, 860), .activate = true}));
    cells = controller->property("cells").value<QObject*>();
    auto* canvas = window->findChild<QQuickItem*>("canvas");
    canvas->forceActiveFocus();
    session().getToolHandler()->selectTool(TOOL_TEXT);  // (as the writing buttons do; with a pen the mouse draws)
    view().startMarkdown(0, GetParam(), 100, 100);
    ASSERT_TRUE(until([&] { return view().getMarkdownEditor() != nullptr; }));
    QGuiApplication::clipboard()->setText("Load\n\n```calc\nforce = 12\narea = 20\n```\n");
    key(Qt::Key_V, Qt::ControlModifier);
    settled();
    const auto at = [&](const std::string& after) {
        editor().setCursorPosition(editor().text().find(after) + after.size());
        QRectF r;
        QMetaObject::invokeMethod(canvas, "pageRectToItem", Q_RETURN_ARG(QRectF, r), Q_ARG(int, 0), Q_ARG(QRectF, editor().cursorRectOnPage()));
        return canvas->mapToScene(r.center()).toPoint();
    };
    const auto selected = [&] {
        QGuiApplication::clipboard()->clear();
        QTest::keyClick(window, Qt::Key_C, Qt::ControlModifier);
        return QGuiApplication::clipboard()->text().toStdString();
    };
    const QPoint from = at("fo"), to = at("area = 2");
    QTest::mousePress(window, Qt::LeftButton, {}, from);
    for (int i = 1; i <= 8; ++i) {
        QTest::mouseMove(window, from + (to - from) * i / 8);
    }
    QTest::mouseRelease(window, Qt::LeftButton, {}, to);
    ASSERT_NE(view().getMarkdownEditor(), nullptr) << "it is still written";
    EXPECT_EQ(selected(), "rce = 12\narea = 2");
    shot(GetParam() ? "box-selection-page" : "box-selection");
    wait(600);
    const QPoint word = at("ar");
    QTest::mouseClick(window, Qt::LeftButton, {}, word);
    QTest::mouseClick(window, Qt::LeftButton, {}, word);
    EXPECT_EQ(selected(), "area");
    QTest::mouseClick(window, Qt::LeftButton, {}, word);
    EXPECT_EQ(selected(), "area = 20");
    editor().setCursorPosition(editor().text().find("area = 20") + 9);
    QTest::keyClick(window, Qt::Key_Slash, Qt::ControlModifier);
    EXPECT_TRUE(has(editor().text(), "\n# area = 20\n")) << editor().text();
    QTest::keyClick(window, Qt::Key_Up, Qt::AltModifier);
    EXPECT_TRUE(has(editor().text(), "```calc\n# area = 20\nforce = 12\n```")) << editor().text();
    editor().setCursorPosition(editor().text().find("force = 12") + 10);
    key(Qt::Key_Return);
    write("p = (for");
    ASSERT_TRUE(view().emojiCompletion().active());
    key(Qt::Key_Tab);
    EXPECT_TRUE(has(editor().text(), "p = (force)\n```")) << editor().text();
}

TEST_P(CalcCellsBoxTest, onAPageOfNotes) {
    makeController();
    controller->newDocument();
    ASSERT_NO_FATAL_FAILURE(loadWindow({.size = QSize(1200, 860), .activate = true}));
    cells = controller->property("cells").value<QObject*>();
    window->findChild<QQuickItem*>("canvas")->forceActiveFocus();
    view().startMarkdown(0, GetParam(), 100, 100);
    ASSERT_TRUE(until([&] { return view().getMarkdownEditor() != nullptr; }));
    ASSERT_TRUE(cells->property("writing").toBool());
    QGuiApplication::clipboard()->setText(QString::fromStdString("Load\n\n" + CELL));
    key(Qt::Key_V, Qt::ControlModifier);
    editor().setCursorPosition(editor().text().find(" kN"));
    ASSERT_TRUE(until([&] { return has(editor().text(), "= 600\\,"); }));
    write("0");
    ASSERT_TRUE(until([&] { return has(editor().text(), "= 6\\,\\mathrm{GPa}"); }));
    editor().undo();
    EXPECT_TRUE(has(editor().text(), "= 600\\,")) << editor().text();
    editor().redo();
    write("0");  // …and at once finished: its results are right
    shot("cell-box");
    view().endTextEditing();
    settled();
    const auto box = [&] {
        const std::vector<Text*> all = md::boxesOf(*session().getDocument()->getPage(0));
        return all.empty() ? std::string() : all.front()->getText();
    };
    EXPECT_FALSE(cells->property("writing").toBool());
    EXPECT_TRUE(has(box(), "= 60\\,\\mathrm{GPa}")) << box();
    controller->undo();
    EXPECT_FALSE(has(box(), "GPa")) << "one step of the page";
    settled();
    controller->redo();
    EXPECT_TRUE(has(box(), "= 60\\,\\mathrm{GPa}")) << box();
}

// --- several texts of a document -----------------------------------------------------------------------------------------------

namespace {
class CellTextsUiTest: public CalcCellsUiTest {
protected:
    void notes(QSize size = {1200, 860}) {
        makeController();
        controller->newDocument();
        ASSERT_NO_FATAL_FAILURE(loadWindow({.size = size, .activate = true}));
        file = fs::path(tmp.path().toStdString()) / "notes.xopp";
        cells = controller->property("cells").value<QObject*>();
        calc = qobject_cast<calc::Calculator*>(controller->property("calculator").value<QObject*>());
        calc->act("reset");
        window->findChild<QQuickItem*>("canvas")->forceActiveFocus();
    }
    /// A new box on the page, or its page's text
    void put(size_t page, const std::string& t, double x, double y, bool pageText = false) {
        view().startMarkdown(page, pageText, x, y);
        ASSERT_TRUE(view().getMarkdownEditor());
        editor().replaceBeforeCursor(0, t);
        settled();
        view().endTextEditing();
    }
    /// Writing in the text that has these words, the cursor behind them
    void writeIn(const std::string& words) {
        for (size_t p = 0; p < session().getDocument()->getPageCount(); ++p) {
            for (const Text* t: md::boxesOf(*session().getDocument()->getPage(p))) {
                if (has(t->getText(), words)) {
                    const auto& at = t->getTransformation().shift;
                    view().startMarkdown(p, TextDocument::pageBoxOf(session().getDocument()->getPage(p)) == t, at.x + 5, at.y + 5);
                    ASSERT_TRUE(view().getMarkdownEditor());
                    ASSERT_NO_FATAL_FAILURE(writeAt(words));
                    return;
                }
            }
        }
        FAIL() << words << "\n" << all();
    }
    /// Every text of the document
    std::string all() const {
        std::string out;
        for (size_t p = 0; p < session().getDocument()->getPageCount(); ++p) {
            for (const Text* t: md::boxesOf(*session().getDocument()->getPage(p))) {
                out += "[" + std::to_string(p + 1) + "] " + t->getText() + "\n";
            }
        }
        return out;
    }
    bool allHave(const std::string& what) {
        return until([&] { return has(all(), what); }, 15000) || (ADD_FAILURE() << what << "\n---\n" << all(), false);
    }
    static std::string cellOf(const std::string& code) { return "```calc\n" + code + "\n```\n"; }
};
}  // namespace

TEST_F(CellTextsUiTest, theyAreReadFromTheTopWhateverWasMadeFirst) {
    ASSERT_NO_FATAL_FAILURE(notes());
    ASSERT_NO_FATAL_FAILURE(put(0, cellOf("sigma = F / A"), 60, 400));
    EXPECT_TRUE(allHave("F=\\,?")) << "nothing above it";
    ASSERT_NO_FATAL_FAILURE(put(0, cellOf("F = 12 kN\nA = 20 mm^2"), 60, 100));
    EXPECT_TRUE(allHave("= 600\\,\\mathrm{MPa}"));
    // Written on: the other one follows at once, and is not what the cursor is in
    ASSERT_NO_FATAL_FAILURE(writeIn("F = 12"));
    const std::string before = all();
    write("0");
    EXPECT_TRUE(allHave("= 6\\,\\mathrm{GPa}"));
    ASSERT_TRUE(view().getMarkdownEditor());
    EXPECT_FALSE(has(editor().text(), "GPa"));
    shot("two-boxes");
    // The step back in the text brings the other one back too
    editor().undo();
    EXPECT_TRUE(until([&] { return all() == before; }, 5000)) << all();
    write("00");
    view().endTextEditing();  // …and at once done
    EXPECT_TRUE(has(all(), "= 60\\,\\mathrm{GPa}")) << all();
    const std::string after = all();
    controller->undo();
    EXPECT_EQ(all(), before) << "one step of the page";
    settled();
    EXPECT_EQ(all(), before);
    controller->redo();
    EXPECT_EQ(all(), after);
}

TEST_F(CellTextsUiTest, aBoxSeesThoseAboveItAndNotThoseBelow) {
    ASSERT_NO_FATAL_FAILURE(notes());
    session().insertNewPage(1);
    ASSERT_NO_FATAL_FAILURE(put(1, cellOf("a = 2 * b\nq = z"), 60, 100));
    ASSERT_NO_FATAL_FAILURE(put(0, cellOf("b = 21"), 60, 100));
    EXPECT_TRUE(allHave("= 42"));
    ASSERT_NO_FATAL_FAILURE(put(1, cellOf("z = 1\nb = 3"), 60, 500));
    EXPECT_TRUE(has(all(), "= 42")) << "a later value counts from there on\n" << all();
    ASSERT_NO_FATAL_FAILURE(writeIn("q = z"));
    EXPECT_TRUE(until([&] { return cell()["problem"].toString().contains("further down"); })) << cell()["problem"].toString().toStdString();
    // The calculator gets what is defined up to here
    ASSERT_NO_FATAL_FAILURE(clickOn("cellCalculator"));
    ASSERT_TRUE(until([&] { return calc->currentSession()->values().contains("a"); }));
    EXPECT_TRUE(calc->currentSession()->values().contains("b"));
    EXPECT_FALSE(calc->currentSession()->values().contains("z"));
    // …and "Insert into cell" knows what the texts before have
    calc->use(nullptr);
    auto* pro = calc->property("pro").value<QObject*>();
    for (const char* line: {"b := 5", "k := 7", "b * k"}) {
        QMetaObject::invokeMethod(pro, "enter", Q_ARG(QString, line));
    }
    ASSERT_TRUE(until([&] { return pro->property("entries").toList().size() == 3; }));
    QVariantMap lines;
    QMetaObject::invokeMethod(cells, "linesOf", Q_RETURN_ARG(QVariantMap, lines), Q_ARG(QVariantList, QVariantList{2}), Q_ARG(bool, true));
    EXPECT_EQ(lines["along"].toStringList(), QStringList{"k = 7"});
}

TEST_F(CellTextsUiTest, onlyLookedAtNothingChangesAndCancelledItIsAsBefore) {
    ASSERT_NO_FATAL_FAILURE(notes());
    ASSERT_NO_FATAL_FAILURE(put(0, cellOf("c = 2 * b"), 60, 400));
    ASSERT_NO_FATAL_FAILURE(put(0, cellOf("b = 1"), 60, 100));
    EXPECT_TRUE(allHave("= 2"));
    ASSERT_TRUE(controller->saveAs(QUrl::fromLocalFile(test::qstr(file))));
    ASSERT_FALSE(session().isModified());
    const std::string before = all();
    // The cursor in it, and out again
    ASSERT_NO_FATAL_FAILURE(writeIn("b = 1"));
    settled();
    view().endTextEditing();
    EXPECT_FALSE(session().isModified());
    EXPECT_EQ(all(), before);
    // To be read
    window->setProperty("readOnly", true);
    settled();
    EXPECT_FALSE(session().isModified());
    window->setProperty("readOnly", false);
    // Beside the page, given up
    double x = 0, y = 0;
    for (const Text* t: md::boxesOf(*session().getDocument()->getPage(0))) {
        if (has(t->getText(), "b = 1")) {
            x = t->getTransformation().shift.x + 5;
            y = t->getTransformation().shift.y + 5;
        }
    }
    QObject* panel = find("markdownPanel");
    ASSERT_TRUE(panel);
    for (const bool keep: {false, true}) {
        QMetaObject::invokeMethod(panel, "openBox", Q_ARG(QVariant, 0), Q_ARG(QVariant, x), Q_ARG(QVariant, y));
        auto* field = panel->property("area").value<QQuickItem*>();
        ASSERT_TRUE(until([&] { return field && field->property("text").toString().contains("b = 1"); }));
        field->forceActiveFocus();
        field->setProperty("cursorPosition", field->property("text").toString().indexOf("b = 1") + 5);
        write("5");
        EXPECT_TRUE(allHave("= 30"));
        QMetaObject::invokeMethod(panel, "close", Q_ARG(QVariant, keep));
        settled();
        if (!keep) {
            EXPECT_EQ(all(), before);
        }
    }
    EXPECT_TRUE(has(all(), "= 30")) << all();
    controller->undo();
    EXPECT_EQ(all(), before) << "one step, from the panel too";
}

TEST_F(CellTextsUiTest, whatWasChangedByHandStaysThere) {
    ASSERT_NO_FATAL_FAILURE(notes());
    ASSERT_NO_FATAL_FAILURE(put(0, cellOf("b = 11"), 60, 100));
    ASSERT_NO_FATAL_FAILURE(put(0, cellOf("c = 2 * b"), 60, 300));
    ASSERT_NO_FATAL_FAILURE(writeIn("= 22"));
    write("7");  // …in the output
    view().endTextEditing();
    const std::string by = "= 227";
    ASSERT_TRUE(has(all(), by));
    ASSERT_NO_FATAL_FAILURE(put(0, cellOf("d = 3 * b"), 60, 500));
    ASSERT_NO_FATAL_FAILURE(writeIn("b = 11"));
    write("0");
    EXPECT_TRUE(allHave("= 330")) << "the one below it is the app's";
    view().endTextEditing();
    EXPECT_TRUE(has(all(), by));
    EXPECT_FALSE(has(all(), "= 220"));
}

TEST_F(CellTextsUiTest, aPagesTextFlowsOnWithItsResults) {
    ASSERT_NO_FATAL_FAILURE(notes());
    // (as many lines as the page just holds with the short results: the longer ones go over its end)
    const std::string shortOne = cellOf("M") + "\n$$\nM = 1\n$$\n\nbehind it\n";
    std::string lines, more;
    {
        MarkdownSession md(session());
        md.begin(0, md::Style{});
        for (int i = 0; session().getDocument()->getPageCount() == 1 && i < 100; ++i) {
            lines = more;
            more += "Line " + std::to_string(i) + "\n\n";
            md.update(more + shortOne);
        }
        md.cancel();
    }
    ASSERT_NO_FATAL_FAILURE(put(0, lines + cellOf("M") + "\nbehind it\n", 100, 100, true));
    ASSERT_NO_FATAL_FAILURE(put(0, cellOf("M = 1"), 300, 20));
    const size_t pages = session().getDocument()->getPageCount();
    const std::string before = all();
    ASSERT_NO_FATAL_FAILURE(writeIn("M = 1"));
    editor().setCursorPosition(editor().text().find("1\n"));
    key(Qt::Key_Delete);
    write("[1;2;3;4;5;6;7;8]");
    EXPECT_TRUE(until([&] { return session().getDocument()->getPageCount() > pages; }, 10000)) << all();
    ASSERT_TRUE(view().getMarkdownEditor()) << "still being written";
    EXPECT_TRUE(has(editor().text(), "M = [1;2;3;4;5;6;7;8]"));
    view().endTextEditing();
    const std::string after = all();
    EXPECT_TRUE(has(after, "[2] ")) << after;
    controller->undo();
    EXPECT_EQ(all(), before);
    EXPECT_EQ(session().getDocument()->getPageCount(), pages);
    controller->redo();
    EXPECT_EQ(all(), after);
}

TEST_F(CellTextsUiTest, savedWhileWritingAndClosedRightAfter) {
    ASSERT_NO_FATAL_FAILURE(notes());
    ASSERT_NO_FATAL_FAILURE(put(0, cellOf("c = 2 * b"), 60, 400));
    ASSERT_NO_FATAL_FAILURE(put(0, cellOf("b = 1"), 60, 100));
    ASSERT_NO_FATAL_FAILURE(writeIn("b = 1"));
    write("4");
    ASSERT_TRUE(controller->saveAs(QUrl::fromLocalFile(test::qstr(file))));
    const auto inFile = [&] {
        auto loaded = DocumentSession::loadFile(file);
        std::string out;
        for (const Text* t: md::boxesOf(*loaded.document->getPage(0))) {
            out += t->getText();
        }
        return out;
    };
    EXPECT_TRUE(has(inFile(), "= 28")) << inFile();
    EXPECT_FALSE(session().isModified());
    controller->undo();
    EXPECT_FALSE(has(all(), "= 28")) << all();
    controller->redo();
    ASSERT_NO_FATAL_FAILURE(writeIn("b = 14"));
    write("0");
    QMetaObject::invokeMethod(controller.get(), "closeTab", Q_ARG(int, 0));  // (at once: nothing may be used after it)
    settled();
}

/// Written here and there, taken back and done again, a document is what a fresh calculation of it gives, and what the user wrote is
/// as written. XQT_CELL_ROUNDS=<n>: more of them.
TEST_F(CellTextsUiTest, writtenAtRandomItIsAsCalculatedAnew) {
    const int rounds = std::max(3, qEnvironmentVariableIntValue("XQT_CELL_ROUNDS"));
    ASSERT_NO_FATAL_FAILURE(notes());
    session().insertNewPage(1);
    // (words of the user's in the texts: `mine` and a number)
    ASSERT_NO_FATAL_FAILURE(put(1, "mine 1\n\n" + cellOf("r = p + 1\ns = 2 * q") + "mine 2\n\n" + cellOf("s + r"), 60, 100));
    ASSERT_NO_FATAL_FAILURE(put(0, cellOf("p = 7\nq = p^2") + "\nmine 3 is `calc`\n", 60, 60));
    ASSERT_NO_FATAL_FAILURE(put(0, "- mine 4\n\n  ```calc\n  p\n  ```\n\n" + cellOf("p = 3\nq * p"), 60, 420));
    ASSERT_NO_FATAL_FAILURE(put(1, "mine 5, no cell\n", 60, 600));
    const auto asCalculated = [&] {
        std::vector<CellText> texts = cellTexts(session(), nullptr);
        std::vector<std::string> codes;
        for (const CellText& t: texts) {
            for (const md::cells::Cell& c: t.cells) {
                codes.push_back(c.code);
            }
        }
        calc::Sheet fresh;
        fresh.setCells(codes);
        ASSERT_TRUE(fresh.finish(20000));
        size_t n = 0;
        for (const CellText& t: texts) {
            for (const md::cells::Cell& c: t.cells) {
                EXPECT_EQ(c.body, fresh.cells()[n].output) << "cell " << n << "\n" << all();
                EXPECT_NE(c.output, md::cells::Cell::Output::Changed) << all();
                ++n;
            }
        }
        EXPECT_EQ(n, 4u) << all();
    };
    const auto mine = [](const std::string& s) {
        size_t n = 0;
        for (size_t at = 0; (at = s.find("mine ", at)) != std::string::npos; ++at) {
            ++n;
        }
        return n;
    };
    ASSERT_NO_FATAL_FAILURE(writeIn("p = 7"));  // (all are calculated once)
    write("0");
    view().endTextEditing();
    ASSERT_NO_FATAL_FAILURE(asCalculated());
    std::mt19937 random(11);
    std::vector<std::string> states{all()};
    const std::vector<std::string> places{"p = 7", "q = p^2", "r = p + 1", "s = 2 * q", "p = 3", "q * p", "s + r", "mine 1", "mine 2", "mine 3 is"};
    for (int round = 0; round < rounds; ++round) {
        ASSERT_NO_FATAL_FAILURE(writeIn(places[random() % places.size()]));
        const size_t written = mine(all());
        for (int n = 1 + static_cast<int>(random() % 7); n > 0; --n) {
            switch (random() % 7) {
                case 0: write("0"); break;
                case 1: write("\nk = p"); break;
                case 2: write(" + 2"); break;
                case 3: editor().undo(); break;
                case 4: editor().redo(); break;
                case 5: wait(static_cast<int>(random() % 600)); break;
                default: write("("); editor().undo(); break;
            }
        }
        view().endTextEditing();
        ASSERT_EQ(mine(all()), written) << "seed 11, round " << round << "\n" << all();
        ASSERT_NO_FATAL_FAILURE(asCalculated()) << "round " << round;
        ASSERT_FALSE(HasFailure()) << "round " << round;
        if (all() != states.back()) {
            states.push_back(all());
        }
    }
    // A step of the page is what was written in one text, with all that follows from it
    // (one of what was typed and taken back at once is of nothing)
    const auto step = [&](bool back) {
        const std::string before = all();
        for (int n = 0; n < rounds && all() == before; ++n) {
            back ? controller->undo() : controller->redo();
        }
    };
    for (size_t i = states.size() - 1; i > 0; --i) {
        step(true);
        ASSERT_EQ(all(), states[i - 1]) << i;
    }
    settled();
    EXPECT_EQ(all(), states.front());
    for (size_t i = 1; i < states.size(); ++i) {
        step(false);
        ASSERT_EQ(all(), states[i]) << i;
    }
}

TEST_F(CellTextsUiTest, jsSeesTheTextsAbove) {
    ASSERT_NO_FATAL_FAILURE(notes());
    ASSERT_NO_FATAL_FAILURE(put(0, cellOf("F = 12 kN"), 60, 60));
    ASSERT_NO_FATAL_FAILURE(put(0, "```js\nlet n = 2\nprint(n)\n```\n", 60, 250));
    ASSERT_NO_FATAL_FAILURE(put(0, "```js\nprint(F * n)\n```\n", 60, 450));
    ASSERT_NO_FATAL_FAILURE(writeIn("print(F * n"));
    ASSERT_TRUE(until([&] { return findInScene("cellRun", true) != nullptr; }));
    ASSERT_NO_FATAL_FAILURE(clickOn("cellRun"));
    ASSERT_TRUE(allHave("24000"));
    EXPECT_FALSE(cell()["outdated"].toBool());
    EXPECT_FALSE(has(all(), "```\n2\n```")) << "the one in the other text ran, its output is its own";
    ASSERT_NO_FATAL_FAILURE(writeIn("F = 12"));
    write("0");
    settled();
    ASSERT_NO_FATAL_FAILURE(writeIn("print(F * n"));
    EXPECT_TRUE(cell()["outdated"].toBool()) << "a value it uses, in another text";
}

/// What a key press costs in a big document (reported in calc-cells.md)
TEST_F(CellTextsUiTest, aBigDocumentWithoutCells) {
    ASSERT_NO_FATAL_FAILURE(notes());
    {
        Document* doc = session().getDocument();
        for (int p = 1; p < 300; ++p) {
            session().insertNewPage(static_cast<size_t>(p), false);
        }
        for (size_t p = 0; p < doc->getPageCount(); ++p) {
            auto* layer = new Layer();
            layer->setName(std::string(xoj::markdown::LAYER_NAME));
            for (int i = 0; i < 10; ++i) {
                auto t = std::make_unique<Text>();
                t->setTransformation(xoj::util::Matrix::TRANSLATION(60, 60 + i * 70));
                t->setWrap(300);
                std::string words = "A box ";
                for (int w = 0; w < 100; ++w) {
                    words += "with `code` and words ";
                }
                t->setText(words);
                layer->addElement(std::move(t));
            }
            session().getLayerController()->insertLayer(doc->getPage(p), layer, 0);
        }
    }
    QElapsedTimer clock;
    clock.start();
    constexpr int ROUNDS = 20;
    for (int i = 0; i < ROUNDS; ++i) {
        EXPECT_TRUE(cellTexts(session(), nullptr).empty());
    }
    const double each = static_cast<double>(clock.nsecsElapsed()) / 1e6 / ROUNDS;
    std::cout << "[ COST     ] 300 pages, 3000 boxes without cells: " << each << " ms to look for cells" << std::endl;
    EXPECT_LT(each, 100);
    // Writing in one of them: not looked for at all
    ASSERT_NO_FATAL_FAILURE(writeIn("A box"));
    clock.restart();
    for (int i = 0; i < ROUNDS; ++i) {
        static_cast<CellsControl*>(cells)->look();
    }
    std::cout << "[ COST     ] …a look of the control: " << static_cast<double>(clock.nsecsElapsed()) / 1e6 / ROUNDS << " ms" << std::endl;
}

// --- `js` cells ---------------------------------------------------------------------------------------------------------------------

namespace {
class JsCellsUiTest: public CalcCellsUiTest {
protected:
    /// Run, pressed
    void run() {
        ASSERT_TRUE(until([&] { return findInScene("cellRun", true) && findInScene("cellRun", true)->isEnabled(); }));
        ASSERT_NO_FATAL_FAILURE(clickOn("cellRun"));
        ASSERT_TRUE(until([&] { return !cell()["running"].toBool(); }, 10000));
        wait(50);
    }
    fs::path assets() const { return file.parent_path() / "beam.assets"; }
};
}  // namespace

TEST_F(JsCellsUiTest, onlyRunRunsThem) {
    const std::string text = "```calc\nF = 12 kN\n```\n\n```js\nlet n = 2\nprint(F * n)\n```\n\n```js\nprint([{n: n, name: 'two'}])\n```\n";
    ASSERT_NO_FATAL_FAILURE(open(text));
    ASSERT_NO_FATAL_FAILURE(writeAt("print([{n: n"));
    ASSERT_TRUE(comes("12\\,\\mathrm{kN}"));
    write(" ");
    settled();
    EXPECT_FALSE(has(this->text(), "ran=")) << "neither opening nor typing runs it";
    ASSERT_NO_FATAL_FAILURE(run());
    ASSERT_TRUE(comes("| n | name |\n| ---: | --- |\n| 2 | two |"));
    EXPECT_TRUE(has(this->text(), "```\n24000\n```")) << "the one before it had none: it has its output too\n" << this->text();
    EXPECT_FALSE(cell()["outdated"].toBool());
    shot("js-table");
    // One step back takes the outputs of the run
    const std::string after = this->text();
    editor().undo();
    EXPECT_FALSE(has(this->text(), "ran="));
    editor().redo();
    EXPECT_EQ(this->text(), after);
    // Changed: its output is older, and says so here, not in the file
    ASSERT_NO_FATAL_FAILURE(writeAt("let n = 2"));
    write("5");
    settled();
    EXPECT_TRUE(cell()["outdated"].toBool());
    EXPECT_TRUE(has(this->text(), "24000"));
    shot("js-outdated");
    ASSERT_NO_FATAL_FAILURE(writeAt("name: 'two"));
    EXPECT_TRUE(cell()["outdated"].toBool()) << "it uses n";
    // Another value above it
    ASSERT_NO_FATAL_FAILURE(run());
    ASSERT_TRUE(comes("300000"));
    ASSERT_TRUE(comes("| 25 | two |"));
}

TEST_F(JsCellsUiTest, aMistakeIsSaidAndTheOldOutputStays) {
    ASSERT_NO_FATAL_FAILURE(open("```js\nprint('good')\n```\n"));
    ASSERT_NO_FATAL_FAILURE(writeAt("print('good')"));
    ASSERT_NO_FATAL_FAILURE(run());
    ASSERT_TRUE(comes("```\ngood\n```"));
    write("\nnothing.here");
    ASSERT_NO_FATAL_FAILURE(run());
    EXPECT_TRUE(cell()["problem"].toString().contains("nothing is not defined")) << cell()["problem"].toString().toStdString();
    EXPECT_EQ(cell()["line"].toInt(), 2);
    EXPECT_TRUE(has(text(), "```\ngood\n```"));
    write("3");
    EXPECT_EQ(cell()["problem"].toString(), "") << "of the code it was of";
    EXPECT_TRUE(cell()["outdated"].toBool());
}

TEST_F(JsCellsUiTest, aPlotIsAPictureBesideTheFile) {
    ASSERT_NO_FATAL_FAILURE(open("```js\nplot(x => Math.sin(x), 0, 6.3, {title: 'Sine', x: 't in s', y: 'v'})\n```\n\nText\n"));
    fs::create_directories(assets());
    test::writeFile(assets() / "plot.svg", "mine");
    ASSERT_NO_FATAL_FAILURE(writeAt("Math.sin"));
    ASSERT_NO_FATAL_FAILURE(run());
    ASSERT_TRUE(comes("![](beam.assets/plot-2.svg)"));
    const std::string one = text();
    const fs::path picture = assets() / "plot-2.svg";
    ASSERT_TRUE(fs::exists(picture)) << one;
    EXPECT_EQ(test::readFile(assets() / "plot.svg"), "mine") << "not the app's";
    shot("js-plot");
    // Run again: the same file
    const std::string first = test::readFile(picture);
    ASSERT_NO_FATAL_FAILURE(writeAt("0, 6"));
    write("0");
    ASSERT_NO_FATAL_FAILURE(run());
    EXPECT_NE(test::readFile(picture), first);
    EXPECT_FALSE(fs::exists(assets() / "plot-3.svg"));
    // The user drew on it: theirs now
    const std::string theirs = test::readFile(picture) + "<!-- mine -->";
    test::writeFile(picture, theirs);
    write("1");
    ASSERT_NO_FATAL_FAILURE(run());
    EXPECT_EQ(test::readFile(picture), theirs);
    EXPECT_TRUE(fs::exists(assets() / "plot-3.svg"));
    EXPECT_TRUE(has(text(), "plot-3.svg")) << text();
}

/// What happens while a cell runs: its output goes below the code it is of, or nowhere
TEST_F(JsCellsUiTest, theTextGoesOnWhileItRuns) {
    const std::string slow = "```js\nconst t = Date.now()\nwhile (Date.now() - t < 300);\nprint('done')\n```\n\nText\n";
    ASSERT_NO_FATAL_FAILURE(open(slow));
    const auto start = [&] {
        ASSERT_TRUE(until([&] { return findInScene("cellRun", true) && findInScene("cellRun", true)->isEnabled(); }));
        ASSERT_NO_FATAL_FAILURE(clickOn("cellRun"));
        ASSERT_TRUE(until([&] { return cell()["running"].toBool(); }));
    };
    const auto over = [&] { wait(550); };
    // Its code is changed meanwhile
    ASSERT_NO_FATAL_FAILURE(writeAt("print('done"));
    ASSERT_NO_FATAL_FAILURE(start());
    write("X");
    over();
    EXPECT_FALSE(has(text(), "xqt:result")) << text();
    EXPECT_TRUE(has(text(), "print('doneX')"));
    EXPECT_TRUE(cell()["note"].toString().contains("changed while it ran")) << cell()["note"].toString().toStdString();
    // Something above and below it
    ASSERT_NO_FATAL_FAILURE(start());
    editor().setCursorPosition(0);
    write("Above\n\n");
    EXPECT_TRUE(until([&] { return has(text(), "```\ndoneX\n```"); }, 10000)) << text();
    EXPECT_TRUE(has(text(), "```\n\n<!-- xqt:result ")) << text();
    EXPECT_TRUE(text().starts_with("Above")) << text();
    // The writing ends meanwhile, another document is shown
    ASSERT_NO_FATAL_FAILURE(writeAt("print('done"));
    write("Y");
    const std::string before = text();
    ASSERT_NO_FATAL_FAILURE(start());
    const fs::path other = file.parent_path() / "other.md";
    test::writeFile(other, "```js\nprint('other')\n```\n");
    ASSERT_TRUE(controller->openPath(test::qstr(other)));
    ASSERT_TRUE(until([&] { return has(text(), "'other'"); }));
    over();
    EXPECT_EQ(text(), "```js\nprint('other')\n```\n") << "not that of the other document";
    ASSERT_TRUE(controller->openPath(test::qstr(file)));
    ASSERT_TRUE(until([&] { return has(text(), "Above"); }));
    EXPECT_EQ(text(), before);
    // Only to be read any more
    ASSERT_NO_FATAL_FAILURE(writeAt("print('done"));
    ASSERT_NO_FATAL_FAILURE(start());
    window->setProperty("readOnly", true);
    over();
    EXPECT_EQ(text(), before);
    window->setProperty("readOnly", false);
    // …and closed
    ASSERT_NO_FATAL_FAILURE(writeAt("print('done"));
    ASSERT_NO_FATAL_FAILURE(start());
    ASSERT_TRUE(controller->save());
    QMetaObject::invokeMethod(controller.get(), "closeTab", Q_ARG(int, 0));
    over();
    EXPECT_EQ(text(), "```js\nprint('other')\n```\n");
}

TEST_F(JsCellsUiTest, inTheSource) {
    ASSERT_NO_FATAL_FAILURE(open("```js\nprint(1 + 1)\n```\n"));
    ASSERT_NO_FATAL_FAILURE(source());
    ASSERT_NO_FATAL_FAILURE(sourceAt("print(1"));
    ASSERT_NO_FATAL_FAILURE(run());
    ASSERT_TRUE(comes("```\n2\n```"));
    key(Qt::Key_Z, Qt::ControlModifier);
    EXPECT_FALSE(has(text(), "ran="));
}

TEST_F(JsCellsUiTest, aPlotNeedsASavedDocument) {
    makeController();
    controller->newDocument();
    ASSERT_NO_FATAL_FAILURE(loadWindow({.size = QSize(412, 915), .activate = true}));
    cells = controller->property("cells").value<QObject*>();
    window->findChild<QQuickItem*>("canvas")->forceActiveFocus();
    view().startMarkdown(0, true, 100, 100);
    QGuiApplication::clipboard()->setText("```js\nplot([1, 2, 3])\n```\n");
    key(Qt::Key_V, Qt::ControlModifier);
    editor().setCursorPosition(10);
    ASSERT_NO_FATAL_FAILURE(run());
    EXPECT_FALSE(cell()["problem"].toString().isEmpty()) << "no place for the picture yet";
    EXPECT_FALSE(has(editor().text(), "ran="));
    shot("js-phone");
}

// --- plots in documents of pages: kept inside them -----------------------------------------------------------------------------------

namespace {
enum class Kind { TextDocument, PageOfAPdf, BoxOnAPdf, BoxInNotes };
class PlotsInsideTest: public JsCellsUiTest, public ::testing::WithParamInterface<Kind> {
protected:
    /// All Markdown of the document
    std::string all() const { return allOf(*session().getDocument()); }
    static std::string allOf(Document& doc) {
        std::string out;
        for (size_t p = 0; p < doc.getPageCount(); ++p) {
            for (const Text* t: md::boxesOf(*doc.getPage(p))) {
                out += t->getText() + "\n";
            }
        }
        return out;
    }
    void put(const std::string& t) {
        const bool pageText = GetParam() == Kind::TextDocument || GetParam() == Kind::PageOfAPdf;
        view().startMarkdown(0, pageText, 60, 100);
        ASSERT_TRUE(until([&] { return view().getMarkdownEditor() != nullptr; }));
        editor().replaceBeforeCursor(0, t);
    }
    /// The bytes of the picture of a link, as they are for the document now
    static std::string picture(const std::string& link) {
        const std::string at = md::images::resolve(link);
        return at.empty() ? std::string() : test::readFile(at);
    }
    void saved() {
        ASSERT_TRUE(controller->save());
        ASSERT_TRUE(until([&] { return !controller->anySaving() && !controller->modified(); }, 20000));
    }
    void keep(const std::string& name) const {
        if (const QString folder = qEnvironmentVariable("XQT_CELL_SHOTS"); !folder.isEmpty()) {
            fs::copy_file(file, fs::path(folder.toStdString()) / (std::to_string(static_cast<int>(GetParam())) + name + file.extension().string()),
                          fs::copy_options::overwrite_existing);
        }
    }
};
INSTANTIATE_TEST_SUITE_P(All, PlotsInsideTest, ::testing::Values(Kind::TextDocument, Kind::PageOfAPdf, Kind::BoxOnAPdf, Kind::BoxInNotes));
}  // namespace

TEST_P(PlotsInsideTest, areInTheFileAsTheyWereLastSaved) {
    const fs::path root = fs::path(tmp.path().toStdString()) / "Library";
    fs::create_directories(root);
    makeController();
    controller->setLibraryRoot(root);
    const bool isPdf = GetParam() != Kind::BoxInNotes;
    file = root / (isPdf ? "beam.pdf" : "beam.xopp");
    ASSERT_NO_FATAL_FAILURE(loadWindow({.size = QSize(1200, 860), .activate = true}));
    cells = controller->property("cells").value<QObject*>();
    if (GetParam() == Kind::TextDocument) {
        DocumentMode::store(*controller->context().getSettings(), DocumentMode::Mode::Pdf);
        ASSERT_TRUE(controller->createTextDocument("beam"));
    } else if (isPdf) {
        test::makeTextPdf(root / "lecture.pdf", {"One", "Two"}, {});
        ASSERT_TRUE(controller->openPath(test::qstr(root / "lecture.pdf")));
        ASSERT_TRUE(controller->saveAsHybrid(QUrl::fromLocalFile(test::qstr(file))));
    } else {
        controller->newDocument();
        ASSERT_TRUE(controller->saveAs(QUrl::fromLocalFile(test::qstr(file))));
    }
    window->findChild<QQuickItem*>("canvas")->forceActiveFocus();
    ASSERT_NO_FATAL_FAILURE(put("```calc\nL = 4\nplot(x * L; x; 0; 5)\n```\n\n```js\nplot(x => x * L, 0, 50)\n```\n"));
    editor().setCursorPosition(editor().text().find("L = 4") + 5);
    write("0");
    ASSERT_TRUE(until([&] { return has(editor().text(), "](beam.assets/plot.svg)"); }, 15000)) << editor().text();
    settled();
    editor().setCursorPosition(editor().text().find("x => x") + 3);
    ASSERT_NO_FATAL_FAILURE(run());
    ASSERT_TRUE(until([&] { return has(editor().text(), "](beam.assets/plot-2.svg)"); }, 15000)) << editor().text();
    shot(QString("inside-%1").arg(static_cast<int>(GetParam())));
    view().endTextEditing();
    settled();
    ASSERT_NO_FATAL_FAILURE(saved());
    keep("-first");
    EXPECT_FALSE(fs::exists(root / "beam.assets")) << "nothing beside it";
    EXPECT_TRUE(has(picture("beam.assets/plot.svg"), ">200</text>"));
    EXPECT_TRUE(has(picture("beam.assets/plot-2.svg"), ">2000</text>"));

    // Another value, saved again
    view().startMarkdown(0, GetParam() == Kind::TextDocument || GetParam() == Kind::PageOfAPdf, 62, 105);
    ASSERT_TRUE(until([&] { return view().getMarkdownEditor() != nullptr; }));
    ASSERT_NO_FATAL_FAILURE(writeAt("L = 40"));
    write("0");
    ASSERT_TRUE(until([&] { return has(picture("beam.assets/plot.svg"), ">2000</text>"); }, 15000));
    settled();
    editor().setCursorPosition(editor().text().find("x => x") + 3);
    ASSERT_NO_FATAL_FAILURE(run());
    ASSERT_TRUE(until([&] { return has(picture("beam.assets/plot-2.svg"), ">20000</text>"); }, 15000));
    view().endTextEditing();
    settled();
    const std::string text = all();
    const std::string one = picture("beam.assets/plot.svg"), two = picture("beam.assets/plot-2.svg");
    ASSERT_NO_FATAL_FAILURE(saved());
    keep("-second");

    // On another computer: only what is in the file
    controller->closeTab(controller->tabManager().currentIndex());
    fs::remove_all(DocumentImages::workFolder(file));
    md::images::changed();
    EXPECT_EQ(picture("beam.assets/plot.svg"), "");
    ASSERT_TRUE(controller->openPath(test::qstr(file)));
    ASSERT_TRUE(until([&] { return controller->tabManager().currentSession() != nullptr; }));
    settled();
    EXPECT_EQ(all(), text);
    EXPECT_EQ(picture("beam.assets/plot.svg"), one);
    EXPECT_EQ(picture("beam.assets/plot-2.svg"), two);
    EXPECT_TRUE(cells->property("stale").toList().isEmpty()) << "nothing is older than its code";
    EXPECT_FALSE(controller->modified());
    shot(QString("inside-%1-again").arg(static_cast<int>(GetParam())));
}

/// Its picture was drawn again and the document closed without saving: opened again it is that of its text
TEST_P(PlotsInsideTest, closedWithoutSavingTheOldOneIsBack) {
    const fs::path root = fs::path(tmp.path().toStdString()) / "Library";
    fs::create_directories(root);
    makeController();
    controller->setLibraryRoot(root);
    file = root / (GetParam() == Kind::BoxInNotes ? "beam.xopp" : "beam.pdf");
    ASSERT_NO_FATAL_FAILURE(loadWindow({.size = QSize(1200, 860), .activate = true}));
    cells = controller->property("cells").value<QObject*>();
    controller->newDocument();
    ASSERT_TRUE(GetParam() == Kind::BoxInNotes ? controller->saveAs(QUrl::fromLocalFile(test::qstr(file))) :
                                                 controller->saveAsHybrid(QUrl::fromLocalFile(test::qstr(file))));
    window->findChild<QQuickItem*>("canvas")->forceActiveFocus();
    ASSERT_NO_FATAL_FAILURE(put("```calc\nL = 2\nplot(x * L; x; 0; 5)\n```\n"));
    editor().setCursorPosition(editor().text().find("L = 2") + 5);
    write("0");
    ASSERT_TRUE(until([&] { return has(picture("beam.assets/plot.svg"), ">100</text>"); }, 15000)) << editor().text();
    view().endTextEditing();
    settled();
    ASSERT_NO_FATAL_FAILURE(saved());
    const std::string before = picture("beam.assets/plot.svg");
    // 20 → 30: a picture that may have as many bytes
    view().startMarkdown(0, GetParam() == Kind::TextDocument || GetParam() == Kind::PageOfAPdf, 62, 105);
    ASSERT_NO_FATAL_FAILURE(writeAt("L = 2"));
    key(Qt::Key_Backspace);
    write("3");
    ASSERT_TRUE(until([&] { return picture("beam.assets/plot.svg") != before; }, 15000));
    settled();
    view().endTextEditing();
    controller->closeTab(controller->tabManager().currentIndex());
    ASSERT_TRUE(controller->openPath(test::qstr(file)));
    settled();
    EXPECT_TRUE(has(all(), "L = 20")) << all();
    EXPECT_EQ(picture("beam.assets/plot.svg"), before);
}

// --- outputs older than the code ----------------------------------------------------------------------------------------------------

namespace {
class StaleCellsUiTest: public JsCellsUiTest {
protected:
    int stale() const { return static_cast<int>(cells->property("stale").toList().size()); }
    static QString pdfText(const fs::path& file) {
        GError* error = nullptr;
        gchar* uri = g_filename_to_uri(file.string().c_str(), nullptr, nullptr);
        PopplerDocument* doc = poppler_document_new_from_file(uri, nullptr, &error);
        g_free(uri);
        QString out;
        for (int i = 0; doc && i < poppler_document_get_n_pages(doc); ++i) {
            PopplerPage* page = poppler_document_get_page(doc, i);
            gchar* words = poppler_page_get_text(page);
            out += QString::fromUtf8(words);
            g_free(words);
            g_object_unref(page);
        }
        if (doc) {
            g_object_unref(doc);
        }
        return out;
    }
    bool staleComes(int count) {
        return until([&] { return stale() == count; }, 5000) || (ADD_FAILURE() << stale() << " instead of " << count << "\n" << text(), false);
    }
    static constexpr const char* TWO = "```calc\nF = 2\nG = 3\n```\n\n```js\nplot([1, F, 3], {title: 'Force'})\n```\n\nText\n\n```js\nprint('b')\n```\n";
};
}  // namespace

TEST_F(StaleCellsUiTest, areMarkedAtTheOutputUntilRun) {
    ASSERT_NO_FATAL_FAILURE(open(TWO));
    ASSERT_NO_FATAL_FAILURE(writeAt("print('b"));
    ASSERT_NO_FATAL_FAILURE(run());
    ASSERT_TRUE(comes("plot.svg)"));
    ASSERT_TRUE(staleComes(0));
    // The code of the second: only it
    write("c");
    ASSERT_TRUE(staleComes(1));
    ASSERT_NO_FATAL_FAILURE(run());
    ASSERT_TRUE(staleComes(0));
    // A value the first uses (the second runs after it, so it may differ too)
    ASSERT_NO_FATAL_FAILURE(writeAt("F = 2"));
    write("5");
    ASSERT_TRUE(staleComes(2));
    ASSERT_NO_FATAL_FAILURE(writeAt("Text"));
    settled();
    EXPECT_EQ(stale(), 2) << "wherever the cursor is";
    EXPECT_FALSE(has(text(), "lder"));
    QQuickItem* mark = findInScene("cellStale0", true);
    ASSERT_TRUE(mark);
    EXPECT_GE(mark->height(), 40);
    shot("js-stale");
    // Not in what is made of it
    const fs::path pdf = file.parent_path() / "out.pdf";
    ASSERT_TRUE(controller->exportPdf(QUrl::fromLocalFile(test::qstr(pdf))));
    EXPECT_FALSE(pdfText(pdf).contains("Older"));
    EXPECT_TRUE(pdfText(pdf).contains("Text"));
    // Tapped: the cursor is in its cell
    ASSERT_NO_FATAL_FAILURE(clickOn("cellStale0"));
    EXPECT_TRUE(until([&] { return cell()["language"].toString() == "js" && cell()["index"].toInt() == 1; }));
    ASSERT_NO_FATAL_FAILURE(run());
    ASSERT_TRUE(staleComes(1));
    // To be read there are none
    window->setProperty("readOnly", true);
    EXPECT_FALSE(findInScene("cellStale0", true));
}

TEST_F(StaleCellsUiTest, afterTheRunWasUndoneThePictureIsTheNewerOne) {
    ASSERT_NO_FATAL_FAILURE(open(TWO));
    ASSERT_NO_FATAL_FAILURE(writeAt("plot([1"));
    ASSERT_NO_FATAL_FAILURE(run());
    ASSERT_TRUE(comes("plot.svg)"));
    const std::string one = text();
    const std::string picture = test::readFile(assets() / "plot.svg");
    write("0");
    ASSERT_NO_FATAL_FAILURE(run());
    ASSERT_NE(test::readFile(assets() / "plot.svg"), picture);
    ASSERT_TRUE(staleComes(0));
    while (text() != one && editor().canUndo()) {
        editor().undo();
    }
    ASSERT_EQ(text(), one);
    EXPECT_FALSE(md::cells::outdated(md::cells::find(text()), 1)) << "the text is right";
    ASSERT_TRUE(staleComes(1));
    ASSERT_NO_FATAL_FAILURE(writeAt("plot([1"));
    EXPECT_TRUE(cell()["outdated"].toBool());
    ASSERT_NO_FATAL_FAILURE(run());
    ASSERT_TRUE(staleComes(0));
    EXPECT_EQ(test::readFile(assets() / "plot.svg"), picture);
    // A plot from before, which does not say what it is of
    std::string old = picture;
    const size_t ran = old.find(" ran=");
    ASSERT_NE(ran, std::string::npos);
    old.erase(ran, 17);
    test::writeFile(assets() / "plot.svg", old);
    write("5");
    ASSERT_TRUE(staleComes(1)) << "the code";
    editor().undo();
    ASSERT_TRUE(staleComes(0));
}

TEST_F(StaleCellsUiTest, inBoxesOfOtherPages) {
    makeController();
    controller->newDocument();
    ASSERT_NO_FATAL_FAILURE(loadWindow({.size = QSize(412, 915), .activate = true}));
    cells = controller->property("cells").value<QObject*>();
    window->findChild<QQuickItem*>("canvas")->forceActiveFocus();
    const auto put = [&](double y, const std::string& t) {
        view().startMarkdown(0, false, 60, y);
        editor().replaceBeforeCursor(0, t);
        settled();
    };
    put(100, "```calc\nF = 2\n```\n");
    put(300, "```js\nprint(F)\n```\n");
    editor().setCursorPosition(8);
    ASSERT_NO_FATAL_FAILURE(run());
    view().endTextEditing();
    settled();
    EXPECT_EQ(stale(), 0);
    view().startMarkdown(0, false, 62, 105);
    ASSERT_NO_FATAL_FAILURE(writeAt("F = 2"));
    write("1");
    ASSERT_TRUE(staleComes(1));
    shot("js-stale-phone");
    ASSERT_NO_FATAL_FAILURE(clickOn("cellStale0"));
    EXPECT_TRUE(until([&] { return cell()["language"].toString() == "js"; }));
    EXPECT_TRUE(has(editor().text(), "print(F)"));
}

// --- asked before saving ---------------------------------------------------------------------------------------------------------------

namespace {
class StaleSaveUiTest: public StaleCellsUiTest {
protected:
    /// A saved `.md` whose plot and text are older than the code now
    void openStale(QSize size = {1200, 860}) {
        ASSERT_NO_FATAL_FAILURE(open(TWO, size));
        ASSERT_NO_FATAL_FAILURE(writeAt("print('b"));
        ASSERT_NO_FATAL_FAILURE(run());
        ASSERT_TRUE(comes("plot.svg)"));
        ASSERT_TRUE(controller->save());
        saved = test::readFile(file);
        ASSERT_NO_FATAL_FAILURE(writeAt("F = 2"));
        write("5");
        settled();
        ASSERT_EQ(stale(), 2);
    }
    QObject* dialog() const { return find("staleCellsDialog"); }
    bool asked() const { return dialog()->property("opened").toBool(); }
    bool asks() { return until([&] { return asked(); }, 3000); }
    /// One of its buttons, where it is shown
    void answer(const QString& name) {
        ASSERT_TRUE(asks());
        wait(100);
        QQuickItem* stacked = findInScene(name + "Stacked", true);
        ASSERT_NO_FATAL_FAILURE(clickOn(stacked ? name + "Stacked" : name));
    }
    bool written() {
        return until([&] { return !session().isModified() && !controller->property("saving").toBool(); }, 10000);
    }
    std::string saved;
};
}  // namespace

TEST_F(StaleSaveUiTest, runAllAndSave) {
    ASSERT_NO_FATAL_FAILURE(openStale());
    const std::string picture = test::readFile(assets() / "plot.svg"), before = text();
    key(Qt::Key_S, Qt::ControlModifier);
    ASSERT_TRUE(asks());
    EXPECT_EQ(dialog()->property("words").toString(), "1 plot and 1 result are older than their code");
    EXPECT_EQ(test::readFile(file), saved) << "nothing is written before the answer";
    shot("stale-dialog");
    key(Qt::Key_Return);  // (the default)
    ASSERT_TRUE(until([&] { return !asked(); }, 5000));
    ASSERT_TRUE(written());
    EXPECT_NE(test::readFile(assets() / "plot.svg"), picture);
    EXPECT_NE(test::readFile(file), saved);
    ASSERT_TRUE(staleComes(0));
    controller->undo();
    EXPECT_EQ(text(), before) << "one step";
}

TEST_F(StaleSaveUiTest, asItIsIsAskedOnce) {
    ASSERT_NO_FATAL_FAILURE(openStale());
    key(Qt::Key_S, Qt::ControlModifier);
    ASSERT_NO_FATAL_FAILURE(answer("staleAsItIs"));
    ASSERT_TRUE(written());
    EXPECT_TRUE(has(test::readFile(file), "F = 25"));
    wait(500);
    EXPECT_EQ(stale(), 2) << "still marked";
    // Text that has nothing to do with it
    ASSERT_NO_FATAL_FAILURE(writeAt("Text"));
    write("s");
    key(Qt::Key_S, Qt::ControlModifier);
    ASSERT_TRUE(written());
    EXPECT_FALSE(asked());
    // Another value
    ASSERT_NO_FATAL_FAILURE(writeAt("F = 25"));
    write("6");
    settled();
    key(Qt::Key_S, Qt::ControlModifier);
    ASSERT_TRUE(asks());
    // Given up: not saved
    const std::string inFile = test::readFile(file);
    key(Qt::Key_Escape);
    ASSERT_TRUE(until([&] { return !asked(); }));
    wait(300);
    EXPECT_TRUE(session().isModified());
    EXPECT_EQ(test::readFile(file), inFile);
}

TEST_F(StaleSaveUiTest, aCellThatFailsKeepsItFromBeingSaved) {
    ASSERT_NO_FATAL_FAILURE(open(std::string(TWO) + "\n```js\nmine\n```\n"));
    ASSERT_NO_FATAL_FAILURE(writeAt("print('b"));
    ASSERT_NO_FATAL_FAILURE(run());
    ASSERT_TRUE(controller->save());
    const std::string inFile = test::readFile(file), picture = test::readFile(assets() / "plot.svg");
    ASSERT_NO_FATAL_FAILURE(writeAt("print('b')"));
    write("\nwrong.here");
    settled();
    key(Qt::Key_S, Qt::ControlModifier);
    ASSERT_NO_FATAL_FAILURE(answer("staleRunAll"));
    ASSERT_TRUE(until([&] { return dialog()->property("problem").toString() != ""; }, 5000));
    EXPECT_TRUE(dialog()->property("problem").toString().contains("page 1, line 2")) << dialog()->property("problem").toString().toStdString();
    EXPECT_TRUE(asked());
    shot("stale-dialog-failed");
    EXPECT_EQ(test::readFile(file), inFile);
    EXPECT_EQ(test::readFile(assets() / "plot.svg"), picture);
    ASSERT_NO_FATAL_FAILURE(answer("staleRunAll"));
    ASSERT_TRUE(until([&] { return view().getMarkdownEditor() && cell()["language"].toString() == "js"; }));
    EXPECT_TRUE(editor().text().substr(0, editor().cursorPosition()).ends_with("wrong.here"));
    EXPECT_TRUE(session().isModified());
    // (the cell nobody ever ran, below the last old one, was not what failed)
    for (int i = 0; i < 10; ++i) {
        key(Qt::Key_Backspace);
    }
    write("print(1)");
    settled();
    key(Qt::Key_S, Qt::ControlModifier);
    ASSERT_NO_FATAL_FAILURE(answer("staleRunAll"));
    ASSERT_TRUE(written());
    EXPECT_FALSE(asked());
    EXPECT_TRUE(has(test::readFile(file), "```js\nmine\n```\n")) << test::readFile(file);
}

TEST_F(StaleSaveUiTest, anAutosaveNeverAsksOrRuns) {
    ASSERT_NO_FATAL_FAILURE(openStale());
    const std::string before = text();
    session().autosaveChanges();
    wait(400);
    EXPECT_FALSE(asked());
    EXPECT_EQ(text(), before);
}

TEST_F(StaleSaveUiTest, whatWasChangedByHandIsNotAskedAbout) {
    ASSERT_NO_FATAL_FAILURE(openStale());
    ASSERT_NO_FATAL_FAILURE(writeAt("```\nb"));
    write("y hand");
    settled();
    EXPECT_EQ(stale(), 1);
    key(Qt::Key_S, Qt::ControlModifier);
    ASSERT_TRUE(asks());
    EXPECT_EQ(dialog()->property("words").toString(), "1 plot is older than its code");
    ASSERT_NO_FATAL_FAILURE(answer("staleRunAll"));
    ASSERT_TRUE(written());
    EXPECT_TRUE(has(test::readFile(file), "by hand"));
}

TEST_F(StaleSaveUiTest, closingWaitsAndGivesUp) {
    ASSERT_NO_FATAL_FAILURE(openStale());
    const auto close = [&] {
        window->close();
        QObject* unsaved = find("unsavedDialog");
        ASSERT_TRUE(waitOpened(unsaved, true));
        wait(100);
        ASSERT_NO_FATAL_FAILURE(clickOn("unsavedSave"));
        ASSERT_TRUE(until([&] { return !unsaved->property("visible").toBool(); })) << "(it takes the clicks while it goes)";
        ASSERT_TRUE(asks());
    };
    ASSERT_NO_FATAL_FAILURE(close());
    key(Qt::Key_Escape);
    wait(300);
    EXPECT_TRUE(window->isVisible()) << "cancelled: it stays open";
    EXPECT_EQ(controller->tabManager().count(), 1);
    EXPECT_EQ(test::readFile(file), saved);
    ASSERT_NO_FATAL_FAILURE(close());
    ASSERT_NO_FATAL_FAILURE(answer("staleRunAll"));
    ASSERT_TRUE(until([&] { return !window->isVisible() || controller->tabManager().count() == 0; }, 10000));
    EXPECT_TRUE(has(test::readFile(file), "F = 25"));
    const auto cellsNow = md::cells::find(test::readFile(file));
    EXPECT_FALSE(md::cells::outdated(cellsNow, 1));
    EXPECT_FALSE(md::cells::outdated(cellsNow, 2));
}

TEST_F(StaleSaveUiTest, exportAsksToo) {
    ASSERT_NO_FATAL_FAILURE(openStale());
    QObject* print = find("printDialog");
    ASSERT_TRUE(print);
    ASSERT_TRUE(QMetaObject::invokeMethod(print, "accepted"));
    ASSERT_TRUE(asks());
    EXPECT_EQ(dialog()->property("doing").toString(), "print");
    key(Qt::Key_Escape);
    ASSERT_TRUE(until([&] { return !asked(); }));
    QObject* pictures = find("imageExportDialog");
    ASSERT_TRUE(pictures);
    ASSERT_TRUE(QMetaObject::invokeMethod(pictures, "accepted"));
    ASSERT_TRUE(asks());
    EXPECT_EQ(dialog()->property("doing").toString(), "export");
    key(Qt::Key_Escape);
    ASSERT_TRUE(until([&] { return !asked(); }));
    QObject* item = find("exportPdfItem");
    ASSERT_TRUE(item);
    ASSERT_TRUE(QMetaObject::invokeMethod(item, "triggered"));
    ASSERT_TRUE(asks());
    EXPECT_EQ(dialog()->property("doing").toString(), "export");
    QQuickItem* button = findInScene("staleRunAll", true);
    ASSERT_TRUE(button);
    EXPECT_EQ(button->property("text").toString(), "Run all and export");
    key(Qt::Key_Escape);
    ASSERT_TRUE(until([&] { return !asked(); }));
    EXPECT_EQ(stale(), 2);
}

TEST_F(StaleSaveUiTest, onAPhoneWithBoxesOnTwoPages) {
    makeController();
    controller->newDocument();
    ASSERT_NO_FATAL_FAILURE(loadWindow({.size = QSize(412, 915), .activate = true}));
    file = fs::path(tmp.path().toStdString()) / "notes.xopp";
    cells = controller->property("cells").value<QObject*>();
    window->findChild<QQuickItem*>("canvas")->forceActiveFocus();
    session().insertNewPage(1);
    const auto put = [&](size_t page, double y, const std::string& t) {
        view().startMarkdown(page, false, 60, y);
        editor().replaceBeforeCursor(0, t);
        settled();
    };
    const auto all = [&] {
        std::string out;
        for (size_t p = 0; p < session().getDocument()->getPageCount(); ++p) {
            for (const Text* t: md::boxesOf(*session().getDocument()->getPage(p))) {
                out += t->getText() + "\n";
            }
        }
        return out;
    };
    put(0, 100, "```calc\nF = 2\n```\n");
    put(0, 300, "```js\nprint(F)\n```\n");
    put(1, 100, "```js\nprint(F + 1)\n```\n");
    editor().setCursorPosition(8);
    // From the pill: the whole document
    ASSERT_TRUE(until([&] { return findInScene("cellRunAll", true) != nullptr; }));
    shot("js-run-all-phone");
    ASSERT_NO_FATAL_FAILURE(clickOn("cellRunAll"));
    ASSERT_TRUE(until([&] { return has(all(), "```\n2\n```") && has(all(), "```\n3\n```"); }, 5000)) << all();
    EXPECT_TRUE(until([&] { return view().getMarkdownEditor() != nullptr; })) << "the writing goes on";
    view().endTextEditing();
    ASSERT_TRUE(controller->saveAs(QUrl::fromLocalFile(test::qstr(file))));
    controller->undo();
    EXPECT_FALSE(has(all(), "ran=")) << "one step\n" << all();
    controller->redo();
    view().startMarkdown(0, false, 62, 105);
    ASSERT_NO_FATAL_FAILURE(writeAt("F = 2"));
    write("0");
    settled();
    const std::string before = all();
    ASSERT_TRUE(QMetaObject::invokeMethod(window, "saveOrAsk", Q_ARG(QVariant, QVariant())));
    ASSERT_TRUE(asks());
    EXPECT_EQ(dialog()->property("words").toString(), "2 results are older than their code (pages 1 and 2)");
    wait(400);
    shot("stale-dialog-phone");
    for (const char* doing: {"export", "print", "share", "save"}) {
        dialog()->setProperty("doing", doing);
        nextFrame();
        for (const char* name: {"staleRunAll", "staleAsItIs", "staleCancel"}) {
            QQuickItem* stacked = findInScene(QString(name) + "Stacked", true);
            QQuickItem* button = stacked ? stacked : findInScene(name, true);
            ASSERT_TRUE(button) << name;
            const QRectF at = sceneRect(button);
            EXPECT_TRUE(QRectF(0, 0, window->width(), window->height()).contains(at)) << doing << " " << name;
            EXPECT_GE(at.height(), 40);
        }
    }
    ASSERT_NO_FATAL_FAILURE(answer("staleRunAll"));
    ASSERT_TRUE(written());
    EXPECT_TRUE(has(all(), "```\n20\n```") && has(all(), "```\n21\n```")) << all();
    controller->undo();
    EXPECT_EQ(all(), before) << "both in one step";
}

TEST_F(StaleSaveUiTest, withoutJsCellsNothingIsAsked) {
    ASSERT_NO_FATAL_FAILURE(open(CELL));
    ASSERT_NO_FATAL_FAILURE(writeAt("F = 12"));
    write("0");
    key(Qt::Key_S, Qt::ControlModifier);
    ASSERT_TRUE(written());
    EXPECT_FALSE(asked());
}

/// What was assumed for the constant of an integral is said at the cell, and in the row
TEST_F(CalcCellsUiTest, theConstantTakenAsZeroIsSaid) {
    ASSERT_NO_FATAL_FAILURE(open("```calc\nA(x) = integrate(x)\nA(3)\n\n```\n", {1300, 860}));
    ASSERT_NO_FATAL_FAILURE(writeAt("A(x) = integrate(x)"));
    write(" ");
    QQuickItem* pill = nullptr;
    const auto said = [&] {
        pill = findItem("cellPill", true);
        const auto labels = pill ? pill->findChildren<QQuickItem*>() : QList<QQuickItem*>();
        return std::any_of(labels.begin(), labels.end(), [](QQuickItem* i) { return i->isVisible() && i->property("text").toString().contains("constant of integration"); });
    };
    EXPECT_TRUE(until(said, 20000));
    nextFrame();
    shot("constant");
}
