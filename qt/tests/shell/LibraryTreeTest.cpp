/*
 * xournal-qt: the folder tree and the numbers of the library's sidebar (qt/docs/features/library.md, "The sidebar"):
 * LibraryTreeModel, LibraryCounts.
 *
 * @license GNU GPLv2 or later
 */
#include <fstream>

#include <QAbstractItemModelTester>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <gtest/gtest.h>

#include "shell/LibraryCounts.h"
#include "shell/LibraryTags.h"
#include "shell/LibraryTodos.h"
#include "shell/LibraryTree.h"

#include "LibraryTestSupport.h"

using namespace xqt::test::library;

namespace {
class LibraryTreeTest: public ::testing::Test {
protected:
    void SetUp() override {
        ASSERT_TRUE(tmp.isValid());
        root = fs::path(tmp.path().toStdString()) / "Lib";
        makePdf(root / "Lectures" / "Mechanics" / "Week 01.pdf");
        makePdf(root / "Lectures" / "Mechanics" / "Week 02.pdf");
        fs::create_directories(root / "Lectures" / "Algebra");
        makePdf(root / "Lectures" / "outline.pdf");
        fs::create_directories(root / "Projects");
        makePdf(root / "paper.pdf");
        touch(root / "table.xlsx");
        library.setLibrary(std::make_unique<Library>(root));
        tree.setLibraryObject(&library);
    }
    /// The rows: "name" or "name/" (a folder), two spaces per depth, "*": the current one
    QStringList rows() const {
        QStringList out;
        for (int i = 0; i < tree.rowCount(); ++i) {
            const QModelIndex m = tree.index(i);
            out << QString(2 * tree.data(m, LibraryTreeModel::DepthRole).toInt(), u' ') +
                            tree.data(m, LibraryTreeModel::NameRole).toString() +
                            (tree.data(m, LibraryTreeModel::IsFolderRole).toBool() ? "/" : "") +
                            (tree.data(m, LibraryTreeModel::CurrentRole).toBool() ? "*" : "");
        }
        return out;
    }
    QString path(const char* relative) const { return QString::fromStdString((root / relative).string()); }

    QTemporaryDir tmp;
    fs::path root;
    LibraryModel library;
    LibraryTreeModel tree;
    QAbstractItemModelTester tester{&tree, QAbstractItemModelTester::FailureReportingMode::Fatal};
};
}  // namespace

// Folders first, then the documents by their file names; a folder's content comes below it while it is unfolded
TEST_F(LibraryTreeTest, foldersUnfoldAndFold) {
    EXPECT_EQ(tree.rowCount(), 0) << "nothing is read while it is not shown";
    tree.setActive(true);
    EXPECT_EQ(rows(), QStringList({"Lectures/", "Projects/", "paper.pdf"}));
    const auto role = [&](int row, int r) { return tree.data(tree.index(row), r); };
    EXPECT_TRUE(role(0, LibraryTreeModel::HasChildrenRole).toBool());
    EXPECT_FALSE(role(1, LibraryTreeModel::HasChildrenRole).toBool()) << "an empty folder has nothing to unfold";
    EXPECT_EQ(role(2, LibraryTreeModel::KindRole).toString(), "pdf");
    EXPECT_EQ(role(2, LibraryTreeModel::PathRole).toString(), path("paper.pdf"));

    QSignalSpy reset(&tree, &QAbstractItemModel::modelReset);
    QSignalSpy inserted(&tree, &QAbstractItemModel::rowsInserted);
    tree.setExpanded("Lectures", true);
    EXPECT_EQ(rows(), QStringList({"Lectures/", "  Algebra/", "  Mechanics/", "  outline.pdf", "Projects/", "paper.pdf"}));
    tree.setExpanded("Lectures/Mechanics", true);
    EXPECT_EQ(rows(), QStringList({"Lectures/", "  Algebra/", "  Mechanics/", "    Week 01.pdf", "    Week 02.pdf",
                                   "  outline.pdf", "Projects/", "paper.pdf"}));
    EXPECT_EQ(role(3, LibraryTreeModel::FolderRole).toString(), "Lectures/Mechanics");
    EXPECT_EQ(inserted.count(), 2) << "only the content of the folder comes";
    tree.setExpanded("Lectures", false);
    EXPECT_EQ(rows(), QStringList({"Lectures/", "Projects/", "paper.pdf"}));
    EXPECT_FALSE(role(0, LibraryTreeModel::ExpandedRole).toBool());
    EXPECT_EQ(reset.count(), 0) << "the view stays where it is";
}

// In the library tab it follows the grid: its folder marked, the ones above it unfolded
TEST_F(LibraryTreeTest, followsTheGrid) {
    tree.setFollowsGrid(true);
    tree.setActive(true);
    EXPECT_EQ(tree.currentRow(), -1) << "the top of the library has no row";
    library.setFolder("Lectures/Mechanics");
    EXPECT_EQ(rows(), QStringList({"Lectures/", "  Algebra/", "  Mechanics/*", "    Week 01.pdf", "    Week 02.pdf",
                                   "  outline.pdf", "Projects/", "paper.pdf"}));
    EXPECT_EQ(tree.currentRow(), 2);
    library.goUp();
    EXPECT_EQ(tree.currentRow(), 0);
    library.setFolder("Projects");
    EXPECT_EQ(tree.currentRow(), 6) << "what is unfolded stays";
    // Folded by hand: the mark goes with it, and the grid stays
    library.setFolder("Lectures/Algebra");
    tree.setExpanded("Lectures", false);
    EXPECT_EQ(tree.currentRow(), -1);
    EXPECT_EQ(library.folder(), "Lectures/Algebra");
}

// Beside a document: the open one is marked and unfolded once; the grid's folder is not its business
TEST_F(LibraryTreeTest, marksTheOpenDocument) {
    tree.setActive(true);
    tree.setCurrentFile(path("Lectures/Mechanics/Week 02.pdf"));
    EXPECT_EQ(rows().filter("*"), QStringList({"    Week 02.pdf*"}));
    library.setFolder("Projects");
    EXPECT_EQ(rows().filter("*"), QStringList({"    Week 02.pdf*"}));
    tree.setExpanded("Lectures", false);
    EXPECT_EQ(tree.currentRow(), -1);
    tree.setCurrentFile("/elsewhere/notes.xopp");
    EXPECT_EQ(rows(), QStringList({"Lectures/", "Projects/", "paper.pdf"})) << "a document of no folder here";
}

// It lists what the library shows, and follows its files: while it is shown at once, else when it is shown again
TEST_F(LibraryTreeTest, followsTheFilesAndTheFilter) {
    tree.setActive(true);
    library.setShown("other", true);
    EXPECT_EQ(rows(), QStringList({"Lectures/", "Projects/", "paper.pdf", "table.xlsx"}));
    EXPECT_EQ(tree.data(tree.index(3), LibraryTreeModel::FileIconRole).toString(), "xqt-file-spreadsheet");
    library.setShown("pdfs", false);
    EXPECT_EQ(rows(), QStringList({"Lectures/", "Projects/", "table.xlsx"}));
    library.resetShown();
    ASSERT_TRUE(library.createFolder("New"));
    EXPECT_EQ(rows(), QStringList({"Lectures/", "New/", "Projects/", "paper.pdf"}));
    tree.setActive(false);
    makePdf(root / "New" / "a.pdf");
    library.refresh();
    EXPECT_EQ(rows(), QStringList({"Lectures/", "New/", "Projects/", "paper.pdf"})) << "not read while hidden";
    tree.setActive(true);
    EXPECT_TRUE(tree.data(tree.index(1), LibraryTreeModel::HasChildrenRole).toBool());
    // Another library: its folders are its own
    tree.setExpanded("Lectures", true);
    const fs::path other = fs::path(tmp.path().toStdString()) / "Other";
    fs::create_directories(other / "Lectures" / "x");
    library.setLibrary(std::make_unique<Library>(other));
    EXPECT_EQ(rows(), QStringList({"Lectures/"}));
}

// "Files": every file on disk, whatever "Show" says, which is kept for "Folders"; the choice stays with the library
TEST_F(LibraryTreeTest, filesShowsEverythingAndIsKept) {
    touch(root / "main.py");
    touch(root / ".hidden");
    touch(root / "paper.pdf~");
    tree.setActive(true);
    library.setShown("pdfs", false);
    QSignalSpy shown(&library, &LibraryModel::showChanged);
    library.setAllFiles(true);
    EXPECT_EQ(shown.count(), 1);
    EXPECT_EQ(rows(), QStringList({"Lectures/", "Projects/", "main.py", "paper.pdf", "table.xlsx"}));
    QStringList grid;
    for (int i = 0; i < library.rowCount(); ++i) {
        grid << QString::fromStdString(
                fs::path(library.data(library.index(i), LibraryModel::PathRole).toString().toStdString()).filename().string());
    }
    grid.sort();
    EXPECT_EQ(grid, QStringList({"Lectures", "Projects", "main.py", "paper.pdf", "table.xlsx"})) << "the grid the same";
    EXPECT_TRUE(library.showFiltered());
    // Another window of the library, and the next start
    LibraryModel again;
    again.setLibrary(std::make_unique<Library>(root));
    EXPECT_TRUE(again.allFiles());
    EXPECT_TRUE(again.showFilter().other);
    library.setAllFiles(false);
    EXPECT_EQ(rows(), QStringList({"Lectures/", "Projects/"})) << "the kinds chosen for Folders are as they were";
    EXPECT_FALSE(library.show()["pdfs"].toBool());
    again.setLibrary(std::make_unique<Library>(root));
    EXPECT_FALSE(again.allFiles());
}

// The numbers beside the sections: the tags and the open to-dos of the whole library, whatever their pages filter
TEST_F(LibraryTreeTest, countsTagsAndOpenTodos) {
    std::ofstream(root / "Projects" / "plan.md") << "#thesis and #thesis/draft\n\n- [ ] todo: write\n- [x] todo: read\n- [ ] milk\n";
    std::ofstream(root / "list.md") << "#home\n\n- [ ] todo: paint\n";
    LibraryTodosModel page(&library);
    LibraryCounts counts;
    counts.setTodosObject(&page);
    counts.setLibraryObject(&library);
    counts.setActive(true);
    EXPECT_FALSE(counts.hasStickers());
    library.refresh();
    ASSERT_TRUE(waitFor([&] { return !library.indexing() && counts.openTodos() == 2 && counts.tags() == 3; }, 10000))
            << counts.openTodos() << " to-dos, " << counts.tags() << " tags";
    page.setStatus("done");
    page.setQuery("nothing");
    library.setFolder("Projects");
    EXPECT_EQ(counts.openTodos(), 2);
    page.setRules({true, page.marker()});
    EXPECT_EQ(counts.openTodos(), 3) << "every check box is a to-do by the setting";
    fs::create_directories(root / "Stickers");
    fs::create_directories(root / "Memos");
    library.refresh();
    EXPECT_TRUE(counts.hasStickers());
    EXPECT_TRUE(counts.hasMemos());
}
