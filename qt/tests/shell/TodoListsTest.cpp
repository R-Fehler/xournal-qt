/*
 * xournal-qt: the library's to-do lists (qt/docs/features/todos.md, "The lists"): each change of a To-dos/To-dos.md as
 * a new text, the links of a task, and the rows of the model: every list of the library or of a folder, and beside a
 * document only the to-dos linked to it.
 *
 * @license GNU GPLv2 or later
 */
#include <memory>

#include <QTemporaryDir>
#include <gtest/gtest.h>

#include "shell/Library.h"
#include "shell/LibraryModel.h"
#include "shell/LibraryTodos.h"
#include "shell/TodoLists.h"
#include "shell/TodoListsModel.h"
#include "shell/Todos.h"

#include "support/TestSupport.h"

using namespace xqt;
using xqt::test::readFile;
using xqt::test::writeFile;

namespace {
todolists::Id id(const char* text, int occurrence = 0) { return {QString::fromUtf8(text), occurrence}; }

const std::string LISTS = "# Mine\n\n- [ ] first\n  - [ ] below it\n- [x] second\n\n## Lab\n\nA word before.\n\n* [ ] mix\n\n## Empty\n";
}  // namespace

TEST(TodoLists, areTheHeadingsOfTheFile) {
    const auto lists = todolists::read(LISTS + "\n```\n## no heading\n- [ ] no task\n```\n");
    ASSERT_EQ(lists.size(), 3u);
    EXPECT_EQ(lists[0].name, "");
    ASSERT_EQ(lists[0].tasks.size(), 3u);
    EXPECT_EQ(lists[0].tasks[0].text, "first");
    EXPECT_EQ(lists[0].tasks[1].depth, 1);
    EXPECT_TRUE(lists[0].tasks[2].done);
    EXPECT_EQ(lists[1].name, "Lab");
    ASSERT_EQ(lists[1].tasks.size(), 1u);
    EXPECT_EQ(lists[2].name, "Empty");
    EXPECT_TRUE(lists[2].tasks.empty());
    EXPECT_EQ(todolists::read("").size(), 1u) << "an empty file: the tasks before the first heading";
}

TEST(TodoLists, aNewTaskGoesToTheEndOfItsList) {
    EXPECT_EQ(todolists::withTask("", 0, "one"), "- [ ] one\n");
    EXPECT_EQ(todolists::withTask("- [ ] one", 0, "two\nlines"), "- [ ] one\n- [ ] two lines\n");
    EXPECT_EQ(todolists::withTask("- [ ] one\n  - [ ] in it\n\n## A\n", 0, "two"),
              "- [ ] one\n  - [ ] in it\n- [ ] two\n\n## A\n");
    EXPECT_EQ(todolists::withTask("## A\n\n* [ ] one\n\n## B\n", 1, "two"), "## A\n\n* [ ] one\n* [ ] two\n\n## B\n")
            << "with the list's own bullet";
    EXPECT_EQ(todolists::withTask("## A\n## B\n", 1, "one"), "## A\n\n- [ ] one\n\n## B\n");
    EXPECT_EQ(todolists::withTask("## A\n\nA text.\n\n## B\n", 1, "one"), "## A\n\nA text.\n\n- [ ] one\n\n## B\n");
    EXPECT_EQ(todolists::withTask("## A\n", 0, "one"), "- [ ] one\n\n## A\n");
    EXPECT_FALSE(todolists::withTask("", 1, "one")) << "no such list";
    EXPECT_FALSE(todolists::withTask("", 0, "  "));
}

TEST(TodoLists, listsAreAddedRenamedAndTakenAway) {
    EXPECT_EQ(todolists::withList("", "Lab"), "## Lab\n");
    EXPECT_EQ(todolists::withList("- [ ] one\n", "Lab"), "- [ ] one\n\n## Lab\n");
    EXPECT_EQ(todolists::withListName("## A\n\n- [ ] one\n", 1, "B"), "## B\n\n- [ ] one\n");
    EXPECT_FALSE(todolists::withListName("- [ ] one\n", 0, "B")) << "the first one has no name";
    EXPECT_EQ(todolists::withoutList("- [ ] one\n\n## A\n\n## B\n", 1), "- [ ] one\n\n## B\n");
    EXPECT_FALSE(todolists::withoutList("## A\n\n- [ ] one\n", 1)) << "a to-do is in it";
}

TEST(TodoLists, aTaskIsMovedWithWhatIsBelowIt) {
    const std::string s = "- [ ] a\n  - [ ] a1\n- [ ] b\n- [ ] c\n\n## L\n\n## M\n\n- [ ] m\n";
    EXPECT_EQ(todolists::withTaskAt(s, id("a"), 0, id("c")), "- [ ] b\n- [ ] a\n  - [ ] a1\n- [ ] c\n\n## L\n\n## M\n\n- [ ] m\n");
    EXPECT_EQ(todolists::withTaskAt(s, id("c"), 0, id("a")), "- [ ] c\n- [ ] a\n  - [ ] a1\n- [ ] b\n\n## L\n\n## M\n\n- [ ] m\n");
    EXPECT_EQ(todolists::withTaskAt(s, id("a"), 0, std::nullopt), "- [ ] b\n- [ ] c\n- [ ] a\n  - [ ] a1\n\n## L\n\n## M\n\n- [ ] m\n");
    EXPECT_EQ(todolists::withTaskAt(s, id("b"), 1, std::nullopt), "- [ ] a\n  - [ ] a1\n- [ ] c\n\n## L\n\n- [ ] b\n\n## M\n\n- [ ] m\n")
            << "into an empty list";
    EXPECT_EQ(todolists::withTaskAt(s, id("m"), 0, id("b")), "- [ ] a\n  - [ ] a1\n- [ ] m\n- [ ] b\n- [ ] c\n\n## L\n\n## M\n\n");
    EXPECT_EQ(todolists::withTaskAt(s, id("a1"), 2, id("m")), "- [ ] a\n- [ ] b\n- [ ] c\n\n## L\n\n## M\n\n- [ ] a1\n- [ ] m\n")
            << "one of below another: no longer indented";
    EXPECT_EQ(todolists::withTaskAt(s, id("a"), 0, id("b")), s) << "it is there";
    EXPECT_FALSE(todolists::withTaskAt(s, id("gone"), 0, id("b")));
    EXPECT_EQ(todolists::withTaskAt("- [ ] a\n- [ ] b", id("b"), 0, id("a")), "- [ ] b\n- [ ] a\n") << "no line break at the end";
}

TEST(TodoLists, aTaskIsChangedInItsLineOnly) {
    EXPECT_EQ(todolists::withText("- [x] a\n- [ ] a\n", id("a", 1), "b"), "- [x] a\n- [ ] b\n") << "the second of two alike";
    EXPECT_EQ(todolists::withDone("- [ ] a [l](x.md)\n", id("a [l](x.md)"), true), "- [x] a [l](x.md)\n");
    EXPECT_EQ(todolists::withoutTask("- [ ] a\n  more\n\n- [ ] b\n", id("a")), "\n- [ ] b\n");
}

TEST(TodoLists, theLinksOfATaskAreItsDocuments) {
    const QString text = "read [chapter 2](a.pdf#page=3) 📅 2026-10-12 [Lab \\[1\\]](../b%20c.xopp) [d](<e f.md>)";
    const auto links = todolists::linksOf(text);
    ASSERT_EQ(links.size(), 3u);
    EXPECT_EQ(links[1].title, "Lab [1]");
    EXPECT_EQ(links[1].target, "../b%20c.xopp");
    EXPECT_EQ(links[2].target, "e f.md");
    EXPECT_EQ(todolists::shownText(text), "read chapter 2");
    EXPECT_EQ(todolists::bodyOf(text), "read [chapter 2](a.pdf#page=3) 📅 2026-10-12");
    EXPECT_EQ(todolists::withBody(text, "read it"), "read it [Lab \\[1\\]](../b%20c.xopp) [d](<e f.md>)");
    EXPECT_EQ(todolists::withoutLink(text, "e f.md"), "read [chapter 2](a.pdf#page=3) 📅 2026-10-12 [Lab \\[1\\]](../b%20c.xopp)");
    EXPECT_EQ(todolists::withoutLink("see [this](a.pdf) again", "a.pdf"), "see this again") << "its words stay in a sentence";
    EXPECT_TRUE(todolists::linksOf("![a picture](p.png)").empty());
}

namespace {
class TodoListsModelTest: public ::testing::Test {
protected:
    void SetUp() override {
        root = fs::path(tmp.path().toStdString()) / "Library";
        writeFile(root / "lecture.md", "# Lecture\n");
        writeFile(root / "Uni" / "sheet.md", "# Sheet\n");
        writeFile(todolists::fileIn(root), "- [ ] shop\n- [ ] read it [lecture](../lecture.md)\n\n## Lab\n\n- [ ] mix\n- [x] clean\n");
        writeFile(todolists::fileIn(root / "Uni"), "- [ ] solve [sheet](../sheet.md)\n");
        library = std::make_unique<LibraryModel>();
        library->setLibrary(std::make_unique<Library>(root));
        page = std::make_unique<LibraryTodosModel>(library.get());
        page->setFolderOnly(true);
        const TodoListsModel::Files files{nullptr, [this](const fs::path& f, const todolists::Change& c) {
                                              return todolists::changeFile(f, c, error);
                                          }};
        lists = std::make_unique<TodoListsModel>(library.get(), page.get(), files);
        beside = std::make_unique<TodoListsModel>(library.get(), nullptr, files);
        lists->setActive(true);
        beside->setActive(true);
    }
    static std::vector<std::string> rowsOf(const TodoListsModel& m) {
        std::vector<std::string> out;
        for (int i = 0; i < m.rowCount(); ++i) {
            const auto get = [&](int role) { return m.data(m.index(i), role).toString().toStdString(); };
            out.push_back(get(TodoListsModel::KindRole) + (get(TodoListsModel::TextRole).empty() ? "" : ":" + get(TodoListsModel::TextRole)));
        }
        return out;
    }
    static int rowOf(const TodoListsModel& m, const std::string& text) {
        const auto rows = rowsOf(m);
        return static_cast<int>(std::find(rows.begin(), rows.end(), text) - rows.begin());
    }
    using Rows = std::vector<std::string>;

    QTemporaryDir tmp;
    fs::path root;
    std::string error;
    std::unique_ptr<LibraryModel> library;
    std::unique_ptr<LibraryTodosModel> page;
    std::unique_ptr<TodoListsModel> lists, beside;
};
}  // namespace

TEST_F(TodoListsModelTest, showsEveryListOfTheLibraryOrOfTheFolder) {
    EXPECT_EQ(rowsOf(*lists), (Rows{"file:Library", "todo:shop", "todo:read it", "add", "list:Lab", "todo:mix", "add",
                                    "addList", "file:Uni", "todo:solve", "add", "addList"}));
    EXPECT_EQ(lists->count(), 4);
    library->setFolder("Uni");
    EXPECT_EQ(rowsOf(*lists), (Rows{"todo:solve", "add", "addList"}));
    page->setFolderOnly(false);
    EXPECT_EQ(lists->count(), 4) << "the whole library again";
    page->setQuery("SHEET");
    EXPECT_EQ(rowsOf(*lists), (Rows{"file:Uni", "todo:solve"})) << "by its document's name; nothing is written while filtered";
    page->setQuery("");
    page->setStatus("done");
    EXPECT_EQ(rowsOf(*lists), (Rows{"file:Library", "list:Lab", "todo:clean"}));
}

TEST_F(TodoListsModelTest, writesAndReorders) {
    EXPECT_TRUE(lists->add(rowOf(*lists, "add"), "new"));
    EXPECT_EQ(rowsOf(*lists)[3], "todo:new");
    EXPECT_TRUE(lists->moveTo(3, 1)) << "dragged to the top";
    EXPECT_EQ(readFile(todolists::fileIn(root)),
              "- [ ] new\n- [ ] shop\n- [ ] read it [lecture](../lecture.md)\n\n## Lab\n\n- [ ] mix\n- [x] clean\n");
    EXPECT_TRUE(lists->moveBy(1, 1));
    EXPECT_EQ(rowsOf(*lists)[2], "todo:new");
    EXPECT_TRUE(lists->moveToList(2, 1));
    EXPECT_EQ(rowsOf(*lists), (Rows{"file:Library", "todo:shop", "todo:read it", "add", "list:Lab", "todo:mix", "todo:new",
                                    "add", "addList", "file:Uni", "todo:solve", "add", "addList"}));
    EXPECT_TRUE(lists->moveBy(rowOf(*lists, "todo:mix"), -1)) << "over the heading: the end of the list above";
    EXPECT_EQ(rowsOf(*lists)[3], "todo:mix");
    EXPECT_TRUE(lists->moveBy(3, 1));
    EXPECT_EQ(rowsOf(*lists)[5], "todo:mix") << "and back";
    EXPECT_FALSE(lists->canMoveTo(1, rowOf(*lists, "todo:solve"))) << "another file";
    // Ticked: it stays where it is until the view is opened again
    EXPECT_TRUE(lists->setDone(1, true));
    EXPECT_EQ(rowsOf(*lists)[1], "todo:shop");
    lists->setActive(false);
    lists->setActive(true);
    EXPECT_EQ(rowsOf(*lists)[1], "todo:read it");
    // A list of its own
    EXPECT_TRUE(lists->addList(rowOf(*lists, "addList"), "Home"));
    EXPECT_TRUE(lists->renameList(rowOf(*lists, "list:Home"), "House"));
    EXPECT_TRUE(lists->removeList(rowOf(*lists, "list:House")));
    EXPECT_FALSE(lists->removeList(rowOf(*lists, "list:Lab"))) << "there are to-dos in it";
}

TEST_F(TodoListsModelTest, besideADocumentOnlyTheLinkedOnes) {
    beside->setLinkedTo(QString::fromStdString((root / "lecture.md").string()));
    EXPECT_EQ(rowsOf(*beside), (Rows{"todo:read it", "add"}));
    // A new one is linked by itself, in the library's list as there is none nearer
    EXPECT_TRUE(beside->add(1, "repeat it"));
    EXPECT_EQ(rowsOf(*beside), (Rows{"todo:read it", "todo:repeat it", "add"}));
    EXPECT_EQ(readFile(todolists::fileIn(root)),
              "- [ ] shop\n- [ ] read it [lecture](../lecture.md)\n- [ ] repeat it [lecture](../lecture.md)\n\n## Lab\n\n- [ ] mix\n- [x] clean\n");
    lists->refresh();
    EXPECT_EQ(rowsOf(*lists)[3], "todo:repeat it") << "in the list of all, too";
    EXPECT_TRUE(beside->moveTo(1, 0));
    EXPECT_EQ(rowsOf(*beside), (Rows{"todo:repeat it", "todo:read it", "add"}));
    // Of a folder with a list of its own: there
    beside->setLinkedTo(QString::fromStdString((root / "Uni" / "sheet.md").string()));
    EXPECT_EQ(rowsOf(*beside), (Rows{"todo:solve", "add"}));
    EXPECT_TRUE(beside->add(1, "hand it in"));
    EXPECT_EQ(readFile(todolists::fileIn(root / "Uni")), "- [ ] solve [sheet](../sheet.md)\n- [ ] hand it in [sheet](../sheet.md)\n");
    // A link more, and away: with the last one it is no longer here
    EXPECT_TRUE(beside->link(1, QString::fromStdString((root / "lecture.md").string())));
    EXPECT_TRUE(beside->unlink(1, "../sheet.md"));
    EXPECT_EQ(rowsOf(*beside), (Rows{"todo:solve", "add"}));
    beside->setLinkedTo(QString::fromStdString((root / "lecture.md").string()));
    EXPECT_EQ(beside->count(), 3);
    // Done ones: hidden, and there on demand
    EXPECT_TRUE(beside->setDone(1, true));
    beside->setActive(false);
    beside->setActive(true);
    EXPECT_EQ(beside->count(), 2);
    EXPECT_EQ(beside->doneCount(), 1);
    beside->setShowDone(true);
    EXPECT_EQ(beside->count(), 3);
}

// Of a to-do linked to two documents, beside each the other one is shown: which one that is follows the document
TEST_F(TodoListsModelTest, aLinkLeadsHereBesideItsDocument) {
    writeFile(todolists::fileIn(root), "- [ ] compare [lecture](../lecture.md) [sheet](../Uni/sheet.md)\n");
    fs::remove(todolists::fileIn(root / "Uni"));
    library->refresh();
    const auto here = [&](QAbstractItemModel& m) {
        std::vector<bool> out;
        for (const QVariant& l: m.data(m.index(0, 0), TodoListsModel::LinksRole).toList()) {
            out.push_back(l.toMap()["here"].toBool());
        }
        return out;
    };
    beside->setLinkedTo(QString::fromStdString((root / "lecture.md").string()));
    ASSERT_EQ(rowsOf(*beside), (Rows{"todo:compare", "add"}));
    EXPECT_EQ(here(*beside), (std::vector<bool>{true, false}));
    int told = 0;
    QObject::connect(beside.get(), &QAbstractItemModel::dataChanged, beside.get(), [&] { ++told; });
    beside->setLinkedTo(QString::fromStdString((root / "Uni" / "sheet.md").string()));
    EXPECT_EQ(here(*beside), (std::vector<bool>{false, true}));
    EXPECT_EQ(told, 1) << "the view shows the other document's name";
}

TEST_F(TodoListsModelTest, theFirstToDoMakesTheFile) {
    writeFile(root / "New" / "n.md", "x\n");
    library->refresh();
    library->setFolder("New");
    EXPECT_EQ(rowsOf(*lists), (Rows{"add", "addList"}));
    EXPECT_FALSE(fs::exists(todolists::fileIn(root / "New"))) << "looking makes nothing";
    EXPECT_TRUE(lists->add(lists->firstAddRow(), "one"));
    EXPECT_EQ(readFile(todolists::fileIn(root / "New")), "- [ ] one\n");
}

// In these files every check box is a to-do, whatever the setting
TEST_F(TodoListsModelTest, countAsToDosWithoutTheMarker) {
    LibraryIndex::Todo t;
    t.text = "shop";
    t.file = todolists::fileIn(root);
    EXPECT_TRUE(todos::listed(t, todos::Rules{}));
    t.file = root / "lecture.md";
    EXPECT_FALSE(todos::listed(t, todos::Rules{}));
}
