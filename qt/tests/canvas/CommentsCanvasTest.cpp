/*
 * xournal-qt: commenting on marks in the canvas (qt/docs/features/comments.md): marking offers nothing, a later tap on
 * the mark does (no dot is left), writing the card, an empty one leaves no trace, the slide stays where it is.
 *
 * @license GNU GPLv2 or later
 */
#include <memory>

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPointingDevice>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTouchEvent>
#include <gtest/gtest.h>

#include "control/ToolHandler.h"
#include "model/Document.h"
#include "model/Layer.h"
#include "model/Stroke.h"
#include "model/Text.h"
#include "model/XojPage.h"
#include "session/AppContext.h"
#include "session/Comments.h"
#include "session/DocumentSearch.h"
#include "session/DocumentSession.h"
#include "undo/UndoRedoHandler.h"

#include "CanvasInput.h"
#include "CanvasTime.h"
#include "CanvasView.h"
#include "MarkdownEditor.h"
#include "StickyNotes.h"
#include "config-test.h"

using namespace xqt;

namespace {
class CommentsCanvasTest: public ::testing::Test {
protected:
    void SetUp() override {
        ASSERT_TRUE(tmp.isValid());
        app = std::make_unique<AppContext>(fs::path(XQT_BUILD_RESOURCE_DIR),
                                           fs::path(tmp.filePath("settings.xml").toStdString()), 2);
        session = std::make_unique<DocumentSession>(*app);
        open();
    }
    void open() {
        view = std::make_unique<CanvasView>(*session);
        view->setClock(clock);
        view->getViewController().setViewSize(QSizeF(900, 1400));
        input = std::make_unique<CanvasInput>(*view);
        app->getToolHandler()->selectTool(TOOL_HIGHLIGHTER);
        pass();
    }
    void TearDown() override {
        input.reset();
        view.reset();
        session.reset();
        app.reset();
    }
    void pass(int ms = 50) { test::passTime(clock, *app, ms); }
    QPointF at(QPointF p) const {
        return view->pageViewRect(0).topLeft() + p * view->getViewController().zoom();
    }
    void mouse(QEvent::Type type, QPointF pos, Qt::MouseButtons buttons) {
        QMouseEvent e(type, pos, pos, Qt::LeftButton, buttons, Qt::NoModifier, &pointer);
        e.setTimestamp(timestamp += 5);
        input->mouseEvent(&e, pos);
    }
    void drag(QPointF from, QPointF to) {
        mouse(QEvent::MouseButtonPress, at(from), Qt::LeftButton);
        for (int i = 1; i <= 10; ++i) {
            mouse(QEvent::MouseMove, at(from + (to - from) * i / 10.0), Qt::LeftButton);
        }
        mouse(QEvent::MouseButtonRelease, at(to), Qt::NoButton);
        pass();
    }
    void tap(QPointF p) {
        mouse(QEvent::MouseButtonPress, at(p), Qt::LeftButton);
        mouse(QEvent::MouseButtonRelease, at(p), Qt::NoButton);
        pass(500);
    }
    void finger(QPointF pos) {
        for (const bool down: {true, false}) {
            QEventPoint p(1, down ? QEventPoint::State::Pressed : QEventPoint::State::Released, pos, pos);
            QTouchEvent e(down ? QEvent::TouchBegin : QEvent::TouchEnd, &screen, Qt::NoModifier, {p});
            input->touchEvent(&e, [](QPointF scene) { return scene; });
            pass(20);
        }
    }
    PageRef page() const { return session->getDocument()->getPage(0); }
    size_t onPage() const { return page()->getSelectedLayer()->getElementsView().size(); }
    std::vector<Layer*> cards() const {
        std::vector<Layer*> out;
        for (const Layer* l: page()->getLayersView()) {
            if (comments::isCard(*l)) {
                out.push_back(const_cast<Layer*>(l));
            }
        }
        return out;
    }
    void type(const std::string& text) {
        ASSERT_TRUE(view->getMarkdownEditor());
        for (const char c: text) {
            bool finish = false;
            QKeyEvent e(QEvent::KeyPress, c, Qt::NoModifier, QString(QLatin1Char(c)));
            view->getMarkdownEditor()->keyPressed(&e, finish);
        }
        pass();
    }

    ManualClock clock;
    QTemporaryDir tmp;
    std::unique_ptr<AppContext> app;
    std::unique_ptr<DocumentSession> session;
    std::unique_ptr<CanvasView> view;
    std::unique_ptr<CanvasInput> input;
    QPointingDevice pointer{"mouse", 1, QInputDevice::DeviceType::Mouse, QPointingDevice::PointerType::Generic,
                            QInputDevice::Capability::Position, 1, 3};
    QPointingDevice screen{"finger", 2, QInputDevice::DeviceType::TouchScreen, QPointingDevice::PointerType::Finger,
                           QInputDevice::Capability::Position, 10, 0};
    ulong timestamp = 1000;
};
}  // namespace

TEST_F(CommentsCanvasTest, markingOffersNothingALaterTapDoesAndLeavesNoDot) {
    QSignalSpy offered(view.get(), &CanvasView::commentOffered);
    drag({100, 200}, {300, 200});
    ASSERT_EQ(onPage(), 1u);
    EXPECT_EQ(offered.count(), 0);
    tap({200, 200});
    EXPECT_EQ(offered.count(), 1);
    EXPECT_EQ(onPage(), 1u) << "no dot";
    drag({150, 200}, {280, 201});
    EXPECT_EQ(offered.count(), 1) << "a stroke over a mark is a stroke";
    EXPECT_EQ(onPage(), 2u);
    tap({200, 500});
    EXPECT_EQ(offered.count(), 1);
    EXPECT_EQ(onPage(), 3u) << "a dot elsewhere, as before";
    // With the PDF text tool and the hand too; for reading only: nothing
    app->getToolHandler()->selectTool(TOOL_SELECT_PDF_TEXT_LINEAR);
    tap({200, 200});
    EXPECT_EQ(offered.count(), 2);
    app->getToolHandler()->selectTool(TOOL_HAND);
    tap({200, 200});
    EXPECT_EQ(offered.count(), 3);
    view->setReadingOnly(true);
    tap({200, 200});
    EXPECT_EQ(offered.count(), 3);
}

TEST_F(CommentsCanvasTest, aCommentIsWrittenOnItsCardWhichGrowsWithIt) {
    const double width = page()->getWidth();
    drag({100, 200}, {300, 200});
    tap({200, 200});
    const QPointF slide = view->pageViewRect(0).topLeft();
    ASSERT_TRUE(view->commentOnMark());
    pass();
    ASSERT_EQ(cards().size(), 1u);
    ASSERT_TRUE(view->getMarkdownEditor()) << "the cursor is on the card";
    EXPECT_GT(page()->getWidth(), width);
    EXPECT_NEAR(view->pageViewRect(0).top(), slide.y(), 40);
    EXPECT_EQ(view->getMarkdownEditor()->fontSize(), view->normalMarkdownSize());
    std::string text;
    for (int i = 0; i < 120; ++i) {
        text += "words and ";
    }
    type(text);
    const auto growing = sticky::lookOf(*cards()[0])->rect;
    EXPECT_GT(growing.height, comments::NEW_HEIGHT * 2);
    view->endTextEditing();
    pass();
    const Text* written = sticky::textOf(*cards()[0]);
    ASSERT_TRUE(written);
    EXPECT_LE(written->getFontSize(), comments::TEXT_SIZE);
    const auto r = sticky::lookOf(*cards()[0])->rect;
    EXPECT_GE(r.y + r.height + 0.1, written->getBoundingBox().y + written->getBoundingBox().height);

    // A tap on the mark selects its card; deleted with it: the page as it was, the user's mark there
    tap({200, 200});
    EXPECT_EQ(view->notes().selectedLayer(), cards()[0]);
    EXPECT_FALSE(view->notes().selectedMark().isNull());
    view->notes().deleteSelected();
    EXPECT_TRUE(cards().empty());
    EXPECT_EQ(page()->getWidth(), width);
    EXPECT_EQ(onPage(), 1u);
    session->getUndoRedoHandler()->undo();
    EXPECT_EQ(cards().size(), 1u);
    EXPECT_TRUE(sticky::textOf(*cards()[0]));
}

TEST_F(CommentsCanvasTest, aCardLeftEmptyLeavesNoTrace) {
    const double width = page()->getWidth();
    drag({100, 200}, {300, 200});
    const std::string before = session->getUndoRedoHandler()->undoDescription();
    tap({200, 200});
    ASSERT_TRUE(view->commentOnMark());
    view->endTextEditing();
    pass();
    EXPECT_TRUE(cards().empty());
    EXPECT_EQ(page()->getWidth(), width);
    EXPECT_EQ(session->getUndoRedoHandler()->undoDescription(), before);
}

TEST_F(CommentsCanvasTest, thePenWritesOnANewCard) {
    drag({100, 200}, {300, 200});
    tap({200, 200});
    ASSERT_TRUE(view->commentOnMark());
    pass();
    app->getToolHandler()->selectTool(TOOL_PEN);
    const auto r = sticky::lookOf(*cards().at(0))->rect;
    drag({r.x + 20, r.y + 20}, {r.x + 60, r.y + 30});
    ASSERT_EQ(cards().size(), 1u) << "not dropped: the press was on it";
    EXPECT_EQ(cards()[0]->getElementsView().size(), 2u);
    drag({100, 600}, {200, 600});
    EXPECT_EQ(cards().size(), 1u) << "it has something on it";
    // Nothing on it, and a press elsewhere: gone
    session->getUndoRedoHandler()->undo();
    session->getUndoRedoHandler()->undo();
    EXPECT_EQ(cards()[0]->getElementsView().size(), 1u);
}

TEST_F(CommentsCanvasTest, resolvedCardsStayHiddenWhenTheNotesAreShown) {
    drag({100, 200}, {300, 200});
    tap({200, 200});
    ASSERT_TRUE(view->commentOnMark());
    type("done");
    view->endTextEditing();
    tap({200, 200});
    const auto ref = view->selectedComment();
    ASSERT_TRUE(ref);
    EXPECT_EQ(view->changeComments({*ref}, CanvasView::CommentChange::Resolve), 1u);
    EXPECT_FALSE(cards()[0]->isVisible());
    view->notes().setNotesHidden(0, true);
    view->notes().setNotesHidden(0, false);
    EXPECT_FALSE(cards()[0]->isVisible());
    EXPECT_EQ(view->changeComments({*ref}, CanvasView::CommentChange::Reopen), 1u);
    EXPECT_TRUE(cards()[0]->isVisible());
}

TEST_F(CommentsCanvasTest, selectedTextIsMarkedAndCommentedInOneStepAndTheMarkIsTheComments) {
    input.reset();
    view.reset();
    auto loaded = DocumentSession::loadFile(GET_TESTFILE(u8"packaged_xopp/pdfBackground/old.xopp"));
    ASSERT_TRUE(loaded.document);
    session = std::make_unique<DocumentSession>(*app, std::move(loaded.document));
    open();
    const size_t before = onPage();
    const auto found = DocumentSearch::findOnPage(*session->getDocument(), 0, "Test");
    ASSERT_FALSE(found.empty());
    ASSERT_TRUE(view->selectPdfTextAt(at(found.front().center()), false));
    ASSERT_TRUE(view->commentSelectedText());
    ASSERT_EQ(cards().size(), 1u);
    const size_t marks = onPage() - before;
    EXPECT_GT(marks, 0u);
    type("mine");
    view->endTextEditing();
    const comments::Ref ref{0, comments::cardOf(*cards()[0])->id};
    EXPECT_EQ(view->changeComments({ref}, CanvasView::CommentChange::Delete), 1u);
    EXPECT_EQ(onPage(), before) << "its mark went with it";
}

TEST_F(CommentsCanvasTest, aFingersTapOffersTwoTapsZoom) {
    drag({100, 200}, {300, 200});
    QSignalSpy offered(view.get(), &CanvasView::commentOffered);
    finger(at({200, 200}));
    EXPECT_EQ(offered.count(), 0) << "it may be the first of two taps";
    pass(500);
    EXPECT_EQ(offered.count(), 1);
    view->getViewController().setViewSize(QSizeF(900, 700));
    view->getViewController().fitPage(0, true);  // (smaller than the width: two taps fill it)
    pass(500);
    const double zoom = view->getViewController().zoom();
    const QPointF on = at({200, 200});
    finger(on);
    finger(on);
    pass(800);
    EXPECT_EQ(offered.count(), 1);
    EXPECT_NE(view->getViewController().zoom(), zoom);
}
