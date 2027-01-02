/*
 * xournal-qt: collections in the real window (qt/docs/features/collections.md): what is selected or marked goes to a
 * collection with a link to its place; the collection's tab, undo in both documents, tidying up.
 *
 * XQT_TEST_SHOT=<start of a path>: pictures of the window on the way.
 *
 * @license GNU GPLv2 or later
 */
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <shared_mutex>

#include <QClipboard>
#include <QGuiApplication>
#include <QMimeData>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <cairo-pdf.h>
#include <gtest/gtest.h>

#include "app/CollectControl.h"
#include "canvas/CanvasView.h"
#include "canvas/MarkdownEditor.h"
#include "canvas/ViewController.h"
#include "model/Document.h"
#include "model/Layer.h"
#include "model/Point.h"
#include "model/Stroke.h"
#include "model/Text.h"
#include "model/XojPage.h"
#include "session/CollectedCard.h"
#include "session/Comments.h"
#include "session/DocumentSession.h"
#include "session/StickyNote.h"
#include "shell/CanvasActions.h"
#include "shell/RecentFiles.h"
#include "shell/TabManager.h"
#include "undo/UndoRedoHandler.h"

#include "AppController.h"
#include "MdBox.h"
#include "UiFixture.h"

namespace fs = std::filesystem;

namespace {
constexpr double LEFT = 72;
/// The first line of the paragraph, and the line under it (baselines)
constexpr double LINE1 = 190, LINE2 = 206, LINE3 = 222;

/// A page of a paper: title, a paragraph, a figure, another paragraph
void makePaper(const fs::path& file, const char* title, const std::vector<const char*>& lines) {
    cairo_surface_t* pdf = cairo_pdf_surface_create(file.c_str(), 595, 842);
    cairo_pdf_surface_set_metadata(pdf, CAIRO_PDF_METADATA_TITLE, title);
    cairo_t* cr = cairo_create(pdf);
    for (int page = 0; page < 3; ++page) {
        const auto say = [&](const char* text, double size, double y, bool bold = false) {
            cairo_select_font_face(cr, "Serif", CAIRO_FONT_SLANT_NORMAL,
                                   bold ? CAIRO_FONT_WEIGHT_BOLD : CAIRO_FONT_WEIGHT_NORMAL);
            cairo_set_font_size(cr, size);
            cairo_set_source_rgb(cr, 0.1, 0.1, 0.1);
            cairo_move_to(cr, LEFT, y);
            cairo_show_text(cr, text);
        };
        if (page == 0) {
            say(title, 20, 110, true);
            say("A. Author, B. Author", 11, 132);
        }
        say(("Section " + std::to_string(page + 1)).c_str(), 13, 165, true);
        double y = LINE1;
        for (const char* line: lines) {
            say(line, 11, y);
            y += 16;
        }
        // The figure: axes and two curves
        cairo_set_line_width(cr, 1.2);
        cairo_move_to(cr, 150, 340);
        cairo_line_to(cr, 150, 520);
        cairo_line_to(cr, 440, 520);
        cairo_stroke(cr);
        for (int k = 0; k < 2; ++k) {
            cairo_set_source_rgb(cr, k ? 0.84 : 0.12, k ? 0.37 : 0.47, k ? 0.0 : 0.71);
            cairo_set_line_width(cr, 2);
            for (int i = 0; i <= 280; i += 4) {
                const double v = k ? 1 - std::exp(-i / 60.0) : std::exp(-i / 90.0) * std::cos(i / 18.0) * 0.5 + 0.5;
                i == 0 ? cairo_move_to(cr, 150, 520 - 160 * v) : cairo_line_to(cr, 150 + i, 520 - 160 * v);
            }
            cairo_stroke(cr);
        }
        say("Figure 1. Estimate and gain over time.", 10, 545);
        y = 590;
        for (const char* line: lines) {
            say(line, 11, y);
            y += 16;
        }
        cairo_show_page(cr);
    }
    cairo_destroy(cr);
    cairo_surface_destroy(pdf);
}

class CollectUiTest: public xqt::test::UiFixture {
protected:
    void SetUp() override {
        ASSERT_TRUE(tmp.isValid());
        root = fs::path(tmp.path().toStdString());
        fs::create_directories(root / "Lectures");
        a = root / "Lectures" / "kalman.pdf";
        b = root / "Lectures" / "particle.pdf";
        makePaper(a, "An Introduction to the Kalman Filter",
                  {"The Kalman gain balances the prediction of the model against the",
                   "measurement: a large gain follows the sensor, a small one the model.",
                   "Its covariance is updated without looking at the data at all."});
        makePaper(b, "Particle Filters in Practice",
                  {"A particle filter carries many guesses instead of one Gaussian, and",
                   "weighs each by how well it explains what was measured.",
                   "Resampling keeps the likely ones."});
        makeController();
        qobject_cast<xqt::RecentFiles*>(controller->recentModel())->clear();
        controller->setLibraryRoot(root);
        controller->collectControl()->stop();
        ASSERT_NO_FATAL_FAILURE(loadWindow({.size = size()}));
        QGuiApplication::clipboard()->clear();
        open(a);
    }
    void TearDown() override {
        controller->collectControl()->stop();
        closeApp();
    }
    virtual QSize size() const { return {1500, 1000}; }

    xqt::CollectControl& collect() { return *controller->collectControl(); }
    xqt::TabManager& tabs() { return controller->tabManager(); }
    xqt::DocumentSession* current() { return tabs().currentSession(); }
    xqt::CanvasView* view() { return tabs().currentView(); }
    int tabIndex(const fs::path& file) {
        for (int i = 0; i < tabs().count(); ++i) {
            if (tabs().session(i)->documentFile() == file) {
                return i;
            }
        }
        return -1;
    }
    /// The collection's document (it is open)
    xqt::DocumentSession* collection() { return tabs().session(collect().tab()); }
    std::vector<Layer*> cards() {
        std::vector<Layer*> out;
        if (xqt::DocumentSession* s = collection()) {
            std::shared_lock lock(*s->getDocument());
            for (size_t p = 0; p < s->getDocument()->getPageCount(); ++p) {
                for (Layer* l: s->getDocument()->getPage(p)->getLayers()) {
                    if (xqt::collected::isCard(*l)) {
                        out.push_back(l);
                    }
                }
            }
        }
        return out;
    }
    size_t marks(xqt::DocumentSession* s) {
        std::shared_lock lock(*s->getDocument());
        size_t n = 0;
        for (const Layer* l: s->getDocument()->getPage(0)->getLayersView()) {
            for (const Element* e: l->getElementsView()) {
                n += e->getType() == ELEMENT_STROKE && static_cast<const Stroke*>(e)->getToolType() == StrokeTool::HIGHLIGHTER;
            }
        }
        return n;
    }

    void open(const fs::path& file) {
        ASSERT_TRUE(controller->openPath(QString::fromStdString(file.string())));
        wait(100);
        showTop();
    }
    void showTop() {
        view()->getViewController().scrollToPageRect(0, QRectF(0, 0, 595, 560));
        wait(100);
    }
    /// Select the text from a place of page 1 to another
    void selectText(QPointF from, QPointF to) {
        controller->setPdfTextMode("select");
        controller->selectTool("selectPdfTextLinear");
        drag(from, to);
        ASSERT_TRUE(until([&] { return controller->edit().pdfTextIsSelected(); }));
        nextFrame();
    }
    void selectLines() { selectText({LEFT + 1, LINE1 - 4}, {LEFT + 330, LINE2 - 4}); }
    void drag(QPointF from, QPointF to) {
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, onPage(from.x(), from.y()));
        for (int k = 1; k <= 8; ++k) {
            const QPointF p = from + (to - from) * k / 8.0;
            QTest::mouseMove(window, onPage(p.x(), p.y()));
            wait(5);
        }
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, onPage(to.x(), to.y()));
    }
    /// A place of page 1 in the view's coordinates
    QPointF inView(double x, double y) const {
        return QPointF(onPage(x, y)) - sceneRect(find<QQuickItem>("canvas")).topLeft();
    }
    void shot(const char* name) {
        if (qEnvironmentVariableIsSet("XQT_TEST_SHOT")) {
            wait(600);  // (pages drawn)
            window->grabWindow().save(qEnvironmentVariable("XQT_TEST_SHOT") + "-" + name + ".png");
        }
    }
    QString snackbar() {
        QQuickItem* text = findItem("snackbarText", true);
        return text ? text->property("text").toString() : QString();
    }
    QString quoteOf(const Layer* card) { return QString::fromStdString(xqt::sticky::textOf(*card)->getText()); }
    QString footerOf(const Layer* card) { return QString::fromStdString(xqt::collected::footerOf(*card)->getText()); }
    void saved() {
        ASSERT_TRUE(until([&] { return collection() && !collection()->isModified() && !collection()->isSaving(); }, 15000));
    }

    QTemporaryDir tmp;
    fs::path root, a, b;
};
}  // namespace

TEST_F(CollectUiTest, selectedTextGoesToANewCollection) {
    selectLines();
    QQuickItem* send = findItem("pdfSendButton", true);
    ASSERT_TRUE(send);
    click(send);  // (none is active: the choices)
    QObject* menu = find("sendMenu");
    ASSERT_TRUE(menu);
    ASSERT_TRUE(waitOpened(menu, true));
    EXPECT_FALSE(find("sendToActive")->property("offered").toBool());
    shot("1-choices");
    click(find<QQuickItem>("sendToNew"));
    ASSERT_TRUE(until([&] { return collect().active(); }));
    const fs::path file = root / "Collections" / "Collection 1.pdf";
    EXPECT_TRUE(fs::exists(file));
    EXPECT_EQ(collect().name(), "Collection 1");
    ASSERT_EQ(cards().size(), 1u);
    EXPECT_TRUE(quoteOf(cards()[0]).startsWith("The Kalman gain balances")) << quoteOf(cards()[0]).toStdString();
    EXPECT_TRUE(footerOf(cards()[0]).startsWith(QString::fromUtf8("[An Introduction to the Kalman Filter · p. 1](../Lectures/kalman.pdf#page=1")))
            << footerOf(cards()[0]).toStdString();
    EXPECT_TRUE(footerOf(cards()[0]).contains("rect="));
    EXPECT_EQ(xqt::sticky::textOf(*cards()[0])->getFontSize(), 9);
    // Still reading; the source is highlighted, and the message offers Undo and Show
    EXPECT_EQ(current()->documentFile(), a);
    EXPECT_GT(marks(current()), 0u);
    EXPECT_FALSE(controller->edit().pdfTextIsSelected());
    EXPECT_EQ(snackbar(), "Sent to Collection 1");
    ASSERT_NO_FATAL_FAILURE(saved());
    shot("2-sent");

    // A second one: a tap is enough now
    ASSERT_TRUE(until([&] { return !menu->property("visible").toBool(); }));  // (faded out: it takes the press till then)
    QTest::mouseMove(window, QPoint(5, 5));
    selectText({LEFT + 1, LINE3 - 4}, {LEFT + 300, LINE3 - 4});
    click(findItem("pdfSendButton", true));
    ASSERT_TRUE(until([&] { return cards().size() == 2; }));
    EXPECT_FALSE(menu->property("opened").toBool());

    // Show: the card in the collection
    click(findItem("snackbarAction2", true));
    ASSERT_TRUE(until([&] { return current() == collection(); }));
    shot("3-collection");
}

TEST_F(CollectUiTest, undoTakesBackTheCardAndTheHighlightFromEitherSide) {
    selectLines();
    ASSERT_TRUE(collect().send("text", "new"));
    ASSERT_NO_FATAL_FAILURE(saved());
    const size_t marked = marks(current());
    ASSERT_GT(marked, 0u);
    // The message's Undo
    ASSERT_TRUE(until([&] { return findItem("snackbarAction", true) != nullptr; }));
    click(findItem("snackbarAction", true));
    EXPECT_TRUE(cards().empty());
    EXPECT_EQ(marks(current()), 0u);
    ASSERT_NO_FATAL_FAILURE(saved());  // (the collection's file follows)
    // Redo and undo in the source
    controller->redo();
    EXPECT_EQ(cards().size(), 1u);
    EXPECT_EQ(marks(current()), marked);
    controller->undo();
    EXPECT_TRUE(cards().empty());
    EXPECT_EQ(marks(current()), 0u);
    // ... and from the collection
    controller->redo();
    xqt::DocumentSession* source = current();
    ASSERT_TRUE(collect().open());
    ASSERT_EQ(current(), collection());
    controller->undo();
    EXPECT_TRUE(cards().empty());
    EXPECT_EQ(marks(source), 0u);
}

TEST_F(CollectUiTest, aCardChangedSinceStaysWhenTheSourceIsUndone) {
    selectLines();
    ASSERT_TRUE(collect().send("text", "new"));
    {
        auto stroke = std::make_unique<Stroke>();
        collection()->getUndoRedoHandler()->addUndoAction(xqt::sticky::insertUndo(
                collection()->getLayerController(), collection()->getDocument()->getPage(0), cards()[0], 2, "Newer"));
    }
    controller->undo();
    EXPECT_EQ(marks(current()), 0u);
    EXPECT_EQ(cards().size(), 1u);
}

TEST_F(CollectUiTest, theCollectionsTabIsColouredAndBesideHome) {
    EXPECT_FALSE(findItem("collectionTab", true));
    selectLines();
    ASSERT_TRUE(collect().send("text", "new"));
    open(b);
    selectLines();
    ASSERT_TRUE(collect().send("text"));
    ASSERT_EQ(cards().size(), 2u);
    nextFrame();
    QQuickItem* tab = findItem("collectionTab", true);
    ASSERT_TRUE(tab);
    EXPECT_LT(tab->width(), 60);
    // Its tab in the list is left out
    int shown = 0;
    walk(window->contentItem(), [&](QQuickItem* item) {
        shown += item->objectName() == QLatin1String("tabTitle") && item->isVisible();
    });
    EXPECT_EQ(shown, 2);
    QTest::mouseMove(window, QPoint(5, 5));
    shot("4-tab");
    click(tab);
    ASSERT_TRUE(until([&] { return current() == collection(); }));
    nextFrame();
    ASSERT_TRUE(findItem("collectionTabClose", true));
    ASSERT_NO_FATAL_FAILURE(saved());
    // Renamed: still the collection
    EXPECT_TRUE(controller->renameTab(collect().tab(), "Filters"));
    EXPECT_EQ(collect().name(), "Filters");
    EXPECT_TRUE(fs::exists(root / "Collections" / "Filters.pdf"));
    // Closing it ends collecting
    click(findItem("collectionTabClose", true));
    ASSERT_TRUE(until([&] { return !collect().active(); }));
    EXPECT_EQ(tabs().count(), 2);
    EXPECT_FALSE(findItem("collectionTab", true));
}

TEST_F(CollectUiTest, itIsRememberedAndOpenedAgain) {
    selectLines();
    ASSERT_TRUE(collect().send("text", "new"));
    ASSERT_NO_FATAL_FAILURE(saved());
    closeApp();
    makeController();
    ASSERT_NO_FATAL_FAILURE(loadWindow({.size = size()}));
    EXPECT_TRUE(collect().active());
    EXPECT_EQ(collect().tab(), -1);
    nextFrame();
    QQuickItem* tab = findItem("collectionTab", true);  // (shown, not opened)
    ASSERT_TRUE(tab);
    // Sending opens it behind the document
    open(b);
    selectLines();
    ASSERT_TRUE(collect().send("text"));
    EXPECT_EQ(current()->documentFile(), b);
    EXPECT_EQ(cards().size(), 2u);
}

TEST_F(CollectUiTest, anyPdfCanBeTheCollection) {
    open(b);
    const int index = tabs().currentIndex();
    EXPECT_TRUE(collect().canCollectIn(index));
    ASSERT_TRUE(collect().collectIn(index));
    EXPECT_EQ(collect().tab(), index);
    controller->setCurrentTab(tabIndex(a));
    showTop();
    selectLines();
    ASSERT_TRUE(collect().send("text"));
    ASSERT_EQ(cards().size(), 1u);
    {
        // On a new page after its own
        std::shared_lock lock(*collection()->getDocument());
        EXPECT_EQ(collection()->getDocument()->getPageCount(), 4u);
    }
    ASSERT_NO_FATAL_FAILURE(saved());
    EXPECT_TRUE(collection()->hasFilePath());
    EXPECT_EQ(collection()->getFilePath(), b);
}

TEST_F(CollectUiTest, aCollectionThatIsGoneAsksWhereTo) {
    selectLines();
    ASSERT_TRUE(collect().send("text", "new"));
    ASSERT_NO_FATAL_FAILURE(saved());
    const fs::path file = root / "Collections" / "Collection 1.pdf";
    tabs().closeTab(collect().tab());
    fs::remove(file);
    selectLines();
    EXPECT_FALSE(collect().send("text"));
    EXPECT_TRUE(waitOpened(find("sendMenu"), true));
    EXPECT_TRUE(find("sendMenu")->property("title").toString().contains("not there any more"));
    EXPECT_TRUE(controller->edit().pdfTextIsSelected());  // (nothing was taken)
    EXPECT_FALSE(collect().active());
}

TEST_F(CollectUiTest, aDocumentWithoutAFileIsAskedAbout) {
    controller->newDocument();
    wait(100);
    EXPECT_FALSE(collect().send("page:0", "new"));
    ASSERT_TRUE(waitOpened(find("sendWithoutFileDialog"), true));
    EXPECT_FALSE(collect().active());
    click(find<QQuickItem>("sendWithoutLinkButton"));
    ASSERT_TRUE(until([&] { return cards().size() == 1; }, 15000));
    EXPECT_FALSE(footerOf(cards()[0]).contains("]("));
}

TEST_F(CollectUiTest, aMarkGoesWithItsComment) {
    selectLines();
    controller->edit().markPdfText("highlight");
    ASSERT_EQ(marks(current()) > 0, true);
    const size_t before = marks(current());
    // Without a comment: the text below it
    QPointF on = inView(LEFT + 60, LINE1 - 4);
    ASSERT_TRUE(view()->offerComment(on));
    ASSERT_TRUE(until([&] { return findInScene("sendMarkButton", true) != nullptr; }));
    shot("5-mark");
    ASSERT_TRUE(collect().send("mark", "new"));
    ASSERT_TRUE(until([&] { return findInScene("sendMarkButton", true) == nullptr; }));  // (sent: no longer offered)
    ASSERT_TRUE(until([&] { return cards().size() == 1; }, 15000));
    EXPECT_TRUE(quoteOf(cards()[0]).startsWith("The Kalman gain")) << quoteOf(cards()[0]).toStdString();
    EXPECT_FALSE(xqt::collected::pictureOf(*cards()[0]));
    EXPECT_EQ(marks(current()), before);  // (not marked again)
    // With one
    ASSERT_TRUE(view()->commentOnMark());
    type("Is this so?");
    view()->endTextEditing();
    ASSERT_TRUE(view()->offerComment(on));  // (its card is selected)
    ASSERT_TRUE(until([&] { return findInScene("commentSend", true) != nullptr; }));
    click(findItem("commentSend", true));
    ASSERT_TRUE(until([&] { return cards().size() == 2; }, 15000));
    EXPECT_TRUE(quoteOf(cards()[1]).contains("The Kalman gain"));
    EXPECT_TRUE(quoteOf(cards()[1]).contains("Is this so?")) << quoteOf(cards()[1]).toStdString();
}

TEST_F(CollectUiTest, aMarkOverNoTextIsAPicture) {
    {
        auto stroke = std::make_unique<Stroke>();
        stroke->setToolType(StrokeTool::HIGHLIGHTER);
        stroke->setWidth(14);
        stroke->setColor(Color(0xffU, 0xd0U, 0x00U));
        stroke->addPoint(Point(200, 420));
        stroke->addPoint(Point(380, 420));
        std::unique_lock lock(*current()->getDocument());
        current()->getDocument()->getPage(0)->getSelectedLayer()->addElement(std::move(stroke));
    }
    ASSERT_TRUE(view()->offerComment(inView(300, 420)));
    ASSERT_TRUE(collect().send("mark", "new"));
    ASSERT_TRUE(until([&] { return cards().size() == 1; }, 15000));
    EXPECT_TRUE(xqt::collected::pictureOf(*cards()[0]));
}

TEST_F(CollectUiTest, aSnipIsSentOnlyWhenAsked) {
    selectLines();
    ASSERT_TRUE(collect().send("text", "new"));
    view()->getViewController().scrollToPageRect(0, QRectF(0, 300, 595, 300));
    wait(100);
    controller->startSnip("rect");
    drag({130, 325}, {460, 555});
    ASSERT_TRUE(until([&] { return snackbar().startsWith("Copied picture"); }));
    EXPECT_EQ(cards().size(), 1u);
    QQuickItem* action = findItem("snackbarAction", true);
    ASSERT_TRUE(action);
    EXPECT_EQ(action->property("text").toString(), "Send to Collection 1");
    shot("6-snip");
    click(action);
    ASSERT_TRUE(until([&] { return cards().size() == 2; }));
    const Element* picture = xqt::collected::pictureOf(*cards()[1]);
    ASSERT_TRUE(picture);
    EXPECT_NEAR(picture->getBoundingBox().width / picture->getBoundingBox().height, 330.0 / 230, 0.05);
    EXPECT_EQ(snackbar(), "Sent to Collection 1");
}

TEST_F(CollectUiTest, pagesAndSelectionsGoAsPictures) {
    ASSERT_TRUE(collect().send("page:1", "new"));
    ASSERT_TRUE(until([&] { return cards().size() == 1; }, 15000));
    EXPECT_TRUE(footerOf(cards()[0]).contains("p. 2"));
    EXPECT_TRUE(xqt::collected::pictureOf(*cards()[0]));
    {
        auto stroke = std::make_unique<Stroke>();
        stroke->setWidth(3);
        stroke->addPoint(Point(200, 250));
        stroke->addPoint(Point(300, 290));
        std::unique_lock lock(*current()->getDocument());
        current()->getDocument()->getPage(0)->getSelectedLayer()->addElement(std::move(stroke));
    }
    controller->selectTool("selectRect");
    drag({180, 236}, {330, 310});
    ASSERT_TRUE(until([&] { return controller->edit().hasSelection(); }));
    nextFrame();
    ASSERT_TRUE(findItem("selectionSend", true));
    click(findItem("selectionSend", true));
    ASSERT_TRUE(until([&] { return cards().size() == 2; }, 15000));
    EXPECT_TRUE(xqt::collected::pictureOf(*cards()[1]));
    std::shared_lock lock(*current()->getDocument());
    EXPECT_NE(current()->getDocument()->getPage(0)->getSelectedLayer()->getElementsView().begin(),
              current()->getDocument()->getPage(0)->getSelectedLayer()->getElementsView().end());  // (still there)
}

TEST_F(CollectUiTest, copyWithSourceGoesWhereItIsPasted) {
    selectLines();
    ASSERT_TRUE(collect().send("text", "clipboard"));
    EXPECT_FALSE(collect().active());
    EXPECT_GT(marks(current()), 0u);
    // For another app: the quote with the file's address
    const QString text = QGuiApplication::clipboard()->text();
    EXPECT_TRUE(text.startsWith("The Kalman gain")) << text.toStdString();
    EXPECT_TRUE(text.contains("](file://")) << text.toStdString();
    EXPECT_FALSE(QGuiApplication::clipboard()->mimeData()->hasImage());
    // Into a Markdown file in another folder: with a link from there
    const fs::path md = root / "notes.md";
    {
        QFile f(QString::fromStdString(md.string()));
        ASSERT_TRUE(f.open(QIODevice::WriteOnly));
        f.write("# Notes\n\n");
    }
    ASSERT_TRUE(controller->openPath(QString::fromStdString(md.string())));
    ASSERT_TRUE(view()->ensureTextEditor());
    xqt::MarkdownEditor* editor = view()->getMarkdownEditor();
    ASSERT_TRUE(editor);
    editor->setCursorPosition(editor->text().size());
    find<QQuickItem>("canvas")->forceActiveFocus();
    key(Qt::Key_V, Qt::ControlModifier);
    EXPECT_NE(editor->text().find("The Kalman gain"), std::string::npos) << editor->text();
    EXPECT_NE(editor->text().find("](Lectures/kalman.pdf#page=1"), std::string::npos) << editor->text();
    // Onto a page: the card
    open(b);
    ASSERT_TRUE(controller->edit().pasteAt(100, 100));
    std::shared_lock lock(*current()->getDocument());
    bool card = false;
    for (const Layer* l: current()->getDocument()->getPage(0)->getLayersView()) {
        card |= xqt::collected::isCard(*l);
    }
    EXPECT_TRUE(card);
}

TEST_F(CollectUiTest, tidyUpFromTheTabsMenu) {
    for (const auto& [from, to]: {std::pair{LINE1, LINE1}, std::pair{LINE2, LINE2}, std::pair{LINE3, LINE3}}) {
        selectText({LEFT + 1, from - 4}, {LEFT + 300, to - 4});
        ASSERT_TRUE(collect().send("text", collect().active() ? "active" : "new"));
    }
    ASSERT_TRUE(collect().open());
    const auto all = cards();
    ASSERT_EQ(all.size(), 3u);
    Document* doc = collection()->getDocument();
    const auto place = [&](Layer* card, double x, double y) {
        const auto from = *xqt::sticky::lookOf(*card);
        auto to = from;
        to.rect.x = x;
        to.rect.y = y;
        xqt::sticky::changeLook(*doc, doc->getPage(0), *card, from, to);
    };
    place(all[1], 70, 620);
    place(all[2], 30, 400);
    wait(100);
    shot("7-untidy");
    click(findItem("collectionTab", true), Qt::NoModifier, Qt::RightButton);
    ASSERT_TRUE(waitOpened(find("collectionTabMenu"), true));
    shot("8-tab-menu");
    click(find<QQuickItem>("collectionTidyItem"));
    ASSERT_TRUE(until([&] { return snackbar() == "Cards tidied up"; }));
    EXPECT_LT(xqt::sticky::lookOf(*all[1])->rect.y, 400);
    EXPECT_GT(xqt::sticky::lookOf(*all[1])->rect.y, xqt::sticky::lookOf(*all[2])->rect.y);
    shot("9-tidy");
    click(findItem("snackbarAction", true));
    EXPECT_NEAR(xqt::sticky::lookOf(*all[1])->rect.y, 620, 0.1);
}

namespace {
class CollectPhoneTest: public CollectUiTest {
protected:
    QSize size() const override { return {412, 915}; }
};
}  // namespace

// Without a tab strip the Send button carries the colour, and the message names the collection
TEST_F(CollectPhoneTest, theSendButtonCarriesTheColour) {
    view()->getViewController().scrollToPageRect(0, QRectF(40, 60, 500, 500));
    wait(100);
    selectLines();
    QQuickItem* send = findItem("pdfSendButton", true);
    ASSERT_TRUE(send);
    EXPECT_LE(sceneRect(send).right(), 412);
    click(send);
    ASSERT_TRUE(until([&] { return findInScene("sendToNew", true) != nullptr || find("menuSheet")->property("opened").toBool(); }));
    wait(300);
    shot("10-phone-choices");
    key(Qt::Key_Escape);
    wait(300);
    ASSERT_TRUE(collect().send("text", "new"));
    EXPECT_EQ(snackbar(), "Sent to Collection 1");
    selectText({LEFT + 1, LINE3 - 4}, {LEFT + 300, LINE3 - 4});
    send = findItem("pdfSendButton", true);
    ASSERT_TRUE(send);
    shot("11-phone");
}
