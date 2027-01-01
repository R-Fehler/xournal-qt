// The source editor in the window (SourceEditor.qml, qt/docs/features/source-editor.md), on a Typst file without the
// compiler. XQT_EDITOR_SHOTS=<folder>: pictures of it and of its settings.
#include <QClipboard>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QQuickTextDocument>
#include <QTemporaryDir>
#include <QTest>

#include "UiFixture.h"

#include "AppController.h"
#include "AppServices.h"
#include "TypstControl.h"
#include "support/FakeTypesetter.h"
#include "support/TestSupport.h"
#include "session/AppContext.h"
#include "session/DocumentSession.h"
#include "model/Document.h"
#include "model/Text.h"
#include "canvas/ViewController.h"
#include "MdBox.h"
#include "CanvasView.h"
#include "MarkdownFile.h"
#include "session/TextDocument.h"
#include "shell/EditorSettings.h"
#include "shell/TabManager.h"

using namespace xqt;
using xqt::test::FakeTypesetter;
using xqt::test::writeFile;

namespace {
class SourceEditorTest: public xqt::test::UiFixture {
protected:
    void SetUp() override {
        ASSERT_TRUE(tmp.isValid());
        TypstControl::setFactory(FakeTypesetter::factory());
        TypstDocument::setPause(20);
    }
    void TearDown() override {
        if (controller) {
            editor().reset();  // (the settings live as long as the process)
        }
        closeApp();
        TypstControl::setFactory({});
        TypstDocument::setPause(250);
    }
    void show(const char* name, const std::string& text, QSize size = {1300, 850}) {
        const fs::path file = fs::path(tmp.path().toStdString()) / "Library" / name;
        writeFile(file, text);
        makeController();
        controller->setLibraryRoot(file.parent_path());
        ASSERT_NO_FATAL_FAILURE(loadWindow({.size = size, .activate = true}));
        ASSERT_TRUE(controller->openPath(test::qstr(file)));
        ASSERT_TRUE(until([&] { return area() != nullptr; }));
        area()->forceActiveFocus();
        ASSERT_TRUE(until([&] { return area()->hasActiveFocus(); }));
    }
    EditorSettings& editor() const { return *qobject_cast<EditorSettings*>(controller->editorObject()); }
    QQuickItem* area() const { return findItem("typstArea", true); }
    QString text() const { return area()->property("text").toString(); }
    void select(int anchor, int caret) const {
        QMetaObject::invokeMethod(area(), "select", Q_ARG(int, anchor), Q_ARG(int, caret));
    }
    int fontSize() const { return area()->property("font").value<QFont>().pixelSize(); }
    void shot(const QString& name) {
        if (const QString folder = qEnvironmentVariable("XQT_EDITOR_SHOTS"); !folder.isEmpty()) {
            wait(400);
            window->grabWindow().save(folder + "/" + name + ".png");
        }
    }
    QTemporaryDir tmp;
};
}  // namespace

TEST_F(SourceEditorTest, theZoomKeysChangeTheTextNotThePages) {
    ASSERT_NO_FATAL_FAILURE(show("a.typ", "= Title\nSome text\n"));
    ASSERT_TRUE(until([&] { return controller->tabManager().currentSession() != nullptr; }));
    wait(200);  // (the pages are fitted once they come)
    const int before = fontSize(), pages = controller->property("zoomPercent").toInt();
    key(Qt::Key_Plus, Qt::ControlModifier);
    EXPECT_EQ(fontSize(), before + 1);
    key(Qt::Key_Minus, Qt::ControlModifier);
    key(Qt::Key_Minus, Qt::ControlModifier);
    EXPECT_EQ(fontSize(), before - 1);
    editor().zoom(0);
    EXPECT_EQ(fontSize(), EditorSettings::FONT_SIZE);
    EXPECT_EQ(controller->property("zoomPercent").toInt(), pages) << "the pages stay as they were";
    // The keys on the pages: the pages again
    window->findChild<QQuickItem*>("canvas")->forceActiveFocus();
    key(Qt::Key_Plus, Qt::ControlModifier);
    EXPECT_EQ(fontSize(), EditorSettings::FONT_SIZE);
    EXPECT_GT(controller->property("zoomPercent").toInt(), pages);
}

TEST_F(SourceEditorTest, controlAndTheWheelZoomTheText) {
    ASSERT_NO_FATAL_FAILURE(show("a.typ", "= Title\nSome text\n"));
    const QPointF at = sceneRect(area()).center();
    const auto turn = [&](int angle, Qt::KeyboardModifiers m) {
        QWheelEvent e(at, window->mapToGlobal(at), {}, {0, angle}, Qt::NoButton, m, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(window, &e);
    };
    const int before = fontSize();
    turn(120, Qt::ControlModifier);
    EXPECT_EQ(fontSize(), before + 1);
    turn(-120, Qt::ControlModifier);
    EXPECT_EQ(fontSize(), before);
    turn(120, Qt::NoModifier);
    EXPECT_EQ(fontSize(), before);
}

TEST_F(SourceEditorTest, itsSettingsAreKeptAndShown) {
    ASSERT_NO_FATAL_FAILURE(show("a.typ", "= Title\n" + std::string(400, 'x') + "\n"));
    auto* gutter = findItem("typstGutter", true);
    ASSERT_TRUE(gutter);
    const double numbered = gutter->width();
    editor().setLineNumbers(false);
    EXPECT_FALSE(gutter->property("numbers").toBool());
    EXPECT_LT(gutter->width(), numbered / 2) << "only the bars of changed lines";
    // Lines of at most 40 letters, in the middle of the room
    const double wide = area()->width();
    editor().setLineWidth(40);
    nextFrame();
    EXPECT_LT(area()->width(), wide - 100);
    editor().setWrap(false);
    EXPECT_EQ(area()->property("wrapMode").toInt(), 0);
    editor().setFontSize(1000);
    EXPECT_EQ(editor().fontSize(), EditorSettings::MOST);
    editor().setIndent(4);
    select(0, 0);
    key(Qt::Key_Tab);
    EXPECT_TRUE(text().startsWith("    = Title"));
    // (written to the settings: another object reads the same)
    EditorSettings again(*controller->context().getSettings());
    EXPECT_EQ(again.fontSize(), EditorSettings::MOST);
    EXPECT_EQ(again.indent(), 4);
    EXPECT_FALSE(again.lineNumbers());
    EXPECT_FALSE(again.wrap());
    EXPECT_EQ(again.lineWidth(), 40);
}

TEST_F(SourceEditorTest, theSettingsPageChangesTheEditor) {
    ASSERT_NO_FATAL_FAILURE(show("a.typ", "= Title\nSome text\n"));
    shot("editor");
    auto* settings = find("settingsPage");
    ASSERT_TRUE(settings);
    QMetaObject::invokeMethod(settings, "open");
    ASSERT_TRUE(waitOpened(settings, true));
    QMetaObject::invokeMethod(settings, "showSection", Q_ARG(QVariant, "editor"));
    nextFrame();
    shot("settings");
    QQuickItem* numbers = findInScene("editorLineNumbersSwitch", true);
    ASSERT_TRUE(numbers);
    click(numbers);
    EXPECT_FALSE(editor().lineNumbers());
    // On a phone everything of it is within the window
    window->resize(400, 820);
    nextFrame();
    nextFrame();
    shot("settings-phone");
    numbers = findInScene("editorLineNumbersSwitch", true);
    ASSERT_TRUE(numbers);
    EXPECT_LE(sceneRect(numbers).right(), 400);
    EXPECT_GE(sceneRect(numbers).left(), 0);
    QQuickItem* list = findInScene("editorShortcutList", true);
    ASSERT_TRUE(list);
    scrollIntoView(list);
    nextFrame();
    shot("settings-keys-phone");
    EXPECT_LE(sceneRect(list).right(), 400);
}

TEST_F(SourceEditorTest, linesMoveWithTheKeysOfTheKeymap) {
    ASSERT_NO_FATAL_FAILURE(show("a.typ", "one\ntwo\nthree"));
    select(0, 0);
    key(Qt::Key_Down, Qt::AltModifier);
    EXPECT_EQ(text(), "two\none\nthree");
    key(Qt::Key_Down, Qt::AltModifier | Qt::ShiftModifier);
    EXPECT_EQ(text(), "two\none\none\nthree");
    key(Qt::Key_K, Qt::ControlModifier | Qt::ShiftModifier);
    EXPECT_EQ(text(), "two\none\nthree");
    editor().setKeymap("jetbrains");
    key(Qt::Key_D, Qt::ControlModifier);
    EXPECT_EQ(text(), "two\none\nthree\nthree");
    key(Qt::Key_Down, Qt::AltModifier);
    EXPECT_EQ(text(), "two\none\nthree\nthree") << "not a key of this keymap";
    key(Qt::Key_Y, Qt::ControlModifier);
    EXPECT_EQ(text(), "two\none\nthree") << "the editor's, though Ctrl+Y is redo in the window";
}

TEST_F(SourceEditorTest, aKeyIsChangedInTheSettingsAndKept) {
    ASSERT_NO_FATAL_FAILURE(show("a.typ", "word"));
    auto* settings = find("settingsPage");
    QMetaObject::invokeMethod(settings, "open");
    ASSERT_TRUE(waitOpened(settings, true));
    QMetaObject::invokeMethod(settings, "showSection", Q_ARG(QVariant, "editor"));
    nextFrame();
    // The first row: bold
    QQuickItem* list = findInScene("editorShortcutList", true);
    ASSERT_TRUE(list);
    scrollIntoView(list);
    nextFrame();
    shot("settings-keys");
    QTest::mouseClick(window, Qt::LeftButton, {}, (sceneRect(list).topLeft() + QPointF(80, 60)).toPoint());
    auto* capture = find("editorShortcutCapture");
    ASSERT_TRUE(capture);
    ASSERT_TRUE(waitOpened(capture, true));
    key(Qt::Key_G, Qt::ControlModifier);  // (grouping, on the pages)
    ASSERT_TRUE(waitOpened(capture, false));
    EXPECT_EQ(editor().keys()->keys("strong"), QStringList{"Ctrl+G"});
    QMetaObject::invokeMethod(settings, "close");
    ASSERT_TRUE(waitOpened(settings, false));
    area()->forceActiveFocus();
    select(0, 4);
    key(Qt::Key_G, Qt::ControlModifier);
    EXPECT_EQ(text(), "*word*");
    key(Qt::Key_B, Qt::ControlModifier);
    EXPECT_EQ(text(), "*word*") << "no longer its key";
    EditorSettings again(*controller->context().getSettings());
    EXPECT_EQ(again.keys()->keys("strong"), QStringList{"Ctrl+G"});
}

TEST_F(SourceEditorTest, pairsAreTypedAndAnAddressMakesALink) {
    ASSERT_NO_FATAL_FAILURE(show("a.typ", "see Typst"));
    select(9, 9);
    type(" (x)");
    EXPECT_EQ(text(), "see Typst (x)") << "typed over the one that was there";
    editor().setPairs(false);
    type(" (");
    EXPECT_EQ(text(), "see Typst (x) (");
    QGuiApplication::clipboard()->setText("https://typst.app");
    select(4, 9);
    key(Qt::Key_V, Qt::ControlModifier);
    EXPECT_EQ(text(), "see #link(\"https://typst.app\")[Typst] (x) (");
    select(0, 3);
    key(Qt::Key_V, Qt::ControlModifier);
    EXPECT_TRUE(text().startsWith("#link(\"https://typst.app\")[see] #link"));
}

TEST_F(SourceEditorTest, theWordsAreCounted) {
    ASSERT_NO_FATAL_FAILURE(show("a.typ", "one two\nthree"));
    const auto says = [&](const char* name, const QString& what) {
        return until([&] { return findItem(name, true) && findItem(name, true)->property("text").toString() == what; });
    };
    EXPECT_TRUE(says("typstStatusCount", "3 words, 12 characters"));
    select(0, 7);
    EXPECT_TRUE(says("typstStatusCount", "Selected: 2 words, 7 characters"));
    select(10, 10);
    EXPECT_TRUE(says("typstStatusPlace", "Line 2, column 3"));
}

TEST_F(SourceEditorTest, homeAndGoToLine) {
    ASSERT_NO_FATAL_FAILURE(show("a.typ", "one\n  two\nthree"));
    const auto cursor = [&] { return area()->property("cursorPosition").toInt(); };
    select(8, 8);
    key(Qt::Key_Home);
    EXPECT_EQ(cursor(), 6);
    key(Qt::Key_Home);
    EXPECT_EQ(cursor(), 4);
    key(Qt::Key_G, Qt::ControlModifier);
    QQuickItem* field = nullptr;
    ASSERT_TRUE(until([&] { return (field = findInScene("typstLineField", true)) && field->hasActiveFocus(); }));
    type("3:2");
    key(Qt::Key_Return);
    EXPECT_TRUE(until([&] { return area()->hasActiveFocus(); }));
    EXPECT_EQ(cursor(), 11);
}

TEST_F(SourceEditorTest, hitsAndBracketsAreMarkedBehindTheText) {
    ASSERT_NO_FATAL_FAILURE(show("a.typ", "#figure(caption: [word (a)])\nword and word\n```python\nif x: # word\n  return 1\n```\n"));
    SourceDocument* document = area()->parentItem() ? qobject_cast<TypstControl*>(controller->typstObject())->current() : nullptr;
    ASSERT_TRUE(document);
    select(8, 8);
    wait(300);
    shot("brackets");
    // The bracket at the cursor and its other half have another ground than the letters between them
    const auto ground = [&](const QImage& image, int position) {
        QRectF r;
        QMetaObject::invokeMethod(area(), "positionToRectangle", Q_RETURN_ARG(QRectF, r), Q_ARG(int, position));
        return QColor(image.pixel((area()->mapToScene(r.topLeft()) + QPointF(1, 1)).toPoint()));
    };
    nextFrame();
    QImage image = window->grabWindow();
    EXPECT_EQ(ground(image, 7), QColor("#c6dafc"));
    EXPECT_EQ(ground(image, 27), QColor("#c6dafc"));
    EXPECT_NE(ground(image, 9), QColor("#c6dafc"));
    // All hits, while the search is open, also after the text changed
    key(Qt::Key_F, Qt::ControlModifier);
    ASSERT_TRUE(until([&] { return findItem("searchField", true) != nullptr; }));
    type("word");
    ASSERT_TRUE(until([&] { return document->hits().size() == 4; }));
    shot("hits");
    area()->forceActiveFocus();
    select(29, 29);
    type("x ");
    EXPECT_TRUE(until([&] { return document->hits().size() == 4 && document->hits()[1].first == 31; }));
}

TEST_F(SourceEditorTest, theMarkdownBesideAPageIsWrittenInIt) {
    makeController();
    ASSERT_NO_FATAL_FAILURE(loadWindow({.size = {1300, 850}, .activate = true}));
    controller->newDocument();
    auto* panel = find<QQuickItem>("markdownPanel");
    QMetaObject::invokeMethod(panel, "open", Q_ARG(QVariant, QVariant(0)));
    QQuickItem* text = nullptr;
    ASSERT_TRUE(until([&] { return (text = findItem("markdownArea", true)) && text->hasActiveFocus(); }));
    const auto now = [&] { return text->property("text").toString(); };
    EXPECT_TRUE(findItem("markdownPlaceholder", true));
    type("1. one");
    EXPECT_FALSE(findItem("markdownPlaceholder", true));
    key(Qt::Key_Return);
    type("two");
    key(Qt::Key_Up, Qt::AltModifier);
    EXPECT_EQ(now(), "1. two\n2. one");
    key(Qt::Key_End, Qt::ControlModifier);
    type(" (:");
    EXPECT_EQ(now(), "1. two\n2. one (:)") << "pairs";
    // Closed with Escape, the suggestions stay away for this name; a second Escape is Done
    type("smi");
    ASSERT_TRUE(until([&] { return findInScene("markdownSuggestions", true) != nullptr; }));
    shot("panel");
    key(Qt::Key_Escape);
    EXPECT_TRUE(panel->isVisible());
    type("l");
    wait(250);
    EXPECT_FALSE(findInScene("markdownSuggestions", true));
    key(Qt::Key_Z, Qt::ControlModifier);
    EXPECT_NE(now(), "1. two\n2. one (:smil)") << "undone";
    key(Qt::Key_Escape);
    EXPECT_FALSE(panel->isVisible());
    // The next one has nothing of it to undo
    QMetaObject::invokeMethod(panel, "openBox", Q_ARG(QVariant, 0), Q_ARG(QVariant, 60.0), Q_ARG(QVariant, 500.0));
    ASSERT_TRUE(until([&] { return panel->isVisible(); }));
    EXPECT_EQ(now(), "");
    key(Qt::Key_Z, Qt::ControlModifier);
    EXPECT_EQ(now(), "");
}

// --- text files in the editor (TextPanel.qml, SourceControl.h) -------------------------------------------------------

namespace {
class TextPanelTest: public SourceEditorTest {
protected:
    void open(const char* name, const std::string& bytes, QSize size = {1300, 850}) {
        file = fs::path(tmp.path().toStdString()) / "Library" / name;
        writeFile(file, bytes);
        makeController();
        controller->setLibraryRoot(file.parent_path());
        ASSERT_NO_FATAL_FAILURE(loadWindow({.size = size, .activate = true}));
        ASSERT_TRUE(controller->openPath(test::qstr(file)));
    }
    QQuickItem* textArea() const { return findItem("textArea", true); }
    DocumentSession& session() const { return *controller->tabManager().currentSession(); }
    CanvasView& view() const { return *controller->tabManager().currentView(); }
    /// What the pages show
    std::string onPages() const { return TextDocument::flowText(*session().getDocument()); }
    void write(const QString& words) {
        for (const QChar c: words) {
            QTest::keyClick(window, c.toLatin1());
        }
    }
    fs::path file;
};
}  // namespace

TEST_F(TextPanelTest, aTextFileFillsTheWindowAndIsSavedByteForByte) {
    ASSERT_NO_FATAL_FAILURE(open("todo.txt", "# not a heading\r\n**as it is**\r\n"));
    ASSERT_TRUE(until([&] { return textArea() && textArea()->hasActiveFocus(); })) << "to be written in at once";
    auto* panel = findItem("textPanel", true);
    auto* canvas = findItem("canvas");
    EXPECT_GE(panel->width() + 1, canvas->width()) << "in place of the pages";
    key(Qt::Key_End, Qt::ControlModifier);
    write("done");
    EXPECT_TRUE(session().isModified());
    EXPECT_TRUE(until([&] { return onPages() == "# not a heading\n**as it is**\ndone"; })) << "its pages follow";
    ASSERT_TRUE(controller->save());
    EXPECT_EQ(test::readFile(file), "# not a heading\r\n**as it is**\r\ndone");
    EXPECT_FALSE(session().isModified());
    key(Qt::Key_Z, Qt::ControlModifier);
    EXPECT_EQ(session().currentText(), "# not a heading\n**as it is**\n");
    EXPECT_TRUE(session().isModified());
    // Another program writes the file, with nothing to lose here: it is shown as it is now, one step to undo
    ASSERT_TRUE(controller->save());
    writeFile(file, "from outside\r\n");
    EXPECT_TRUE(until([&] { controller->checkTextFiles(); return textArea()->property("text") == "from outside\n"; }));
    EXPECT_FALSE(session().isModified());
    controller->undo();
    EXPECT_EQ(session().currentText(), "# not a heading\n**as it is**\n");
    // To be read: its pages
    window->setProperty("readOnly", true);
    ASSERT_TRUE(until([&] { return !findItem("textPanel", true); }));
    EXPECT_EQ(onPages(), session().currentText());
    window->setProperty("readOnly", false);
    ASSERT_TRUE(until([&] { return findItem("textPanel", true) != nullptr; }));
}

TEST_F(TextPanelTest, aMarkdownFilesSourceIsBesideItsFormattedPages) {
    ASSERT_NO_FATAL_FAILURE(open("a.md", "# Title\n\nSome words\n"));
    EXPECT_FALSE(findItem("textPanel", true)) << "formatted, on its pages";
    key(Qt::Key_M, Qt::ControlModifier | Qt::ShiftModifier);
    ASSERT_TRUE(until([&] { return textArea() && textArea()->hasActiveFocus(); }));
    auto* panel = findItem("textPanel", true);
    auto* canvas = findItem("canvas");
    EXPECT_NEAR(canvas->x(), panel->x() + panel->width(), 2);
    EXPECT_FALSE(session().isModified());
    key(Qt::Key_End, Qt::ControlModifier);
    write("- [ ] task");
    EXPECT_TRUE(until([&] { return onPages() == "# Title\n\nSome words\n- [ ] task"; }));
    // The formatting bar works on it
    ASSERT_TRUE(QMetaObject::invokeMethod(panel, "applyFormat", Q_ARG(QVariant, "heading2"), Q_ARG(QVariant, "")));
    EXPECT_NE(session().currentText().find("## "), std::string::npos) << session().currentText();
    key(Qt::Key_Z, Qt::ControlModifier);
    EXPECT_EQ(session().currentText().find("## "), std::string::npos);
    // A bookmark, and a to-do ticked on the pages, are changes of the source
    const std::string text = session().currentText();
    controller->toggleBookmark(0);
    EXPECT_NE(session().currentText().find("xqt:bookmark"), std::string::npos);
    EXPECT_NE(textArea()->property("text").toString().indexOf("xqt:bookmark"), -1);
    controller->undo();
    EXPECT_EQ(session().currentText(), text);
    // Formatted again: written on the pages as before, and one step takes back what was written in the source
    key(Qt::Key_M, Qt::ControlModifier | Qt::ShiftModifier);
    ASSERT_TRUE(until([&] { return !findItem("textPanel", true); }));
    EXPECT_EQ(session().currentText(), text);
    EXPECT_EQ(onPages(), text);
    EXPECT_FALSE(session().isReadOnly());
    view().endTextEditing();
    ASSERT_TRUE(controller->canUndo());
    while (controller->canUndo()) {
        controller->undo();
    }
    EXPECT_EQ(session().currentText(), "# Title\n\nSome words\n");
    EXPECT_FALSE(session().isModified());
}

TEST_F(TextPanelTest, aTapOnThePagesGoesToItsPlaceInTheSourceAndTheCursorIsInView) {
    std::string text = "# Title\n\n";
    for (int i = 0; i < 90; ++i) {
        text += "Paragraph " + std::to_string(i) + " with some words.\n\n";
    }
    ASSERT_NO_FATAL_FAILURE(open("long.md", text));
    controller->setTextSource(true);
    ASSERT_TRUE(until([&] { return textArea() && textArea()->hasActiveFocus(); }));
    wait(300);
    // The cursor at the end: the last page
    key(Qt::Key_End, Qt::ControlModifier);
    const auto place = [&](const std::string& what) {
        const size_t page = MarkdownFile::pageOf(*session().getDocument(), text.find(what));
        const Text* box = TextDocument::pageBoxOf(session().getDocument()->getPage(page));
        const auto r = md::sourceRects(*box, box->getText().find(what), box->getText().find(what) + what.size()).front();
        return std::pair(page, QRectF(r.x, r.y, r.width, r.height));
    };
    const auto end = place("Paragraph 89");
    const size_t last = end.first;
    const QRectF lastRect = end.second;
    ASSERT_GT(last, 1u);
    EXPECT_TRUE(until([&] { return view().showsPlace(last, lastRect); }));
    // A tap on a paragraph of the pages
    const auto [page, rect] = place("Paragraph 87");
    ASSERT_TRUE(view().showsPlace(page, rect));
    const QPointF at = view().pageViewRect(page).topLeft() + rect.center() * view().getViewController().zoom();
    QTest::mouseClick(window, Qt::LeftButton, {}, findItem("canvas")->mapToScene(at).toPoint());
    const int from = static_cast<int>(text.find("Paragraph 87"));
    EXPECT_TRUE(until([&] {
        const int p = textArea()->property("cursorPosition").toInt();
        return p >= from && p <= from + 13;
    })) << textArea()->property("cursorPosition").toInt() << " " << from;
}

TEST_F(TextPanelTest, codeOpensInTheEditorAfterEditAnyway) {
    ASSERT_NO_FATAL_FAILURE(open("a.py", "def f():\n    pass\n"));
    EXPECT_FALSE(findItem("textPanel", true));
    ASSERT_TRUE(controller->editAnyway(true));
    ASSERT_TRUE(until([&] { return textArea() && textArea()->hasActiveFocus(); }));
    key(Qt::Key_End);
    key(Qt::Key_Return);
    write("x = 1");
    EXPECT_EQ(session().currentText(), "def f():\n    x = 1\n    pass\n") << "deeper after the colon";
    key(Qt::Key_Slash, Qt::ControlModifier);
    EXPECT_NE(session().currentText().find("    # x = 1"), std::string::npos) << session().currentText();
}

TEST_F(TextPanelTest, theWindowsKeysWorkWhileTheTextHasTheFocus) {
    ASSERT_NO_FATAL_FAILURE(open("a.md", "# One\n\nwords\n"));
    for (const bool reads: {false, true}) {
        window->setProperty("readOnly", reads);
        controller->setTextSource(true);
        ASSERT_TRUE(until([&] { return textArea() && textArea()->property("readOnly").toBool() == reads; }));
        textArea()->forceActiveFocus();
        // (one the text field has a meaning for, its own command, and those of the window)
        key(Qt::Key_A, Qt::ControlModifier);
        EXPECT_EQ(textArea()->property("selectedText").toString().size(), 13) << reads;
        key(Qt::Key_F, Qt::ControlModifier);
        EXPECT_TRUE(until([&] { return window->property("activeFocusItem").value<QQuickItem*>() != textArea(); })) << "the search, " << reads;
        key(Qt::Key_Escape);
        textArea()->forceActiveFocus();
        key(Qt::Key_M, Qt::ControlModifier | Qt::ShiftModifier);
        EXPECT_FALSE(controller->textSource()) << reads;
    }
}

TEST_F(TextPanelTest, theOutlineGoesToAHeading) {
    const std::string text = "# One\n\nwords\n\n## Two\n\nwords\n\n## Twenty\n\nwords\n";
    ASSERT_NO_FATAL_FAILURE(open("a.md", text));
    controller->setTextSource(true);
    ASSERT_TRUE(until([&] { return textArea() && textArea()->hasActiveFocus(); }));
    key(Qt::Key_O, Qt::ControlModifier | Qt::ShiftModifier);
    auto* list = findItem("headingsList", true);
    ASSERT_TRUE(until([&] { return findItem("headingsField", true) && findItem("headingsField")->hasActiveFocus(); }));
    EXPECT_EQ(list->property("count").toInt(), 3);
    shot("outline");
    write("tw");
    EXPECT_EQ(list->property("count").toInt(), 2);
    key(Qt::Key_Down);
    key(Qt::Key_Return);
    ASSERT_TRUE(until([&] { return textArea()->hasActiveFocus(); }));
    EXPECT_EQ(textArea()->property("cursorPosition").toInt(), static_cast<int>(text.find("## Twenty")));
    // Esc leaves everything as it is
    key(Qt::Key_O, Qt::ControlModifier | Qt::ShiftModifier);
    ASSERT_TRUE(until([&] { return findItem("headingsField", true) && findItem("headingsField")->hasActiveFocus(); }));
    key(Qt::Key_Escape);
    ASSERT_TRUE(until([&] { return textArea()->hasActiveFocus(); }));
    EXPECT_EQ(session().currentText(), text);
}

TEST_F(TextPanelTest, picturesOfTheTextPanel) {
    if (!qEnvironmentVariableIsSet("XQT_EDITOR_SHOTS")) {
        GTEST_SKIP() << "XQT_EDITOR_SHOTS not set";
    }
    const std::string text = "# Kalman filter\n\nA *linear* estimator, see [the paper](https://example.org).\n\n"
                             "- [ ] prove it\n- [x] read it\n\n1. predict\n2. update\n\n```python\ndef f(x):\n"
                             "    return x + 1  # one more\n```\n";
    ASSERT_NO_FATAL_FAILURE(open("kalman.md", text));
    controller->setTextSource(true);
    wait(600);
    shot("md-source-wide");
    window->resize(412, 915);
    wait(500);
    shot("md-source-phone");
    window->resize(900, 700);
    wait(500);
    shot("md-source-narrow");
    window->resize(1300, 850);
    writeFile(file.parent_path() / "todo.txt", "Things to do\n\n1. buy milk\n2. write the report\n\n" + text);
    ASSERT_TRUE(controller->openPath(test::qstr(file.parent_path() / "todo.txt")));
    wait(600);
    shot("txt-wide");
    window->resize(412, 915);
    wait(500);
    shot("txt-phone");
}

// XQT_BENCH_TEXT=<kB>: how long a key takes in the largest file that is edited
TEST_F(TextPanelTest, benchTypingInALargeFile) {
    if (!qEnvironmentVariableIsSet("XQT_BENCH_TEXT")) {
        GTEST_SKIP() << "XQT_BENCH_TEXT not set";
    }
    const size_t bytes = static_cast<size_t>(std::max(1, qEnvironmentVariableIntValue("XQT_BENCH_TEXT"))) * 1000;
    const std::string name = qEnvironmentVariable("XQT_BENCH_NAME", "big.txt").toStdString();
    std::string text;
    while (text.size() < bytes) {
        text += "A paragraph with *some* words and `code`, as long as one is on most days of the week.\n\n";
    }
    QElapsedTimer t;
    t.start();
    ASSERT_NO_FATAL_FAILURE(open(name.c_str(), text));
    controller->setTextSource(true);
    ASSERT_TRUE(until([&] { return textArea() && textArea()->hasActiveFocus(); }, 60000));
    const qint64 opened = t.restart();
    wait(1500);
    QMetaObject::invokeMethod(textArea(), "select", Q_ARG(int, int(bytes / 2)), Q_ARG(int, int(bytes / 2)));
    wait(300);
    std::vector<qint64> keys;
    for (int i = 0; i < 30; ++i) {
        t.restart();
        QTest::keyClick(window, 'x');
        QCoreApplication::processEvents();
        window->grabWindow();
        keys.push_back(t.elapsed());
    }
    std::sort(keys.begin(), keys.end());
    t.restart();
    wait(900);
    const qint64 pages = t.elapsed() - 900;
    t.restart();
    controller->undo();
    std::cerr << name << " " << bytes / 1000 << " kB: open " << opened << " ms, key median " << keys[15] << " ms, worst "
              << keys.back() << " ms, pages after it " << pages << " ms, undo " << t.elapsed() << " ms\n";
}
