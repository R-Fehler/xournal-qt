/*
 * xournal-qt: the cards of a collection (session/CollectedCard.h, qt/docs/features/collections.md).
 *
 * @license GNU GPLv2 or later
 */
#include <cstdlib>
#include <memory>

#include <QTemporaryDir>
#include <cairo.h>
#include <gtest/gtest.h>

#include "model/Document.h"
#include "model/Layer.h"
#include "model/Point.h"
#include "model/Stroke.h"
#include "model/Text.h"
#include "model/XojPage.h"
#include "session/AppContext.h"
#include "session/CollectedCard.h"
#include "session/Comments.h"
#include "session/DocumentSession.h"
#include "session/StickyNote.h"
#include "view/DocumentView.h"
#include "view/View.h"

#include "MdBox.h"
#include "config-test.h"

using namespace xqt;

namespace {
const Color BAR(0xff, 0xd0, 0x00);

collected::Source kalman() {
    links::Link link;
    link.path = "../Lectures/kalman.pdf";
    link.page = link.pdfPage = 12;
    link.rect = QRectF(72, 100, 200, 24);
    return {"Kalman lecture", "p. 12", link};
}

class CollectedCardTest: public ::testing::Test {
protected:
    void SetUp() override {
        ASSERT_TRUE(tmp.isValid());
        app = std::make_unique<AppContext>(fs::path(XQT_BUILD_RESOURCE_DIR),
                                           fs::path(tmp.filePath("settings.xml").toStdString()), 2);
        session = std::make_unique<DocumentSession>(*app);
        page = session->getDocument()->getPage(0);
    }
    Layer* put(const std::string& quote, double y = 100) {
        Layer* card = collected::make(40, y, 480, {quote, "Sans", 10}, kalman(), BAR);
        page->getLayers().push_back(card);
        return card;
    }
    static double bottomOf(const Text& t) {
        const auto r = md::boxRect(t);
        return r.y + r.height;
    }
    /// The quote above the footer, the footer at the bottom, both in the left two thirds
    static void expectInOrder(const Layer& card) {
        const auto look = *sticky::lookOf(card);
        const Text* footer = collected::footerOf(card);
        ASSERT_TRUE(footer);
        EXPECT_NEAR(bottomOf(*footer), look.rect.y + look.rect.height - sticky::TEXT_PADDING, 2);
        EXPECT_NEAR(md::boxRect(*footer).x, look.rect.x + sticky::TEXT_PADDING, 0.5);
        EXPECT_NEAR(footer->getWrap(), collected::textWidth(look.rect.width), 0.01);
        if (const Text* quote = sticky::textOf(card)) {
            EXPECT_NEAR(quote->getWrap(), collected::textWidth(look.rect.width), 0.01);
            EXPECT_LE(quote->getTransformation().shift.x + quote->getWrap(), look.rect.x + look.rect.width * 0.67);
            EXPECT_LE(bottomOf(*quote), md::boxRect(*footer).y);
        }
    }

    QTemporaryDir tmp;
    std::unique_ptr<AppContext> app;
    std::unique_ptr<DocumentSession> session;
    PageRef page;
};
const std::string LONG = "The gain balances what the model says and what was measured, and it does so in every step, "
                         "for every state, whatever the noise of the sensor was in the step before. ";
}  // namespace

TEST_F(CollectedCardTest, aCardIsANoteAsHighAsItsContent) {
    Layer* card = put("The gain balances model and measurement.");
    ASSERT_TRUE(sticky::isNote(*card));
    ASSERT_TRUE(collected::isCard(*card));
    EXPECT_FALSE(comments::isCard(*card));
    EXPECT_EQ(uint32_t(collected::cardOf(*card)->color) & 0xffffffU, 0xffd000U);
    const auto look = *sticky::lookOf(*card);
    EXPECT_EQ(look.color, Color(0xff, 0xff, 0xff));
    EXPECT_EQ(look.rect.width, 480);
    EXPECT_LT(look.rect.height, 70);
    ASSERT_TRUE(sticky::textOf(*card));
    EXPECT_EQ(sticky::textOf(*card)->getText(), "The gain balances model and measurement.");
    expectInOrder(*card);

    Layer* high = put(LONG + LONG + LONG, 300);
    EXPECT_GT(sticky::lookOf(*high)->rect.height, look.rect.height + 30);
    expectInOrder(*high);

    Layer* ordinary = sticky::makeNote({{0, 0, 100, 100}, Color(0xff, 0xff, 0xff), false});
    page->getLayers().push_back(ordinary);
    EXPECT_FALSE(collected::isCard(*ordinary));
}

TEST_F(CollectedCardTest, theFooterIsTheLinkToThePlace) {
    Layer* card = put("Quote");
    const Text* footer = collected::footerOf(*card);
    ASSERT_TRUE(footer);
    EXPECT_TRUE(footer->isMarkdown());
    EXPECT_EQ(footer->getText(), "[Kalman lecture \u00b7 p. 12](../Lectures/kalman.pdf#page=12&pdfpage=12&rect=72,100,200,24)");
    const auto hits = md::linkBoxes(*footer);
    ASSERT_EQ(hits.size(), 1u);
    EXPECT_EQ(hits[0].target, "../Lectures/kalman.pdf#page=12&pdfpage=12&rect=72,100,200,24");
    EXPECT_TRUE(md::styleOf(*footer).quietLinks);
    EXPECT_FALSE(md::styleOf(*sticky::textOf(*card)).quietLinks);
}

TEST_F(CollectedCardTest, aTitleIsShownLetterByLetter) {
    collected::Source s = kalman();
    s.title = "C# [draft] *new* 5$";
    EXPECT_EQ(collected::footerText(s), "[C\\# \\[draft\\] \\*new\\* 5\\$ \u00b7 p. 12](" + links::write(*s.link) + ")");
    s.link.reset();
    s.title = "1. Introduction";
    EXPECT_EQ(collected::footerText(s), "1\\. Introduction \u00b7 p\\. 12");
    s.place.clear();
    EXPECT_EQ(collected::footerText(s), "1\\. Introduction");
}

TEST_F(CollectedCardTest, resizingAndMovingKeepItsParts) {
    Layer* card = put(LONG);
    const auto look = *sticky::lookOf(*card);
    auto to = look;
    to.rect.height += 80;
    sticky::applyLook(*card, look, to);
    expectInOrder(*card);
    auto narrow = to;
    narrow.rect.width = 260;
    narrow.rect.height = collected::heightFor(*card, 260);
    EXPECT_GT(narrow.rect.height, look.rect.height);
    sticky::applyLook(*card, to, narrow);
    expectInOrder(*card);
    auto moved = narrow;
    moved.rect.x += 33;
    moved.rect.y += 44;
    sticky::applyLook(*card, narrow, moved);
    expectInOrder(*card);
    sticky::applyLook(*card, moved, look);
    expectInOrder(*card);
    EXPECT_EQ(*sticky::lookOf(*card), look);
}

TEST_F(CollectedCardTest, aCopyOnTheClipboardIsACard) {
    Layer* card = put(LONG);
    const std::string bytes = sticky::serialize(*card);
    auto copy = sticky::deserialize(bytes.data(), bytes.size());
    ASSERT_TRUE(copy);
    EXPECT_TRUE(collected::isCard(*copy));
    ASSERT_TRUE(collected::footerOf(*copy));
    EXPECT_TRUE(collected::footerOf(*copy)->isMarkdown());
    expectInOrder(*copy);

    const std::string both = sticky::serializeGroup({40, 100, 480, 300}, {card, card}, {});
    const auto group = sticky::deserializeGroup(both.data(), both.size());
    ASSERT_TRUE(group);
    ASSERT_EQ(group->notes.size(), 2u);
    EXPECT_TRUE(collected::isCard(*group->notes[1]));
}

TEST_F(CollectedCardTest, aCopiedCommentIsTiedToNothing) {
    auto s = std::make_unique<Stroke>();
    s->setToolType(StrokeTool::HIGHLIGHTER);
    s->setWidth(10);
    s->addPoint(Point(100, 100));
    s->addPoint(Point(200, 100));
    Stroke* mark = s.get();
    page->getSelectedLayer()->addElement(std::move(s));
    Layer* comment = comments::create(*session, 0, {mark}, true);
    ASSERT_TRUE(comment);
    const std::string bytes = sticky::serialize(*comment);
    auto copy = sticky::deserialize(bytes.data(), bytes.size());
    ASSERT_TRUE(copy);
    EXPECT_FALSE(comments::isCard(*copy)) << "two cards with one id: deleting one would take the other's mark";
}

TEST_F(CollectedCardTest, itIsAsHighAsItsQuoteAfterWriting) {
    Layer* card = put(LONG + LONG);
    const auto before = *sticky::lookOf(*card);
    sticky::textOf(*card)->setText("Short.");
    auto step = collected::fit(*session, page, *card, before.rect.height, true);
    ASSERT_TRUE(step);
    EXPECT_LT(sticky::lookOf(*card)->rect.height, before.rect.height);
    expectInOrder(*card);
    step->undo(session.get());
    EXPECT_EQ(*sticky::lookOf(*card), before);
    step->redo(session.get());

    // Made higher by hand: it keeps its height
    auto low = *sticky::lookOf(*card);
    auto high = low;
    high.rect.height = 200;
    sticky::applyLook(*card, low, high);
    EXPECT_FALSE(collected::fit(*session, page, *card, 200, false));
    EXPECT_EQ(sticky::lookOf(*card)->rect.height, 200);
}

TEST_F(CollectedCardTest, atThePagesEndItMovesUp) {
    Layer* card = put("Short.", page->getHeight() - 60);
    const double height = sticky::lookOf(*card)->rect.height;
    sticky::textOf(*card)->setText(LONG + LONG + LONG);
    EXPECT_TRUE(collected::fit(*session, page, *card, height, true));
    const auto look = *sticky::lookOf(*card);
    EXPECT_LE(look.rect.y + look.rect.height, page->getHeight() + 0.01);
    EXPECT_NEAR(look.rect.height, collected::heightFor(*card, 480), 0.01);
    expectInOrder(*card);
}

TEST_F(CollectedCardTest, itIsACardAfterSavingAndLoading) {
    put(LONG);
    const fs::path file(tmp.filePath("c.xopp").toStdString());
    ASSERT_TRUE(DocumentSession::writeDocument(*session->getDocument(), file).ok);
    auto loaded = DocumentSession::loadFile(file);
    ASSERT_TRUE(loaded.document);
    const Layer* card = loaded.document->getPage(0)->getLayers().back();
    ASSERT_TRUE(collected::isCard(*card));
    expectInOrder(*card);
}

TEST_F(CollectedCardTest, theBarIsDrawnInItsColor) {
    Layer* card = put("Quote");
    const auto rect = sticky::lookOf(*card)->rect;
    cairo_surface_t* surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 600, 300);
    cairo_t* cr = cairo_create(surface);
    sticky::draw(*card, xoj::view::Context::createDefault(cr));
    cairo_destroy(cr);
    cairo_surface_flush(surface);
    const auto at = [&](double x, double y) {
        const unsigned char* p = cairo_image_surface_get_data(surface) +
                                 static_cast<int>(y) * cairo_image_surface_get_stride(surface) + 4 * static_cast<int>(x);
        return (p[2] << 16) | (p[1] << 8) | p[0];
    };
    EXPECT_EQ(at(rect.x + 1.5, rect.y + rect.height / 2), 0xffd000);
    EXPECT_EQ(at(rect.x + rect.width - 20, rect.y + rect.height / 2), 0xffffff);
    cairo_surface_destroy(surface);

    if (const char* dir = std::getenv("XQT_STICKY_SHOTS")) {  // (cards on a page, to look at)
        Layer* high = put("The **gain** $K_k$ balances both. " + LONG + LONG, 160);
        auto look = *sticky::lookOf(*high);
        auto blue = look;
        blue.color = sticky::presetColors()[2];
        sticky::applyLook(*high, look, blue);
        surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1190, 640);
        cr = cairo_create(surface);
        cairo_set_source_rgb(cr, 1, 1, 1);
        cairo_paint(cr);
        cairo_scale(cr, 2, 2);
        DocumentView().drawPage(page, cr, true);
        cairo_destroy(cr);
        cairo_surface_write_to_png(surface, (fs::path(dir) / "cards.png").string().c_str());
        cairo_surface_destroy(surface);
    }
}
