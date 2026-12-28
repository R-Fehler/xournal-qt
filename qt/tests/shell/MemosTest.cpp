/*
 * xournal-qt: the library's audio memos (qt/docs/features/audio.md, "Memos"): the recordings of the folders `Memos/` as
 * rows, their names, their text and links in the Markdown file beside them.
 *
 * @license GNU GPLv2 or later
 */
#include <memory>
#include <vector>

#include <QTemporaryDir>
#include <gtest/gtest.h>

#include "shell/Library.h"
#include "shell/LibraryModel.h"
#include "shell/MemosModel.h"
#include "shell/SystemApps.h"
#include "shell/TodoLists.h"

#include "support/Ogg.h"
#include "support/TestSupport.h"

using namespace xqt;
using xqt::test::readFile;
using xqt::test::writeFile;

namespace {
/// The system's trash, faked: removes (never the user's trash)
struct FakeTrash: SystemApps {
    bool moveToTrash(const QString& path) override { return fs::remove(fs::path(path.toStdString())); }
};

class MemosModelTest: public ::testing::Test {
protected:
    void SetUp() override {
        SystemApps::setInstance(&trash);
        root = fs::path(tmp.path().toStdString()) / "Library";
        writeFile(root / "lecture.md", "# Lecture\n");
        memo("2026-12-26 09.00", 1);
        memo("2026-12-27 15.40", 2);
        writeFile(root / "Memos" / "2026-12-26 09.00.md", "about the lab [lecture](../lecture.md)\n");
        writeFile(root / "Uni" / "sheet.md", "# Sheet\n");
        memo("2026-12-27 10.00", 1, "Uni");
        library = std::make_unique<LibraryModel>();
        library->setLibrary(std::make_unique<Library>(root));
        memos = std::make_unique<MemosModel>(
                library.get(), TodoListsModel::Files{nullptr, [this](const fs::path& f, const todolists::Change& c) {
                                                         return todolists::changeFile(f, c, error);
                                                     }});
        memos->setActive(true);
    }
    void TearDown() override { SystemApps::setInstance(nullptr); }
    void memo(const std::string& name, int seconds, const fs::path& folder = {}) {
        xqt::test::writeOgg(root / folder / "Memos" / (name + ".ogg"), seconds);
    }
    std::vector<std::string> rows() const {
        std::vector<std::string> out;
        for (int i = 0; i < memos->rowCount(); ++i) {
            out.push_back(get(i, MemosModel::KindRole).toString().left(1).toStdString() + ":" +
                          get(i, MemosModel::NameRole).toString().toStdString());
        }
        return out;
    }
    QVariant get(int row, int role) const { return memos->data(memos->index(row), role); }
    using Rows = std::vector<std::string>;

    FakeTrash trash;
    QTemporaryDir tmp;
    fs::path root;
    std::string error;
    std::unique_ptr<LibraryModel> library;
    std::unique_ptr<MemosModel> memos;
};
}  // namespace

TEST_F(MemosModelTest, areListedNewestFirstByFolder) {
    EXPECT_EQ(rows(), (Rows{"f:Library", "m:2026-12-27 15.40", "m:2026-12-26 09.00", "f:Uni", "m:2026-12-27 10.00"}));
    EXPECT_EQ(memos->count(), 3);
    EXPECT_NEAR(get(1, MemosModel::DurationRole).toLongLong(), 2000, 20);
    EXPECT_EQ(get(1, MemosModel::WhenRole).toDateTime(), QDateTime(QDate(2026, 12, 27), QTime(15, 40)));
    EXPECT_EQ(get(2, MemosModel::NoteRole).toString(), "about the lab");
    const auto links = get(2, MemosModel::LinksRole).toList();
    ASSERT_EQ(links.size(), 1);
    EXPECT_EQ(links[0].toMap()["title"].toString(), "lecture");
    // In a folder: its own; a new one goes there
    library->setFolder("Uni");
    EXPECT_EQ(rows(), (Rows{"m:2026-12-27 10.00"}));
    EXPECT_EQ(fs::path(memos->newFile().toStdString()).parent_path(), root / "Uni" / "Memos");
    memos->setFolderOnly(false);
    EXPECT_EQ(memos->count(), 3);
    // The one being recorded is not there yet
    memos->setRecordingFile(QString::fromStdString((root / "Memos" / "2026-12-27 15.40.ogg").string()));
    EXPECT_EQ(memos->count(), 2);
}

// A memo that comes or goes leaves the other rows as they are: one that is named just now keeps its field
TEST_F(MemosModelTest, theOtherRowsStayWhenOneComesOrGoes) {
    int resets = 0, changed = 0;
    std::vector<int> in, out;
    QObject::connect(memos.get(), &QAbstractItemModel::modelReset, memos.get(), [&] { ++resets; });
    QObject::connect(memos.get(), &QAbstractItemModel::dataChanged, memos.get(), [&] { ++changed; });
    QObject::connect(memos.get(), &QAbstractItemModel::rowsInserted, memos.get(),
                     [&](const QModelIndex&, int a, int b) { in.insert(in.end(), {a, b}); });
    QObject::connect(memos.get(), &QAbstractItemModel::rowsRemoved, memos.get(),
                     [&](const QModelIndex&, int a, int b) { out.insert(out.end(), {a, b}); });
    memo("2026-12-26 12.00", 1);
    memos->refresh();
    EXPECT_EQ(rows(), (Rows{"f:Library", "m:2026-12-27 15.40", "m:2026-12-26 12.00", "m:2026-12-26 09.00", "f:Uni",
                            "m:2026-12-27 10.00"}));
    EXPECT_EQ(in, (std::vector<int>{2, 2}));
    fs::remove(root / "Memos" / "2026-12-27 15.40.ogg");
    memos->refresh();
    EXPECT_EQ(out, (std::vector<int>{1, 1}));
    EXPECT_EQ(resets, 0);
    EXPECT_EQ(changed, 0);
    memos->refresh();
    EXPECT_EQ(changed, 0) << "nothing happened";
}

TEST_F(MemosModelTest, aNewOneIsNamedByItsTime) {
    const QDateTime when(QDate(2026, 12, 27), QTime(15, 40, 12));
    EXPECT_EQ(MemosModel::newFileIn(root / "Uni", when), root / "Uni" / "Memos" / "2026-12-27 15.40.ogg");
    EXPECT_EQ(MemosModel::newFileIn(root, when), root / "Memos" / "2026-12-27 15.40 (2).ogg") << "the minute is taken";
}

TEST_F(MemosModelTest, renamedWithItsText) {
    EXPECT_TRUE(memos->rename(2, "the lab"));
    EXPECT_TRUE(fs::exists(root / "Memos" / "the lab.ogg"));
    EXPECT_EQ(readFile(root / "Memos" / "the lab.md"), "about the lab [lecture](../lecture.md)\n");
    EXPECT_FALSE(fs::exists(root / "Memos" / "2026-12-26 09.00.md"));
    // A name that is taken: both stay
    const int row = memos->rowOf(QString::fromStdString((root / "Memos" / "the lab.ogg").string()));
    ASSERT_GE(row, 0);
    EXPECT_FALSE(memos->rename(row, "2026-12-27 15.40"));
    EXPECT_TRUE(fs::exists(root / "Memos" / "the lab.ogg"));
    EXPECT_TRUE(fs::exists(root / "Memos" / "the lab.md"));
}

TEST_F(MemosModelTest, itsTextAndLinksAreAMarkdownFile) {
    const fs::path note = root / "Memos" / "2026-12-27 15.40.md";
    EXPECT_FALSE(fs::exists(note));
    EXPECT_TRUE(memos->link(1, QString::fromStdString((root / "Uni" / "sheet.md").string())));
    EXPECT_EQ(readFile(note), "[sheet](../Uni/sheet.md)\n");
    EXPECT_TRUE(memos->setNote(1, "for the sheet"));
    EXPECT_EQ(readFile(note), "for the sheet [sheet](../Uni/sheet.md)\n");
    EXPECT_EQ(get(1, MemosModel::NoteRole).toString(), "for the sheet");
    EXPECT_TRUE(memos->unlink(1, "../Uni/sheet.md"));
    EXPECT_EQ(readFile(note), "for the sheet\n");
    // Several lines written elsewhere stay lines
    writeFile(note, "one\n\ntwo [sheet](../Uni/sheet.md)\n");
    memos->refresh();
    EXPECT_FALSE(memos->setNote(1, "gone?"));
    EXPECT_TRUE(memos->unlink(1, "../Uni/sheet.md"));
    EXPECT_EQ(readFile(note), "one\n\ntwo\n");
    EXPECT_TRUE(memos->remove(2));
    EXPECT_FALSE(fs::exists(root / "Memos" / "2026-12-26 09.00.ogg"));
    EXPECT_FALSE(fs::exists(root / "Memos" / "2026-12-26 09.00.md"));
}
