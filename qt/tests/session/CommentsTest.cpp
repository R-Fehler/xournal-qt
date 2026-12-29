/*
 * xournal-qt: comments on marks (qt/docs/features/comments.md): the tie and its .xopp round trip, where a card goes, the
 * margin made for it and taken back, resolving, opening again and deleting, each one undo step.
 *
 * @license GNU GPLv2 or later
 */
#include <memory>
#include <mutex>
#include <set>

#include <QTemporaryDir>
#include <gtest/gtest.h>
#include <qpdf/QPDF.hh>
#include <qpdf/QPDFObjectHandle.hh>
#include <qpdf/QPDFPageDocumentHelper.hh>
#include <qpdf/QPDFPageObjectHelper.hh>

#include "model/Document.h"
#include "model/Layer.h"
#include "model/Point.h"
#include "model/Stroke.h"
#include "model/XojPage.h"
#include "session/AppContext.h"
#include "session/Comments.h"
#include "session/DocumentSession.h"
#include "session/HybridPdf.h"
#include "session/PageNoteSpace.h"
#include "session/StickyNote.h"
#include "undo/UndoRedoHandler.h"

using namespace xqt;

namespace {
constexpr double W = 600, H = 800;

class CommentsTest: public ::testing::Test {
protected:
    void SetUp() override {
        ASSERT_TRUE(tmp.isValid());
        app = std::make_unique<AppContext>(fs::path(XQT_BUILD_RESOURCE_DIR),
                                           fs::path(tmp.filePath("settings.xml").toStdString()), 2);
        session = std::make_unique<DocumentSession>(*app);
        page()->setSize(W, H);
    }
    PageRef page() const { return session->getDocument()->getPage(0); }
    UndoRedoHandler& undo() const { return *session->getUndoRedoHandler(); }

    Stroke* line(double x0, double x1, double y, StrokeTool tool = StrokeTool::HIGHLIGHTER,
                 Color color = Color(0xffffcc00U)) {
        auto s = std::make_unique<Stroke>();
        s->setToolType(tool);
        s->setColor(color);
        s->setWidth(10);
        s->addPoint(Point(x0, y));
        s->addPoint(Point(x1, y));
        s->getBoundingBox();
        Stroke* raw = s.get();
        std::unique_lock lock(*session->getDocument());
        page()->getSelectedLayer()->addElement(std::move(s));
        return raw;
    }
    comments::Ref refOf(const Layer* card) const { return {0, comments::cardOf(*card)->id}; }
    static xoj::util::Rectangle<double> rect(const Layer* card) { return sticky::lookOf(*card)->rect; }
    size_t strokes() const {
        size_t n = 0;
        for (const Layer* l: page()->getLayersView()) {
            n += sticky::isNote(*l) ? 0 : l->getElementsView().size();
        }
        return n;
    }

    QTemporaryDir tmp;
    std::unique_ptr<AppContext> app;
    std::unique_ptr<DocumentSession> session;
};
}  // namespace

TEST_F(CommentsTest, aCardGoesBesideItsMarkInAMarginMadeForItAndOneUndoTakesAllBack) {
    Stroke* mark = line(100, 300, 200);
    Layer* card = comments::create(*session, 0, {mark}, false);
    ASSERT_TRUE(card);
    EXPECT_GT(page()->getWidth(), W);
    EXPECT_EQ(page()->getNoteSpace().left, 0);
    EXPECT_GE(rect(card).x, W) << "beside the page";
    EXPECT_NEAR(rect(card).y, mark->getBoundingBox().y, 0.01) << "at the mark's height";
    EXPECT_LE(rect(card).x + rect(card).width, page()->getWidth());
    EXPECT_EQ(comments::markOf(*mark)->id, comments::cardOf(*card)->id);
    EXPECT_FALSE(comments::markOf(*mark)->own);
    EXPECT_FALSE(sticky::isNote(*page()->getSelectedLayer())) << "the pen goes on writing on the page";

    undo().undo();
    EXPECT_EQ(page()->getWidth(), W);
    EXPECT_EQ(page()->getLayerCount(), 1u);
    EXPECT_FALSE(comments::markOf(*mark));
    EXPECT_FALSE(undo().canUndo()) << "one step";
    undo().redo();
    EXPECT_GT(page()->getWidth(), W);
    EXPECT_TRUE(comments::cardById(*page(), comments::markOf(*mark)->id));
}

TEST_F(CommentsTest, aCrowdedPageUsesTheLeftMarginAndNothingOverlaps) {
    std::vector<Layer*> cards;
    std::vector<Stroke*> marks;
    for (int i = 0; i < 8; ++i) {
        marks.push_back(line(100, 300, 200 + 12 * i, StrokeTool::HIGHLIGHTER, Color(0xff000000U | uint32_t(i + 1))));
    }
    for (Stroke* m: marks) {
        cards.push_back(comments::create(*session, 0, {m}, false));
        ASSERT_TRUE(cards.back());
    }
    EXPECT_GT(page()->getNoteSpace().left, 0) << "the right one was taken at that height";
    EXPECT_GT(page()->getNoteSpace().right, 0);
    int left = 0;
    for (size_t i = 0; i < cards.size(); ++i) {
        const auto a = rect(cards[i]);
        left += a.x < page()->getNoteSpace().left ? 1 : 0;
        for (size_t k = i + 1; k < cards.size(); ++k) {
            EXPECT_FALSE(a.intersects(rect(cards[k])).has_value()) << i << " and " << k;
        }
    }
    EXPECT_GT(left, 0);
    EXPECT_LT(left, 8);

    // All gone: both margins too, and the marks are where they were
    std::vector<comments::Ref> refs;
    for (const Layer* c: cards) {
        refs.push_back(refOf(c));
    }
    EXPECT_EQ(comments::remove(*session, refs), 8u);
    EXPECT_EQ(page()->getWidth(), W);
    EXPECT_TRUE(page()->getNoteSpace().empty());
    EXPECT_NEAR(marks[0]->getBoundingBox().x, 95, 6);
    EXPECT_EQ(strokes(), 8u) << "the user's marks stay";
    undo().undo();
    EXPECT_EQ(page()->getLayerCount(), 9u) << "one step brings them all back";
    EXPECT_GT(page()->getNoteSpace().left, 0);
}

TEST_F(CommentsTest, theCommentsOwnMarkGoesWithItTheUsersStays) {
    Stroke* own = line(100, 300, 200);
    Stroke* users = line(100, 300, 500, StrokeTool::HIGHLIGHTER, Color(0xff00ff00U));
    const auto a = refOf(comments::create(*session, 0, {own}, true));
    const auto b = refOf(comments::create(*session, 0, {users}, false));
    EXPECT_EQ(comments::resolve(*session, {a, b}, true), 2u);
    EXPECT_EQ(strokes(), 1u);
    EXPECT_EQ(page()->getWidth(), W) << "the margin was theirs";
    EXPECT_TRUE(comments::isResolved(*comments::cardById(*page(), a.id)));
    EXPECT_FALSE(comments::cardById(*page(), a.id)->isVisible());
    EXPECT_FALSE(sticky::hasNotes(*page()));

    EXPECT_EQ(comments::resolve(*session, {a}, false), 1u);
    EXPECT_EQ(strokes(), 2u) << "its mark is back";
    EXPECT_GT(page()->getWidth(), W);
    EXPECT_NEAR(rect(comments::cardById(*page(), a.id)).y, own->getBoundingBox().y, 0.01);
    undo().undo();
    EXPECT_EQ(strokes(), 1u);
    EXPECT_EQ(page()->getWidth(), W);
    undo().undo();
    EXPECT_EQ(strokes(), 2u);
    EXPECT_GT(page()->getWidth(), W);
    EXPECT_TRUE(comments::cardById(*page(), a.id)->isVisible());

    // Recolored by hand: the user's now
    own->setColor(Color(0xffff0000U));
    EXPECT_EQ(comments::remove(*session, {a}), 1u);
    EXPECT_EQ(strokes(), 2u);
    EXPECT_FALSE(comments::markOf(*own)) << "it belongs to nothing any more";
    undo().undo();
    own->setColor(Color(0xffffcc00U));
    EXPECT_EQ(comments::remove(*session, {a}), 1u);
    EXPECT_EQ(strokes(), 1u);
}

TEST_F(CommentsTest, aMarginWithSomethingInItOrMadeByHandStays) {
    Stroke* mark = line(100, 300, 200);
    auto ref = refOf(comments::create(*session, 0, {mark}, false));
    const double wide = page()->getWidth();
    line(W + 20, W + 60, 600, StrokeTool::PEN);
    comments::remove(*session, {ref});
    EXPECT_EQ(page()->getWidth(), wide) << "something is written there";

    // Made by hand (another page's worth): used as it is, and kept
    session->insertNewPage(1);
    const PageRef other = session->getDocument()->getPage(1);
    notespace::Amounts a;
    a.right = 250;
    a.relative = false;
    ASSERT_EQ(notespace::apply(*session, {1}, a), 1u);
    const double with = other->getWidth();
    auto s = std::make_unique<Stroke>();
    s->setToolType(StrokeTool::HIGHLIGHTER);
    s->setWidth(10);
    s->addPoint(Point(100, 100));
    s->addPoint(Point(200, 100));
    Stroke* second = s.get();
    other->getSelectedLayer()->addElement(std::move(s));
    const Layer* card = comments::create(*session, 1, {second}, false);
    ASSERT_TRUE(card);
    EXPECT_EQ(other->getWidth(), with);
    EXPECT_EQ(comments::remove(*session, {{1, comments::cardOf(*card)->id}}), 1u);
    EXPECT_EQ(other->getWidth(), with);
}

TEST_F(CommentsTest, savedAndOpenedAgainTheTieIsThereAndResolvedOnesAreHidden) {
    Stroke* first = line(100, 300, 200);
    Stroke* second = line(100, 300, 500, StrokeTool::HIGHLIGHTER, Color(0xff00ff00U));
    const auto a = refOf(comments::create(*session, 0, {first}, true));
    const auto b = refOf(comments::create(*session, 0, {second}, true));
    comments::resolve(*session, {b}, true);
    const fs::path file = fs::path(tmp.filePath("c.xopp").toStdString());
    ASSERT_TRUE(DocumentSession::writeDocument(*session->getDocument(), file).ok);

    auto loaded = DocumentSession::loadFile(file, false, "");
    ASSERT_TRUE(loaded.document) << loaded.error;
    const PageRef p = loaded.document->getPage(0);
    const Layer* open = comments::cardById(*p, a.id);
    const Layer* resolved = comments::cardById(*p, b.id);
    ASSERT_TRUE(open && resolved);
    EXPECT_TRUE(open->isVisible());
    EXPECT_FALSE(resolved->isVisible());
    EXPECT_EQ(comments::strokesOf(*p, a.id).size(), 1u);
    EXPECT_TRUE(comments::strokesOf(*p, b.id).empty());
    EXPECT_EQ(comments::cardOf(*open)->space, comments::cardOf(*comments::cardById(*page(), a.id))->space);
}

TEST_F(CommentsTest, theMarkAtAPlaceIsTheWholeRunAndPastedDataHasNoTie) {
    Stroke* one = line(100, 300, 200);
    Stroke* two = line(100, 250, 214);
    line(100, 300, 600);
    const auto hit = comments::markAt(*page(), 200, 201, 2);
    ASSERT_TRUE(hit);
    EXPECT_EQ(hit->strokes, (std::vector<Stroke*>{one, two})) << "two lines, one mark";
    EXPECT_FALSE(hit->card);
    EXPECT_FALSE(comments::markAt(*page(), 400, 201, 2));
    Layer* card = comments::create(*session, 0, hit->strokes, false);
    EXPECT_EQ(comments::markAt(*page(), 200, 214, 2)->card, card);
    EXPECT_EQ(comments::withoutTie(one->getData()), "");
    EXPECT_EQ(comments::withoutTie("{\"a.b\":1}"), "{\"a.b\":1}");
}

TEST_F(CommentsTest, thePdfWithNotesShowsTheOpenOneOnlyAndKeepsBoth) {
    Stroke* first = line(100, 300, 200);
    Stroke* second = line(100, 300, 500, StrokeTool::HIGHLIGHTER, Color(0xff00ff00U));
    const auto a = refOf(comments::create(*session, 0, {first}, true));
    const auto b = refOf(comments::create(*session, 0, {second}, true));
    comments::resolve(*session, {b}, true);
    const fs::path file = fs::path(tmp.filePath("c.pdf").toStdString());
    ASSERT_TRUE(HybridPdf::write(*session->getDocument(), file).ok);
    QPDF q;
    q.processFile(file.string().c_str());
    int stamps = 0;
    for (auto& annot: QPDFPageDocumentHelper(q).getAllPages().at(0).getObjectHandle().getKey("/Annots").aitems()) {
        stamps += annot.getKey("/Subtype").getName() == "/Stamp" ? 1 : 0;
    }
    EXPECT_EQ(stamps, 1) << "the resolved card is not shown";
    auto loaded = DocumentSession::loadFile(file);
    ASSERT_TRUE(loaded.document) << loaded.error;
    const PageRef p = loaded.document->getPage(0);
    ASSERT_TRUE(comments::cardById(*p, a.id) && comments::cardById(*p, b.id));
    EXPECT_FALSE(comments::cardById(*p, b.id)->isVisible());
}
