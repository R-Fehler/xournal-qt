/*
 * xournal-qt: Typst files (.typ) as documents of the app (qt/docs/features/typst.md), without a window: opened, saved,
 * recovered, changed by another program, in the library. The compiler is a fake one (tests/support/FakeTypesetter.h).
 *
 * @license GNU GPLv2 or later
 */
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>

#include <gtest/gtest.h>

#include "model/Document.h"
#include "session/DocumentSession.h"
#include "session/MergedPdf.h"
#include "shell/DocumentFiles.h"
#include "shell/LibraryModel.h"
#include "shell/SessionRecovery.h"
#include "shell/TabManager.h"
#include "support/FakeTypesetter.h"
#include "support/TestSupport.h"

#include "AppController.h"
#include "TypstControl.h"

using namespace xqt;
using xqt::test::FakeTypesetter;
using xqt::test::readFile;
using xqt::test::waitFor;
using xqt::test::writeFile;

namespace {
class TypstFilesTest: public ::testing::Test {
protected:
    void SetUp() override {
        ASSERT_TRUE(tmp.isValid());
        fs::remove(SessionRecovery::defaultJournalFile());
        TypstControl::setFactory(FakeTypesetter::factory());
        TypstDocument::setPause(20);
        root = fs::path(tmp.path().toStdString()) / "Library";
        file = root / "report.typ";
        writeFile(file, "First page\n#pagebreak()\nSecond page\n");
    }
    void TearDown() override {
        TypstControl::setFactory({});
        TypstDocument::setPause(250);
        fs::remove(SessionRecovery::defaultJournalFile());
    }
    static TypstControl& typst(AppController& c) { return *qobject_cast<TypstControl*>(c.typstObject()); }
    static DocumentSession& current(AppController& c) { return *c.tabManager().currentSession(); }
    bool open(AppController& c) { return c.openPath(test::qstr(file)); }
    static size_t pages(AppController& c) { return current(c).getDocument()->getPageCount(); }
    /// Its pages are there.
    static bool made(AppController& c, size_t count) {
        return waitFor([&] {
            TypstDocument* d = typst(c).current();
            return d && !d->pending() && d->state() == "ok" && pages(c) == count;
        });
    }
    QTemporaryDir tmp;
    fs::path root, file;
};
}  // namespace

TEST_F(TypstFilesTest, aTypstFileIsOpenedWithItsPages) {
    AppController c;
    ASSERT_TRUE(open(c));
    EXPECT_EQ(c.textDocument(), "typst");
    EXPECT_TRUE(c.textEditable());
    ASSERT_TRUE(made(c, 2));
    EXPECT_FALSE(current(c).isModified());
    EXPECT_FALSE(c.canUndo());
    EXPECT_FALSE(c.textContinuous());
}

TEST_F(TypstFilesTest, whatIsWrittenIsSavedAsText) {
    AppController c;
    ASSERT_TRUE(open(c));
    ASSERT_TRUE(made(c, 2));
    current(c).setSourceText("Only one page\n");
    EXPECT_TRUE(current(c).isModified());
    ASSERT_TRUE(made(c, 1));
    ASSERT_TRUE(c.save());
    EXPECT_FALSE(current(c).isModified());
    EXPECT_EQ(readFile(file), "Only one page\n");
    std::vector<fs::path> there;
    for (const auto& e: fs::directory_iterator(root)) {
        if (e.path().filename().string()[0] != '.') {
            there.push_back(e.path().filename());
        }
    }
    EXPECT_EQ(there, std::vector<fs::path>{"report.typ"}) << "nothing is written beside it";
}

TEST_F(TypstFilesTest, anErrorKeepsThePagesAndSaysSo) {
    AppController c;
    ASSERT_TRUE(open(c));
    ASSERT_TRUE(made(c, 2));
    TypstDocument* d = typst(c).current();
    current(c).setSourceText("First page\n#error here\n");
    ASSERT_TRUE(waitFor([&] { return d->state() == "errors"; }));
    EXPECT_TRUE(d->stale());
    EXPECT_EQ(pages(c), 2u);
    ASSERT_EQ(d->errorCount(), 1);
    EXPECT_EQ(d->diagnostics()[0].toMap()["line"].toInt(), 2);
    QSignalSpy cursor(d, &TypstDocument::cursorRequested);
    ASSERT_TRUE(d->goToDiagnostic(0));
    ASSERT_EQ(cursor.count(), 1);
    EXPECT_EQ(cursor[0][0].toInt(), 11);
    // Saved with its error, as any text
    ASSERT_TRUE(c.save());
    EXPECT_EQ(readFile(file), "First page\n#error here\n");
    current(c).setSourceText("First page\n");
    ASSERT_TRUE(made(c, 1));
    EXPECT_FALSE(d->stale());
}

TEST_F(TypstFilesTest, placesFollowWhatWasTypedSince) {
    AppController c;
    ASSERT_TRUE(open(c));
    ASSERT_TRUE(made(c, 2));
    TypstDocument* d = typst(c).current();
    TypstDocument::setPause(60000);  // (the pages stay behind the text)
    current(c).setSourceText("Before. First page\n#pagebreak()\nSecond page\n");
    QSignalSpy cursor(d, &TypstDocument::cursorRequested);
    ASSERT_TRUE(d->goToSource(1, {100, 100}));
    ASSERT_EQ(cursor.count(), 1);
    EXPECT_EQ(cursor[0][0].toInt(), 11 + 12 + 8) << "the second page's place, moved by what was typed before it";
    d->setCursor(11 + 12 + 8 + 2, false);
    ASSERT_TRUE(waitFor([&] { return d->spotPage() == 1; }));
    d->setCursor(3, false);
    ASSERT_TRUE(waitFor([&] { return d->spotPage() == 0; }));
    EXPECT_FALSE(d->goToSource(5, {0, 0}));
}

TEST_F(TypstFilesTest, withoutTheCompilerTheTextIsStillADocument) {
    TypstControl::setFactory(FakeTypesetter::missing("Not in this build"));
    AppController c;
    ASSERT_TRUE(open(c));
    TypstDocument* d = typst(c).current();
    ASSERT_TRUE(d);
    ASSERT_TRUE(waitFor([&] { return d->state() == "missing"; }));
    EXPECT_EQ(d->message(), "Not in this build");
    current(c).setSourceText("Written without it\n");
    ASSERT_TRUE(c.save());
    EXPECT_EQ(readFile(file), "Written without it\n");
    QSignalSpy said(&typst(c), &TypstControl::message);
    ASSERT_TRUE(waitFor([&] { return !d->pending(); }));
    typst(c).exportPdf(QUrl::fromLocalFile(tmp.filePath("out.pdf")));
    EXPECT_EQ(said.count(), 1);
    EXPECT_FALSE(QFile::exists(tmp.filePath("out.pdf")));
}

TEST_F(TypstFilesTest, aTextThatDoesNotEndCanBeStoppedAndClosed) {
    writeFile(file, "#endless\n");
    AppController c;
    ASSERT_TRUE(open(c));
    TypstDocument* d = typst(c).current();
    ASSERT_TRUE(waitFor([&] { return d->slow(); }));
    d->stop();
    ASSERT_TRUE(waitFor([&] { return d->state() == "stopped"; }));
    EXPECT_FALSE(d->working());
    current(c).setSourceText("#endless again\n");
    ASSERT_TRUE(waitFor([&] { return d->working(); }));
    c.closeTab(0);  // (and the controller goes at once)
}

TEST_F(TypstFilesTest, aChangeByAnotherProgramIsShownOrAskedAbout) {
    AppController c;
    ASSERT_TRUE(open(c));
    ASSERT_TRUE(made(c, 2));
    writeFile(file, "Written elsewhere\n");
    c.checkTextFiles();
    EXPECT_EQ(current(c).currentText(), "Written elsewhere\n");
    EXPECT_FALSE(current(c).isModified());
    ASSERT_TRUE(made(c, 1));

    current(c).setSourceText("Mine\n");
    QSignalSpy asked(&c, &AppController::textChangedOnDisk);
    writeFile(file, "Theirs, longer\n");
    c.checkTextFiles();
    ASSERT_EQ(asked.count(), 1);
    c.resolveTextChange(false);
    EXPECT_EQ(current(c).currentText(), "Mine\n");
    ASSERT_TRUE(c.save());
    EXPECT_EQ(readFile(file), "Mine\n");
}

TEST_F(TypstFilesTest, unsavedTextIsRecovered) {
    {
        AppController a;
        a.startSession({});
        ASSERT_TRUE(open(a));
        current(a).setSourceText("Unsaved\n");
        EXPECT_EQ(SessionRecovery::emergencySaveAll(), 1);
    }
    auto j = SessionRecovery::readJournal(SessionRecovery::defaultJournalFile());
    ASSERT_TRUE(j);
    j->clean = false;
    j->pid = 0x7ffffff0;  // (it ended without saying so)
    ASSERT_TRUE(SessionRecovery::writeJournal(*j, SessionRecovery::defaultJournalFile()));
    AppController b;
    b.startSession({});
    ASSERT_EQ(b.recoveryItems().size(), 1);
    b.recover(true);
    ASSERT_EQ(b.tabCount(), 1);
    EXPECT_TRUE(current(b).isTypst());
    EXPECT_EQ(current(b).currentText(), "Unsaved\n");
    EXPECT_TRUE(current(b).isModified());
    EXPECT_TRUE(readFile(file).starts_with("First page")) << "the file is only written by saving";
}

TEST_F(TypstFilesTest, aFileThatCannotBeWrittenIsReadOnly) {
    QFile::setPermissions(test::qstr(file), QFile::ReadOwner);
    if (QFileInfo(test::qstr(file)).isWritable()) {
        // (root may write everything) A text that is not UTF-8 is not written back either
        QFile::setPermissions(test::qstr(file), QFile::ReadOwner | QFile::WriteOwner);
        writeFile(file, "caf\xE9\n");
    }
    AppController c;
    ASSERT_TRUE(open(c));
    EXPECT_FALSE(c.textEditable());
    EXPECT_FALSE(typst(c).current()->editable());
    EXPECT_FALSE(c.shownFileNote().isEmpty());
    QFile::setPermissions(test::qstr(file), QFile::ReadOwner | QFile::WriteOwner);
}

TEST_F(TypstFilesTest, thePdfIsWrittenWithWhatWasJustTyped) {
    AppController c;
    ASSERT_TRUE(open(c));
    ASSERT_TRUE(made(c, 2));
    EXPECT_EQ(typst(c).suggestedPdf(), QUrl::fromLocalFile(test::qstr(root / "report.pdf")));
    current(c).setSourceText("Typed a moment ago\n");
    QSignalSpy said(&typst(c), &TypstControl::message);
    typst(c).exportPdf(typst(c).suggestedPdf());
    ASSERT_TRUE(waitFor([&] { return said.count() == 1; }));
    EXPECT_FALSE(said[0][2].toBool()) << said[0][1].toString().toStdString();
    EXPECT_TRUE(readFile(root / "report.pdf").starts_with("%PDF"));
    auto written = DocumentSession::loadFile(root / "report.pdf");
    ASSERT_TRUE(written.document);
    EXPECT_EQ(written.document->getPageCount(), 1u);
}

TEST_F(TypstFilesTest, theLibraryListsSearchesAndMakesTypstFiles) {
    AppController c;
    c.setLibraryRoot(root);
    LibraryModel& library = *qobject_cast<LibraryModel*>(c.libraryModel());
    ASSERT_TRUE(waitFor([&] { return library.count() == 1; }));
    EXPECT_EQ(library.data(library.index(0), LibraryModel::NameRole).toString(), "report.typ");
    EXPECT_EQ(DocumentFiles::itemOf(file).kind(), DocumentItem::Kind::Typst);
    ShowFilter hidden;
    hidden.typst = false;
    EXPECT_FALSE(hidden.shows(DocumentFiles::itemOf(file)));

    ASSERT_TRUE(c.createTextFile("letter", ".typ"));
    EXPECT_TRUE(fs::exists(root / "letter.typ"));
    EXPECT_TRUE(current(c).isTypst());
    EXPECT_TRUE(current(c).isEditableText());
    ASSERT_TRUE(made(c, 1));

    // Found by its text
    library.setSearchQuery("Second page");
    ASSERT_TRUE(waitFor([&] {
        for (int i = 0; i < library.count(); ++i) {
            if (library.data(library.index(i), LibraryModel::NameRole).toString() == "report.typ") {
                return library.count() == 1;
            }
        }
        return false;
    }));
}

TEST_F(TypstFilesTest, aRenamedFileStaysOpen) {
    AppController c;
    c.setLibraryRoot(root);
    ASSERT_TRUE(open(c));
    LibraryModel& library = *qobject_cast<LibraryModel*>(c.libraryModel());
    ASSERT_TRUE(waitFor([&] { return library.count() == 1; }));
    ASSERT_TRUE(library.rename(0, "thesis.typ"));
    current(c).setSourceText("After\n");
    ASSERT_TRUE(c.save());
    EXPECT_EQ(readFile(root / "thesis.typ"), "After\n");
    EXPECT_FALSE(fs::exists(file));
}

// Beside another document (the reference), its pages are made too
TEST_F(TypstFilesTest, asAReferenceItsPagesAreMade) {
    AppController c;
    c.newDocument();
    ASSERT_TRUE(c.openAsReference(test::qstr(file)));
    ASSERT_FALSE(current(c).isTypst());
    DocumentSession* beside = c.tabManager().session(c.tabManager().indexOfFile(file));
    ASSERT_TRUE(beside);
    EXPECT_TRUE(waitFor([&] { return beside->getDocument()->getPageCount() == 2; }));
}
