/*
 * xournal-qt: headless tests of the per-tab DocumentSession (the Qt implementation of the shadow `Control`).
 *
 * @license GNU GPLv2 or later
 */
#include <fstream>
#include <memory>

#include <QCoreApplication>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <gtest/gtest.h>

#include "control/layer/LayerController.h"
#include "control/settings/Settings.h"
#include "model/Document.h"
#include "model/Layer.h"
#include "model/Point.h"
#include "model/Stroke.h"
#include "model/XojPage.h"
#include "pdf/base/XojCairoPdfExport.h"
#include "session/AppContext.h"
#include "session/DocumentSession.h"
#include "undo/InsertUndoAction.h"
#include "undo/UndoRedoHandler.h"

#include "config-test.h"

using namespace xqt;

namespace {
class DocumentSessionTest: public ::testing::Test {
protected:
    void SetUp() override {
        ASSERT_TRUE(tmp.isValid());
        app = std::make_unique<AppContext>(fs::path(XQT_BUILD_RESOURCE_DIR),
                                           fs::path(tmp.filePath("settings.xml").toStdString()), 2);
    }
    fs::path tmpPath(const char* name) const { return fs::path(tmp.filePath(name).toStdString()); }

    /// Add a stroke through the upstream undo machinery, like the stroke tool does.
    static const Stroke* addStroke(DocumentSession& s, size_t pageNo) {
        auto page = s.getDocument()->getPage(pageNo);
        auto stroke = std::make_unique<Stroke>();
        stroke->setWidth(1.41);
        stroke->addPoint(Point(50, 50, 1.0));
        stroke->addPoint(Point(90, 70, 0.8));
        const Stroke* raw = stroke.get();
        Layer* layer = page->getSelectedLayer();
        s.getDocument()->lock();
        layer->addElement(std::move(stroke));
        s.getDocument()->unlock();
        s.getUndoRedoHandler()->addUndoAction(std::make_unique<InsertUndoAction>(page, layer, raw));
        return raw;
    }

    QTemporaryDir tmp;
    std::unique_ptr<AppContext> app;
};
}  // namespace

TEST_F(DocumentSessionTest, newDocumentHasOneTemplatePage) {
    DocumentSession session(*app);
    EXPECT_EQ(session.getDocument()->getPageCount(), 1u);
    EXPECT_FALSE(session.isModified());
    EXPECT_FALSE(session.hasFilePath());
    const auto& tpl = app->getSettings()->getPageTemplateSettings();
    EXPECT_DOUBLE_EQ(session.getDocument()->getPage(0)->getWidth(), tpl.getPageWidth());
}

TEST_F(DocumentSessionTest, insertNewPageIsUndoableAndScrolls) {
    DocumentSession session(*app);
    QSignalSpy scrolls(&session, &DocumentSession::scrollToPageRequested);
    session.insertNewPage(1);
    EXPECT_EQ(session.getDocument()->getPageCount(), 2u);
    EXPECT_EQ(session.getCurrentPageNo(), 1u);
    EXPECT_EQ(scrolls.count(), 1);
    EXPECT_TRUE(session.isModified());
    EXPECT_TRUE(session.getActions().isActionEnabled(Action::DELETE_PAGE));

    session.getPageUndoRedoHandler()->undo();  // upstream InsertDeletePageUndoAction through the shadow Control
    EXPECT_EQ(session.getDocument()->getPageCount(), 1u);
    EXPECT_FALSE(session.isModified());
    session.getPageUndoRedoHandler()->redo();
    EXPECT_EQ(session.getDocument()->getPageCount(), 2u);
}

TEST_F(DocumentSessionTest, saveAsAndReload) {
    const fs::path target = tmpPath("note.xopp");
    {
        DocumentSession session(*app);
        QSignalSpy modified(&session, &DocumentSession::modifiedChanged);
        addStroke(session, 0);
        EXPECT_TRUE(session.isModified());
        EXPECT_EQ(modified.count(), 1);
        auto result = session.saveAs(target);
        ASSERT_TRUE(result.ok) << result.error;
        EXPECT_FALSE(session.isModified());
        EXPECT_EQ(session.getFilePath(), target);
        EXPECT_EQ(session.getDisplayName(), "note.xopp");
        // Second save creates and removes a backup, like upstream.
        addStroke(session, 0);
        ASSERT_TRUE(session.save().ok);
        EXPECT_FALSE(fs::exists(fs::path(target) += "~"));
    }
    auto loaded = DocumentSession::loadFile(target);
    ASSERT_TRUE(loaded.document) << loaded.error;
    EXPECT_TRUE(loaded.warnings.empty());
    DocumentSession reopened(*app, std::move(loaded.document));
    auto page = reopened.getDocument()->getPage(0);
    EXPECT_EQ(page->getSelectedLayer()->getElementsView().size(), 2u);
    EXPECT_FALSE(reopened.isModified());
}

TEST_F(DocumentSessionTest, loadFixtureAndEditThroughUndo) {
    auto loaded = DocumentSession::loadFile(GET_TESTFILE(u8"packaged_xopp/pdfBackground/old.xopp"));
    ASSERT_TRUE(loaded.document) << loaded.error;
    EXPECT_TRUE(loaded.missingPdf.empty());
    DocumentSession session(*app, std::move(loaded.document));
    const auto pages = session.getDocument()->getPageCount();
    ASSERT_GE(pages, 2u);
    EXPECT_EQ(session.getDocument()->getPdfPageCount(), pages);

    session.setCurrentPageNo(1);
    addStroke(session, 1);
    session.getUndoRedoHandler()->undo();
    EXPECT_EQ(session.getDocument()->getPage(1)->getSelectedLayer()->getElementsView().size(), 0u);
}

TEST_F(DocumentSessionTest, annotatePdf) {
    auto loaded = DocumentSession::loadFile(GET_TESTFILE(u8"cjk/测试.pdf"));
    ASSERT_TRUE(loaded.document) << loaded.error;
    DocumentSession session(*app, std::move(loaded.document));
    EXPECT_GE(session.getDocument()->getPageCount(), 1u);
    EXPECT_TRUE(session.getDocument()->getPage(0)->getBackgroundType().isPdfPage());
    EXPECT_FALSE(session.hasFilePath());
    EXPECT_EQ(session.getDisplayName(), "测试.pdf");
}

TEST_F(DocumentSessionTest, layerControllerWorksThroughSession) {
    DocumentSession session(*app);
    LayerController* layers = session.getLayerController();
    ASSERT_NE(layers, nullptr);
    const auto before = layers->getLayerCount();
    layers->addNewLayer(false);  // upstream LayerController, unmodified
    EXPECT_EQ(layers->getLayerCount(), before + 1);
    session.getUndoRedoHandler()->undo();
    EXPECT_EQ(layers->getLayerCount(), before);
}

TEST_F(DocumentSessionTest, autosaveNextToDocument) {
    DocumentSession session(*app);
    ASSERT_TRUE(session.saveAs(tmpPath("draft.xopp")).ok);
    addStroke(session, 0);
    auto result = session.autosave();
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(session.getLastAutosaveFile(), tmpPath(".draft.autosave.xopp"));
    EXPECT_TRUE(fs::exists(session.getLastAutosaveFile()));
    session.deleteAutosaveFile();
    EXPECT_FALSE(fs::exists(tmpPath(".draft.autosave.xopp")));
}

TEST_F(DocumentSessionTest, loadErrorsAreReported) {
    auto missing = DocumentSession::loadFile(tmpPath("does-not-exist.xopp"));
    EXPECT_FALSE(missing.document);
    EXPECT_FALSE(missing.error.empty());
}

// A damaged PDF: its second page is no object of its own, so poppler counts it and has no page for it. (A library reads
// every PDF of its folders: one of these ended the app.)
TEST_F(DocumentSessionTest, aPdfWithAPageThatCannotBeReadIsOpenedAndExported) {
    const fs::path pdf = tmpPath("damaged.pdf");
    std::ofstream(pdf) << "%PDF-1.4\n1 0 obj\n<< /Type /Catalog /Pages 2 0 R >>\nendobj\n"
                          "2 0 obj\n<< /Type /Pages /Count 2 /Kids [ 3 0 R "
                          "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 400] >> ] >>\nendobj\n"
                          "3 0 obj\n<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 400] >>\nendobj\n"
                          "trailer\n<< /Root 1 0 R /Size 4 >>\n%%EOF\n";
    auto loaded = DocumentSession::loadFile(pdf);
    ASSERT_TRUE(loaded.document) << loaded.error;
    ASSERT_EQ(loaded.document->getPdfPage(1), nullptr) << "the page this is about";
    ASSERT_EQ(loaded.document->getPageCount(), 2u);
    EXPECT_EQ(loaded.document->getPage(0)->getWidth(), 300);
    EXPECT_EQ(loaded.document->getPage(1)->getWidth(), 300) << "as large as the one before";
    XojCairoPdfExport exporter(loaded.document.get(), nullptr);
    EXPECT_TRUE(exporter.createPdf(tmpPath("out.pdf"), false)) << exporter.getLastError();
}

TEST_F(DocumentSessionTest, saveSuggestionForAnnotatedPdfIsNextToThePdf) {
    // Copy a PDF to a folder of its own, annotate it: "Save as" suggests lecture.xopp next to lecture.pdf.
    const fs::path pdf = tmpPath("lecture.pdf");
    fs::copy_file(fs::path(GET_TESTFILE(u8"cjk/测试.pdf")), pdf);
    auto loaded = DocumentSession::loadFile(pdf);
    ASSERT_TRUE(loaded.document) << loaded.error;
    DocumentSession session(*app, std::move(loaded.document));
    EXPECT_EQ(session.suggestSavePath(), tmpPath("lecture.xopp"));

    // Once saved, the suggestion is the document's own path.
    ASSERT_TRUE(session.saveAs(tmpPath("renamed.xopp")).ok);
    EXPECT_EQ(session.suggestSavePath(), tmpPath("renamed.xopp"));
}

TEST_F(DocumentSessionTest, saveSuggestionForNewDocumentUsesTheLastSaveFolder) {
    app->getSettings()->setLastSavePath(fs::path(tmp.path().toStdString()));
    DocumentSession session(*app);
    const fs::path suggestion = session.suggestSavePath();
    EXPECT_EQ(suggestion.parent_path(), fs::path(tmp.path().toStdString()));
    EXPECT_EQ(suggestion.extension(), ".xopp");
}

TEST_F(DocumentSessionTest, pageOperationsAreUndoable) {
    DocumentSession session(*app);
    Document* doc = session.getDocument();
    addStroke(session, 0);
    session.insertNewPage(1);
    session.insertNewPage(2);
    ASSERT_EQ(doc->getPageCount(), 3u);
    const PageRef p0 = doc->getPage(0), p1 = doc->getPage(1), p2 = doc->getPage(2);

    // Duplicate: a copy (not the same page) after the current page, with its content.
    session.setCurrentPageNo(0);
    session.duplicatePage();
    ASSERT_EQ(doc->getPageCount(), 4u);
    EXPECT_NE(doc->getPage(1), p0);
    EXPECT_EQ(doc->getPage(1)->getSelectedLayer()->getElements().size(), 1u);
    EXPECT_EQ(session.getCurrentPageNo(), 1u);
    session.getPageUndoRedoHandler()->undo();
    ASSERT_EQ(doc->getPageCount(), 3u);
    EXPECT_EQ(doc->getPage(1), p1);

    // Move: the current page swaps with its neighbour and stays current.
    session.setCurrentPageNo(0);
    session.movePageTowardsEnd();
    EXPECT_EQ(doc->getPage(0), p1);
    EXPECT_EQ(doc->getPage(1), p0);
    EXPECT_EQ(session.getCurrentPageNo(), 1u);
    session.movePageTowardsBeginning();
    EXPECT_EQ(doc->getPage(0), p0);
    session.getPageUndoRedoHandler()->undo();
    session.getPageUndoRedoHandler()->undo();
    EXPECT_EQ(doc->getPage(0), p0);
    EXPECT_EQ(doc->getPage(1), p1);
    session.movePageTowardsBeginning();  // already first: nothing
    EXPECT_EQ(doc->getPage(0), p0);

    // Delete the last page: the page before becomes current; undo puts the same page back.
    session.setCurrentPageNo(2);
    session.deletePage();
    ASSERT_EQ(doc->getPageCount(), 2u);
    EXPECT_EQ(session.getCurrentPageNo(), 1u);
    session.getPageUndoRedoHandler()->undo();
    ASSERT_EQ(doc->getPageCount(), 3u);
    EXPECT_EQ(doc->getPage(2), p2);
}

TEST_F(DocumentSessionTest, theLastPageIsNotDeleted) {
    DocumentSession session(*app);
    session.deletePage();
    EXPECT_EQ(session.getDocument()->getPageCount(), 1u);
    EXPECT_FALSE(session.getPageUndoRedoHandler()->canUndo());
}

TEST_F(DocumentSessionTest, undoAndRedoReportTheChangedPage) {
    DocumentSession session(*app);
    session.insertNewPage(1);
    addStroke(session, 1);
    QSignalSpy changed(&session, &DocumentSession::pageContentChanged);
    session.getUndoRedoHandler()->undo();
    ASSERT_GE(changed.count(), 1);
    EXPECT_EQ(changed.last().at(0).toULongLong(), 1u);
    changed.clear();
    session.getUndoRedoHandler()->redo();
    ASSERT_GE(changed.count(), 1);
    EXPECT_EQ(changed.last().at(0).toULongLong(), 1u);
}

TEST_F(DocumentSessionTest, severalPagesAtOnceWithTheirOwnUndo) {
    DocumentSession session(*app);
    for (size_t i = 1; i < 6; ++i) {
        session.insertNewPage(i);
    }
    addStroke(session, 0);  // an annotation: on the other undo stack
    Document* doc = session.getDocument();
    const auto original = session.pageOrder();
    ASSERT_EQ(original.size(), 6u);

    // Delete 1, 3, 4
    ASSERT_TRUE(session.deletePages({4, 1, 3}));
    EXPECT_EQ(session.pageOrder(), (std::vector<PageRef>{original[0], original[2], original[5]}));
    EXPECT_FALSE(session.deletePages({0, 1, 2})) << "not all pages";

    // Move page 5 (now at index 2) to the front, then pages 0 and 2 behind the last one
    ASSERT_TRUE(session.movePages({2}, 0));
    EXPECT_EQ(session.pageOrder(), (std::vector<PageRef>{original[5], original[0], original[2]}));
    ASSERT_TRUE(session.movePages({0, 2}, 3));
    EXPECT_EQ(session.pageOrder(), (std::vector<PageRef>{original[0], original[5], original[2]}));
    EXPECT_FALSE(session.movePages({1}, 1)) << "same place";

    // Paste two copies before index 1
    auto a = std::make_shared<XojPage>(*original[0]), b = std::make_shared<XojPage>(*original[1]);
    session.insertPages({a, b}, 1);
    EXPECT_EQ(session.pageOrder(), (std::vector<PageRef>{original[0], a, b, original[5], original[2]}));

    // Page undo steps back through the page operations only; the stroke stays.
    UndoRedoHandler* pages = session.getPageUndoRedoHandler();
    pages->undo();  // paste
    pages->undo();  // move
    pages->undo();  // move
    pages->undo();  // delete
    EXPECT_EQ(session.pageOrder(), original);
    EXPECT_EQ(doc->getPage(0)->getSelectedLayer()->getElements().size(), 1u);
    EXPECT_TRUE(session.getUndoRedoHandler()->canUndo()) << "the annotation undo is untouched";
    pages->redo();
    EXPECT_EQ(session.pageOrder().size(), 3u);

    // Both stacks count for "modified"
    session.getUndoRedoHandler()->undo();
    EXPECT_TRUE(session.isModified());
}

// The page "Add page" adds in this document (qt/docs/features/add-page.md) is saved in it, in every way it is saved
TEST_F(DocumentSessionTest, thePageToAddIsSavedInTheDocument) {
    const std::string choice = "template:library/Week \"3\" & more.xopp";
    DocumentSession session(*app);
    session.insertNewPage(1);
    ASSERT_TRUE(session.saveAs(tmpPath("none.xopp")).ok);
    auto none = DocumentSession::loadFile(tmpPath("none.xopp"));
    ASSERT_TRUE(none.document) << none.error;
    EXPECT_EQ(none.document->getAddPageChoice(), "") << "by default it asks";

    session.getDocument()->setAddPageChoice(choice);
    ASSERT_TRUE(session.saveAs(tmpPath("notes.xopp")).ok);
    auto loaded = DocumentSession::loadFile(tmpPath("notes.xopp"));
    ASSERT_TRUE(loaded.document) << loaded.error;
    EXPECT_TRUE(loaded.warnings.empty());
    EXPECT_EQ(loaded.document->getAddPageChoice(), choice);

    ASSERT_TRUE(session.saveAsHybrid(tmpPath("notes.pdf")).ok);
    auto hybrid = DocumentSession::loadFile(tmpPath("notes.pdf"));
    ASSERT_TRUE(hybrid.document) << hybrid.error;
    EXPECT_EQ(hybrid.document->getAddPageChoice(), choice) << "in a PDF with notes";
}
