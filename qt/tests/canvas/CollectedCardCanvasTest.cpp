/*
 * xournal-qt: a collection's card in the canvas (qt/docs/features/collections.md): copied into a document in another
 * folder its link still leads to the source, also several at once; it grows while its quote is written; its handle does
 * not make it too small for what is on it.
 *
 * @license GNU GPLv2 or later
 */
#include <memory>

#include <QClipboard>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMimeData>
#include <QTemporaryDir>
#include <gtest/gtest.h>

#include "control/layer/LayerController.h"
#include "model/Document.h"
#include "model/Layer.h"
#include "model/Text.h"
#include "model/XojPage.h"
#include "session/AppContext.h"
#include "session/CollectedCard.h"
#include "session/Comments.h"
#include "session/DocumentSession.h"
#include "undo/UndoRedoHandler.h"

#include "CanvasView.h"
#include "MdBox.h"
#include "MarkdownEditor.h"
#include "MixedSelection.h"
#include "StickyNotes.h"
#include "config-test.h"

using namespace xqt;

namespace {
struct Open {
    std::unique_ptr<DocumentSession> session;
    std::unique_ptr<CanvasView> view;
    PageRef page() const { return session->getDocument()->getPage(0); }
    std::vector<Layer*> cards() const {
        std::vector<Layer*> out;
        for (const Layer* l: page()->getLayersView()) {
            if (collected::isCard(*l)) {
                out.push_back(const_cast<Layer*>(l));
            }
        }
        return out;
    }
};

class CollectedCardCanvasTest: public ::testing::Test {
protected:
    void SetUp() override {
        ASSERT_TRUE(tmp.isValid());
        app = std::make_unique<AppContext>(fs::path(XQT_BUILD_RESOURCE_DIR),
                                           fs::path(tmp.filePath("settings.xml").toStdString()), 2);
        collection = open("Collections/Collection 1.xopp");
    }
    /// A document saved there (empty: never saved)
    Open open(const std::string& name) {
        Open o;
        o.session = std::make_unique<DocumentSession>(*app);
        if (!name.empty()) {
            const fs::path file = fs::path(tmp.path().toStdString()) / name;
            fs::create_directories(file.parent_path());
            EXPECT_TRUE(o.session->saveAs(file).ok);
        }
        o.view = std::make_unique<CanvasView>(*o.session);
        o.view->getViewController().setViewSize(QSizeF(900, 1400));
        return o;
    }
    Layer* put(Open& in, double y, const std::string& quote = "The gain balances model and measurement.") {
        links::Link link;
        link.path = "../Lectures/kalman.pdf";
        link.page = 12;
        link.rect = QRectF(72, 100, 200, 24);
        Layer* card = collected::make(40, y, 480, {quote, "Sans", 10}, {"Kalman", "p. 12", link}, Color(0xff, 0xd0, 0));
        in.session->getLayerController()->insertLayer(in.page(), card, in.page()->getLayerCount());
        sticky::leaveNoteLayer(*in.session->getDocument(), in.page());
        return card;
    }
    static std::string footer(const Layer* card) { return collected::footerOf(*card)->getText(); }
    static void type(Open& in, const std::string& text) {
        for (const char c: text) {
            bool finish = false;
            QKeyEvent e(QEvent::KeyPress, c, Qt::NoModifier, QString(QLatin1Char(c)));
            in.view->getMarkdownEditor()->keyPressed(&e, finish);
        }
    }

    QTemporaryDir tmp;
    std::unique_ptr<AppContext> app;
    Open collection;
};
const std::string PLACE = "#page=12&rect=72,100,200,24)";
}  // namespace

TEST_F(CollectedCardCanvasTest, aCopiedCardsLinkLeadsOnFromAnotherFolder) {
    Layer* card = put(collection, 100);
    collection.view->notes().select(*collection.view->getPage(0), card);
    ASSERT_TRUE(collection.view->copySelection());

    Open note = open("Notes/2027/january.xopp");
    ASSERT_TRUE(note.view->notes().paste(0));
    ASSERT_EQ(note.cards().size(), 1u);
    EXPECT_EQ(footer(note.cards()[0]), "[Kalman \u00b7 p. 12](../../Lectures/kalman.pdf" + PLACE);
    EXPECT_EQ(footer(card), "[Kalman \u00b7 p. 12](../Lectures/kalman.pdf" + PLACE) << "the original stays";

    // Copied on from there
    ASSERT_TRUE(note.view->copySelection());
    ASSERT_TRUE(collection.view->notes().paste(0));
    ASSERT_EQ(collection.cards().size(), 2u);
    EXPECT_EQ(footer(collection.cards()[1]), footer(card));

    // Into a document without a file: a path that leads there from anywhere
    Open fresh = open("");
    ASSERT_TRUE(fresh.view->notes().paste(0));
    EXPECT_EQ(footer(fresh.cards().at(0)),
              "[Kalman \u00b7 p. 12](" + tmp.path().toStdString() + "/Lectures/kalman.pdf" + PLACE);
}

TEST_F(CollectedCardCanvasTest, severalCardsKeepTheirLinks) {
    Layer* a = put(collection, 100);
    Layer* b = put(collection, 300);
    CanvasPage* page = collection.view->getPage(0);
    collection.view->notes().select(*page, a);
    collection.view->toggleSelected(*page, b, nullptr);
    ASSERT_TRUE(collection.view->mixed().active());
    ASSERT_TRUE(collection.view->copySelection());
    Open note = open("january.xopp");
    ASSERT_TRUE(note.view->mixed().paste(0));
    ASSERT_EQ(note.cards().size(), 2u);
    for (const Layer* card: note.cards()) {
        EXPECT_EQ(footer(card), "[Kalman \u00b7 p. 12](Lectures/kalman.pdf" + PLACE);
    }
}

TEST_F(CollectedCardCanvasTest, aCopiedLinkMarkerLeadsOnToo) {
    const fs::path root(tmp.path().toStdString());
    auto* link = new QMimeData;
    links::toMime(*link, "Kalman", root / "Lectures" / "kalman.pdf", links::Link{.page = 12});
    QGuiApplication::clipboard()->setMimeData(link);
    ASSERT_TRUE(collection.view->pasteLinkMarker());
    Layer* boxes = md::markdownLayer(collection.page());
    ASSERT_TRUE(boxes);
    const Element* marker = boxes->getElementsView().front();
    collection.view->clearSelection();
    collection.view->selectTogether(*collection.view->getPage(0), {}, {{boxes, const_cast<Element*>(marker)}});
    ASSERT_TRUE(collection.view->copySelection());
    Open note = open("Notes/2027/january.xopp");
    ASSERT_TRUE(note.view->pasteElements());
    note.view->clearSelection();
    std::vector<std::string> texts;
    for (const Layer* l: note.page()->getLayersView()) {
        for (const Element* e: l->getElementsView()) {
            if (e->getType() == ELEMENT_TEXT) {
                texts.push_back(static_cast<const Text*>(e)->getText());
            }
        }
    }
    ASSERT_EQ(texts.size(), 1u);
    EXPECT_NE(texts[0].find("](../../Lectures/kalman.pdf#page=12)"), std::string::npos) << texts[0];
}

TEST_F(CollectedCardCanvasTest, itGrowsWithItsQuoteInOneStep) {
    Layer* card = put(collection, 100);
    const auto before = *sticky::lookOf(*card);
    const std::string quote = sticky::textOf(*card)->getText();
    collection.view->startMarkdown(0, false, before.rect.x + 20, before.rect.y + 15);
    ASSERT_TRUE(collection.view->getMarkdownEditor());
    std::string more;
    for (int i = 0; i < 60; ++i) {
        more += "words and ";
    }
    type(collection, more);
    EXPECT_GT(sticky::lookOf(*card)->rect.height, before.rect.height + 30) << "while it is written";
    collection.view->endTextEditing();
    const auto after = *sticky::lookOf(*card);
    EXPECT_NEAR(after.rect.height, collected::heightFor(*card, after.rect.width), 0.01);
    EXPECT_NEAR(sticky::textOf(*card)->getWrap(), collected::textWidth(after.rect.width), 0.01);
    EXPECT_NE(sticky::textOf(*card)->getText(), quote);
    collection.session->getUndoRedoHandler()->undo();
    EXPECT_EQ(sticky::textOf(*card)->getText(), quote);
    EXPECT_EQ(*sticky::lookOf(*card), before);
    collection.session->getUndoRedoHandler()->redo();
    EXPECT_EQ(*sticky::lookOf(*card), after);
}

TEST_F(CollectedCardCanvasTest, itsHandleStopsAtItsContent) {
    Layer* card = put(collection, 100);
    auto& notes = collection.view->notes();
    CanvasPage* page = collection.view->getPage(0);
    notes.select(*page, card);
    const auto r = sticky::lookOf(*card)->rect;
    bool deselected = false;
    ASSERT_TRUE(notes.press(*page, r.x + r.width, r.y + r.height, true, deselected));
    notes.dragTo(r.x + 150, r.y + 5);
    notes.endDrag();
    const auto now = sticky::lookOf(*card)->rect;
    EXPECT_NEAR(now.width, 150, 0.01);
    EXPECT_GT(now.height, r.height);
    EXPECT_NEAR(now.height, collected::heightFor(*card, 150), 0.01);
}

TEST_F(CollectedCardCanvasTest, itsColorIsItsOwn) {
    Layer* card = put(collection, 100);
    auto& notes = collection.view->notes();
    notes.select(*collection.view->getPage(0), card);
    notes.setColor(sticky::presetColors()[2]);
    EXPECT_EQ(sticky::lookOf(*card)->color, sticky::presetColors()[2]);
    EXPECT_TRUE(collected::isCard(*card)) << "its bar stays";
    ASSERT_TRUE(notes.insert());
    EXPECT_EQ(notes.selectedLook()->color, sticky::presetColors()[0]) << "the next sticky note is none of the collection's";
}

TEST_F(CollectedCardCanvasTest, aCopiedCommentIsANoteOfItsOwn) {
    Layer* note = sticky::makeNote({{100, 100, 120, 80}, comments::PAPER, false});
    note->getElements().front()->setData(R"({"xqt:comment":{"id":"abc","color":"#ffcc00"},"plugin":1})");
    collection.session->getLayerController()->insertLayer(collection.page(), note, 1);
    collection.view->notes().select(*collection.view->getPage(0), note);
    ASSERT_TRUE(collection.view->copySelection());
    Open other = open("o.xopp");
    ASSERT_TRUE(other.view->notes().paste(0));
    const Layer* pasted = other.view->notes().selectedLayer();
    ASSERT_TRUE(pasted);
    EXPECT_FALSE(comments::isCard(*pasted));
    EXPECT_NE(sticky::paperOf(*pasted)->getData().find("plugin"), std::string::npos) << "other data comes along";
}
