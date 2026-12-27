/*
 * xournal-qt: a .md file edited as a document (DocumentSession::setTextFile, MarkdownFile, CanvasView's text mode):
 * the pages hold its text, saving writes the text back byte for byte where it did not change, the modified state
 * follows the text, and a change on disk can be taken over.
 *
 * @license GNU GPLv2 or later
 */
#include <fstream>
#include <iostream>
#include <memory>
#include <shared_mutex>
#include <string>

#include <QClipboard>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <gtest/gtest.h>

#include "model/Document.h"
#include "render/RenderService.h"
#include "session/AppContext.h"
#include "session/DocumentSession.h"
#include "session/PageBookmarks.h"
#include "session/TextDocument.h"
#include "session/TextFile.h"
#include "undo/UndoRedoHandler.h"
#include "util/Util.h"
#include "view/DocumentView.h"
#include "view/background/BackgroundFlags.h"

#include "CanvasTime.h"
#include "CanvasView.h"
#include "MarkdownBookmarks.h"
#include "MarkdownEditor.h"
#include "MarkdownFile.h"
#include "MdBox.h"
#include "MdDocument.h"
#include "MdImages.h"
#include "MdLayout.h"
#include "CanvasPage.h"
#include "session/PageMargins.h"
#include "model/Layer.h"
#include "model/Text.h"
#include "model/XojPage.h"
#include "support/TestSupport.h"

using xqt::test::readFile;
using xqt::test::writeFile;

using namespace xqt;

namespace {

/// A Markdown text of several pages with all kinds of blocks, lines ending in `eol`.
std::string longMarkdown(const std::string& eol) {
    std::string s = "# A long file" + eol + eol;
    for (int i = 0; i < 40; ++i) {
        s += "## Section " + std::to_string(i) + eol + eol;
        s += "Paragraph " + std::to_string(i) + " with **bold**, *italic* and `code`, long enough to wrap onto a "
             "second line of the page, and a [link](https://example.org)." + eol + eol;
        if (i % 5 == 0) {
            s += "- item one" + eol + "- item two" + eol + "  - nested" + eol + eol;
            s += "```cpp" + eol + "int main() {" + eol + "    return 0;" + eol + "}" + eol + "```" + eol + eol;
            s += "| a | b |" + eol + "|---|---|" + eol + "| 1 | 2 |" + eol + "| 3 | 4 |" + eol + eol;
        }
    }
    return s + "The end." + eol;
}

class TextDocumentTest: public ::testing::Test {
protected:
    void SetUp() override {
        ASSERT_TRUE(tmp.isValid());
        app = std::make_unique<AppContext>(fs::path(XQT_BUILD_RESOURCE_DIR),
                                           fs::path(tmp.filePath("settings.xml").toStdString()), 2);
    }
    void TearDown() override {
        view.reset();
        session.reset();
        app.reset();
    }
    fs::path file(const std::string& name, const std::string& bytes) {
        fs::path p = fs::path(tmp.path().toStdString()) / name;
        writeFile(p, bytes);
        return p;
    }
    void open(const fs::path& p, TextFile::Kind kind = TextFile::Kind::Markdown, bool continuous = false) {
        auto text = std::make_unique<TextFile>();
        std::string error;
        ASSERT_TRUE(text->load(p, kind, error)) << error;
        session = std::make_unique<DocumentSession>(*app, MarkdownFile::textDocument(*text, continuous));
        session->setTextContinuous(continuous);
        session->setTextFile(std::move(text), false);
        view = std::make_unique<CanvasView>(*session);
        view->setClock(clock);
        view->getViewController().setViewSize(QSizeF(900, 1400));
        processEvents();
    }
    /// `ms` pass on the canvas's clock, the event loop and the renders run meanwhile (no real time passes)
    void processEvents(int ms = 20) { test::passTime(clock, *app, ms); }
    void key(Qt::Key k, const QString& text = {}, Qt::KeyboardModifiers mods = Qt::NoModifier) {
        ASSERT_NE(view->getMarkdownEditor(), nullptr);
        QKeyEvent e(QEvent::KeyPress, k, mods, text);
        bool finish = false;
        view->getMarkdownEditor()->keyPressed(&e, finish);
    }
    void type(const std::string& s) {
        for (const char c: s) {
            key(Qt::Key_A, QString(QChar(c)));
        }
    }
    /// Put the cursor right before `what` (its first place in the text).
    void cursorBefore(const std::string& what) {
        ASSERT_TRUE(view->ensureTextEditor());
        const size_t at = session->currentText().find(what);
        ASSERT_NE(at, std::string::npos) << what;
        view->getMarkdownEditor()->setCursorPosition(at);
    }

    ManualClock clock;  ///< the canvas's time (CanvasTime.h): the tests move it on
    QTemporaryDir tmp;
    std::unique_ptr<AppContext> app;
    std::unique_ptr<DocumentSession> session;
    std::unique_ptr<CanvasView> view;
};
}  // namespace

TEST_F(TextDocumentTest, theFileFlowsOverPagesAndSavedUnchangedIsTheSameBytes) {
    const std::string bytes = longMarkdown("\r\n");
    const fs::path p = file("long.md", bytes);
    open(p);
    EXPECT_GT(session->getDocument()->getPageCount(), 3u);
    EXPECT_EQ(session->currentText(), TextFile::normalized(bytes)) << "the pages give the text again";
    EXPECT_FALSE(session->isModified());
    EXPECT_TRUE(session->isEditableText());
    EXPECT_FALSE(session->isReadOnly());
    EXPECT_EQ(session->getDisplayName(), "long.md");
    const auto r = session->save();
    ASSERT_TRUE(r.ok) << r.error;
    EXPECT_EQ(readFile(p), bytes);
    // Never a .xopp
    EXPECT_FALSE(fs::exists(fs::path(p).replace_extension(".xopp")));
    EXPECT_FALSE(session->hasFilePath());
}

TEST_F(TextDocumentTest, anEditIsWrittenBackAndTheRestStaysByteForByte) {
    const std::string bytes = longMarkdown("\r\n");
    const fs::path p = file("edit.md", bytes);
    open(p);
    cursorBefore("Paragraph 25 ");
    type("NEW ");
    EXPECT_TRUE(session->isModified());
    ASSERT_TRUE(session->save().ok);
    std::string expected = bytes;
    expected.insert(expected.find("Paragraph 25 "), "NEW ");
    EXPECT_EQ(readFile(p), expected);
    EXPECT_FALSE(session->isModified());
    // A new line in a Windows file ends in "\r\n"
    cursorBefore("The end.");
    key(Qt::Key_Return, "\r", Qt::ShiftModifier);  // (before a line's text: one line more)
    ASSERT_TRUE(session->save().ok);
    expected.insert(expected.find("The end."), "\r\n");
    EXPECT_EQ(readFile(p), expected);
    // Undone in the editor (the line, the space, the word): modified again, and saved it is the file from before
    view->getMarkdownEditor()->undo();
    view->getMarkdownEditor()->undo();
    view->getMarkdownEditor()->undo();
    EXPECT_TRUE(session->isModified());
    EXPECT_EQ(session->currentText(), TextFile::normalized(bytes));
    ASSERT_TRUE(session->save().ok);
    EXPECT_EQ(readFile(p), bytes);
    EXPECT_FALSE(session->isModified()) << "the text is the file's again";
}

TEST_F(TextDocumentTest, aFileWithoutNewlineAtTheEndKeepsItsEnd) {
    const fs::path p = file("end.md", "# Title\n\nLast line");
    open(p);
    cursorBefore("Title");
    type("My ");
    ASSERT_TRUE(session->save().ok);
    EXPECT_EQ(readFile(p), "# My Title\n\nLast line");
}

TEST_F(TextDocumentTest, typingWithoutACursorStartsAtThePageAndEscapeKeepsTheText) {
    const fs::path p = file("empty.md", "");
    open(p);
    EXPECT_TRUE(view->textMode());
    EXPECT_EQ(view->getMarkdownEditor(), nullptr);
    ASSERT_TRUE(view->ensureTextEditor());
    type("Hello");
    EXPECT_EQ(session->currentText(), "Hello");
    view->endTextEditing();
    EXPECT_EQ(session->currentText(), "Hello");
    EXPECT_TRUE(session->isModified());
    ASSERT_TRUE(session->save().ok);
    EXPECT_EQ(readFile(p), "Hello");
}

TEST_F(TextDocumentTest, aChangeOnDiskIsSeenAndReadAgain) {
    const fs::path p = file("disk.md", "# One\n\nText.\n");
    open(p);
    std::string bytes;
    EXPECT_FALSE(session->textChangedOnDisk(bytes));
    ASSERT_TRUE(session->save().ok);
    EXPECT_FALSE(session->textChangedOnDisk(bytes)) << "our own save";
    writeFile(p, "# One\n\nText changed elsewhere.\n");
    ASSERT_TRUE(session->textChangedOnDisk(bytes));
    // Not modified here: read again (as the window does, AppController::reloadText)
    ASSERT_FALSE(session->isModified());
    MarkdownFile::setText(*session, TextFile::normalized(bytes));
    session->textReloaded(bytes);
    EXPECT_EQ(session->currentText(), "# One\n\nText changed elsewhere.\n");
    EXPECT_FALSE(session->isModified());
    EXPECT_FALSE(session->textChangedOnDisk(bytes));
    // Undo brings the text before back (modified: the file has the other one)
    session->getUndoRedoHandler()->undo();
    EXPECT_EQ(session->currentText(), "# One\n\nText.\n");
    EXPECT_TRUE(session->isModified());
    // Kept over the file's version: not asked about it again, and saving writes over it
    writeFile(p, "# One\n\nThird version.\n");
    ASSERT_TRUE(session->textChangedOnDisk(bytes));
    session->keepTextOverDisk();
    EXPECT_FALSE(session->textChangedOnDisk(bytes));
    ASSERT_TRUE(session->save().ok);
    EXPECT_EQ(readFile(p), "# One\n\nText.\n");
}

TEST_F(TextDocumentTest, theAutosaveHoldsTheText) {
    const fs::path p = file("auto.md", "Start.\n");
    open(p);
    ASSERT_TRUE(session->autosaveText().ok);
    const fs::path autosave = DocumentSession::textAutosavePath(Util::getPid(), session->serial());
    EXPECT_FALSE(fs::exists(autosave)) << "nothing to keep";
    cursorBefore("Start.");
    type("A ");
    ASSERT_TRUE(session->autosaveText().ok);
    EXPECT_EQ(readFile(autosave), "A Start.\n");
    EXPECT_EQ(readFile(p), "Start.\n") << "the file is written only by saving";
    ASSERT_TRUE(session->save().ok);
    EXPECT_FALSE(fs::exists(autosave)) << "saved: the autosave goes";
}

TEST_F(TextDocumentTest, aTapAnywhereOnAPagePutsTheCursorIntoTheText) {
    const fs::path p = file("tap.md", longMarkdown("\n"));
    open(p);
    ASSERT_GT(session->getDocument()->getPageCount(), 2u);
    // Far below the text of page 2: the cursor goes to the end of that page's part
    CanvasPage* page = view->canvasPageOf(session->getDocument()->getPage(1).get());
    ASSERT_NE(page, nullptr);
    view->textPress(*page, 300, 835);
    ASSERT_NE(view->getMarkdownEditor(), nullptr);
    const auto starts = MarkdownFile::pageStarts(*session->getDocument());
    const size_t cursor = view->getMarkdownEditor()->cursorPosition();
    EXPECT_GE(cursor, starts[1]);
    EXPECT_LE(cursor, starts[2]);
    // Another tap on the first page moves it there
    view->textPress(*view->canvasPageOf(session->getDocument()->getPage(0).get()), PageMargins::FULL + 1,
                    PageMargins::FULL + 1);
    EXPECT_LT(view->getMarkdownEditor()->cursorPosition(), starts[1]);
}

/// A picture of one color, w × h pixels, as a PNG.
static void writePng(const fs::path& file, int w, int h) {
    fs::create_directories(file.parent_path());
    cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_RGB24, w, h);
    cairo_t* cr = cairo_create(s);
    cairo_set_source_rgb(cr, 1, 0, 0);
    cairo_paint(cr);
    cairo_destroy(cr);
    cairo_surface_write_to_png(s, file.string().c_str());
    cairo_surface_destroy(s);
}

/// A page drawn as the thumbnails and exports draw it (DocumentView), at 1 pixel per point.
static cairo_surface_t* drawPage(const PageRef& page) {
    cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_RGB24, static_cast<int>(page->getWidth()),
                                                    static_cast<int>(page->getHeight()));
    cairo_t* cr = cairo_create(s);
    xoj::view::BackgroundFlags flags = xoj::view::BACKGROUND_SHOW_ALL;
    flags.forceBackgroundColor = xoj::view::FORCE_AT_LEAST_BACKGROUND_COLOR;
    DocumentView().drawPage(page, cr, true, flags);
    cairo_destroy(cr);
    cairo_surface_flush(s);
    return s;
}

static int redPixels(cairo_surface_t* s) {
    int n = 0;
    const unsigned char* d = cairo_image_surface_get_data(s);
    for (int y = 0; y < cairo_image_surface_get_height(s); ++y) {
        for (int x = 0; x < cairo_image_surface_get_width(s); ++x) {
            n += (*reinterpret_cast<const uint32_t*>(d + y * cairo_image_surface_get_stride(s) + x * 4) & 0xffffff) ==
                 0xff0000;
        }
    }
    return n;
}

// qt/docs/features/md-images.md: a .md's pictures in "name.assets/" next to it are drawn on its pages, laid out with
// them (the file's root is there while the pages are made, and while the session lives).
TEST_F(TextDocumentTest, aPictureNextToTheFileIsDrawnOnItsPage) {
    const fs::path dir(tmp.path().toStdString());
    writePng(dir / "notes.assets" / "red.png", 400, 200);  // 300 × 150 pt
    std::string text = "# Notes\n\nA picture:\n\n![](notes.assets/red.png)\n\n";
    for (int i = 0; i < 60; ++i) {
        text += "Line " + std::to_string(i) + " of the text after the picture.\n\n";
    }
    const fs::path p = file("notes.md", text);
    open(p);
    ASSERT_GE(session->getDocument()->getPageCount(), 2u);
    cairo_surface_t* s = drawPage(session->getDocument()->getPage(0));
    EXPECT_NEAR(redPixels(s), 300 * 150, 2 * (300 + 150));
    cairo_surface_destroy(s);
    // Its page holds as much less text as the picture takes
    const Text* box = TextDocument::pageBoxOf(session->getDocument()->getPage(0));
    ASSERT_NE(box, nullptr);
    const std::string first = box->getText();
    const auto lines = [](const std::string& t) {
        size_t n = 0;
        while (t.find("Line " + std::to_string(n) + " ") != std::string::npos) {
            ++n;
        }
        return n;
    };
    std::string without = text;
    without.replace(without.find("![](notes.assets/red.png)"), 25, "No picture.");
    auto plain = MarkdownFile::document(without);
    const Text* plainBox = TextDocument::pageBoxOf(plain->getPage(0));
    ASSERT_NE(plainBox, nullptr);
    // (150 pt of picture: some 7 lines of 22 pt less)
    EXPECT_LT(lines(first) + 5, lines(plainBox->getText())) << "the picture takes room on the page";
    // The root goes with the session
    EXPECT_FALSE(md::images::resolve("notes.assets/red.png").empty());
    view.reset();
    session.reset();
    EXPECT_TRUE(md::images::resolve("notes.assets/red.png").empty());
}

// A web picture is never fetched unasked (qt/docs/features/md-images.md): it shows its alt text and "Load image", and a
// tap on that asks the window (imageLoadRequested), also while the text is written.
TEST_F(TextDocumentTest, aWebPicturesLoadButtonAsksTheWindow) {
    const std::string url = "https://example.org/logo.png";
    const fs::path p = file("web.md", "# Web\n\nSee ![Logo](" + url + ") here.\n\nMore text.\n");
    open(p);
    const PageRef page = session->getDocument()->getPage(0);
    const Text* box = TextDocument::pageBoxOf(page);
    ASSERT_NE(box, nullptr);
    std::optional<md::Rect> button;
    {
        const md::Layout& l = md::cachedLayout(box->getText(), md::styleOf(*box));
        for (const md::Item& it: l.items) {
            for (const md::ImageSpan& span: it.images) {
                if (span.web) {
                    button = md::textRects(it, span.buttonStart, span.buttonEnd).front();
                }
            }
        }
    }
    ASSERT_TRUE(button) << "a web picture has a Load image button";
    EXPECT_TRUE(md::images::resolve(url).empty() || !fs::exists(md::images::resolve(url)));
    const auto& shift = box->getTransformation().shift;
    const double x = shift.x + button->x + button->width / 2;
    const double y = shift.y + button->y + button->height / 2;
    QSignalSpy asked(view.get(), &CanvasView::imageLoadRequested);
    CanvasPage* onPage = view->canvasPageOf(page.get());
    ASSERT_NE(onPage, nullptr);
    view->textPress(*onPage, x, y);
    ASSERT_EQ(asked.count(), 1);
    EXPECT_EQ(asked.front().front().toString().toStdString(), url);
    // While the text is written (the cursor elsewhere in it): the same
    view->textPress(*onPage, shift.x + 2, shift.y + 2);
    ASSERT_NE(view->getMarkdownEditor(), nullptr);
    view->getMarkdownEditor()->setCursorPosition(session->currentText().find("More"));
    processEvents();
    view->textPress(*onPage, x, y);
    EXPECT_EQ(asked.count(), 2);
}

TEST_F(TextDocumentTest, aPlainTextFileIsWrittenAsItIsWithoutMarkdown) {
    std::string bytes;
    for (int i = 0; i < 120; ++i) {
        bytes += "    line " + std::to_string(i) + ": **not bold**, # not a heading, - not a list\r\n";
    }
    const fs::path p = file("notes.txt", bytes);
    open(p, TextFile::Kind::Plain);
    EXPECT_GT(session->getDocument()->getPageCount(), 1u);
    EXPECT_EQ(session->currentText(), TextFile::normalized(bytes));
    // Nothing is formatted: every page's box is plain text, drawn as it is
    const Text* box = nullptr;
    {
        const Layer* layer = md::markdownLayer(session->getDocument()->getPage(0));
        ASSERT_NE(layer, nullptr);
        box = md::pageBoxOf(*layer, PageMargins::FULL, PageMargins::FULL);
    }
    ASSERT_NE(box, nullptr);
    EXPECT_TRUE(md::isPlain(box->getText()));
    EXPECT_EQ(md::shownTexts(*box).at(0), "    line 0: **not bold**, # not a heading, - not a list");
    // Enter keeps the indentation (no list, no new paragraph), Ctrl+B adds no marks, Tab is a tab
    cursorBefore("line 5:");
    key(Qt::Key_End);
    key(Qt::Key_Return, "\r");
    type("next");
    key(Qt::Key_B, "", Qt::ControlModifier);
    key(Qt::Key_Tab, "\t");
    type("x");
    ASSERT_TRUE(session->save().ok);
    std::string expected = bytes;
    const std::string line5 = "    line 5: **not bold**, # not a heading, - not a list";
    expected.insert(expected.find(line5) + line5.size(), "\r\n    next\tx");
    EXPECT_EQ(readFile(p), expected);
}

TEST_F(TextDocumentTest, aContinuousPageGrowsWithTheTextAndSwitchesToPagesAndBack) {
    const std::string bytes = longMarkdown("\n");
    const fs::path p = file("cont.md", bytes);
    open(p, TextFile::Kind::Markdown, true);
    ASSERT_EQ(session->getDocument()->getPageCount(), 1u);
    const double height = session->getDocument()->getPage(0)->getHeight();
    EXPECT_GT(height, 3 * MarkdownFile::PAGE_HEIGHT) << "one page as high as the text";
    EXPECT_EQ(session->currentText(), bytes);
    // Typing lines makes it higher, taking them away lower again
    cursorBefore("The end.");
    for (int i = 0; i < 10; ++i) {
        type("x");
        key(Qt::Key_Return, "\r");  // (a paragraph each)
    }
    EXPECT_EQ(session->getDocument()->getPageCount(), 1u);
    EXPECT_GT(session->getDocument()->getPage(0)->getHeight(), height + 100);
    while (view->getMarkdownEditor()->canUndo()) {
        view->getMarkdownEditor()->undo();
    }
    EXPECT_NEAR(session->getDocument()->getPage(0)->getHeight(), height, 1);
    EXPECT_FALSE(session->isModified());
    ASSERT_TRUE(session->save().ok);
    EXPECT_EQ(readFile(p), bytes);
    // On pages, and back: the same text, not modified
    MarkdownFile::relayout(*session, false);
    EXPECT_EQ(view->getMarkdownEditor(), nullptr) << "the text being written ends";
    EXPECT_GT(session->getDocument()->getPageCount(), 3u);
    EXPECT_NEAR(session->getDocument()->getPage(0)->getHeight(), MarkdownFile::PAGE_HEIGHT, 0.01);
    EXPECT_EQ(session->currentText(), bytes);
    EXPECT_FALSE(session->isModified());
    EXPECT_FALSE(session->isTextContinuous());
    cursorBefore("Paragraph 30");
    type("x");
    EXPECT_GT(session->getDocument()->getPageCount(), 3u) << "pages stay pages while typing";
    MarkdownFile::relayout(*session, true);
    EXPECT_EQ(session->getDocument()->getPageCount(), 1u);
    EXPECT_TRUE(session->isModified()) << "the text typed before stays";
    std::string expected = bytes;
    expected.insert(expected.find("Paragraph 30"), "x");
    EXPECT_EQ(session->currentText(), expected);
}

// --- a .md as its source (qt/docs/features/md-editor.md, "The source") -----------------------------------------------

TEST_F(TextDocumentTest, aMarkdownFileIsShownAsItsSourceAndFormattedAgain) {
    const std::string bytes = longMarkdown("\n");
    const fs::path p = file("source.md", bytes);
    open(p);
    view->showTextSource(true);
    EXPECT_TRUE(session->isTextSource());
    EXPECT_EQ(session->currentText(), bytes) << "the same text";
    EXPECT_FALSE(session->isModified());
    ASSERT_GT(session->getDocument()->getPageCount(), 2u);
    // Written in: the Markdown keys work, Enter is a line and goes on with a list
    cursorBefore("Paragraph 3 ");
    key(Qt::Key_1, "1", Qt::ControlModifier);
    EXPECT_NE(session->currentText().find("\n# Paragraph 3 with"), std::string::npos);
    cursorBefore("The end.");
    type("first");
    key(Qt::Key_Return, "\r");
    type("- a");
    key(Qt::Key_Return, "\r");
    type("b");
    EXPECT_NE(session->currentText().find("\nfirst\n- a\n- bThe end.\n"), std::string::npos)
            << "a line break without spaces, the next item";
    // Saved: the text, nothing of how it is shown
    const std::string written = session->currentText();
    ASSERT_TRUE(session->save().ok);
    EXPECT_EQ(readFile(p), written);
    // Formatted again, with the cursor where it was; undo goes back over the switches to the steps before
    const size_t cursor = view->getMarkdownEditor()->cursorPosition();
    view->showTextSource(false);
    EXPECT_FALSE(session->isTextSource());
    EXPECT_EQ(session->currentText(), written);
    ASSERT_NE(view->getMarkdownEditor(), nullptr);
    EXPECT_EQ(view->getMarkdownEditor()->cursorPosition(), cursor);
    view->endTextEditing();
    UndoRedoHandler* undo = session->getUndoRedoHandler();
    undo->undo();
    EXPECT_TRUE(session->isTextSource()) << "the switch back";
    EXPECT_EQ(session->currentText(), written);
    undo->undo();
    EXPECT_EQ(session->currentText(), bytes) << "what was typed";
    EXPECT_TRUE(session->isTextSource());
    undo->undo();
    EXPECT_FALSE(session->isTextSource());
    EXPECT_EQ(session->currentText(), bytes);
    EXPECT_FALSE(undo->canUndo());
    while (undo->canRedo()) {
        undo->redo();
    }
    EXPECT_FALSE(session->isTextSource());
    EXPECT_EQ(session->currentText(), written);
}

TEST_F(TextDocumentTest, theSourceIsCopiedAsItIsInTheFile) {
    const std::string bytes = longMarkdown("\n");
    open(file("copy.md", bytes));
    view->showTextSource(true);
    view->setReadingOnly(true);
    EXPECT_TRUE(view->readsTextFile());
    view->selectAllOnPage();
    ASSERT_TRUE(view->hasPdfTextSelection());
    // (the last line break is no text to select)
    EXPECT_EQ(view->selectedPdfText() + "\n", bytes) << "every mark, blank line and indentation, over all pages";
    view->showTextSource(false);
    EXPECT_FALSE(view->hasPdfTextSelection());
    EXPECT_FALSE(session->isTextSource()) << "switched while read only";
}

TEST_F(TextDocumentTest, switchingToTheSourceKeepsThePlace) {
    const std::string bytes = longMarkdown("\n");
    for (const bool continuous: {false, true}) {
        open(file("place.md", bytes), TextFile::Kind::Markdown, continuous);
        // The heading of a section in the middle at the top of the view
        const auto top = [&](const std::string& what) {
            for (size_t i = 0; i < session->getDocument()->getPageCount(); ++i) {
                const Text* box = TextDocument::pageBoxOf(session->getDocument()->getPage(i));
                const size_t at = box ? box->getText().find(what) : std::string::npos;
                if (at == std::string::npos) {
                    continue;
                }
                const auto rects = md::sourceRects(*box, at + 3, at + what.size() - 1);  // (without "## ")
                EXPECT_FALSE(rects.empty());
                return view->pageViewRect(i).top() + rects.front().y * view->getViewController().zoom();
            }
            ADD_FAILURE() << what;
            return 0.0;
        };
        const std::string heading = "## Section 20\n";
        auto& controller = view->getViewController();
        controller.setScrollPosition(controller.scrollPosition() + QPointF(0, top(heading) - 10));
        processEvents();
        ASSERT_NEAR(top(heading), 10, 3) << continuous;
        view->showTextSource(true);
        processEvents();
        EXPECT_NEAR(top(heading), 10, 25) << continuous;
        view->showTextSource(false);
        processEvents();
        EXPECT_NEAR(top(heading), 10, 25) << continuous;
        view.reset();
        session.reset();
    }
}

TEST_F(TextDocumentTest, aPlainTextHasNoSourceToShow) {
    open(file("plain.txt", "# text\n"), TextFile::Kind::Plain);
    view->showTextSource(true);
    EXPECT_FALSE(session->isTextSource());
    EXPECT_FALSE(session->getUndoRedoHandler()->canUndo());
}

// --- bookmarks in a .md (qt/docs/features/bookmarks.md, "Markdown") --------------------------------------------------

namespace {
std::vector<std::pair<size_t, std::string>> bookmarksOf(DocumentSession& s) {
    std::vector<std::pair<size_t, std::string>> out;
    std::shared_lock lock(*s.getDocument());
    for (const auto& m: PageBookmarks::of(*s.getDocument())) {
        out.emplace_back(m.page, m.label);
    }
    return out;
}
}  // namespace

// The comments are the pages' bookmarks: on the page of the block they mark, named after it; typing one by hand makes
// one, deleting it (or text across it) removes it
TEST_F(TextDocumentTest, bookmarkCommentsAreThePagesBookmarks) {
    std::string text = longMarkdown("\n");
    text.insert(text.find("## Section 20"), "<!-- xqt:bookmark -->\n");
    text.insert(text.find("Paragraph 31 "), "<!-- xqt:bookmark Thirty-one -->\n");
    const fs::path p = file("marks.md", text);
    open(p);
    const size_t page20 = MarkdownFile::pageOf(*session->getDocument(), text.find("## Section 20"));
    const size_t page31 = MarkdownFile::pageOf(*session->getDocument(), text.find("Paragraph 31 "));
    ASSERT_LT(page20, page31);
    EXPECT_EQ(bookmarksOf(*session), (std::vector<std::pair<size_t, std::string>>{{page20, "Section 20"},
                                                                                     {page31, "Thirty-one"}}));
    // Typed by hand (as other editors write it): a bookmark as soon as the line is complete
    cursorBefore("## Section 5");
    type("<!-- xqt:bookmark Five -->");
    key(Qt::Key_Return, "\r", Qt::ShiftModifier);
    const size_t page5 = MarkdownFile::pageOf(*session->getDocument(), session->currentText().find("## Section 5"));
    ASSERT_EQ(bookmarksOf(*session).size(), 3u) << session->currentText().substr(0, 2000);
    EXPECT_EQ(bookmarksOf(*session)[0], (std::pair<size_t, std::string>{page5, "Five"}));
    // An example in a code block is not one
    cursorBefore("int main()");
    type("<!-- xqt:bookmark code --> ");
    EXPECT_EQ(bookmarksOf(*session).size(), 3u);
    view->getMarkdownEditor()->undo();
    view->getMarkdownEditor()->undo();
    view->getMarkdownEditor()->undo();
    view->getMarkdownEditor()->undo();
    ASSERT_EQ(session->currentText().find("code -->"), std::string::npos);
}

// In the text being written, the comment's line is not shown and the cursor goes past it; Backspace and Delete next to
// it take the whole line (undoable)
TEST_F(TextDocumentTest, theCursorGoesPastABookmarkComment) {
    const std::string text = "# Title\n\nFirst paragraph.\n\n<!-- xqt:bookmark Mark -->\n## Heading\n\nLast.\n";
    const fs::path p = file("cursor.md", text);
    open(p);
    ASSERT_EQ(bookmarksOf(*session).size(), 1u);
    const size_t comment = text.find("<!--");
    const size_t heading = text.find("## Heading");
    cursorBefore("## Heading");
    MarkdownEditor* e = view->getMarkdownEditor();
    EXPECT_EQ(e->cursorPosition(), heading);
    key(Qt::Key_Left);
    EXPECT_EQ(e->cursorPosition(), comment - 1) << "past the comment: the blank line before it";
    key(Qt::Key_Right);
    EXPECT_EQ(e->cursorPosition(), heading);
    // Put onto it: moved off it (the way it went)
    e->setCursorPosition(comment + 5);
    EXPECT_TRUE(e->cursorPosition() == heading || e->cursorPosition() == comment - 1) << e->cursorPosition();
    // It is not shown in the text being written either: the heading's page lays out as without it
    cursorBefore("Last.");
    {
        const std::string shown = session->currentText();
        std::string without = shown;
        without.erase(comment, heading - comment);
        md::Style s = MarkdownFile::style();
        EXPECT_NEAR(md::layout(md::parse(shown), s, shown, shown.find("Last.")).height,
                    md::layout(md::parse(without), s, without, without.find("Last.")).height, 0.01);
    }
    // Backspace at the start of the heading: the comment's line goes (one step), the heading stays
    cursorBefore("## Heading");
    key(Qt::Key_Backspace);
    EXPECT_EQ(session->currentText(), "# Title\n\nFirst paragraph.\n\n## Heading\n\nLast.\n");
    EXPECT_TRUE(bookmarksOf(*session).empty());
    e->undo();
    EXPECT_EQ(session->currentText(), text);
    EXPECT_EQ(bookmarksOf(*session).size(), 1u);
    // Delete at the end of the line before: the comment's line goes, the cursor stays
    e->setCursorPosition(comment - 1);
    key(Qt::Key_Delete);
    EXPECT_EQ(session->currentText(), "# Title\n\nFirst paragraph.\n\n## Heading\n\nLast.\n");
    EXPECT_EQ(e->cursorPosition(), comment - 1);
    e->undo();
    EXPECT_EQ(session->currentText(), text);
    // A selection across it takes it with it
    e->setCursorPosition(text.find("paragraph."));
    for (int i = 0; i < 100 && e->cursorPosition() < heading + 3; ++i) {
        key(Qt::Key_Right, {}, Qt::ShiftModifier);
    }
    EXPECT_EQ(e->cursorPosition(), heading + 3);
    key(Qt::Key_Backspace);
    EXPECT_EQ(session->currentText(), "# Title\n\nFirst Heading\n\nLast.\n");
    EXPECT_TRUE(bookmarksOf(*session).empty());
    e->undo();
    EXPECT_EQ(session->currentText(), text);
    EXPECT_EQ(bookmarksOf(*session).size(), 1u);
}

// "Bookmark this page" (the page menu, ⋮): a comment before the first block that starts on the page, one undo step;
// removed and renamed the same way; saved, the file has the line and nothing else changed
TEST_F(TextDocumentTest, bookmarkThisPageWritesTheCommentIntoTheText) {
    const std::string bytes = longMarkdown("\n");
    const fs::path p = file("menu.md", bytes);
    open(p);
    ASSERT_GT(session->getDocument()->getPageCount(), 4u);
    // Without a cursor: an edit of its own
    auto r = MarkdownBookmarks::edit(*session, view.get(), 2, MarkdownBookmarks::Change::Add);
    ASSERT_TRUE(r.changed);
    EXPECT_FALSE(r.earlier);
    auto marks = bookmarksOf(*session);
    ASSERT_EQ(marks.size(), 1u);
    EXPECT_EQ(marks[0].first, 2u);
    const std::string added = session->currentText();
    const size_t at = added.find("<!-- xqt:bookmark -->\n");
    ASSERT_NE(at, std::string::npos);
    EXPECT_EQ(added.substr(0, at) + added.substr(at + 22), bytes) << "only the line";
    EXPECT_EQ(MarkdownFile::pageOf(*session->getDocument(), at), 2u);
    EXPECT_TRUE(session->isModified());
    ASSERT_TRUE(session->save().ok);
    EXPECT_EQ(readFile(p), added);
    // One undo step
    session->getUndoRedoHandler()->undo();
    processEvents();
    EXPECT_EQ(session->currentText(), bytes);
    EXPECT_TRUE(bookmarksOf(*session).empty());
    session->getUndoRedoHandler()->redo();
    processEvents();
    EXPECT_EQ(bookmarksOf(*session).size(), 1u);

    // Renamed (the label cleaned), then back to the automatic one
    r = MarkdownBookmarks::edit(*session, view.get(), 2, MarkdownBookmarks::Change::Rename, "Proof -- of 3.2");
    ASSERT_TRUE(r.changed);
    EXPECT_NE(session->currentText().find("<!-- xqt:bookmark Proof \xe2\x80\x93 of 3.2 -->\n"), std::string::npos);
    EXPECT_EQ(bookmarksOf(*session)[0].second, "Proof \xe2\x80\x93 of 3.2");
    r = MarkdownBookmarks::edit(*session, view.get(), 2, MarkdownBookmarks::Change::Rename, "Page 3");
    ASSERT_TRUE(r.changed);
    EXPECT_EQ(session->currentText(), added);

    // With the cursor in the text: a step of the text being written, the cursor stays in its text
    cursorBefore("Paragraph 30 ");
    MarkdownEditor* e = view->getMarkdownEditor();
    const size_t page = MarkdownFile::pageOf(*session->getDocument(), e->cursorPosition());
    ASSERT_NE(page, 2u);
    r = MarkdownBookmarks::edit(*session, view.get(), page, MarkdownBookmarks::Change::Add);
    ASSERT_TRUE(r.changed);
    EXPECT_EQ(session->currentText().substr(e->cursorPosition(), 13), "Paragraph 30 ");
    EXPECT_EQ(bookmarksOf(*session).size(), 2u);
    e->undo();
    EXPECT_EQ(session->currentText(), added);
    EXPECT_EQ(bookmarksOf(*session).size(), 1u);
    e->redo();
    EXPECT_EQ(bookmarksOf(*session).size(), 2u);
    // Removed: its line goes
    r = MarkdownBookmarks::edit(*session, view.get(), page, MarkdownBookmarks::Change::Remove);
    ASSERT_TRUE(r.changed);
    EXPECT_EQ(session->currentText(), added);
    r = MarkdownBookmarks::edit(*session, view.get(), 2, MarkdownBookmarks::Change::Remove);
    ASSERT_TRUE(r.changed);
    EXPECT_EQ(session->currentText(), bytes);
    EXPECT_TRUE(bookmarksOf(*session).empty());
    ASSERT_TRUE(session->save().ok);
    EXPECT_EQ(readFile(p), bytes) << "saved: the file as it was";
}

// A comment written elsewhere (odd spacing, Windows line ends) stays as it is, byte for byte, when the file is edited
// and saved
TEST_F(TextDocumentTest, aBookmarkLineIsSavedByteForByte) {
    std::string bytes = longMarkdown("\r\n");
    bytes.insert(bytes.find("## Section 12"), "<!--   xqt:bookmark   Odd  spacing   -->\r\n");
    const fs::path p = file("crlf.md", bytes);
    open(p);
    ASSERT_EQ(bookmarksOf(*session).size(), 1u);
    EXPECT_EQ(bookmarksOf(*session)[0].second, "Odd  spacing");
    cursorBefore("Paragraph 25 ");
    type("NEW ");
    ASSERT_TRUE(session->save().ok);
    std::string expected = bytes;
    expected.insert(expected.find("Paragraph 25 "), "NEW ");
    EXPECT_EQ(readFile(p), expected);
}

// Read only, the text of a .md is selected as PDF text is (DrawnTextSelection; qt/docs/features/zen.md): on one page and
// from one page to another, by its ends, all of it; it goes when the text changes or is written again
TEST_F(TextDocumentTest, theTextIsSelectedAndCopiedWhileReadOnly) {
    const std::string bytes = longMarkdown("\n");
    open(file("read.md", bytes));
    ASSERT_GT(view->pageCount(), 2u);
    // Where a text is shown on a page (view coordinates)
    const auto shown = [&](size_t page, const std::string& what, bool last = false) {
        const auto found = md::findText(*md::boxesOf(*view->getPage(page)->getPage()).front(), what);
        EXPECT_FALSE(found.empty()) << what;
        const md::Rect r = found.empty() ? md::Rect{} : last ? found.back() : found.front();
        const double zoom = view->getViewController().zoom();
        return QRectF(view->pageViewRect(page).topLeft() + QPointF(r.x, r.y) * zoom, QSizeF(r.width, r.height) * zoom);
    };
    const auto leftOf = [](const QRectF& r) { return QPointF(r.left() + 0.5, r.center().y()); };
    const auto rightOf = [](const QRectF& r) { return QPointF(r.right() - 0.5, r.center().y()); };

    EXPECT_FALSE(view->selectPdfTextAt(shown(0, "bold").center(), false)) << "written, not read only";
    view->setReadingOnly(true);
    QSignalSpy selected(view.get(), &CanvasView::pdfTextSelected);
    QSignalSpy cleared(view.get(), &CanvasView::pdfTextSelectionCleared);
    ASSERT_TRUE(view->selectPdfTextAt(shown(0, "bold").center(), false));
    EXPECT_EQ(view->selectedPdfText(), "bold");
    EXPECT_EQ(view->selectedText(), "bold") << "(to look it up)";
    EXPECT_EQ(selected.size(), 1);
    EXPECT_TRUE(view->hasPdfTextSelection());
    EXPECT_TRUE(view->getPage(0)->hasOverlays()) << "it is marked";
    const QRectF bold = shown(0, "bold");
    EXPECT_TRUE(view->pdfTextSelectionContains(bold.center()));
    EXPECT_FALSE(view->pdfTextSelectionContains(bold.center() + QPointF(0, 200)));
    EXPECT_NEAR(view->pdfSelectionBox().left(), bold.left(), 1.5);
    EXPECT_NEAR(view->pdfSelectionEnds().right(), bold.right(), 1.5);
    EXPECT_FALSE(view->markPdfText(CanvasView::PdfTextMode::Highlight)) << "nothing is written";
    // The knobs: an end goes on, the other stays; it stops at the other one
    const QRectF italic = shown(0, "italic");
    ASSERT_TRUE(view->dragPdfSelection(italic.bottomRight(), false));
    EXPECT_EQ(view->selectedPdfText(), "bold, italic");
    ASSERT_TRUE(view->dragPdfSelection(italic.topLeft(), true));
    EXPECT_EQ(view->selectedPdfText(), "italic");
    EXPECT_FALSE(view->dragPdfSelection(bold.topLeft(), false));
    EXPECT_EQ(view->selectedPdfText(), "italic");

    // From one page to the next
    ASSERT_TRUE(view->selectPdfTextBetween(leftOf(shown(0, "Section", true)), rightOf(shown(1, "Section"))));
    std::string text = view->selectedPdfText();
    EXPECT_EQ(text.rfind("Section ", 0), 0u) << text;
    EXPECT_EQ(text.substr(text.size() - 9), "\n\nSection") << text;
    EXPECT_EQ(text.find("**"), std::string::npos) << "no marks: " << text;
    EXPECT_EQ(text.find("xqt:"), std::string::npos) << text;
    EXPECT_TRUE(view->getPage(0)->hasOverlays());
    EXPECT_TRUE(view->getPage(1)->hasOverlays());
    // (backwards the same)
    ASSERT_TRUE(view->selectPdfTextBetween(rightOf(shown(1, "Section")), leftOf(shown(0, "Section", true))));
    EXPECT_EQ(view->selectedPdfText(), text);
    ASSERT_TRUE(view->copyPdfText());
    EXPECT_EQ(QGuiApplication::clipboard()->text().toStdString(), text);

    view->clearPdfTextSelection();
    EXPECT_FALSE(view->hasPdfTextSelection());
    EXPECT_FALSE(view->getPage(0)->hasOverlays());
    EXPECT_FALSE(view->getPage(1)->hasOverlays());
    EXPECT_GE(cleared.size(), 1);

    // All of it, not only the page's; no element is lifted out of its page
    view->selectAllOnPage();
    text = view->selectedPdfText();
    EXPECT_EQ(text.rfind("A long file\n\nSection 0\n\nParagraph 0 with bold", 0), 0u) << text.substr(0, 80);
    EXPECT_EQ(text.substr(text.size() - 8), "The end.");
    EXPECT_NE(text.find("a\tb\n1\t2\n3\t4"), std::string::npos);
    EXPECT_FALSE(view->hasAnySelection());
    EXPECT_EQ(session->currentText(), bytes);

    // Written again: nothing selected; and it does not outlive a change of the text (another program's)
    view->setReadingOnly(false);
    EXPECT_FALSE(view->hasPdfTextSelection());
    view->setReadingOnly(true);
    view->selectAllOnPage();
    ASSERT_TRUE(view->hasPdfTextSelection());
    MarkdownFile::setText(*session, "Short.\n");
    processEvents();
    EXPECT_FALSE(view->hasPdfTextSelection());
    view->selectAllOnPage();
    EXPECT_EQ(view->selectedPdfText(), "Short.");
}

// XQT_BENCH_TEXT=1: typing into a long .md on pages and on one continuous page (which lays out all of the text on
// every key: see qt/docs/features/md-editor.md)
TEST_F(TextDocumentTest, benchTyping) {
    if (!qEnvironmentVariableIsSet("XQT_BENCH_TEXT")) {
        GTEST_SKIP() << "XQT_BENCH_TEXT not set";
    }
    for (int mode = 0; mode < 4; ++mode) {
        const bool continuous = mode % 2;
        const bool source = mode >= 2;
        const fs::path p = file(continuous ? "b1.md" : "b2.md", longMarkdown("\n") + longMarkdown("\n"));
        QElapsedTimer t;
        t.start();
        open(p, TextFile::Kind::Markdown, continuous);
        view->showTextSource(source);
        const qint64 opened = t.restart();
        cursorBefore("Paragraph 30");
        const qint64 started = t.restart();
        type("abcdefghijklmnopqrst");
        const qint64 typed = t.elapsed();
        std::cerr << (source ? "source, " : "") << (continuous ? "continuous" : "pages") << ": open " << opened << " ms, start " << started
                  << " ms, 20 keys " << typed << " ms, pages " << session->getDocument()->getPageCount() << "\n";
        view.reset();
        session.reset();
    }
}
