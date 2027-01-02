/*
 * xournal-qt: links between documents in the real window (qt/docs/features/links.md): a tapped link asks where to open
 * the document (a new tab, the reference, here), remembers the choice if asked to, goes to the chapter, heading or
 * page, and Back and Forward go across documents.
 *
 * @license GNU GPLv2 or later
 */
#include <fstream>
#include <functional>

#include <QClipboard>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QMouseEvent>
#include <QMimeData>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <gtest/gtest.h>

#include "shell/CanvasActions.h"
#include "model/Document.h"
#include "model/Layer.h"
#include "model/Text.h"
#include "model/XojPage.h"
#include "canvas/CanvasView.h"
#include "app/SourceControl.h"
#include "app/SourceDocument.h"
#include "canvas/MarkdownEditor.h"
#include "control/tools/EditSelection.h"
#include "session/DocumentLink.h"
#include "markdown/MdBox.h"
#include "session/DocumentSession.h"
#include "session/PageNoteSpace.h"
#include "shell/LibraryModel.h"
#include "shell/PageSketches.h"
#include "shell/DocumentCovers.h"
#include "shell/RecentFiles.h"
#include "shell/ReferenceMode.h"
#include "shell/SettingsModel.h"
#include "shell/TabManager.h"
#include "shell/Thumbnails.h"
#include "shell/HitPages.h"
#include "shell/MdSnippets.h"

#include "AppController.h"
#include "UiFixture.h"
#include "support/TestSupport.h"

using xqt::test::writeFile;

namespace fs = std::filesystem;

namespace {

class DocumentLinksTest: public xqt::test::UiFixture {
protected:
    void SetUp() override {
        ASSERT_TRUE(tmp.isValid());
        root = fs::path(tmp.path().toStdString());
        makeController();
        settings()->set("linkOpening", "ask");
        makeDocuments();
        controller->setLibraryRoot(root);
        qobject_cast<xqt::RecentFiles*>(controller->recentModel())->clear();
        ASSERT_NO_FATAL_FAILURE(loadWindow());
        wait(100);
    }
    void TearDown() override {
        settings()->set("linkOpening", "ask");
        closeApp();
    }
    xqt::SettingsModel* settings() const { return qobject_cast<xqt::SettingsModel*>(controller->settingsModel()); }

    /// Lectures/kalman.xopp: 5 pages, the chapter "Prediction step" on page 4; Notes/a.md links to it and to b.md,
    /// whose "Part two" is on its second page.
    void makeDocuments() {
        controller->newDocument();
        ASSERT_TRUE(controller->insertPages(1, 0, -1, false, 4));
        ASSERT_TRUE(controller->addChapter(3, "Prediction step", 0));
        fs::create_directories(root / "Lectures");
        ASSERT_TRUE(controller->saveAs(QUrl::fromLocalFile(QString::fromStdString((root / "Lectures" / "kalman.xopp").string()))));
        controller->closeTab(0);
        writeFile(root / "Notes" / "a.md",
                  "# Notes\n\nSee [Kalman](../Lectures/kalman.xopp#chapter=Prediction%20step&page=2) first.\n\n"
                  "Then [[b#Part two]] and [gone](../Lectures/kalman.xopp#chapter=Gone&page=5).\n\n"
                  "And [lost](../Lectures/lost.xopp#page=1).\n");
        std::string b = "# Part one\n\n";
        for (int i = 0; i < 80; ++i) {
            b += "A line of the first part, number " + std::to_string(i) + ".\n\n";
        }
        b += "## Part two\n\nThe second part.\n";
        writeFile(root / "Notes" / "b.md", b);
    }

    xqt::DocumentSession* current() const { return controller->tabManager().currentSession(); }
    xqt::SourceDocument* sourceDoc() const {
        auto* c = qobject_cast<xqt::SourceControl*>(controller->property("sources").value<QObject*>());
        return c ? c->current() : nullptr;
    }
    std::string currentFile() const { return current() ? current()->documentFile().filename().string() : ""; }

    /// Ctrl + click on the words `text` of the current text document's page (text mode follows links so).
    void tapText(const std::string& text) {
        auto* canvasItem = find<QQuickItem>("canvas");
        auto* view = qobject_cast<xqt::CanvasView*>(canvasItem->property("view").value<QObject*>());
        ASSERT_NE(view, nullptr);
        const size_t page = current()->getCurrentPageNo();
        const Text* box = nullptr;
        {
            Layer* layer = xqt::md::markdownLayer(current()->getDocument()->getPage(page));
            ASSERT_NE(layer, nullptr);
            box = xqt::md::boxOf(*layer);
        }
        ASSERT_NE(box, nullptr);
        const auto rects = xqt::md::findText(*box, text);
        ASSERT_FALSE(rects.empty()) << text;
        const auto& r = rects.front();
        view->getViewController().scrollToPageRect(page, QRectF(r.x, r.y, r.width, r.height));
        wait(100);
        const QPointF at = view->pageViewRect(page).topLeft() +
                           QPointF(r.x + r.width / 2, r.y + r.height / 2) * view->getViewController().zoom();
        QTest::mouseClick(window, Qt::LeftButton, Qt::ControlModifier, canvasItem->mapToScene(at).toPoint());
        wait(80);
    }
    bool popupOpen() const { return find("linkPopup")->property("opened").toBool(); }
    /// The middle of the words `text` on the current text document's page (window coordinates), scrolled into view
    QPoint textPlace(const std::string& text) {
        auto* canvasItem = find<QQuickItem>("canvas");
        auto* view = qobject_cast<xqt::CanvasView*>(canvasItem->property("view").value<QObject*>());
        const size_t page = current()->getCurrentPageNo();
        const Text* box = xqt::md::boxOf(*xqt::md::markdownLayer(current()->getDocument()->getPage(page)));
        const auto rects = xqt::md::findText(*box, text);
        if (rects.empty()) {
            ADD_FAILURE() << text;
            return {};
        }
        const auto& r = rects.front();
        view->getViewController().scrollToPageRect(page, QRectF(r.x, r.y, r.width, r.height));
        wait(100);
        const QPointF at = view->pageViewRect(page).topLeft() +
                           QPointF(r.x + r.width / 2, r.y + r.height / 2) * view->getViewController().zoom();
        return canvasItem->mapToScene(at).toPoint();
    }
    /// The status line under the canvas: its text while it is shown, else ""
    QString statusLine() const {
        auto* line = find<QQuickItem>("linkStatusLine");
        return line && line->property("shown").toBool() ? line->property("text").toString() : QString();
    }

    QTemporaryDir tmp;
    fs::path root;
};
}  // namespace

TEST_F(DocumentLinksTest, aTappedLinkAsksWhereAndBackAndForwardGoAcrossDocuments) {
    ASSERT_TRUE(controller->openPath(QString::fromStdString((root / "Notes" / "a.md").string())));
    wait(200);
    ASSERT_EQ(currentFile(), "a.md");
    tapText("Kalman");
    until([&] { return popupOpen(); });
    ASSERT_TRUE(popupOpen()) << "a link to a document asks where to open it";
    EXPECT_NE(find("linkLabel")->property("text").toString().indexOf("kalman.xopp"), -1)
            << find("linkLabel")->property("text").toString().toStdString();
    click(find<QQuickItem>("linkNewTab"));
    until([&] { return currentFile() == "kalman.xopp"; });
    ASSERT_EQ(currentFile(), "kalman.xopp");
    EXPECT_EQ(controller->tabCount(), 2);
    EXPECT_EQ(controller->pageNumber(), 4) << "the chapter's page, not the saved one";

    // Back to the notes, forward to the lecture: across the documents
    ASSERT_TRUE(controller->canGoBack());
    controller->navigateBack();
    until([&] { return currentFile() == "a.md"; });
    EXPECT_EQ(currentFile(), "a.md");
    EXPECT_EQ(controller->tabCount(), 2) << "the lecture stays open";
    ASSERT_TRUE(controller->canGoForward());
    controller->navigateForward();
    until([&] { return currentFile() == "kalman.xopp"; });
    EXPECT_EQ(currentFile(), "kalman.xopp");
    EXPECT_EQ(controller->pageNumber(), 4);

    // Back, then the same link again: the open lecture is switched to, not opened twice
    controller->navigateBack();
    until([&] { return currentFile() == "a.md"; });
    controller->goToPage(0);
    tapText("Kalman");
    until([&] { return popupOpen(); });
    click(find<QQuickItem>("linkNewTab"));
    until([&] { return currentFile() == "kalman.xopp"; });
    EXPECT_EQ(controller->tabCount(), 2);
}

// The window's history (qt/docs/features/navigation.md): files opened, tabs switched and jumps in a text are steps
// too; Alt+Left also while the cursor is in a text, the mouse's side buttons, the arrows in the tab strip.
TEST_F(DocumentLinksTest, backAndForwardGoThroughOpenedFilesSwitchedTabsAndJumpsInAText) {
    std::string lines;
    for (int i = 1; i <= 120; ++i) {
        lines += "Line " + std::to_string(i) + "\n";
    }
    writeFile(root / "Notes" / "todo.txt", lines);
    auto* back = find<QQuickItem>("historyBack");
    ASSERT_NE(back, nullptr) << "back and forward are in the tab strip";
    ASSERT_NE(find<QQuickItem>("historyForward"), nullptr);
    EXPECT_FALSE(back->isEnabled());

    // Opening a file is a step
    ASSERT_TRUE(controller->openPath(QString::fromStdString((root / "Notes" / "a.md").string())));
    wait(100);
    ASSERT_TRUE(controller->openPath(QString::fromStdString((root / "Lectures" / "kalman.xopp").string())));
    until([&] { return controller->canGoBack(); });
    ASSERT_TRUE(controller->canGoBack()) << "opened from a.md";
    EXPECT_TRUE(back->isEnabled());
    EXPECT_FALSE(find<QQuickItem>("navPill")->isVisible()) << "the tab strip has them: no pill besides";

    // A tab switched to is a step: Back goes to the tab before, Forward again
    controller->setCurrentTab(0);
    until([&] { return currentFile() == "a.md"; });
    wait(50);
    controller->navigateBack();
    until([&] { return currentFile() == "kalman.xopp"; });
    EXPECT_EQ(currentFile(), "kalman.xopp");
    ASSERT_TRUE(controller->canGoForward());
    controller->navigateForward();
    until([&] { return currentFile() == "a.md"; });
    EXPECT_EQ(currentFile(), "a.md");

    // A jump in a text: Ctrl+G to line 100, then Back to where the cursor was
    ASSERT_TRUE(controller->openPath(QString::fromStdString((root / "Notes" / "todo.txt").string())));
    until([&] { return sourceDoc(); });
    auto* text = sourceDoc();
    ASSERT_NE(text, nullptr);
    wait(100);
    const int start = text->cursorPosition();
    ASSERT_TRUE(text->goToPlace("100"));
    until([&] { return text->cursorPosition() > 500; });
    const int far = text->cursorPosition();
    EXPECT_GT(far, 500);
    QQuickItem* area = nullptr;  // (the shown one: each open text has its editor)
    until([&] { return (area = findItem("textArea", true)) != nullptr; });
    ASSERT_NE(area, nullptr);
    area->forceActiveFocus();
    ASSERT_TRUE(area->hasActiveFocus());
    key(Qt::Key_Left, Qt::AltModifier);  // (in the text: Back, not a key of the text)
    until([&] { return text->cursorPosition() == start; });
    EXPECT_EQ(text->cursorPosition(), start) << "Alt+Left in the text goes back to where the cursor was";
    EXPECT_EQ(currentFile(), "todo.txt");

    // The mouse's side buttons, the arrows of the tab strip
    controller->navigateForward();
    until([&] { return text->cursorPosition() == far; });
    EXPECT_EQ(text->cursorPosition(), far);
    const QPointF middle(window->width() / 2.0, window->height() / 2.0);
    QMouseEvent press(QEvent::MouseButtonPress, middle, middle, Qt::BackButton, Qt::BackButton, Qt::NoModifier);
    QMouseEvent release(QEvent::MouseButtonRelease, middle, middle, Qt::BackButton, Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(window, &press);
    QCoreApplication::sendEvent(window, &release);
    until([&] { return text->cursorPosition() == start; });
    EXPECT_EQ(text->cursorPosition(), start) << "the side button goes back: first the jump in the text";
    click(back);
    until([&] { return currentFile() == "a.md"; });
    EXPECT_EQ(currentFile(), "a.md") << "then the file before it";
    click(find<QQuickItem>("historyForward"));
    until([&] { return currentFile() == "todo.txt"; });
    EXPECT_EQ(currentFile(), "todo.txt");
}

// Go to a heading in a document with pages: its table of contents (here: the chapter written in it), a step of Back
TEST_F(DocumentLinksTest, goToAHeadingOfADocumentGoesToItsPage) {
    ASSERT_TRUE(controller->openPath(QString::fromStdString((root / "Lectures" / "kalman.xopp").string())));
    wait(200);
    controller->goToPage(0);
    key(Qt::Key_O, Qt::ControlModifier | Qt::ShiftModifier);
    ASSERT_TRUE(until([&] { return findItem("headingsField", true) && findItem("headingsField")->hasActiveFocus(); }));
    QQuickItem* list = findItem("headingsList", true);
    ASSERT_TRUE(until([&] { return list->property("count").toInt() >= 1; }));
    type("predic");
    key(Qt::Key_Return);
    EXPECT_TRUE(until([&] { return controller->pageNumber() == 4; })) << controller->pageNumber();
    ASSERT_TRUE(controller->canGoBack());
    controller->navigateBack();
    EXPECT_TRUE(until([&] { return controller->pageNumber() == 1; }));
}

TEST_F(DocumentLinksTest, openHereReplacesTheDocumentAndTheChoiceIsRemembered) {
    ASSERT_TRUE(controller->openPath(QString::fromStdString((root / "Notes" / "a.md").string())));
    wait(200);
    tapText("Kalman");
    until([&] { return popupOpen(); });
    ASSERT_TRUE(popupOpen());
    click(find<QQuickItem>("linkRemember"));
    click(find<QQuickItem>("linkHere"));
    until([&] { return currentFile() == "kalman.xopp"; });
    EXPECT_EQ(currentFile(), "kalman.xopp");
    EXPECT_EQ(controller->tabCount(), 1) << "the notes had no changes: they went";
    EXPECT_EQ(settings()->get("linkOpening").toString(), "here");

    // Back opens the notes again, in place of the lecture
    ASSERT_TRUE(controller->canGoBack());
    controller->navigateBack();
    until([&] { return currentFile() == "a.md"; });
    EXPECT_EQ(currentFile(), "a.md");
    EXPECT_EQ(controller->tabCount(), 1);

    // Remembered: no question any more
    wait(500);  // (opened again: the canvas takes it over first)
    controller->goToPage(0);
    QSignalSpy tapped(controller.get(), &AppController::linkTapped);
    tapText("Kalman");
    EXPECT_EQ(tapped.count(), 1);
    until([&] { return currentFile() == "kalman.xopp"; });
    EXPECT_EQ(currentFile(), "kalman.xopp");
    EXPECT_FALSE(popupOpen());
}

TEST_F(DocumentLinksTest, wikiLinksHeadingsReferenceAndWhatWasNotFound) {
    ASSERT_TRUE(controller->openPath(QString::fromStdString((root / "Notes" / "a.md").string())));
    wait(200);
    // [[b#Part two]]: the file of that name next to it, at the heading (on its second page)
    tapText("b#Part two");
    until([&] { return popupOpen(); });
    ASSERT_TRUE(popupOpen());
    click(find<QQuickItem>("linkNewTab"));
    until([&] { return currentFile() == "b.md"; });
    ASSERT_EQ(currentFile(), "b.md");
    EXPECT_GT(controller->pageNumber(), 1) << "at the heading";
    controller->navigateBack();
    until([&] { return currentFile() == "a.md"; });

    // A chapter that is gone: the saved page, and a note says so
    QSignalSpy notes(controller.get(), &AppController::pageActionDone);
    ASSERT_TRUE(controller->followDocumentLink("../Lectures/kalman.xopp#chapter=Gone&page=5", "tab"));
    EXPECT_EQ(currentFile(), "kalman.xopp");
    EXPECT_EQ(controller->pageNumber(), 5);
    ASSERT_FALSE(notes.isEmpty());
    EXPECT_EQ(notes.last().at(0).toString(), "Chapter \"Gone\" not found, opened page 5");

    // As the reference, beside the notes
    controller->navigateBack();
    until([&] { return currentFile() == "a.md"; });
    ASSERT_TRUE(controller->followDocumentLink("../Lectures/kalman.xopp#page=2", "reference"));
    EXPECT_EQ(currentFile(), "a.md");
    EXPECT_TRUE(controller->reference().active());
    EXPECT_EQ(controller->reference().actions().pageNumber(), 2);

    // A file that is not there: said (the window offers to locate it), nothing opens
    QSignalSpy messages(controller.get(), &AppController::linkTargetMissing);
    const int tabs = controller->tabCount();
    EXPECT_FALSE(controller->followDocumentLink("../Lectures/nothing.xopp#page=2", "tab"));
    EXPECT_EQ(controller->tabCount(), tabs);
    EXPECT_FALSE(messages.isEmpty());
    // Web addresses are not links to documents
    EXPECT_FALSE(controller->documentLink("https://example.org/a.pdf").value("document").toBool());
    EXPECT_TRUE(controller->documentLink("../Lectures/kalman.xopp#page=2").value("found").toBool());
}

// A link to a part of a page (`rect=`) shows that part and marks it for a moment, wherever the document opens
TEST_F(DocumentLinksTest, aLinkToAPartOfAPageShowsAndMarksIt) {
    const QRectF part(300, 760, 120, 40);  // (low on the page: not in sight when its top is)
    const QString uri = "../Lectures/kalman.xopp#page=3&rect=300,760,120,40";
    const auto shows = [&](xqt::CanvasView* view, const QRectF& rect) {
        const auto& vc = view->getViewController();
        const QRectF page = view->pageViewRect(2);
        const QRectF there(page.topLeft() + rect.topLeft() * vc.zoom(), rect.size() * vc.zoom());
        return view->currentPageNo() == 2 && QRectF(QPointF(0, 0), vc.viewSize()).contains(there);
    };
    const auto marked = [](xqt::CanvasView* view) {
        return view && view->placeMark() ? view->placeMark()->rect : QRectF();
    };
    const auto mainView = [&] { return controller->tabManager().currentView(); };
    ASSERT_TRUE(controller->openPath(QString::fromStdString((root / "Notes" / "a.md").string())));
    wait(200);

    // In a new tab (the view has no size when the link is followed)
    ASSERT_TRUE(controller->followDocumentLink(uri, "tab"));
    ASSERT_EQ(currentFile(), "kalman.xopp");
    EXPECT_EQ(marked(mainView()), part);
    until([&] { return shows(mainView(), part); });
    EXPECT_TRUE(shows(mainView(), part));
    until([&] { return !mainView()->placeMark(); }, 12000);
    EXPECT_FALSE(mainView()->placeMark()) << "for a moment only";

    // In the document itself, from its first page; Back returns there
    controller->goToPage(0);
    wait(100);
    ASSERT_TRUE(controller->followDocumentLink("#page=3&rect=300,760,120,40", "tab"));
    EXPECT_EQ(marked(mainView()), part);
    EXPECT_TRUE(shows(mainView(), part));
    ASSERT_TRUE(controller->canGoBack());
    controller->navigateBack();
    until([&] { return controller->pageNumber() == 1; });
    EXPECT_EQ(controller->pageNumber(), 1);

    // Space for notes at the left and the top moves the page's content: the link still leads to it
    ASSERT_EQ(xqt::notespace::apply(*current(), {2}, {150, 100, 0, 0, false}), 1u);
    ASSERT_TRUE(controller->followDocumentLink("#page=3&rect=300,760,120,40", "tab"));
    EXPECT_EQ(marked(mainView()), part.translated(150, 100));
    EXPECT_TRUE(shows(mainView(), part.translated(150, 100)));
    controller->undo();

    // Beside the notes
    ASSERT_TRUE(controller->openPath(QString::fromStdString((root / "Notes" / "a.md").string())));
    wait(100);
    ASSERT_TRUE(controller->followDocumentLink(uri, "reference"));
    EXPECT_EQ(currentFile(), "a.md");
    auto* beside = qobject_cast<xqt::CanvasView*>(controller->reference().property("view").value<QObject*>());
    ASSERT_NE(beside, nullptr);
    EXPECT_EQ(marked(beside), part);
    until([&] { return shows(beside, part); });
    EXPECT_TRUE(shows(beside, part));
}

TEST_F(DocumentLinksTest, copiedLinksArePastedAsMarkdownAndAsMarkers) {
    const QString kalman = QString::fromStdString((root / "Lectures" / "kalman.xopp").string());
    ASSERT_TRUE(controller->openPath(kalman));
    wait(200);
    // A page: on the clipboard as the app's link, as Markdown and as HTML
    controller->copyPageLink(2);
    const QMimeData* mime = QGuiApplication::clipboard()->mimeData();
    ASSERT_TRUE(mime->hasFormat(xqt::links::MIME));
    EXPECT_EQ(mime->text(), "[kalman, page 3](" + kalman + "#page=3)");
    EXPECT_NE(mime->html().indexOf("file://"), -1);
    // A chapter
    controller->copyChapterLink(3, "Prediction step");
    EXPECT_EQ(QGuiApplication::clipboard()->text(), "[kalman, Prediction step](" + kalman + "#chapter=Prediction%20step&page=4)");

    // Pasted into a .md being written: relative to it
    ASSERT_TRUE(controller->openPath(QString::fromStdString((root / "Notes" / "a.md").string())));
    wait(300);
    auto* canvasItem = find<QQuickItem>("canvas");
    auto* view = qobject_cast<xqt::CanvasView*>(canvasItem->property("view").value<QObject*>());
    ASSERT_NE(view, nullptr);
    ASSERT_TRUE(view->ensureTextEditor());
    xqt::MarkdownEditor* editor = view->getMarkdownEditor();
    ASSERT_NE(editor, nullptr);
    QTest::keyClick(window, Qt::Key_V, Qt::ControlModifier);
    wait(50);
    EXPECT_NE(editor->text().find("[kalman, Prediction step](../Lectures/kalman.xopp#chapter=Prediction%20step&page=4)"),
              std::string::npos)
            << editor->text();
    view->endTextEditing();
    controller->undo();

    // A library card
    ASSERT_TRUE(controller->copyDocumentLink(QString::fromStdString((root / "Notes" / "b.md").string())));
    EXPECT_EQ(QGuiApplication::clipboard()->text(),
              "[b](" + QString::fromStdString((root / "Notes" / "b.md").string()) + ")");

    // On a page of notes: a link marker in the Markdown layer, readable as Markdown; undo takes it away
    controller->newDocument();
    ASSERT_TRUE(controller->saveAs(QUrl::fromLocalFile(QString::fromStdString((root / "Notes" / "sketch.xopp").string()))));
    controller->copyDocumentLink(kalman, 3);
    view = qobject_cast<xqt::CanvasView*>(canvasItem->property("view").value<QObject*>());
    ASSERT_TRUE(controller->pasteElements());
    PageRef page = current()->getDocument()->getPage(0);
    Layer* layer = xqt::md::markdownLayer(page);
    ASSERT_NE(layer, nullptr);
    const Text* marker = xqt::md::boxOf(*layer);
    ASSERT_NE(marker, nullptr);
    EXPECT_EQ(marker->getText(),
              "[\xF0\x9F\x94\x97 kalman, page 4](../Lectures/kalman.xopp#page=4&text=prediction%20step)")
            << "a page without a PDF page: the page's first words";
    EXPECT_LT(marker->getWrap(), 250) << "as wide as its text";

    // A tap on it asks where to open the lecture
    controller->selectTool("hand");
    const auto r = xqt::md::boxRect(*marker);
    view->getViewController().scrollToPageRect(0, QRectF(r.x, r.y, r.width, r.height));
    wait(100);
    const QPointF at = view->pageViewRect(0).topLeft() +
                       QPointF(r.x + r.width / 2, r.y + r.height / 2) * view->getViewController().zoom();
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, canvasItem->mapToScene(at).toPoint());
    until([&] { return popupOpen(); });
    ASSERT_TRUE(popupOpen());
    EXPECT_NE(find("linkLabel")->property("text").toString().indexOf("kalman.xopp"), -1);
    QMetaObject::invokeMethod(find("linkPopup"), "close");
    wait(100);
    controller->undo();
    EXPECT_EQ(xqt::md::boxOf(*layer), nullptr) << "undone";

    // With something selected: the marker goes next to it
    ASSERT_TRUE(view->pasteText("A sketch", QPointF(view->pageViewRect(0).topLeft() + QPointF(60, 60))));
    controller->selectTool("selectRect");
    view->selectAllOnPage();
    ASSERT_NE(view->getSelection(), nullptr);
    const auto selected = view->getSelection()->getRect();
    ASSERT_TRUE(controller->pasteElements());
    const Text* next = xqt::md::boxOf(*layer);
    ASSERT_NE(next, nullptr);
    EXPECT_NEAR(next->getTransformation().shift.x, selected.x + selected.width + 4, 1);
    EXPECT_NEAR(next->getTransformation().shift.y, selected.y, 1);
}

namespace {
std::string readText(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
}  // namespace

TEST_F(DocumentLinksTest, renamingInTheLibraryUpdatesTheLinksAndBacklinksAreListed) {
    auto* library = qobject_cast<xqt::LibraryModel*>(controller->libraryModel());
    const fs::path kalman = root / "Lectures" / "kalman.xopp";
    // A sketch with a link marker to the lecture (closed), and the note with links to it (open)
    controller->newDocument();
    ASSERT_TRUE(controller->saveAs(QUrl::fromLocalFile(QString::fromStdString((root / "Notes" / "sketch.xopp").string()))));
    ASSERT_TRUE(controller->copyDocumentLink(QString::fromStdString(kalman.string()), 1));
    ASSERT_TRUE(controller->pasteElements());
    ASSERT_TRUE(controller->save());
    controller->closeTab(controller->currentTab());
    ASSERT_TRUE(controller->openPath(QString::fromStdString((root / "Notes" / "a.md").string())));
    library->refresh();
    library->searchIndex()->waitForDone();

    // Linked from
    ASSERT_TRUE(controller->openPath(QString::fromStdString(kalman.string())));
    const QVariantList from = controller->backlinks();
    ASSERT_EQ(from.size(), 2);
    QStringList names;
    for (const QVariant& v: from) {
        names << v.toMap().value("name").toString();
    }
    names.sort();
    EXPECT_EQ(names, (QStringList{"a", "sketch"}));

    // Renamed in the library: the open note is changed through itself (undo), the closed sketch in the background
    QSignalSpy notes(controller.get(), &AppController::pageActionDone);
    library->setFolder("Lectures");
    const int row = library->rowOf(QString::fromStdString(kalman.string()));
    ASSERT_GE(row, 0);
    ASSERT_TRUE(library->rename(row, "Kalman filter"));
    until([&] {
        auto loaded = xqt::DocumentSession::loadFile(root / "Notes" / "sketch.xopp");
        Layer* layer = loaded.document ? xqt::md::markdownLayer(loaded.document->getPage(0)) : nullptr;
        return layer && xqt::md::boxOf(*layer) &&
               xqt::md::boxOf(*layer)->getText().find("Kalman%20filter.xopp#page=2") != std::string::npos;
    }, 5000);
    auto sketch = xqt::DocumentSession::loadFile(root / "Notes" / "sketch.xopp");
    ASSERT_TRUE(sketch.document);
    Layer* layer = xqt::md::markdownLayer(sketch.document->getPage(0));
    ASSERT_NE(layer, nullptr);
    EXPECT_EQ(xqt::md::boxOf(*layer)->getText(),
              "[\xF0\x9F\x94\x97 kalman, page 2](../Lectures/Kalman%20filter.xopp#page=2)");
    until([&] { return readText(root / "Notes" / "a.md").find("Kalman%20filter.xopp") != std::string::npos; }, 3000);
    const std::string note = readText(root / "Notes" / "a.md");
    EXPECT_NE(note.find("[Kalman](../Lectures/Kalman%20filter.xopp#chapter=Prediction%20step&page=2)"), std::string::npos)
            << note;
    EXPECT_NE(note.find("[gone](../Lectures/Kalman%20filter.xopp#chapter=Gone&page=5)"), std::string::npos) << note;
    EXPECT_NE(note.find("[[b#Part two]]"), std::string::npos) << "the rest as it was";
    until([&] {
        for (const auto& args: notes) {
            if (args.at(0).toString().startsWith("Updated")) {
                return true;
            }
        }
        return false;
    }, 3000);
    bool said = false;
    for (const auto& args: notes) {
        said = said || args.at(0).toString().startsWith("Updated ");
    }
    EXPECT_TRUE(said) << "a note says so";
}

TEST_F(DocumentLinksTest, aLinkWhoseFileWasMovedElsewhereIsFoundOrLocated) {
    auto* library = qobject_cast<xqt::LibraryModel*>(controller->libraryModel());
    // Moved by another program
    fs::create_directories(root / "Archive");
    fs::rename(root / "Lectures" / "kalman.xopp", root / "Archive" / "kalman.xopp");
    library->refresh();
    library->searchIndex()->waitForDone();
    ASSERT_TRUE(controller->openPath(QString::fromStdString((root / "Notes" / "a.md").string())));
    wait(200);
    QSignalSpy found(controller.get(), &AppController::linkTargetFound);
    ASSERT_TRUE(controller->followDocumentLink("../Lectures/kalman.xopp#chapter=Prediction%20step&page=2", "tab"));
    EXPECT_EQ(currentFile(), "kalman.xopp");
    EXPECT_EQ(controller->pageNumber(), 4);
    ASSERT_EQ(found.count(), 1);
    EXPECT_EQ(found.first().at(1).toString(), "Archive");
    until([&] { return find("linkFoundDialog")->property("opened").toBool(); });
    EXPECT_TRUE(find("linkFoundDialog")->property("opened").toBool());
    QMetaObject::invokeMethod(find("linkFoundDialog"), "close");
    ASSERT_TRUE(controller->updateFoundLink());
    xqt::DocumentSession* note = controller->tabManager().session(0);
    EXPECT_NE(note->currentText().find("[Kalman](../Archive/kalman.xopp#chapter=Prediction%20step&page=2)"),
              std::string::npos)
            << note->currentText();

    // Nothing like it: the reader locates it
    controller->setCurrentTab(0);
    QSignalSpy missing(controller.get(), &AppController::linkTargetMissing);
    EXPECT_FALSE(controller->followDocumentLink("../Lectures/lost.xopp#page=1", "tab"));
    ASSERT_EQ(missing.count(), 1);
    EXPECT_EQ(missing.first().at(0).toString(), "lost.xopp");
    until([&] { return find("linkMissingDialog")->property("opened").toBool(); });
    EXPECT_TRUE(find("linkMissingDialog")->property("opened").toBool());
    QMetaObject::invokeMethod(find("linkMissingDialog"), "close");
    ASSERT_TRUE(controller->relinkTo(QUrl::fromLocalFile(QString::fromStdString((root / "Archive" / "kalman.xopp").string()))));
    EXPECT_EQ(currentFile(), "kalman.xopp") << "followed";
    EXPECT_NE(note->currentText().find("[lost](../Archive/kalman.xopp#page=1)"), std::string::npos) << note->currentText();
}

// References in a text (qt/docs/features/md-references.md): the popup says what is there (a figure's caption, the text of
// a footnote); followed, the place is in sight, also on another page; Back comes back.
TEST_F(DocumentLinksTest, referencesLeadToTheirPlaceInTheText) {
    std::string text = "---\nnumbersections: true\n---\n\nSee @fig:gear, @sec:end and a note[^1].\n\n";
    for (int i = 0; i < 80; ++i) {
        text += "A line of the text, number " + std::to_string(i) + ".\n\n";
    }
    text += "![A gear](gear.png){#fig:gear}\n\n# The end {#sec:end}\n\n[^1]: What the note says.\n";
    writeFile(root / "Notes" / "paper.md", text);
    ASSERT_TRUE(controller->openPath(QString::fromStdString((root / "Notes" / "paper.md").string())));
    wait(200);
    ASSERT_GE(controller->pageCount(), 3);
    EXPECT_EQ(controller->documentLink("#sec:end").value("place").toString(), "1 The end");
    EXPECT_EQ(controller->documentLink("#fn:1").value("place").toString(), "What the note says.");
    tapText("fig.");
    until([&] { return popupOpen(); });
    ASSERT_TRUE(popupOpen());
    EXPECT_EQ(find("linkLabel")->property("text").toString(), "Figure 1: A gear");
    click(find<QQuickItem>("linkButton"));
    until([&] { return controller->pageNumber() == controller->pageCount(); });
    EXPECT_EQ(controller->pageNumber(), controller->pageCount());
    // The caption is in sight
    auto* canvasItem = find<QQuickItem>("canvas");
    auto* view = qobject_cast<xqt::CanvasView*>(canvasItem->property("view").value<QObject*>());
    const auto page = static_cast<size_t>(controller->pageCount() - 1);
    const Text* box = xqt::md::boxOf(*xqt::md::markdownLayer(current()->getDocument()->getPage(page)));
    const auto rects = xqt::md::findText(*box, "Figure");
    ASSERT_FALSE(rects.empty());
    const QPointF at = view->pageViewRect(page).topLeft() + QPointF(rects[0].x, rects[0].y) * view->getViewController().zoom();
    EXPECT_TRUE(QRectF(0, 0, canvasItem->width(), canvasItem->height()).contains(at)) << at.y();
    ASSERT_TRUE(controller->canGoBack());
    controller->navigateBack();
    until([&] { return controller->pageNumber() == 1; });
    EXPECT_EQ(controller->pageNumber(), 1);
}

// Settings → Markdown: the names of figures, … in references and captions; open texts show them at once.
TEST_F(DocumentLinksTest, theNamesOfReferencesAreSet) {
    writeFile(root / "Notes" / "paper.md",
              "See @fig:gear and [@fig:gear; @fig:b].\n\n![A gear](gear.png){#fig:gear}\n\n![B](b.png){#fig:b}\n");
    ASSERT_TRUE(controller->openPath(QString::fromStdString((root / "Notes" / "paper.md").string())));
    wait(200);
    const auto pageShows = [&](const char* text) {
        const Text* box = xqt::md::boxOf(*xqt::md::markdownLayer(current()->getDocument()->getPage(0)));
        return !xqt::md::findText(*box, text).empty();
    };
    ASSERT_TRUE(pageShows("fig."));
    auto* sheet = find("settingsPage");
    QMetaObject::invokeMethod(sheet, "open");
    ASSERT_TRUE(waitOpened(sheet, true));
    QMetaObject::invokeMethod(sheet, "showSection", Q_ARG(QVariant, "markdown"));
    wait(300);
    const auto write = [&](const char* field, const char* text) {
        click(findItem(field));
        type(text);
        key(Qt::Key_Return);
    };
    ASSERT_TRUE(findItem("refFigureField")->isVisible());
    auto* sections = findItem("settingsSections");
    auto* help = findItem("helpTab");
    EXPECT_LE(help->mapToItem(sections, QPointF(help->width(), 0)).x(), sections->width()) << "every tab is in sight";
    EXPECT_FALSE(findItem("captionSectionField")) << "a section has no caption";
    EXPECT_FALSE(findItem("referenceNamesReset")->isEnabled());
    write("refFigureField", "Abb.");
    write("captionFigureField", "Abbildung");
    EXPECT_EQ(settings()->get("refFigure").toString(), "Abb.");
    EXPECT_TRUE(findItem("referenceNamesExample")->property("text").toString().contains("Abbildung 1: "));
    EXPECT_TRUE(pageShows("Abb."));
    EXPECT_TRUE(pageShows("Abbildung"));
    EXPECT_TRUE(pageShows("figs.")) << "the others stay";
    EXPECT_FALSE(current()->isModified()) << "a setting, no change of the document";
    EXPECT_EQ(controller->documentLink("#fig:gear").value("place").toString(), "Abbildung 1: A gear");
    if (qEnvironmentVariableIsSet("XQT_TEST_SHOT")) {
        wait(300);
        window->grabWindow().save(qEnvironmentVariable("XQT_TEST_SHOT"));
    }
    click(findItem("referenceNamesReset"));
    EXPECT_EQ(settings()->get("captionFigure").toString(), "");
    EXPECT_TRUE(pageShows("fig."));
    EXPECT_FALSE(pageShows("Abb."));
    EXPECT_EQ(findItem("refFigureField")->property("text").toString(), "");

    // As wide as a phone: the three fields of a row fit
    window->resize(380, 780);
    until([&] { return sheet->property("phone").toBool(); });
    ASSERT_TRUE(sheet->property("phone").toBool());
    QMetaObject::invokeMethod(sheet, "showSection", Q_ARG(QVariant, "markdown"));
    wait(300);
    auto* last = findItem("captionFigureField");
    EXPECT_GE(last->width(), 60);
    EXPECT_LE(last->mapToScene(QPointF(last->width(), 0)).x(), window->width());
    if (qEnvironmentVariableIsSet("XQT_TEST_SHOT")) {
        window->grabWindow().save(qEnvironmentVariable("XQT_TEST_SHOT") + ".phone.png");
    }
}

// Links with the mouse (qt/docs/features/links.md): resting on a link shows where it leads in a line at the bottom of
// the canvas; in a text being written a plain click puts the cursor there, Ctrl + click follows.
TEST_F(DocumentLinksTest, hoveringALinkShowsWhereItLeadsAndAClickInWrittenTextPutsTheCursor) {
    ASSERT_TRUE(controller->openPath(QString::fromStdString((root / "Notes" / "a.md").string())));
    wait(200);
    ASSERT_EQ(currentFile(), "a.md");
    auto* canvasItem = find<QQuickItem>("canvas");

    const QPoint kalman = textPlace("Kalman");
    QTest::mouseMove(window, kalman + QPoint(-2, 0));
    QTest::mouseMove(window, kalman);
    wait(60);
    EXPECT_EQ(statusLine(), "") << "not at once";
    until([&] { return !statusLine().isEmpty(); });
    EXPECT_EQ(statusLine(), "kalman.xopp, chapter “Prediction step”");
    if (qEnvironmentVariableIsSet("XQT_TEST_SHOT")) {
        wait(300);  // (faded in)
        window->grabWindow().save(qEnvironmentVariable("XQT_TEST_SHOT"));
    }
    auto* line = find<QQuickItem>("linkStatusLine");
    const QPointF corner = line->mapToItem(canvasItem, QPointF(0, line->height()));
    EXPECT_LT(corner.x(), 20) << "at the bottom left";
    EXPECT_GT(corner.y(), canvasItem->height() - 20);

    const QPoint lost = textPlace("lost");
    QTest::mouseMove(window, lost);
    until([&] { return statusLine() == "lost.xopp (not found)"; });
    EXPECT_EQ(statusLine(), "lost.xopp (not found)");

    // Off the link: it goes
    QTest::mouseMove(window, textPlace("Notes"));
    until([&] { return statusLine().isEmpty(); });
    EXPECT_EQ(statusLine(), "");

    // A plain click on a link in the text being written: the cursor goes there, nothing is followed
    const QPoint link = textPlace("Kalman");
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, link);
    wait(150);
    EXPECT_FALSE(popupOpen());
    auto* view = qobject_cast<xqt::CanvasView*>(canvasItem->property("view").value<QObject*>());
    ASSERT_NE(view->getMarkdownEditor(), nullptr);
    const size_t at = current()->currentText().find("Kalman");
    EXPECT_GE(view->getMarkdownEditor()->cursorPosition(), at);
    EXPECT_LE(view->getMarkdownEditor()->cursorPosition(), at + 6);
    // Ctrl + click follows it
    QTest::mouseClick(window, Qt::LeftButton, Qt::ControlModifier, link);
    until([&] { return popupOpen(); });
    EXPECT_TRUE(popupOpen());
}

// A link to a note that is not there: it can be made, where the link says (qt/docs/features/obsidian.md)
TEST_F(DocumentLinksTest, aLinkToAMissingNoteOffersToMakeIt) {
    writeFile(root / ".obsidian" / "app.json", "{}");
    writeFile(root / "Notes" / "idea.md", "See [[Ideas/Big one|this]] and [x](gone.pdf).\n");
    ASSERT_TRUE(controller->openPath(QString::fromStdString((root / "Notes" / "idea.md").string())));
    wait(200);
    EXPECT_FALSE(controller->followDocumentLink("gone.pdf", "tab"));
    until([&] { return find("linkMissingDialog")->property("opened").toBool(); });
    EXPECT_FALSE(find<QQuickItem>("linkCreateNoteButton")->isVisible()) << "no note";
    QMetaObject::invokeMethod(find("linkMissingDialog"), "close");
    until([&] { return !find("linkMissingDialog")->property("visible").toBool(); });

    EXPECT_FALSE(controller->followDocumentLink("[[Ideas/Big one]]", "tab"));
    until([&] { return find("linkMissingDialog")->property("opened").toBool(); });
    EXPECT_FALSE(fs::exists(root / "Ideas")) << "only when asked to";
    ASSERT_TRUE(find<QQuickItem>("linkCreateNoteButton")->isVisible());
    click(find<QQuickItem>("linkCreateNoteButton"));
    until([&] { return currentFile() == "Big one.md"; });
    EXPECT_EQ(currentFile(), "Big one.md");
    EXPECT_TRUE(fs::exists(root / "Ideas" / "Big one.md"));
    EXPECT_EQ(xqt::test::readFile(root / "Notes" / "idea.md"), "See [[Ideas/Big one|this]] and [x](gone.pdf).\n");
}

// "[[" offers the documents of the library, on the page and in the source
TEST_F(DocumentLinksTest, aLinkIsCompletedWhileItIsTyped) {
    writeFile(root / ".obsidian" / "app.json", "{}");
    writeFile(root / "Notes" / "Kalman notes.md", "---\naliases: [Estimator]\n---\nText\n");
    writeFile(root / "Notes" / "new.md", "");
    writeFile(root / "Notes" / "source.md", "a [[esti]] b");
    auto* library = qobject_cast<xqt::LibraryModel*>(controller->libraryModel());
    library->refresh();
    until([&] { return library->searchIndex()->files().size() == 6; });
    ASSERT_EQ(library->searchIndex()->files().size(), 6u);
    ASSERT_TRUE(controller->openPath(QString::fromStdString((root / "Notes" / "new.md").string())));
    wait(200);
    auto* view = qobject_cast<xqt::CanvasView*>(find<QQuickItem>("canvas")->property("view").value<QObject*>());
    ASSERT_NE(view, nullptr);
    view->ensureTextEditor();
    find<QQuickItem>("canvas")->forceActiveFocus();
    type("See [[kalman n");
    auto* list = findItem("emojiSuggestions");
    until([&] { return list->isVisible(); });
    ASSERT_TRUE(list->isVisible());
    key(Qt::Key_Return);
    EXPECT_EQ(current()->currentText().substr(0, 20), "See [[Kalman notes]]");

    // The source: the "]]" that came with the "[[" is not written twice
    ASSERT_TRUE(controller->openPath(QString::fromStdString((root / "Notes" / "source.md").string())));
    qobject_cast<xqt::SourceControl*>(controller->property("sources").value<QObject*>())->setBeside(true);
    xqt::SourceDocument* source = sourceDoc();
    ASSERT_NE(source, nullptr);
    until([&] { return source->editorText() != nullptr; });
    ASSERT_NE(source->editorText(), nullptr) << "(a text shown beside its pages)";
    QSignalSpy offered(source, &xqt::SourceDocument::suggested);
    source->suggest(8, false);
    ASSERT_EQ(offered.count(), 1);
    EXPECT_EQ(offered[0][1].toInt(), 2);
    const QVariantList items = offered[0][2].toList();
    ASSERT_EQ(items.size(), 1);
    source->applySuggestion(2, 8, items[0].toMap().value("apply").toString());
    EXPECT_EQ(source->currentText(), "a [[Kalman notes|Estimator]] b");
}

// What of Obsidian is only shown as its source is said once, and only in a vault
TEST_F(DocumentLinksTest, inAVaultANoticeNamesWhatIsNotShown) {
    writeFile(root / "Notes" / "query.md", "```dataview\nLIST\n```\n");
    QSignalSpy said(controller.get(), &AppController::pageActionDone);
    ASSERT_TRUE(controller->openPath(QString::fromStdString((root / "Notes" / "query.md").string())));
    EXPECT_EQ(said.count(), 0) << "no vault";
    controller->closeTab(controller->tabManager().currentIndex());
    writeFile(root / ".obsidian" / "app.json", "{}");
    for (int i = 0; i < 2; ++i) {
        ASSERT_TRUE(controller->openPath(QString::fromStdString((root / "Notes" / "query.md").string())));
        ASSERT_EQ(said.count(), 1);
        EXPECT_TRUE(said[0][0].toString().contains("dataview")) << said[0][0].toString().toStdString();
        controller->closeTab(controller->tabManager().currentIndex());
    }
}
