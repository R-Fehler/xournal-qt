// The source editor in the window (SourceEditor.qml, qt/docs/features/source-editor.md), on a Typst file without the
// compiler. XQT_EDITOR_SHOTS=<folder>: pictures of it and of its settings.
#include <QClipboard>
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
    EXPECT_TRUE(findItem("typstGutter", true));
    editor().setLineNumbers(false);
    EXPECT_FALSE(findItem("typstGutter", true));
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
