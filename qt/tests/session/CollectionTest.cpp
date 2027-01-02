/*
 * xournal-qt: cards put into a collection, and tidied up (session/Collection.h, qt/docs/features/collections.md).
 *
 * @license GNU GPLv2 or later
 */
#include <cmath>
#include <memory>

#include <QBuffer>
#include <QImage>
#include <QTemporaryDir>
#include <gtest/gtest.h>

#include "model/Document.h"
#include "model/Layer.h"
#include "model/PageType.h"
#include "model/Point.h"
#include "model/Stroke.h"
#include "model/Text.h"
#include "model/XojPage.h"
#include "session/AppContext.h"
#include "session/Collection.h"
#include "session/DocumentSession.h"
#include "session/SequenceUndoAction.h"
#include "session/StickyNote.h"
#include "undo/UndoRedoHandler.h"

#include "MdBox.h"
#include "config-test.h"

using namespace xqt;
using collected::Item;

namespace {
Item quote(const std::string& text, const QString& source = "kalman", int page = 12) {
    links::Link link;
    link.path = "../Lectures/" + source + ".pdf";
    link.page = link.pdfPage = page;
    Item item;
    item.quote.markdown = text;
    item.source = {source, QString("p. %1").arg(page), link};
    item.fileName = source + ".pdf";
    return item;
}
std::string words(int n) {
    std::string s;
    for (int i = 0; i < n; ++i) {
        s += (i ? " word" : "word") + std::to_string(i);
    }
    return s;
}

class CollectionTest: public ::testing::Test {
protected:
    void SetUp() override {
        ASSERT_TRUE(tmp.isValid());
        app = std::make_unique<AppContext>(fs::path(XQT_BUILD_RESOURCE_DIR),
                                           fs::path(tmp.filePath("settings.xml").toStdString()), 2);
        session = std::make_unique<DocumentSession>(*app, collected::newCollection());
        doc = session->getDocument();
    }
    UndoRedoHandler& undo() { return *session->getUndoRedoHandler(); }
    std::vector<Layer*> cards(size_t page) const {
        std::vector<Layer*> out;
        for (Layer* l: doc->getPage(page)->getLayers()) {
            if (collected::isCard(*l)) {
                out.push_back(l);
            }
        }
        return out;
    }
    std::vector<Text*> headings(size_t page) const {
        std::vector<Text*> out;
        if (Layer* l = md::markdownLayer(doc->getPage(page))) {
            for (const Element* e: l->getElementsView()) {
                out.push_back(const_cast<Text*>(static_cast<const Text*>(e)));
            }
        }
        return out;
    }
    static QRectF rectOf(const Layer* card) {
        const auto r = sticky::lookOf(*card)->rect;
        return {r.x, r.y, r.width, r.height};
    }
    void line(size_t page, double y, double x = 60) {
        auto s = std::make_unique<Stroke>();
        s->setWidth(2);
        s->addPoint(Point(x, y));
        s->addPoint(Point(x + 200, y));
        doc->getPage(page)->getSelectedLayer()->addElement(std::move(s));
    }
    void moveTo(Layer* card, size_t page, double x, double y) {
        const auto from = *sticky::lookOf(*card);
        auto to = from;
        to.rect.x = x;
        to.rect.y = y;
        sticky::changeLook(*doc, doc->getPage(page), *card, from, to);
    }

    QTemporaryDir tmp;
    std::unique_ptr<AppContext> app;
    std::unique_ptr<DocumentSession> session;
    Document* doc = nullptr;
};
}  // namespace

TEST_F(CollectionTest, aNewCollectionIsOnePlainA4Page) {
    ASSERT_EQ(doc->getPageCount(), 1u);
    EXPECT_NEAR(doc->getPage(0)->getWidth(), 595.28, 0.1);
    EXPECT_NEAR(doc->getPage(0)->getHeight(), 841.89, 0.1);
    EXPECT_TRUE(doc->getPage(0)->getBackgroundType() == PageType(PageTypeFormat::Plain));
    EXPECT_FALSE(collected::hasCards(*doc));
}

TEST_F(CollectionTest, oneHeadingForOneSourceAndAnotherOneForTheNext) {
    ASSERT_TRUE(collected::append(*session, quote("One")));
    ASSERT_TRUE(collected::append(*session, quote("Two", "kalman", 14)));
    ASSERT_EQ(headings(0).size(), 2u);
    EXPECT_EQ(headings(0)[0]->getText(), "# kalman");
    EXPECT_EQ(headings(0)[1]->getText(), "kalman.pdf");
    EXPECT_NE(headings(0)[0]->getGroup(), 0u);
    EXPECT_EQ(headings(0)[0]->getGroup(), headings(0)[1]->getGroup());
    ASSERT_TRUE(collected::append(*session, quote("Three", "particle")));
    ASSERT_TRUE(collected::append(*session, quote("Four")));
    EXPECT_EQ(headings(0).size(), 6u);

    // Each below the one before, all in the margins
    const auto all = cards(0);
    ASSERT_EQ(all.size(), 4u);
    for (size_t i = 1; i < all.size(); ++i) {
        EXPECT_GE(rectOf(all[i]).top(), rectOf(all[i - 1]).bottom() + collected::CARD_GAP - 0.01);
    }
    EXPECT_NEAR(rectOf(all[0]).left(), collected::PAGE_MARGIN, 0.01);
    EXPECT_NEAR(rectOf(all[0]).right(), 595.28 - collected::PAGE_MARGIN, 0.1);
    EXPECT_GT(rectOf(all[0]).top(), md::boxRect(*headings(0)[1]).y + 5);
}

TEST_F(CollectionTest, aSourceWithoutAFileIsKnownByItsTitle) {
    Item item = quote("One");
    item.source.link.reset();
    item.source.title = "New document";
    item.fileName.clear();
    collected::append(*session, item);
    collected::append(*session, item);
    EXPECT_EQ(headings(0).size(), 1u);
    collected::append(*session, quote("Two"));
    EXPECT_EQ(headings(0).size(), 3u);
}

TEST_F(CollectionTest, theNextCardGoesBelowTheInkAndOnANewPageWhereItDoesNotFit) {
    collected::append(*session, quote("One"));
    line(0, 500);
    const auto put = collected::append(*session, quote("Two"));
    ASSERT_TRUE(put);
    EXPECT_EQ(put->page, 0u);
    EXPECT_GT(put->rect.top(), 501);
    EXPECT_LT(put->rect.top(), 501 + 2 * collected::CARD_GAP);
    line(0, 790);
    const auto next = collected::append(*session, quote("Three", "particle"));
    ASSERT_TRUE(next);
    EXPECT_EQ(next->page, 1u);
    EXPECT_EQ(doc->getPageCount(), 2u);
    EXPECT_EQ(headings(0).size(), 2u);  // (the heading went with its card)
    EXPECT_EQ(headings(1).size(), 2u);
    EXPECT_NEAR(md::boxRect(*headings(1)[0]).y, collected::PAGE_MARGIN, 1);
}

TEST_F(CollectionTest, allOfItIsOneUndoStep) {
    collected::append(*session, quote("One"));
    line(0, 790);
    collected::append(*session, quote("Two", "particle"));
    ASSERT_EQ(doc->getPageCount(), 2u);
    undo().undo();
    EXPECT_EQ(doc->getPageCount(), 1u);
    EXPECT_EQ(cards(0).size(), 1u);
    undo().undo();
    EXPECT_TRUE(cards(0).empty());
    EXPECT_TRUE(headings(0).empty());
    EXPECT_FALSE(undo().canUndo());
    undo().redo();
    undo().redo();
    ASSERT_EQ(doc->getPageCount(), 2u);
    EXPECT_EQ(cards(1).size(), 1u);
    EXPECT_EQ(headings(1).size(), 2u);
}

TEST_F(CollectionTest, aQuoteHigherThanAPageIsSeveralCards) {
    const std::string text = words(1500);
    const auto put = collected::append(*session, quote(text));
    ASSERT_TRUE(put);
    EXPECT_GT(put->cards, 1u);
    std::string together;
    size_t count = 0;
    for (size_t p = 0; p < doc->getPageCount(); ++p) {
        for (Layer* c: cards(p)) {
            ++count;
            EXPECT_LE(rectOf(c).bottom(), 841.89 - collected::PAGE_MARGIN + 0.1);
            EXPECT_GE(rectOf(c).top(), collected::PAGE_MARGIN - 0.1);
            ASSERT_TRUE(collected::footerOf(*c));
            together += (together.empty() ? "" : " ") + sticky::textOf(*c)->getText();
        }
    }
    EXPECT_EQ(count, put->cards);
    EXPECT_EQ(together, text);
    undo().undo();
    EXPECT_EQ(doc->getPageCount(), 1u);
}

TEST_F(CollectionTest, aPictureIsBetweenTheQuoteAndTheFooter) {
    QImage image(600, 300, QImage::Format_ARGB32);
    image.fill(Qt::red);
    QByteArray png;
    QBuffer buffer(&png);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    Item item = quote("What it shows");
    item.picture = collected::Picture{png.toStdString(), 200, 100};
    collected::append(*session, item);
    Layer* card = cards(0).at(0);
    const auto inOrder = [&] {
        const auto p = collected::pictureOf(*card)->getBoundingBox();
        const auto q = md::boxRect(*sticky::textOf(*card));
        const auto f = md::boxRect(*collected::footerOf(*card));
        EXPECT_GE(p.y, q.y + q.height);
        EXPECT_LE(p.y + p.height, f.y);
        EXPECT_NEAR(p.width, 200, 0.5);
        EXPECT_NEAR(p.height, 100, 0.5);
        EXPECT_NEAR(rectOf(card).height(), collected::heightFor(*card, rectOf(card).width()), 1);
    };
    ASSERT_TRUE(collected::pictureOf(*card));
    inOrder();
    moveTo(card, 0, 50, 300);
    inOrder();

    // One without a quote; one larger than a page is made smaller
    item.quote.markdown.clear();
    item.picture->width = 1200;
    item.picture->height = 1800;
    const auto put = collected::append(*session, item);
    ASSERT_TRUE(put);
    Layer* big = cards(put->page).back();
    EXPECT_LE(rectOf(big).bottom(), 841.89 - collected::PAGE_MARGIN + 0.1);
    const auto p = collected::pictureOf(*big)->getBoundingBox();
    EXPECT_LE(p.width, collected::textWidth(rectOf(big).width()) + 0.1);
    EXPECT_NEAR(p.height / p.width, 1.5, 0.01);
}

TEST_F(CollectionTest, noCardGoesOntoAPageOfAPdf) {
    doc->getPage(0)->setBackgroundType(PageType(PageTypeFormat::Pdf));
    const auto put = collected::append(*session, quote("One"));
    ASSERT_TRUE(put);
    EXPECT_EQ(put->page, 1u);
    EXPECT_TRUE(cards(0).empty());
}

TEST_F(CollectionTest, tidyUpClosesTheGapsAroundTheInk) {
    for (const char* t: {"One", "Two", "Three"}) {
        collected::append(*session, quote(t));
    }
    auto all = cards(0);
    ASSERT_EQ(all.size(), 3u);
    moveTo(all[0], 0, 90, 600);  // below the others
    moveTo(all[2], 0, 42, 300);
    line(0, 170);                // (loose ink)
    ASSERT_TRUE(collected::tidyUp(*session));
    EXPECT_LT(rectOf(all[1]).bottom(), 170);
    EXPECT_GT(rectOf(all[2]).top(), 170);
    EXPECT_LT(rectOf(all[2]).top(), 170 + 2 * collected::CARD_GAP);
    EXPECT_NEAR(rectOf(all[0]).top(), rectOf(all[2]).bottom() + collected::CARD_GAP, 0.1);
    EXPECT_NEAR(rectOf(all[0]).left(), collected::PAGE_MARGIN, 0.01);
    EXPECT_NEAR(doc->getPage(0)->getSelectedLayer()->getElementsView().front()->getBoundingBox().y, 169, 1.5);

    EXPECT_FALSE(collected::tidyUp(*session));  // (tidy already: no step)
    undo().undo();
    EXPECT_NEAR(rectOf(all[0]).top(), 600, 0.01);
    EXPECT_NEAR(rectOf(all[2]).top(), 300, 0.01);
}

TEST_F(CollectionTest, tidyUpBringsCardsBackFromLaterPagesAndDropsTheEmptyOnes) {
    collected::append(*session, quote("One"));
    line(0, 790);
    collected::append(*session, quote("Two", "particle"));
    ASSERT_EQ(doc->getPageCount(), 2u);
    Layer* ink = doc->getPage(0)->getSelectedLayer();
    auto line = ink->clearNoFree();
    ASSERT_TRUE(collected::tidyUp(*session));
    EXPECT_EQ(doc->getPageCount(), 1u);
    ASSERT_EQ(cards(0).size(), 2u);
    ASSERT_EQ(headings(0).size(), 4u);
    const double head = md::boxRect(*headings(0)[2]).y;
    EXPECT_GT(head, rectOf(cards(0)[0]).bottom());
    EXPECT_LT(head, rectOf(cards(0)[1]).top());

    undo().undo();
    ASSERT_EQ(doc->getPageCount(), 2u);
    EXPECT_EQ(cards(1).size(), 1u);
    EXPECT_EQ(headings(1).size(), 2u);
    undo().redo();
    EXPECT_EQ(doc->getPageCount(), 1u);
    EXPECT_EQ(cards(0).size(), 2u);
}

TEST_F(CollectionTest, tidyUpNeedsMorePagesWhereCardsGrew) {
    for (int i = 0; i < 4; ++i) {
        collected::append(*session, quote(words(25)));
    }
    ASSERT_EQ(doc->getPageCount(), 1u);
    Layer* first = cards(0)[0];
    const auto from = *sticky::lookOf(*first);
    auto to = from;
    // (just too much for the page, whatever the font)
    to.rect.height += 841.89 - collected::PAGE_MARGIN - rectOf(cards(0)[3]).bottom() + 20;
    sticky::changeLook(*doc, doc->getPage(0), *first, from, to);
    ASSERT_TRUE(collected::tidyUp(*session));
    EXPECT_EQ(doc->getPageCount(), 2u);
    EXPECT_EQ(cards(0).size() + cards(1).size(), 4u);
    for (size_t p = 0; p < 2; ++p) {
        for (Layer* c: cards(p)) {
            EXPECT_LE(rectOf(c).bottom(), 841.89 - collected::PAGE_MARGIN + 0.1);
        }
    }
    undo().undo();
    EXPECT_EQ(doc->getPageCount(), 1u);
    EXPECT_EQ(cards(0).size(), 4u);
}

TEST_F(CollectionTest, aQuoteIsPlainText) {
    EXPECT_EQ(collected::plainAsMarkdown("The measure-\nment of x_1\nand * is done."), "The measurement of x_1 and \\* is done.");
    EXPECT_EQ(collected::plainAsMarkdown("1. First"), "1\\. First");
    EXPECT_EQ(collected::plainAsMarkdown("In 1999. And # so"), "In 1999. And # so");
    EXPECT_EQ(collected::plainAsMarkdown("- a [b] $5"), "\\- a \\[b\\] \\$5");
}
