/*
 * xournal-qt: one action in two documents, undone in both (session/TiedUndo.h).
 *
 * @license GNU GPLv2 or later
 */
#include <memory>

#include <QTemporaryDir>
#include <gtest/gtest.h>

#include "session/AppContext.h"
#include "session/DocumentSession.h"
#include "session/TiedUndo.h"
#include "undo/UndoRedoHandler.h"

#include "config-test.h"

using namespace xqt;

namespace {
class Count final: public UndoAction {
public:
    explicit Count(int& n): UndoAction("Count"), n(n) { ++n; }
    bool undo(Control*) override { --n; return true; }
    bool redo(Control*) override { ++n; return true; }
    std::vector<PageRef> getPages() override { return {}; }
    std::string getText() override { return "Count"; }
    int& n;
};

class TiedUndoTest: public ::testing::Test {
protected:
    void SetUp() override {
        ASSERT_TRUE(tmp.isValid());
        app = std::make_unique<AppContext>(fs::path(XQT_BUILD_RESOURCE_DIR),
                                           fs::path(tmp.filePath("settings.xml").toStdString()), 2);
        a = std::make_unique<DocumentSession>(*app);
        b = std::make_unique<DocumentSession>(*app);
    }
    void send() {
        tiedundo::push(*a, std::make_unique<Count>(inA), *b, std::make_unique<Count>(inB),
                       [this](DocumentSession& s, bool before) {
                           followed = before ? nullptr : &s;
                       });
    }
    static void more(DocumentSession& s, int& n) { s.getUndoRedoHandler()->addUndoAction(std::make_unique<Count>(n)); }
    int inA = 0, inB = 0, other = 0;
    DocumentSession* followed = nullptr;
    QTemporaryDir tmp;
    std::unique_ptr<AppContext> app;
    std::unique_ptr<DocumentSession> a, b;
};
}  // namespace

TEST_F(TiedUndoTest, undoneAndRedoneInBothFromEither) {
    send();
    send();
    a->getUndoRedoHandler()->undo();
    EXPECT_EQ(inA, 1);
    EXPECT_EQ(inB, 1);
    EXPECT_EQ(followed, b.get());
    b->getUndoRedoHandler()->undo();
    EXPECT_EQ(inA, 0);
    EXPECT_EQ(inB, 0);
    EXPECT_EQ(followed, a.get());
    EXPECT_FALSE(a->getUndoRedoHandler()->canUndo());
    b->getUndoRedoHandler()->redo();
    a->getUndoRedoHandler()->redo();
    EXPECT_EQ(inA, 2);
    EXPECT_EQ(inB, 2);
}

TEST_F(TiedUndoTest, aNewerStepInTheOtherDocumentStays) {
    send();
    more(*b, other);
    a->getUndoRedoHandler()->undo();
    EXPECT_EQ(inA, 0);
    EXPECT_EQ(inB, 1);
    EXPECT_EQ(other, 1);
    EXPECT_EQ(followed, nullptr);
    // Undone there by itself later: only that one; redone here: only this one
    b->getUndoRedoHandler()->undo();
    b->getUndoRedoHandler()->undo();
    EXPECT_EQ(inB, 0);
    EXPECT_EQ(inA, 0);
    a->getUndoRedoHandler()->redo();
    EXPECT_EQ(inA, 1);
    EXPECT_EQ(inB, 1);  // (both undone, and it is the next one to redo there)
    EXPECT_EQ(other, 0);
}

TEST_F(TiedUndoTest, aClosedDocumentIsLeftOut) {
    send();
    b.reset();
    a->getUndoRedoHandler()->undo();
    EXPECT_EQ(inA, 0);
    EXPECT_EQ(followed, nullptr);
    a->getUndoRedoHandler()->redo();
    EXPECT_EQ(inA, 1);
}

TEST_F(TiedUndoTest, theMessagesUndoTakesItBackWhereItIsTheLastStep) {
    const auto both = tiedundo::push(*a, std::make_unique<Count>(inA), *b, std::make_unique<Count>(inB));
    more(*a, other);
    EXPECT_TRUE(both->undo());  // (the last step of b only)
    EXPECT_EQ(inA, 1);
    EXPECT_EQ(inB, 0);
    EXPECT_FALSE(both->undo());
    const auto one = tiedundo::push(*a, nullptr, *b, std::make_unique<Count>(inB));
    EXPECT_EQ(inB, 1);
    EXPECT_TRUE(one->undo());
    EXPECT_FALSE(one->undo());
    EXPECT_EQ(inB, 0);
}
