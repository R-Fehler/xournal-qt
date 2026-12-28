/*
 * xournal-qt: a Typst file as a document (qt/docs/features/typst.md; TypesetPages.cpp): its text is what is saved, its
 * pages are those of the PDF made of it, exchanged without steps to undo and without redrawing what did not change.
 *
 * @license GNU GPLv2 or later
 */
#include <QSignalSpy>
#include <QTemporaryDir>
#include <memory>
#include <numeric>

#include <gtest/gtest.h>

#include "control/settings/Settings.h"
#include "model/Document.h"
#include "model/DocumentListener.h"
#include "model/XojPage.h"
#include "session/AppContext.h"
#include "session/DocumentSession.h"
#include "session/MergedPdf.h"
#include "session/TextFile.h"
#include "support/TestSupport.h"
#include "undo/UndoRedoHandler.h"

using namespace xqt;
using xqt::test::readFile;
using xqt::test::writeFile;

namespace {
class TypesetPagesTest: public ::testing::Test {
protected:
    void SetUp() override {
        ASSERT_TRUE(tmp.isValid());
        app = std::make_unique<AppContext>(fs::path(XQT_BUILD_RESOURCE_DIR), path("settings.xml"), 2);
    }
    fs::path path(const std::string& name) const { return fs::path(tmp.path().toStdString()) / name; }
    std::unique_ptr<DocumentSession> open(const std::string& bytes, bool readOnly = false) {
        writeFile(path("a.typ"), bytes);
        auto text = std::make_unique<TextFile>();
        std::string error;
        EXPECT_TRUE(text->load(path("a.typ"), TextFile::Kind::Typst, error)) << error;
        auto s = std::make_unique<DocumentSession>(*app);
        s->setTextFile(std::move(text), readOnly);
        return s;
    }
    /// The pages with these texts, as the compiler would make them; `hashes`: how each looks
    bool show(DocumentSession& s, const std::vector<std::string>& texts, const std::vector<quint64>& hashes,
              double height = 842) {
        const fs::path pdf = s.nextTypesetPdf();
        test::makeTextPdf(pdf, texts, {.height = height});
        std::vector<DocumentSession::TypesetPage> pages;
        for (const quint64 h: hashes) {
            pages.push_back({595, height, h});
        }
        std::string error;
        return s.setTypesetPages(pdf, pages, error);
    }
    static size_t pagesOf(DocumentSession& s) { return s.getDocument()->getPageCount(); }
    QTemporaryDir tmp;
    std::unique_ptr<AppContext> app;
};

/// The pages told to have changed.
struct Listener: DocumentListener {
    explicit Listener(DocumentSession& s) { registerListener(&s); }
    ~Listener() override { unregisterListener(); }
    void documentChanged(DocumentChangeType type) override { complete += type == DOCUMENT_CHANGE_COMPLETE; }
    void pageSizeChanged(size_t p) override { resized.push_back(p); }
    void pageChanged(size_t p) override { changed.push_back(p); }
    void pageInserted(size_t p) override { inserted.push_back(p); }
    void pageDeleted(size_t p) override { deleted.push_back(p); }
    void pageSelected(size_t) override {}
    std::vector<size_t> resized, changed, inserted, deleted;
    int complete = 0;
};
}  // namespace

TEST_F(TypesetPagesTest, theTextIsWhatIsSavedAndNothingElse) {
    auto s = open("= Title\r\nText\r\n");
    EXPECT_TRUE(s->isTypst());
    EXPECT_TRUE(s->isEditableText());
    EXPECT_FALSE(s->isTextOnPages());
    EXPECT_TRUE(s->isReadOnly()) << "no ink on its pages";
    EXPECT_FALSE(s->isModified());
    ASSERT_TRUE(show(*s, {"Title"}, {1}));
    EXPECT_FALSE(s->isModified()) << "its pages are not a change";
    EXPECT_FALSE(s->getUndoRedoHandler()->canUndo());

    QSignalSpy changed(s.get(), &DocumentSession::sourceTextChanged);
    s->setSourceText("= Title\nText, more\n");
    EXPECT_EQ(changed.count(), 1);
    EXPECT_TRUE(s->isModified());
    s->setSourceText("= Title\nText\n");
    EXPECT_FALSE(s->isModified()) << "the text of the file again";
    s->setSourceText("= Title\nText, more\n");
    ASSERT_TRUE(s->save().ok);
    EXPECT_FALSE(s->isModified());
    EXPECT_EQ(readFile(path("a.typ")), "= Title\r\nText, more\r\n") << "its line ends stay";
}

TEST_F(TypesetPagesTest, onlyChangedPagesAreDrawnAgain) {
    auto s = open("x");
    ASSERT_TRUE(show(*s, {"one", "two", "three"}, {1, 2, 3}));
    ASSERT_EQ(pagesOf(*s), 3u);
    s->setCurrentPageNo(1);
    Listener l(*s);
    ASSERT_TRUE(show(*s, {"one", "TWO", "three"}, {1, 22, 3}));
    EXPECT_EQ(l.changed, std::vector<size_t>{1});
    EXPECT_TRUE(l.inserted.empty() && l.deleted.empty() && l.resized.empty());
    EXPECT_EQ(s->getCurrentPageNo(), 1u);
}

TEST_F(TypesetPagesTest, pagesComeAndGoAtTheEndAndChangeTheirSize) {
    auto s = open("x");
    ASSERT_TRUE(show(*s, {"one", "two", "three"}, {1, 2, 3}));
    s->setCurrentPageNo(2);
    Listener l(*s);
    ASSERT_TRUE(show(*s, {"one"}, {1}));
    EXPECT_EQ(pagesOf(*s), 1u);
    EXPECT_EQ(l.deleted, (std::vector<size_t>{2, 1}));
    EXPECT_EQ(s->getCurrentPageNo(), 0u);
    ASSERT_TRUE(show(*s, {"one", "two"}, {1, 2}, 400));
    EXPECT_EQ(pagesOf(*s), 2u);
    EXPECT_EQ(l.resized, std::vector<size_t>{0});
    EXPECT_EQ(l.inserted, std::vector<size_t>{1});
    EXPECT_DOUBLE_EQ(s->getDocument()->getPage(0)->getHeight(), 400);
}

// (the lists of pages take their time for each page that comes)
TEST_F(TypesetPagesTest, manyPagesAtOnceAreOneChange) {
    auto s = open("x");
    std::vector<quint64> hashes(40);
    std::iota(hashes.begin(), hashes.end(), 1);
    Listener l(*s);
    ASSERT_TRUE(show(*s, test::numbered("page", 40), hashes));
    EXPECT_EQ(pagesOf(*s), 40u);
    EXPECT_EQ(l.complete, 1);
    EXPECT_TRUE(l.inserted.empty());
    s->setCurrentPageNo(30);
    ASSERT_TRUE(show(*s, {"one", "two"}, {1, 2}));
    EXPECT_EQ(pagesOf(*s), 2u);
    EXPECT_EQ(l.complete, 2);
    EXPECT_TRUE(l.deleted.empty());
    EXPECT_EQ(s->getCurrentPageNo(), 1u);
}

TEST_F(TypesetPagesTest, theirPdfIsTheAppsOwnAndGoesWithTheDocument) {
    auto s = open("x");
    ASSERT_TRUE(show(*s, {"one"}, {1}));
    const fs::path first = s->getDocument()->getPdfFilepath();
    EXPECT_TRUE(MergedPdf::inCache(first));
    EXPECT_TRUE(s->annotatedPdf().empty()) << "not a PDF of the user's";
    ASSERT_TRUE(show(*s, {"ONE"}, {2}));
    const fs::path second = s->getDocument()->getPdfFilepath();
    EXPECT_NE(first, second);
    EXPECT_FALSE(fs::exists(first));
    EXPECT_TRUE(fs::exists(second));
    s.reset();
    EXPECT_FALSE(fs::exists(second));
}

TEST_F(TypesetPagesTest, aBrokenPdfLeavesThePagesAsTheyAre) {
    auto s = open("x");
    ASSERT_TRUE(show(*s, {"one", "two"}, {1, 2}));
    const fs::path before = s->getDocument()->getPdfFilepath();
    const fs::path broken = s->nextTypesetPdf();
    writeFile(broken, "no PDF");
    std::string error;
    EXPECT_FALSE(s->setTypesetPages(broken, {{595, 842, 5}}, error));
    EXPECT_FALSE(error.empty());
    EXPECT_EQ(pagesOf(*s), 2u);
    EXPECT_EQ(s->getDocument()->getPdfFilepath(), before);
}

TEST_F(TypesetPagesTest, pdfsOfAProgramThatEndedAreRemoved) {
    const fs::path mine = MergedPdf::cacheFolder() / "typst-1234-1-1.pdf";
    const fs::path other = MergedPdf::cacheFolder() / "typst-99-1-1.pdf";
    writeFile(mine, "x");
    writeFile(other, "x");
    DocumentSession::removeTypesetLeftovers([](int64_t pid) { return pid == 1234; });
    EXPECT_TRUE(fs::exists(mine));
    EXPECT_FALSE(fs::exists(other));
    fs::remove(mine);
}
