/*
 * xournal-qt: the left sidebars in the real window (qt/docs/features/library.md, "The sidebar";
 * qt/docs/features/adaptive-layout.md, "The page sidebar"): the menus and the tabs of the document's sidebar and of the
 * library hold their entries at every width, in English and in German.
 *
 * The app has no German texts yet: LongTexts stands in for them (the words of these menus as they would be in German,
 * any other text about a third longer, as German is).
 *
 * @license GNU GPLv2 or later
 */
#include <fstream>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <QCoreApplication>
#include <QPointer>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTest>
#include <QTranslator>
#include <gtest/gtest.h>

#include "model/Document.h"
#include "model/Layer.h"
#include "model/XojPage.h"
#include "session/DocumentSession.h"
#include "shell/Library.h"
#include "shell/LibraryModel.h"
#include "shell/RecentFiles.h"
#include "shell/TabManager.h"
#include "shell/SystemApps.h"

#include "AppController.h"
#include "UiFixture.h"
#include "config-test.h"
#include "filesystem.h"

namespace {

/// The app's texts as long as German ones
class LongTexts final: public QTranslator {
public:
    bool isEmpty() const override { return false; }
    QString translate(const char*, const char* source, const char*, int) const override {
        static const std::map<std::string, QString> german{
                {"Pages", "Seiten"},
                {"Layers", "Ebenen"},
                {"Contents", "Inhaltsverzeichnis"},
                {"Annotations", "Anmerkungen"},
                {"Version history", "Versionsverlauf"},
                {"Merge into the one below", "Mit der darunterliegenden zusammenführen"},
                {"Compare with another version…", "Mit einer anderen Version vergleichen…"},
                {"Show beside the document", "Neben dem Dokument anzeigen"},
                {"Copy link to this chapter", "Link zu diesem Kapitel kopieren"},
                {"Copy link to this page", "Link zu dieser Seite kopieren"},
                {"Remove bookmark", "Lesezeichen entfernen"},
                {"Background…", "Hintergrund…"},
                {"Size…", "Größe…"},
                {"Insert pages…", "Seiten einfügen…"},
                {"Select all pages", "Alle Seiten auswählen"},
                {"Start a chapter here…", "Hier ein Kapitel beginnen…"},
                {"Make it the title page", "Als Titelseite verwenden"},
                {"New library… (new window)", "Neue Bibliothek… (neues Fenster)"},
                {"Open a folder as library… (new window)", "Ordner als Bibliothek öffnen… (neues Fenster)"},
                {"Downloads folder (quick library)", "Downloads-Ordner (schnelle Bibliothek)"},
                {"Show in file manager", "In der Dateiverwaltung anzeigen"},
                {"Export library as archive…", "Bibliothek als Archiv exportieren…"},
                {"Open as library (new window)", "Als Bibliothek öffnen (neues Fenster)"},
                {"Import a folder with its subfolders…", "Einen Ordner mit seinen Unterordnern importieren…"},
                {"Open documents where they were left off", "Dokumente an der zuletzt gelesenen Stelle öffnen"},
                {"All documents at once (no folders)", "Alle Dokumente auf einmal (ohne Ordner)"},
                {"Text and code (.txt, .tex, .py, …)", "Text und Quellcode (.txt, .tex, .py, …)"},
        };
        if (const auto it = german.find(source); it != german.end()) {
            return it->second;
        }
        const QString text = QString::fromUtf8(source);
        QString more;
        for (const QChar c: text) {
            if (more.size() >= (text.size() + 2) / 3) {
                break;
            }
            if (c.isLetter()) {
                more += c.toLower();
            }
        }
        return text + more;
    }
};

class SidebarTest: public xqt::test::UiFixture {
protected:
    void SetUp() override {
        ASSERT_TRUE(tmp.isValid());
        // (a folder elsewhere with a long name: its menu entries carry the name)
        root = fs::path(tmp.path().toStdString()) / "Mechanical engineering, winter semester 2026 and 2027";
        fs::create_directories(root / "Lectures" / "Mechanics");
        fs::create_directories(root / "Projects");
        fs::copy_file(fs::path(GET_TESTFILE(u8"load/pages.xopp")), root / "pages.xopp");
        fs::copy_file(fs::path(GET_TESTFILE(u8"load/pages.xopp.bg_1.png")), root / "pages.xopp.bg_1.png");
        fs::copy_file(fs::path(GET_TESTFILE(u8"load/strokes.xopp")), root / "Lectures" / "Mechanics" / "Week 01.xopp");
    }
    void TearDown() override {
        if (controller) {
            QMetaObject::invokeMethod(controller->settingsModel(), "resetLayoutChoices");
            QMetaObject::invokeMethod(controller->settingsModel(), "set", Q_ARG(QString, "touchProfile"),
                                      Q_ARG(QVariant, "auto"));
        }
        closeApp();
        QCoreApplication::removeTranslator(&german);
    }
    void start(bool inGerman = false) {
        if (inGerman) {
            QCoreApplication::installTranslator(&german);
        }
        makeController();
        controller->setLibraryRoot(root);
        library = qobject_cast<xqt::LibraryModel*>(controller->libraryModel());
        qobject_cast<xqt::RecentFiles*>(controller->recentModel())->clear();
        QMetaObject::invokeMethod(controller->settingsModel(), "resetLayoutChoices");
        ASSERT_NO_FATAL_FAILURE(loadWindow({.activate = true}));
    }
    void touch(bool on) {
        QMetaObject::invokeMethod(controller->settingsModel(), "set", Q_ARG(QString, "touchProfile"),
                                  Q_ARG(QVariant, on ? "on" : "off"));
    }

    /// A finger from the left edge to `to`, at rest before it is lifted (no fling)
    void swipeIn(int to) {
        static QPointingDevice* finger = QTest::createTouchDevice(QInputDevice::DeviceType::TouchScreen);
        QPoint p(6, window->height() - 200);
        QTest::touchEvent(window, finger).press(0, p);
        while (p.x() < to) {
            p.rx() += 10;
            QTest::touchEvent(window, finger).move(0, p);
            wait(16);
        }
        wait(150);
        QTest::touchEvent(window, finger).move(0, p);
        QTest::touchEvent(window, finger).release(0, p);
    }
    /// The row of a folder or a document in the sidebar's tree
    static QQuickItem* treeRow(QQuickItem* in, const QString& name) {
        QQuickItem* found = nullptr;
        walk(in, [&](QQuickItem* i) {
            if (i->objectName().startsWith("libraryTree") && i->property("depth").isValid() &&
                i->property("name").toString() == name) {
                found = i;
            }
        });
        return found;
    }
    static void walk(QQuickItem* i, const std::function<void(QQuickItem*)>& f) {
        if (!i || !i->isVisible()) {
            return;
        }
        f(i);
        for (QQuickItem* c: i->childItems()) {
            walk(c, f);
        }
    }
    /// Every text shown in `in` lies inside `box` (and inside its own button), whole: not over its edge, not cut.
    /// `cutAllowed`: the user's own words (a file's name, a path) may end in "…".
    void expectTextsFit(const std::string& at, QQuickItem* in, const QRectF& box,
                        const std::function<bool(QQuickItem*)>& cutAllowed = {}) {
        walk(in, [&](QQuickItem* i) {
            const QString text = i->inherits("QQuickText") ? i->property("text").toString() : QString();
            if (text.isEmpty() || i->property("opacity").toDouble() == 0) {
                return;
            }
            // (where the text is painted: a text without a width of its own is as wide as its words)
            const double painted = i->property("contentWidth").toDouble();
            const QRectF r = sceneRect(i);
            const std::string what = at + ": \"" + text.toStdString() + "\"";
            EXPECT_LE(painted, r.width() + 1) << what << " wider than its place";
            EXPECT_GE(r.left(), box.left() - 1) << what << " over the left edge";
            EXPECT_LE(r.left() + std::min(painted, r.width()), box.right() + 1) << what << " over the right edge";
            for (QQuickItem* p = i->parentItem(); p && p != in; p = p->parentItem()) {
                if (p->inherits("QQuickAbstractButton")) {
                    const QRectF b = sceneRect(p);
                    EXPECT_LE(r.right(), b.right() + 1) << what << " over the edge of its button";
                    EXPECT_GE(r.left(), b.left() - 1) << what << " over the edge of its button";
                    break;
                }
            }
            if (i->property("truncated").toBool() && !(cutAllowed && cutAllowed(i))) {
                ADD_FAILURE() << what << " cut off (" << painted << " of " << r.width() << " px)";
            }
        });
    }
    /// The submenus of a menu that are offered, with their row in it
    static std::vector<std::pair<int, QPointer<QObject>>> submenusOf(QObject* menu) {
        std::vector<std::pair<int, QPointer<QObject>>> subs;
        for (int i = 0; i < menu->property("count").toInt(); ++i) {
            QQuickItem* entry = nullptr;
            QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem*, entry), Q_ARG(int, i));
            QObject* sub = entry ? entry->property("subMenu").value<QObject*>() : nullptr;
            if (sub && sub->property("offered").toBool()) {
                subs.emplace_back(i, sub);
            }
        }
        return subs;
    }
    /// The entries of a menu (or of the phone's sheet) that is open: inside it, whole
    void checkEntries(const std::string& where, QObject* shown) {
        wait(30);
        auto* content = shown->property("contentItem").value<QQuickItem*>();
        ASSERT_NE(content, nullptr) << where;
        const QRectF box = sceneRect(content->parentItem());
        EXPECT_LE(box.right(), window->width() + 1) << where << " wider than the window";
        EXPECT_GE(box.left(), -1) << where << " wider than the window";
        // (a title, a path and a library's name are the user's words: they may end in "…")
        expectTextsFit(where, content, box, [&](QQuickItem* t) {
            return t->objectName() == "menuTitle" || t->objectName() == "menuSheetTitle" ||
                   t->objectName().endsWith("Detail") || t->property("text").toString().startsWith("Mechanical");
        });
    }
    /// Every menu under `in` with its submenus, opened and closed again: its entries fit (as a menu, or in the phone's
    /// sheet)
    void checkMenus(const std::string& at, QObject* in, std::set<std::string>* seen = nullptr) {
        QObject* sheet = find("menuSheet");
        ASSERT_NE(sheet, nullptr);
        for (const QPointer<QObject>& menu: menusIn(in)) {
            if (!menu) {
                continue;  // (in a delegate that is gone)
            }
            const std::string name = menu->objectName().toStdString();
            auto* anchor = menu->property("parent").value<QQuickItem*>();
            if (!anchor || !anchor->window() || menu->property("count").toInt() == 0) {
                continue;  // (in a dialog that is closed)
            }
            if (seen) {
                seen->insert(name);
            }
            const std::string where = at + ": " + name;
            const bool asSheet = menu->property("asSheet").toBool();
            QObject* shown = asSheet ? sheet : menu.data();
            QMetaObject::invokeMethod(menu, "openMenu", Q_ARG(QVariant, QVariant()), Q_ARG(QVariant, QVariant()));
            ASSERT_TRUE(waitOpened(shown, true)) << where;
            ASSERT_NO_FATAL_FAILURE(checkEntries(where, shown));
            for (const auto& [row, sub]: submenusOf(menu)) {
                const std::string inside = where + " > " + sub->property("title").toString().toStdString();
                if (asSheet) {
                    QMetaObject::invokeMethod(sheet, "drillInto", Q_ARG(QVariant, QVariant::fromValue(sub.data())));
                    ASSERT_NO_FATAL_FAILURE(checkEntries(inside, sheet));
                    QMetaObject::invokeMethod(sheet, "back");
                } else {
                    menu->setProperty("currentIndex", row);
                    QTest::keyClick(window, Qt::Key_Right);
                    ASSERT_TRUE(waitOpened(sub, true)) << inside;
                    ASSERT_NO_FATAL_FAILURE(checkEntries(inside, sub));
                    QMetaObject::invokeMethod(sub, "close");
                    ASSERT_TRUE(waitOpened(sub, false)) << inside;
                }
            }
            QMetaObject::invokeMethod(shown, "close");
            ASSERT_TRUE(waitOpened(shown, false)) << where;
        }
    }
    /// The app's menus (AdaptiveMenu) below an item: also those in its delegates and submenus
    static std::vector<QPointer<QObject>> menusIn(QObject* in) {
        std::vector<QPointer<QObject>> menus;
        std::set<QObject*> done;
        std::function<void(QObject*)> look = [&](QObject* o) {
            if (!o || !done.insert(o).second) {
                return;
            }
            if (o->property("entryWidth").isValid() && o->property("offered").toBool()) {
                menus.push_back(o);
            }
            for (QObject* c: o->children()) {
                look(c);
            }
            if (auto* item = qobject_cast<QQuickItem*>(o)) {
                for (QQuickItem* c: item->childItems()) {
                    look(c);
                }
            }
        };
        look(in);
        // (a submenu opens from its entry)
        std::set<QObject*> subs;
        for (const auto& m: menus) {
            for (const auto& [row, sub]: submenusOf(m)) {
                subs.insert(sub);
            }
        }
        std::erase_if(menus, [&](const QPointer<QObject>& m) { return subs.contains(m.data()); });
        return menus;
    }

    /// The sidebar of a document (docked, or as the drawer), its tabs and its menus in every mode
    void checkDocumentSidebar(const std::string& at) {
        window->setProperty("visible", true);
        QMetaObject::invokeMethod(window, "showSidebar", Q_ARG(QVariant, true));
        QQuickItem* sidebar = findItem("sidebar");
        ASSERT_NE(sidebar, nullptr);
        ASSERT_TRUE(until([&] { return sidebar->isVisible() && (window->property("drawerSlide").toDouble() == 1 ||
                                                                 sidebar->x() >= 0); }));
        const QRectF box = sceneRect(sidebar);
        for (const char* mode: {"Library", "Pages", "Layers", "Contents", "Annotations", "History"}) {
            QQuickItem* tab = findUnder(sidebar, "sidebar" + QString(mode) + "Button", true);
            ASSERT_NE(tab, nullptr) << at << ": " << mode;
            const QRectF r = sceneRect(tab);
            EXPECT_GE(r.left(), box.left()) << at << ": the tab " << mode;
            EXPECT_LE(r.right(), box.right()) << at << ": the tab " << mode;
            expectTextsFit(at + ": the tab " + mode, tab, r);
            sidebar->setProperty("mode", QString(mode).toLower());
            wait(30);
            if (QString(mode) == "Library") {  // (the names of files and folders may end in "…")
                QQuickItem* library = findUnder(sidebar, "librarySidebar", true);
                ASSERT_NE(library, nullptr) << at;
                expectTextsFit(at + ": the Library tab", library, box, [](QQuickItem* t) {
                    return t->objectName() == "libraryTreeName" || t->objectName() == "librarySidebarName";
                });
            }
        }
        sidebar->setProperty("mode", "pages");
        ASSERT_NO_FATAL_FAILURE(checkMenus(at, sidebar));  // (of all its panels, shown or not)
        // The page menu: a popup of its own
        QObject* pageMenu = sidebar->findChild<QObject*>("pageMenu");
        ASSERT_NE(pageMenu, nullptr);
        QMetaObject::invokeMethod(pageMenu, "openFor", Q_ARG(QVariant, 0),
                                  Q_ARG(QVariant, QVariant::fromValue(static_cast<QObject*>(sidebar))),
                                  Q_ARG(QVariant, 60), Q_ARG(QVariant, 100));
        ASSERT_TRUE(waitOpened(pageMenu, true)) << at;
        wait(30);
        auto* content = pageMenu->property("contentItem").value<QQuickItem*>();
        expectTextsFit(at + ": the page menu", content, sceneRect(content->parentItem()));
        QMetaObject::invokeMethod(pageMenu, "close");
        ASSERT_TRUE(waitOpened(pageMenu, false));
        QMetaObject::invokeMethod(window, "showSidebar", Q_ARG(QVariant, false));
    }
    /// A document with a contents tab: a bookmark
    void openDocument() {
        ASSERT_TRUE(controller->openPath(QString::fromStdString((root / "pages.xopp").string())));
        ASSERT_TRUE(until([&] { return !controller->homeVisible(); }));
        QMetaObject::invokeMethod(controller.get(), "toggleBookmark", Q_ARG(int, 0));
        ASSERT_TRUE(until([&] { return !controller->property("bookmarks").toList().isEmpty(); }));
    }

    LongTexts german;
    QTemporaryDir tmp;
    fs::path root;
    xqt::LibraryModel* library = nullptr;
};

struct Window {
    int width, height;
    bool touch;
    bool german;
};
std::string nameOf(const Window& w) {
    return std::to_string(w.width) + (w.touch ? "Touch" : "") + (w.german ? "German" : "English");
}
class SidebarMenusTest: public SidebarTest, public ::testing::WithParamInterface<Window> {};
}  // namespace

// The menus and tabs of the left sidebars at a phone's, a tablet's and a desktop's width: every entry inside its menu,
// its words whole
TEST_P(SidebarMenusTest, noEntryIsWiderThanItsMenu) {
    const Window w = GetParam();
    start(w.german);
    ASSERT_NO_FATAL_FAILURE(openDocument());
    touch(w.touch);
    resize(w.width, w.height);
    controller->setHomeVisible(true);
    wait(30);
    std::set<std::string> seen;
    ASSERT_NO_FATAL_FAILURE(checkMenus("the library", findItem("homeView"), &seen));
    ASSERT_NE(inLibrarySidebar("libraryMenuButton"), nullptr);
    ASSERT_NO_FATAL_FAILURE(checkMenus("the library's sidebar", findItem("librarySidebar"), &seen));
    EXPECT_TRUE(seen.contains("libraryMenu"));
    controller->setHomeVisible(false);
    wait(30);
    checkDocumentSidebar("the document");
}
INSTANTIATE_TEST_SUITE_P(Widths, SidebarMenusTest,
                         ::testing::Values(Window{1280, 900, false, false}, Window{1280, 900, true, false},
                                           Window{768, 1024, true, false}, Window{412, 915, true, false},
                                           Window{360, 800, true, false}, Window{1280, 900, false, true},
                                           Window{1280, 900, true, true}, Window{768, 1024, true, true},
                                           Window{412, 915, true, true}, Window{360, 800, true, true}),
                         [](const auto& p) { return nameOf(p.param); });

// --- the library's sidebar (qt/docs/features/library.md, "The sidebar") ---

// A wide window: the sidebar beside the grid, there by itself; hidden or shown by
// hand it stays so. A section shows its page, a folder opens in the grid, and the tree follows the grid
TEST_F(SidebarTest, besideTheGridInAWideWindow) {
    start();
    resize(1700, 950);
    QQuickItem* side = findItem("librarySidebar");
    ASSERT_NE(side, nullptr);
    EXPECT_TRUE(side->isVisible()) << "there by itself";
    QQuickItem* header = findItem("homeHeader");
    EXPECT_GE(sceneRect(header).left(), sceneRect(side).right() - 1) << "the grid and its header beside it";
    EXPECT_EQ(findItem("sidebarPagesButton", true), nullptr) << "no document, no tabs of one";
    EXPECT_TRUE(findItem("importButton")->isVisible()) << "every action keeps its button";

    click(findItem("sidebarArrow", true));  // (at its edge, as beside a document)
    ASSERT_TRUE(until([&] { return !side->isVisible(); }));
    EXPECT_EQ(findItem("sidebarArrow", true), nullptr) << "over the cards it would take their taps";
    EXPECT_LE(sceneRect(header).left(), 1) << "the grid takes its room";
    resize(1500, 950);
    resize(1700, 950);
    EXPECT_FALSE(side->isVisible()) << "hidden by hand: it stays so";
    click(findItem("librarySidebarButton"));
    ASSERT_TRUE(until([&] { return side->isVisible(); }));

    // The sections
    QQuickItem* home = findItem("homeView");
    click(findUnder(side, "recentPageButton", true));
    EXPECT_EQ(home->property("page").toInt(), 1);
    EXPECT_TRUE(findItem("sidebarPageTab")->isVisible()) << "the header says which page it is";
    click(findUnder(side, "tagsPageButton", true));
    EXPECT_EQ(home->property("page").toInt(), 4);
    click(findUnder(side, "todosPageButton", true));
    EXPECT_EQ(home->property("page").toInt(), 3);
    EXPECT_EQ(findUnder(side, "stickersSectionRow", true), nullptr) << "no folder Stickers yet";
    EXPECT_TRUE(side->isVisible()) << "beside the grid it stays";

    // A folder opens in the grid; its content is unfolded below it
    click(treeRow(side, "Lectures"));
    EXPECT_EQ(home->property("page").toInt(), 0);
    EXPECT_EQ(library->folder(), "Lectures");
    ASSERT_TRUE(until([&] { return treeRow(side, "Mechanics") != nullptr; }));
    click(treeRow(side, "Mechanics"));
    EXPECT_EQ(library->folder(), "Lectures/Mechanics");
    EXPECT_FALSE(findItem("sidebarPageTab", true)) << "the documents again";
    // The arrow only folds it
    click(findUnder(treeRow(side, "Lectures"), "libraryTreeFold", true));
    ASSERT_TRUE(until([&] { return treeRow(side, "Mechanics") == nullptr; }));
    EXPECT_EQ(library->folder(), "Lectures/Mechanics");
    // The grid moves on: the tree follows
    library->goUp();
    ASSERT_TRUE(until([&] { return treeRow(side, "Lectures")->property("current").toBool(); }));
    EXPECT_TRUE(until([&] { return treeRow(side, "Mechanics") != nullptr; }));

    // The special folders: a row each once there is one
    fs::create_directories(root / "Stickers");
    library->refresh();
    ASSERT_TRUE(until([&] { return findUnder(side, "stickersSectionRow", true) != nullptr; }));
    click(findUnder(side, "stickersSectionRow", true));
    EXPECT_EQ(library->folder(), "Stickers");

    // A document opens as a tab
    click(treeRow(side, "pages.xopp"));
    ASSERT_TRUE(until([&] { return !controller->homeVisible(); }));
    EXPECT_EQ(controller->tabCount(), 1);
}

// Folders | Files: Files lists every file, in the grid too; a file that is not a document opens with its app
TEST_F(SidebarTest, filesListsEveryFile) {
    start();
    resize(1700, 950);
    QQuickItem* side = findItem("librarySidebar");
    ASSERT_NE(side, nullptr);
    std::ofstream(root / "table.xlsx") << "PK";
    std::ofstream(root / "main.py") << "print(1)\n";
    library->refresh();
    wait(100);
    EXPECT_TRUE(findUnder(side, "librarySidebarFolders", true)->property("active").toBool());
    EXPECT_EQ(treeRow(side, "table.xlsx"), nullptr);
    const int before = library->rowCount();
    click(findUnder(side, "librarySidebarFiles", true));
    ASSERT_TRUE(until([&] { return treeRow(side, "table.xlsx") && treeRow(side, "main.py"); }));
    EXPECT_EQ(library->rowCount(), before + 2) << "the grid shows the same";
    EXPECT_TRUE(treeRow(side, "table.xlsx")->property("foreign").toBool()) << "greyed";
    EXPECT_FALSE(treeRow(side, "main.py")->property("foreign").toBool());
    // The kinds of files are those of Folders: not to be chosen now, with the reason
    click(findItem("showButton"));
    ASSERT_TRUE(waitOpened(find("showPopup"), true));
    EXPECT_FALSE(findInScene("showPdfs")->isEnabled());
    EXPECT_TRUE(findInScene("showAllFilesNote")->isVisible());
    QTest::keyClick(window, Qt::Key_Escape);
    ASSERT_TRUE(waitOpened(find("showPopup"), false));

    struct FakeApps: xqt::SystemApps {
        QStringList opened;
        bool openWithSystemApp(const QString& path) override {
            opened << path;
            return true;
        }
    } apps;
    xqt::SystemApps::setInstance(&apps);
    click(treeRow(side, "table.xlsx"));
    xqt::SystemApps::setInstance(nullptr);
    EXPECT_EQ(apps.opened, QStringList{QString::fromStdString((root / "table.xlsx").string())});
    EXPECT_EQ(controller->tabCount(), 0) << "no tab for it";

    click(findUnder(side, "librarySidebarFolders", true));
    ASSERT_TRUE(until([&] { return treeRow(side, "table.xlsx") == nullptr; }));
    EXPECT_EQ(library->rowCount(), before);
}

// A tablet held sideways has room beside the grid: hidden there, a finger from the left edge brings it back, and it stays
TEST_F(SidebarTest, theSwipeLeavesItBesideTheGridOnAWideTablet) {
    start();
    touch(true);
    resize(1280, 800);
    ASSERT_TRUE(until([&] { return findItem("librarySidebar", true) != nullptr; })) << "there by itself";
    QQuickItem* side = findItem("librarySidebar");
    click(findItem("librarySidebarButton"));
    ASSERT_TRUE(until([&] { return !side->isVisible(); }));
    swipeIn(240);
    ASSERT_TRUE(until([&] { return side->isVisible() && window->property("sidebarShown").toBool(); }));
    EXPECT_NEAR(findItem("homeHeader")->width(), 1280 - side->width(), 1);
    click(treeRow(side, "Lectures"));
    wait(250);
    EXPECT_TRUE(side->isVisible()) << "it stays";
    click(findItem("librarySidebarButton"));
    EXPECT_TRUE(until([&] { return !side->isVisible(); }));
}

// A phone and a portrait tablet: a drawer over the grid, closed by default; what is chosen closes it, so do the dimmed
// grid, Esc and Back; a finger from the left edge pulls it in
TEST_F(SidebarTest, aDrawerWithoutRoom) {
    start();
    touch(true);
    for (const QSize size: {QSize(360, 800), QSize(412, 915), QSize(768, 1024)}) {
        resize(size.width(), size.height());
        const std::string at = std::to_string(size.width());
        QQuickItem* home = findItem("homeView");
        QQuickItem* sidebar = findItem("sidebar");
        QQuickItem* side = nullptr;  // (made when it is first opened)
        EXPECT_FALSE(sidebar->isVisible()) << at << ": closed by default";
        const double grid = findItem("homeHeader")->width();
        auto opened = [&] {
            side = findItem("librarySidebar", true);
            return side && sidebar->x() >= 0 && window->property("sidebarShown").toBool();
        };
        auto closed = [&] { return !sidebar->isVisible(); };
        auto open = [&] {
            click(findItem("librarySidebarButton"));
            return until(opened);
        };
        ASSERT_TRUE(open()) << at;
        EXPECT_EQ(findItem("homeHeader")->width(), grid) << at << ": over the grid, which keeps its width";
        EXPECT_LE(side->width(), size.width() * 0.86) << at;
        EXPECT_GE(findUnder(side, "recentPageButton", true)->height(), 48) << at << ": rows for a finger";

        click(findUnder(side, "recentPageButton", true));
        EXPECT_TRUE(until(closed)) << at << ": closed by what was chosen";
        EXPECT_EQ(home->property("page").toInt(), 1);
        EXPECT_LE(sceneRect(findItem("homeSettingsButton")).right(), size.width()) << at << ": the header holds its buttons";

        ASSERT_TRUE(open());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, QPoint(size.width() - 20, size.height() / 2));
        EXPECT_TRUE(until(closed)) << at << ": closed by a tap beside it";
        EXPECT_EQ(home->property("page").toInt(), 1) << "which does nothing else";

        ASSERT_TRUE(open());
        QTest::keyClick(window, Qt::Key_Escape);
        EXPECT_TRUE(until(closed)) << at << ": Esc";
        ASSERT_TRUE(open());
        QTest::keyClick(window, Qt::Key_Back);
        EXPECT_TRUE(until(closed)) << at << ": Back";

        // Unfolding a folder leaves it open; opening one closes it
        ASSERT_TRUE(open());
        if (treeRow(side, "Mechanics")) {  // (unfolded at the width before)
            click(findUnder(treeRow(side, "Lectures"), "libraryTreeFold", true));
            ASSERT_TRUE(until([&] { return treeRow(side, "Mechanics") == nullptr; })) << at;
        }
        click(findUnder(treeRow(side, "Lectures"), "libraryTreeFold", true));
        ASSERT_TRUE(until([&] { return treeRow(side, "Mechanics") != nullptr; })) << at;
        EXPECT_TRUE(opened()) << at;
        click(treeRow(side, "Mechanics"));
        EXPECT_TRUE(until(closed)) << at;
        EXPECT_EQ(home->property("page").toInt(), 0);
        EXPECT_EQ(library->folder(), "Lectures/Mechanics");
        library->setFolder("");
        QMetaObject::invokeMethod(window, "requestActivate");

        // The swipe: let go past a third it opens, before it closes again
        swipeIn(60);
        wait(250);
        EXPECT_FALSE(sidebar->isVisible()) << at << ": pulled in a little and let go";
        swipeIn(240);
        EXPECT_TRUE(until(opened)) << at << ": pulled in";
        QTest::keyClick(window, Qt::Key_Escape);
        EXPECT_TRUE(until(closed)) << at;
    }
}

// Beside a document the page sidebar's Library tab shows the same: a folder unfolds there and the page stays, its end
// goes to the library tab at that folder, a document opens as a tab
TEST_F(SidebarTest, theLibraryBesideADocument) {
    start();
    touch(true);
    const QString open = QString::fromStdString((root / "Lectures" / "Mechanics" / "Week 01.xopp").string());
    ASSERT_TRUE(controller->openPath(open));
    auto* finger = QTest::createTouchDevice(QInputDevice::DeviceType::TouchScreen);
    for (const QSize size: {QSize(1500, 950), QSize(768, 1024), QSize(412, 915)}) {
        resize(size.width(), size.height());
        const std::string at = std::to_string(size.width());
        controller->setHomeVisible(false);
        ASSERT_TRUE(controller->openPath(open));
        wait(100);
        QQuickItem* sidebar = findItem("sidebar");
        const bool drawer = size.width() < 1000;
        auto show = [&] {
            QMetaObject::invokeMethod(window, "showSidebar", Q_ARG(QVariant, true));
            return until([&] { return sidebar->isVisible() && sidebar->x() >= 0; });
        };
        auto put = [&] { return !drawer || until([&] { return !sidebar->isVisible(); }); };
        ASSERT_TRUE(show()) << at;
        click(findUnder(sidebar, "sidebarLibraryButton", true));
        QQuickItem* side = nullptr;
        ASSERT_TRUE(until([&] { return (side = findUnder(sidebar, "librarySidebar", true)) != nullptr; })) << at;
        ASSERT_TRUE(until([&] { return treeRow(side, "Week 01.xopp") != nullptr; })) << at;
        EXPECT_TRUE(treeRow(side, "Week 01.xopp")->property("current").toBool()) << at << ": the open one is marked";

        // A folder folds and unfolds; the page stays, the grid's folder too
        library->setFolder("Projects");
        click(treeRow(side, "Mechanics"));
        ASSERT_TRUE(until([&] { return treeRow(side, "Week 01.xopp") == nullptr; })) << at;
        click(treeRow(side, "Mechanics"));
        ASSERT_TRUE(until([&] { return treeRow(side, "Week 01.xopp") != nullptr; })) << at;
        EXPECT_FALSE(controller->homeVisible()) << at;
        EXPECT_TRUE(sidebar->isVisible()) << at;
        EXPECT_EQ(library->folder(), "Projects") << at;

        // A document: a tab, and the drawer goes
        click(treeRow(side, "pages.xopp"));
        EXPECT_FALSE(controller->homeVisible());
        EXPECT_EQ(controller->tabCount(), 2) << at;
        EXPECT_TRUE(controller->documentFile().endsWith("/pages.xopp")) << at;
        EXPECT_TRUE(put()) << at << ": the drawer closes";

        // Open in library: the library tab at that folder
        ASSERT_TRUE(show()) << at;
        ASSERT_TRUE(until([&] { return treeRow(side, "pages.xopp")->property("current").toBool(); })) << at;
        QQuickItem* leave = findUnder(treeRow(side, "Mechanics"), "libraryTreeOpen", true);
        ASSERT_NE(leave, nullptr) << at;
        EXPECT_LE(leave->width(), 40) << at << ": an icon, the names have the room";
        // A finger held on it: what it does, without doing it
        const QPoint on = sceneRect(leave).center().toPoint();
        QTest::touchEvent(window, finger).press(0, on);
        QObject* tip = nullptr;
        ASSERT_TRUE(until([&] { return (tip = leave->findChild<QObject*>("libraryTreeOpenHeld")) != nullptr; })) << at;
        EXPECT_EQ(tip->property("text").toString(), "Open in library") << at;
        QTest::touchEvent(window, finger).release(0, on);
        ASSERT_TRUE(until([&] { return !leave->property("held").toBool(); })) << at;
        wait(50);
        EXPECT_FALSE(controller->homeVisible()) << at << ": only asked for its name";
        click(leave);
        EXPECT_TRUE(controller->homeVisible()) << at;
        EXPECT_EQ(library->folder(), "Lectures/Mechanics") << at;

        // A section: its page in the library tab
        controller->setHomeVisible(false);
        ASSERT_TRUE(show()) << at;
        click(findUnder(side, "todosPageButton", true));
        EXPECT_TRUE(controller->homeVisible()) << at;
        EXPECT_EQ(findItem("homeView")->property("page").toInt(), 3) << at;
        controller->setHomeVisible(false);
        EXPECT_TRUE(put()) << at;
    }
    // The menu of the libraries works from here too: its dialogs are the home screen's
    resize(1500, 950);
    QQuickItem* side = findUnder(findItem("sidebar"), "librarySidebar", true);
    ASSERT_NE(side, nullptr);
    click(findUnder(side, "libraryMenuButton", true));
    QObject* menu = side->findChild<QObject*>("libraryMenu");
    ASSERT_TRUE(waitOpened(menu, true));
    EXPECT_FALSE(menu->findChild<QObject*>("shareThisFolderItem")->property("offered").toBool())
            << "the grid's folder is not in sight";
    QMetaObject::invokeMethod(menu->findChild<QObject*>("shareLibraryItem"), "triggered");
    ASSERT_TRUE(waitOpened(find("shareZipDialog"), true));
    EXPECT_FALSE(controller->homeVisible());
    QMetaObject::invokeMethod(find("shareZipDialog"), "close");
    ASSERT_TRUE(waitOpened(find("shareZipDialog"), false));
}

// Deep folders and long names: a name takes more lines instead of losing its middle, without the .xopp; what is still cut
// shows whole, with its folder, while a finger is held on it (and that does not open it)
TEST_F(SidebarTest, longNamesInDeepFoldersAreReadable) {
    const fs::path deep = root / "Lectures" / "2026 Winter" / "Engineering Mechanics III" / "Exercises";
    fs::create_directories(deep);
    const std::string open = "Sheet 07 - Lagrange equations of the second kind.xopp";
    const std::string other = "Sheet 08 - Lagrange equations with constraints.xopp";
    const std::string longest =
            "Sheet 09 - Lagrange equations with constraints, corrected after the lecture on Tuesday, with the "
            "solutions of all groups and the drawings, version 2.xopp";
    for (const std::string& n: {open, other, longest}) {
        fs::copy_file(fs::path(GET_TESTFILE(u8"load/strokes.xopp")), deep / n);
    }
    start();
    auto* finger = QTest::createTouchDevice(QInputDevice::DeviceType::TouchScreen);
    for (const Window& w: {Window{1440, 1000, false, false}, Window{1280, 1000, true, false},
                           Window{800, 1200, true, false}, Window{412, 915, true, false}}) {
        const std::string at = nameOf(w);
        touch(w.touch);
        resize(w.width, w.height);
        ASSERT_TRUE(controller->openPath(QString::fromStdString((deep / open).string())));
        controller->setHomeVisible(false);
        QQuickItem* sidebar = findItem("sidebar");
        QMetaObject::invokeMethod(window, "showSidebar", Q_ARG(QVariant, true));
        ASSERT_TRUE(until([&] { return sidebar->isVisible() && sidebar->x() >= 0; })) << at;
        EXPECT_GE(sidebar->width(), 256) << at;
        click(findUnder(sidebar, "sidebarLibraryButton", true));
        ASSERT_TRUE(until([&] { return treeRow(sidebar, open.c_str()) != nullptr; })) << at;
        wait(100);
        QQuickItem* tree = findUnder(sidebar, "libraryTree", true);
        ASSERT_NE(tree, nullptr);
        QQuickItem* marked = treeRow(sidebar, open.c_str());
        EXPECT_TRUE(sceneRect(tree).adjusted(0, -1, 0, 1).contains(sceneRect(marked))) << at << ": the open one is in sight";
        for (const std::string& n: {open, other}) {
            QQuickItem* row = treeRow(sidebar, n.c_str());
            if (!row) {
                continue;  // (scrolled out)
            }
            QQuickItem* label = findUnder(row, "libraryTreeName");
            EXPECT_FALSE(label->property("truncated").toBool()) << at << ": " << n;
            EXPECT_FALSE(label->property("text").toString().contains(".xopp")) << at;
            EXPECT_GE(row->height(), label->height()) << at << ": " << n;
        }

        // Held: the whole name and its folder; let go, it is not opened
        QMetaObject::invokeMethod(tree, "positionViewAtEnd");
        wait(100);
        QQuickItem* row = treeRow(sidebar, longest.c_str());
        ASSERT_NE(row, nullptr) << at;
        EXPECT_TRUE(findUnder(row, "libraryTreeName")->property("truncated").toBool()) << at;
        if (w.touch) {
            const QPoint p = sceneRect(row).center().toPoint();
            QTest::touchEvent(window, finger).press(0, p);
            QObject* tip = nullptr;
            ASSERT_TRUE(until([&] { return (tip = row->findChild<QObject*>("libraryTreeHeld")) != nullptr; })) << at;
            EXPECT_EQ(tip->property("text").toString(),
                      QString::fromStdString(longest) +
                              QString::fromUtf8("\nLectures › 2026 Winter › Engineering Mechanics III › Exercises"));
            QTest::touchEvent(window, finger).release(0, p);
            EXPECT_TRUE(until([&] { return !row->property("held").toBool(); })) << at;
            wait(50);
            EXPECT_TRUE(controller->documentFile().endsWith(QString::fromStdString(open))) << at << ": only looked at";
        }
        QMetaObject::invokeMethod(window, "showSidebar", Q_ARG(QVariant, false));
        QMetaObject::invokeMethod(controller->settingsModel(), "resetLayoutChoices");
    }
}

// A tab that comes or goes (the first bookmark, a recording) does not make the other tabs' buttons anew
TEST_F(SidebarTest, aTabMoreLeavesTheOtherButtonsAsTheyAre) {
    ASSERT_NO_FATAL_FAILURE(start());
    ASSERT_NO_FATAL_FAILURE(openDocument());
    resize(1440, 900);
    QMetaObject::invokeMethod(window, "showSidebar", Q_ARG(QVariant, true));
    ASSERT_TRUE(until([&] { return findItem("sidebarContentsButton", true) != nullptr; })) << "it has a bookmark";
    QQuickItem* pages = findItem("sidebarPagesButton", true);
    ASSERT_NE(pages, nullptr);
    controller->toggleBookmark(0);
    ASSERT_TRUE(until([&] { return findItem("sidebarContentsButton", true) == nullptr; }));
    controller->toggleBookmark(0);
    ASSERT_TRUE(until([&] { return findItem("sidebarContentsButton", true) != nullptr; }));
    EXPECT_EQ(findItem("sidebarPagesButton", true), pages) << "a finger on it goes on pressing it";
}

// The document sidebar's width: the arrow dragged with a finger, the edge with the mouse; remembered per size class, let
// go near the width it has by itself it is that one again. A tap on the arrow still closes it, and nothing is drawn
TEST_F(SidebarTest, theDocumentSidebarsWidthIsDraggedAndRememberedPerClass) {
    start();
    ASSERT_NO_FATAL_FAILURE(openDocument());
    touch(false);
    resize(1440, 900);
    auto* sidebar = findItem("sidebar");
    auto* arrow = findItem("sidebarArrow");
    auto* edge = findItem("sidebarEdge");
    auto* canvas = findItem("canvas");
    ASSERT_NE(edge, nullptr);
    auto choice = [&] {
        QVariant chosen;
        QMetaObject::invokeMethod(window, "layoutChoice", Q_RETURN_ARG(QVariant, chosen), Q_ARG(QVariant, "sidebarWidth"));
        return chosen.toString();
    };
    auto* layer = controller->tabManager().currentSession()->getDocument()->getPage(0)->getSelectedLayer();
    const size_t elements = layer->getElements().size();
    auto dragEdge = [&](int by) {
        const QPoint from = edge->mapToScene(QPointF(edge->width() / 2, 100)).toPoint();
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, from);
        for (int i = 1; i <= 8; ++i) {
            QTest::mouseMove(window, from + QPoint(by * i / 8, 0));
            wait(5);
        }
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, from + QPoint(by, 0));
        wait(60);
    };
    auto* finger = QTest::createTouchDevice(QInputDevice::DeviceType::TouchScreen);
    auto dragArrow = [&](int by) {
        const QPoint from = arrow->mapToScene(QPointF(10, arrow->height() / 2)).toPoint();
        QTest::touchEvent(window, finger).press(0, from);
        for (int i = 1; i <= 8; ++i) {
            QTest::touchEvent(window, finger).move(0, from + QPoint(by * i / 8, 0));
            wait(5);
        }
        QTest::touchEvent(window, finger).release(0, from + QPoint(by, 0));
        wait(60);
    };

    // Beside the page, with the mouse
    ASSERT_TRUE(sidebar->isVisible());
    EXPECT_NEAR(sidebar->width(), 256, 1);
    const QPoint over = edge->mapToScene(QPointF(edge->width() / 2, 100)).toPoint();
    for (int dx: {-1, 0, 1}) {
        QTest::mouseMove(window, over + QPoint(dx, 0));
        wait(10);
    }
    EXPECT_NEAR(sidebar->width(), 256, 1) << "only pointed at";
    dragEdge(100);
    EXPECT_NEAR(sidebar->width(), 356, 2);
    EXPECT_NEAR(sceneRect(canvas).left(), sceneRect(sidebar).right(), 1) << "the page beside it";
    EXPECT_EQ(choice().toInt(), std::lround(sidebar->width())) << "remembered";
    dragEdge(900);
    EXPECT_NEAR(sidebar->width(), 520, 1) << "no wider";
    dragEdge(-900);
    EXPECT_NEAR(sidebar->width(), 200, 1) << "no narrower";
    dragEdge(53);
    EXPECT_NEAR(sidebar->width(), 256, 1) << "near its own width: that one";
    EXPECT_EQ(choice(), "") << "and nothing is remembered";
    dragEdge(60);
    const double wide = sidebar->width();

    // A tablet upright: its own width, dragged at the arrow with a finger; a tap on it still closes the drawer
    touch(true);
    resize(800, 1200);
    QMetaObject::invokeMethod(window, "showSidebar", Q_ARG(QVariant, true));
    ASSERT_TRUE(until([&] { return window->property("drawerSlide").toDouble() >= 1.0; }));
    EXPECT_NEAR(sidebar->width(), 320, 1);
    dragArrow(120);
    EXPECT_TRUE(window->property("sidebarShown").toBool()) << "dragged, not tapped";
    EXPECT_NEAR(sidebar->width(), 440, 3);
    const double drawer = sidebar->width();
    // A finger on the edge beside the arrow is not taken for the sidebar's width
    const QPoint beside = edge->mapToScene(QPointF(edge->width() / 2, 60)).toPoint();
    QTest::touchEvent(window, finger).press(0, beside);
    QTest::touchEvent(window, finger).move(0, beside + QPoint(40, 0));
    QTest::touchEvent(window, finger).release(0, beside + QPoint(40, 0));
    wait(60);
    EXPECT_NEAR(sidebar->width(), drawer, 1);
    if (!window->property("sidebarShown").toBool()) {  // (it may have been a tap on the dimmed page)
        QMetaObject::invokeMethod(window, "showSidebar", Q_ARG(QVariant, true));
        ASSERT_TRUE(until([&] { return window->property("drawerSlide").toDouble() >= 1.0; }));
    }
    click(arrow);
    EXPECT_TRUE(until([&] { return !sidebar->isVisible(); })) << "a tap closes it";

    // A phone: nearly the whole width, not dragged
    resize(412, 915);
    QMetaObject::invokeMethod(window, "showSidebar", Q_ARG(QVariant, true));
    ASSERT_TRUE(until([&] { return window->property("drawerSlide").toDouble() >= 1.0; }));
    EXPECT_FALSE(edge->isVisible());
    dragArrow(-100);
    EXPECT_NEAR(sidebar->width(), 350, 1);
    QMetaObject::invokeMethod(window, "showSidebar", Q_ARG(QVariant, false));

    // Back: each its own
    resize(800, 1200);
    QMetaObject::invokeMethod(window, "showSidebar", Q_ARG(QVariant, true));
    EXPECT_NEAR(sidebar->width(), drawer, 1);
    touch(false);
    resize(1440, 900);
    EXPECT_NEAR(sidebar->width(), wide, 1);
    EXPECT_EQ(layer->getElements().size(), elements) << "nothing drawn";
}

// One sidebar for the library and the documents: as wide and as open in both, and the tree of folders stays as it was
TEST_F(SidebarTest, theSameInTheLibraryAndBesideADocument) {
    start();
    resize(1440, 900);
    QQuickItem* sidebar = findItem("sidebar");
    ASSERT_TRUE(until([&] { return treeRow(sidebar, "Lectures") != nullptr; }));
    QQuickItem* side = findItem("librarySidebar", true);
    const double byItself = sidebar->width();

    // Its width is dragged in the library as beside a page
    QQuickItem* edge = findItem("sidebarEdge", true);
    ASSERT_NE(edge, nullptr);
    const QPoint from = edge->mapToScene(QPointF(edge->width() / 2, 500)).toPoint();
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, from);
    for (int i = 1; i <= 8; ++i) {
        QTest::mouseMove(window, from + QPoint(80 * i / 8, 0));
        wait(5);
    }
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, from + QPoint(80, 0));
    wait(60);
    EXPECT_NEAR(sidebar->width(), byItself + 80, 2);
    EXPECT_NEAR(sceneRect(findItem("homeHeader")).left(), sceneRect(sidebar).right(), 1) << "the cards beside it";
    const QRectF place = sceneRect(sidebar);

    // A document opened from the tree: the same sidebar at the same place, the tree still there, the document marked
    click(findUnder(treeRow(side, "Lectures"), "libraryTreeFold", true));
    ASSERT_TRUE(until([&] { return treeRow(side, "Mechanics") != nullptr; }));
    click(treeRow(side, "pages.xopp"));
    ASSERT_TRUE(until([&] { return !controller->homeVisible(); }));
    EXPECT_EQ(sceneRect(sidebar), place);
    ASSERT_TRUE(until([&] { return findItem("sidebarPagesButton", true) != nullptr; })) << "now with the document's tabs";
    EXPECT_EQ(findItem("librarySidebar", true), side);
    EXPECT_NE(treeRow(side, "Mechanics"), nullptr) << "still unfolded";
    EXPECT_TRUE(until([&] { return treeRow(side, "pages.xopp")->property("current").toBool(); }));

    // A document's tab is kept while the library is shown
    click(findItem("sidebarLayersButton", true));
    controller->setHomeVisible(true);
    ASSERT_TRUE(until([&] { return side->isVisible(); }));
    EXPECT_EQ(findItem("sidebarLayersButton", true), nullptr);
    EXPECT_NE(treeRow(side, "Mechanics"), nullptr) << "still unfolded";
    controller->setHomeVisible(false);
    EXPECT_TRUE(until([&] { return !side->isVisible(); }));
    EXPECT_EQ(sidebar->property("mode").toString(), "layers");

    // Closed beside the document, it is closed in the library, and opened there it is open here
    click(findItem("sidebarArrow", true));
    ASSERT_TRUE(until([&] { return !sidebar->isVisible(); }));
    controller->setHomeVisible(true);
    wait(100);
    EXPECT_FALSE(sidebar->isVisible());
    EXPECT_LE(sceneRect(findItem("homeHeader")).left(), 1);
    click(findItem("librarySidebarButton", true));
    ASSERT_TRUE(until([&] { return side->isVisible(); }));
    controller->setHomeVisible(false);
    wait(100);
    EXPECT_TRUE(sidebar->isVisible());
    EXPECT_EQ(sceneRect(sidebar), place);
}

// Kept open beside a page on a phone or an upright tablet, it leaves the library's cards their room: a drawer there
TEST_F(SidebarTest, keptBesideAPageItLeavesTheCardsTheirRoom) {
    start();
    ASSERT_NO_FATAL_FAILURE(openDocument());
    touch(true);
    resize(412, 915);
    QQuickItem* sidebar = findItem("sidebar");
    QMetaObject::invokeMethod(window, "chooseLayout", Q_ARG(QVariant, "sidebar"), Q_ARG(QVariant, "shown"));
    ASSERT_TRUE(until([&] { return sidebar->isVisible(); }));
    controller->setHomeVisible(true);
    ASSERT_TRUE(until([&] { return !sidebar->isVisible(); }));
    EXPECT_NEAR(findItem("homeHeader")->width(), 412, 1);
    ASSERT_NE(inLibrarySidebar("recentPageButton"), nullptr);
    EXPECT_NEAR(findItem("homeHeader")->width(), 412, 1) << "over the cards";
    EXPECT_EQ(findItem("sidebarPin", true), nullptr) << "not to be kept here";
    // Going to the document takes the drawer away; there it is beside the page
    controller->setHomeVisible(false);
    ASSERT_TRUE(until([&] { return sidebar->isVisible() && sidebar->x() >= 0; }));
    EXPECT_NEAR(sceneRect(findItem("canvas")).left(), sceneRect(sidebar).right(), 1);
}
