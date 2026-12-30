/*
 * xournal-qt: calculating cells in the real window (qt/docs/features/calc-cells.md): `.md` files on their pages and as their
 * source, Markdown boxes, and what goes from and to the calculator. XQT_CELL_SHOTS=<folder>: pictures.
 *
 * @license GNU GPLv2 or later
 */
#include <QClipboard>
#include <QGuiApplication>
#include <QTemporaryDir>
#include <QTest>

#include "Calculator.h"
#include "CalcSession.h"
#include "CanvasView.h"
#include "MarkdownEditor.h"
#include "MdCells.h"
#include "UiFixture.h"
#include "canvas/ViewController.h"
#include "markdown/MdBox.h"
#include "model/Document.h"
#include "model/Layer.h"
#include "model/Text.h"
#include "model/XojPage.h"
#include "session/DocumentSession.h"
#include "session/TextFile.h"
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
