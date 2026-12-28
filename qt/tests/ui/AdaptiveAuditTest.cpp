/*
 * xournal-qt: the UI audit of window sizes (qt/docs/testing/README.md, "Looking at the UI"). Opt-in, not a test that
 * passes or fails:
 *   XQT_UI_AUDIT=<folder> ./xqt-ui-tests --gtest_filter='AdaptiveAudit*'   (about 20 minutes for all sizes)
 *   (XQT_UI_AUDIT_SIZES=412x915,1280x800 limits the sizes, XQT_UI_AUDIT_SCREENS=doc,moreMenu the screens)
 * For each window size it walks the screens (library and its pages, document with the page sidebar and its tabs, the ⋮
 * menu, tab overview, settings, Markdown with its format bar, the reference split, full-screen and presentation chrome
 * in the window, dialogs), saves a picture of each and writes a line per screen to <folder>/report.tsv: what lies
 * outside the window, which buttons are hidden in a scrolled area, buttons smaller than a finger, and how tall the open
 * menu is.
 *
 * @license GNU GPLv2 or later
 */
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTest>
#include <gtest/gtest.h>

#include "shell/HitPages.h"
#include "shell/MdSnippets.h"
#include "shell/PageSketches.h"
#include "shell/DocumentCovers.h"
#include "shell/RecentFiles.h"
#include "shell/ReferenceMode.h"
#include "shell/Thumbnails.h"

#include "AppController.h"
#include "UiFixture.h"
#include "LayoutWalk.h"
#include "config-test.h"
#include "support/Ogg.h"
#include "support/TestSupport.h"

namespace fs = std::filesystem;
using xqt::test::writeFile;
using xqt::test::writeOgg;

namespace {
using Size = xqt::uitest::WindowSize;
using xqt::uitest::labelOf;

class AdaptiveAuditTest: public xqt::test::UiFixture {
protected:
    void SetUp() override {}  // (openWindow makes a controller and a window for each size)
    /// A new window of this size, with a library of a few documents (each size starts afresh)
    void openWindow(const Size& s) {
        size = s;
        QDir().mkpath(folder);
        tmpDir = std::make_unique<QTemporaryDir>();
        ASSERT_TRUE(tmpDir->isValid());
        root = fs::path(tmpDir->path().toStdString());
        fs::create_directories(root / "Physics");
        fs::create_directories(root / "Physics" / "Semester 3 (winter)" / "Quantum mechanics" / "Exercise sheets");
        fs::create_directories(root / "Seminar with a rather long folder name");
        const fs::path pdf = fs::path(GET_TESTFILE(u8"packaged_xopp/pdfBackground/old.xopp.bg.pdf"));
        fs::copy_file(pdf, root / "Physics" / "sheet.pdf");
        fs::copy_file(pdf, root / "lecture.pdf");
        fs::copy_file(pdf, root / "A lecture with a very long title about Kalman filters and control.pdf");
        fs::copy_file(fs::path(GET_TESTFILE(u8"load/strokes.xopp")), root / "notes.xopp");
        fs::copy_file(fs::path(GET_TESTFILE(u8"load/pages.xopp")), root / "pages.xopp");
        fs::copy_file(fs::path(GET_TESTFILE(u8"load/pages.xopp.bg_1.png")), root / "pages.xopp.bg_1.png");
        std::string text = "# Lecture 3\n\n## Kalman filter\n\nThe **prediction** step, then the *update*.\n\n";
        for (int i = 0; i < 30; ++i) {
            text += "Paragraph " + std::to_string(i) + " about the prediction step of the filter.\n\n";
        }
        std::ofstream(root / "kalman.md") << text;
        fillTodosAndMemos();

        makeController();
        controller->setLibraryRoot(root);
        qobject_cast<xqt::RecentFiles*>(controller->recentModel())->clear();
        ASSERT_NO_FATAL_FAILURE(loadWindow());
        window->resize(s.w, s.h);  // (before anything is shown: the bindings on the width see the size first)
        wait(300);
    }
    /// The library's to-do lists (one linked to talk.xopp), memos in two folders, and a document with recordings
    void fillTodosAndMemos() {
        writeFile(root / "To-dos" / "To-dos.md",
                  "- [ ] buy ink\n- [x] send the slides\n- [ ] solve sheet 3 \U0001F4C5 2026-01-12 [talk](../talk.xopp)\n\n"
                  "## Physics\n\n- [ ] read the long chapter about Kalman filters again and write the questions down "
                  "[kalman](../kalman.md) [talk](../talk.xopp)\n  - [ ] the figures\n\n## Empty\n");
        writeFile(root / "Physics" / "To-dos" / "To-dos.md", "- [ ] book the lab\n");
        writeFile(root / "tasks.md", "# Tasks #lab\n\n- [ ] todo: call the lab\n- [ ] todo: order the parts #lab/orders\n");
        writeOgg(root / "Memos" / "2026-12-26 09.00.ogg", 4);
        writeOgg(root / "Memos" / "An idea about the long derivation in chapter 4.ogg", 2);
        writeFile(root / "Memos" / "2026-12-26 09.00.md", "about the lab [kalman](../kalman.md) [talk](../talk.xopp)\n");
        writeOgg(root / "Physics" / "Memos" / "2026-12-25 10.30.ogg", 1);
        writeOgg(root / "talk.audio" / "2026-10-04_14-03-22.ogg", 3);
        const std::string page = "<page width=\"595\" height=\"842\" xqt-audio=\"2026-10-04_14-03-22.ogg\">"
                                 "<background type=\"solid\" color=\"#ffffffff\" style=\"lined\"/><layer/></page>";
        writeFile(root / "talk.xopp", "<?xml version=\"1.0\"?><xournal creator=\"test\" fileversion=\"4\">" + page + page +
                                              "</xournal>");
    }
    /// An object of a QML type (for those without an objectName)
    QObject* findType(const char* type) const {
        for (QObject* o: window->findChildren<QObject*>()) {
            if (QString::fromLatin1(o->metaObject()->className()).startsWith(QLatin1String(type) + "_QML")) {
                return o;
            }
        }
        return nullptr;
    }
    bool wanted(const char* screen) const {
        const QString only = qEnvironmentVariable("XQT_UI_AUDIT_SCREENS");
        return only.isEmpty() || only.split(',').contains(screen);
    }
    void closePopups() {
        for (int i = 0; i < 3; ++i) {
            QTest::keyClick(window, Qt::Key_Escape);
            wait(60);
        }
        wait(250);
    }

    /// The picture, and what is wrong with the layout: a line of report.tsv
    void shot(const char* screen, const QString& extra = {}) {
        wait(450);
        const Size s = size;
        const QString name = QString("%1-%2x%3-%4").arg(screen).arg(s.w).arg(s.h).arg(s.label);
        const QImage picture = window->grabWindow();
        picture.save(folder + '/' + name + ".png");

        const xqt::uitest::LayoutFindings f = xqt::uitest::walkLayout(window);
        const QStringList &outside = f.outside, &hidden = f.hidden, &small = f.small;
        const int buttons = f.buttons;

        std::ofstream report((folder + "/report.tsv").toStdString(), std::ios::app);
        const QObject* adaptive = window->property("adaptive").value<QObject*>();
        const QString sizeClass = adaptive ? adaptive->property("sizeClass").toString() : QString();
        report << name.toStdString() << "\t" << screen << "\t" << s.w << "x" << s.h << "\tclass="
               << sizeClass.toStdString() << "\tbuttons=" << buttons
               << "\toutside=" << outside.size() << "\thidden=" << hidden.size() << "\tsmall=" << small.size() << "\t"
               << extra.toStdString() << "\tOUT[" << outside.join(' ').toStdString() << "]\tHIDDEN["
               << hidden.join(' ').toStdString() << "]\tSMALL[" << small.join(' ').toStdString() << "]\n";
        std::cerr << "shot " << name.toStdString() << "\n";
    }
    /// How a menu fits: its height against the window, whether it scrolls
    QString menuFit(QObject* menu) {
        if (!menu) {
            return "menu=none";
        }
        // The phone classes: the menu's entries in the bottom sheet (qt/adaptive-menus)
        QObject* sheet = find("menuSheet");
        if (sheet && sheet->property("opened").toBool() && !menu->property("opened").toBool()) {
            auto* flick = findItem("menuSheetList");
            return QString("sheet h=%1 content=%2 y=%3 w=%4 scrolls=%5")
                    .arg(sheet->property("height").toDouble())
                    .arg(flick ? flick->property("contentHeight").toDouble() : -1)
                    .arg(sheet->property("y").toDouble())
                    .arg(sheet->property("width").toDouble())
                    .arg(flick ? flick->property("interactive").toBool() : false);
        }
        auto* list = menu->property("contentItem").value<QQuickItem*>();
        const double contentH = list ? list->property("contentHeight").toDouble() : -1;
        return QString("menu h=%1 content=%2 y=%3 x=%4 w=%5 scrolls=%6 opened=%7")
                .arg(menu->property("height").toDouble())
                .arg(contentH)
                .arg(menu->property("y").toDouble())
                .arg(menu->property("x").toDouble())
                .arg(menu->property("width").toDouble())
                .arg(list ? list->property("interactive").toBool() : false)
                .arg(menu->property("opened").toBool());
    }
    /// The tool bar's buttons: how many show without scrolling it, and which do not
    QString toolbarFit() {
        auto* row = findItem("topBarTools");  // (the top bar's items, qt/top-bar)
        if (!row || !row->isVisible()) {
            return "toolbar=hidden";
        }
        QQuickItem* flick = row->parentItem();
        while (flick && !flick->inherits("QQuickFlickable")) {
            flick = flick->parentItem();
        }
        const QRectF view = flick ? flick->mapRectToScene(QRectF(0, 0, flick->width(), flick->height())) : QRectF();
        int shown = 0, all = 0;
        QStringList off;
        for (QQuickItem* c: row->childItems()) {
            if (!c->isVisible() || c->width() < 20) {
                continue;  // (a divider)
            }
            ++all;
            const QRectF r = c->mapRectToScene(QRectF(0, 0, c->width(), c->height()));
            if (view.contains(r.center()) && QRectF(0, 0, window->width(), window->height()).contains(r.center())) {
                ++shown;
            } else {
                off << labelOf(c);
            }
        }
        return QString("toolbar %1/%2 shown; row=%3x%4 view=%5x%6; off: %7")
                .arg(shown)
                .arg(all)
                .arg(int(row->implicitWidth()))
                .arg(int(row->implicitHeight()))
                .arg(int(view.width()))
                .arg(int(view.height()))
                .arg(off.join(','));
    }
    void walk();
    QString path(const char* name) const { return QString::fromStdString((root / name).string()); }

    QString folder = qEnvironmentVariable("XQT_UI_AUDIT");
    Size size{};
    std::unique_ptr<QTemporaryDir> tmpDir;
    fs::path root;
};
}  // namespace

void AdaptiveAuditTest::walk() {
    const Size s = size;
    // The library (home screen) as the window starts
    if (wanted("home")) {
        shot("home", QString("sidebarDefault=%1").arg(window->property("sidebarShown").toBool()));
    }
    if (wanted("libraryMenu")) {
        if (auto* b = inLibrarySidebar("libraryMenuButton")) {
            QMetaObject::invokeMethod(b, "clicked");
            wait(350);
            shot("libraryMenu", menuFit(find("libraryMenu")));
            closePopups();
        }
    }
    // Everything selected: the selection bar instead of the header
    if (wanted("homeSelection")) {
        QMetaObject::invokeMethod(controller->libraryModel(), "selectAll");
        wait(300);
        shot("homeSelection");
        QMetaObject::invokeMethod(controller->libraryModel(), "clearSelection");
        wait(200);
    }
    // The library's sidebar where it is a drawer, and the pages it leads to
    if (wanted("librarySidebar") && inLibrarySidebar("libraryTree")) {
        shot("librarySidebar");
        closePopups();
    }
    for (const auto& [name, section]: {std::pair("recent", "recentPageButton"), std::pair("tags", "tagsPageButton"),
                                       std::pair("todos", "todosPageButton"), std::pair("memos", "memosPageButton")}) {
        if (wanted(name)) {
            QMetaObject::invokeMethod(inLibrarySidebar(section), "clicked");
            shot(name);
            if (auto* list = findItem("todosList"); list && name == std::string("todos")) {
                QMetaObject::invokeMethod(list, "positionViewAtEnd");
                shot("todosInDocuments");
            }
        }
    }
    if (auto* home = findItem("homeView"); home && wanted("bookmarks")) {
        home->setProperty("page", 2);
        shot("bookmarks");
    }
    if (auto* home = findItem("homeView")) {
        home->setProperty("page", 0);
    }
    if (wanted("quickSwitcher")) {
        QTest::keyClick(window, Qt::Key_P, Qt::ControlModifier);
        shot("quickSwitcher");
        closePopups();
    }
    // A folder deep down: the breadcrumbs
    if (wanted("homeDeep")) {
        controller->libraryModel()->setProperty("folder", "Physics/Semester 3 (winter)/Quantum mechanics/Exercise sheets");
        wait(400);
        shot("homeDeep");
        controller->libraryModel()->setProperty("folder", "");
        wait(300);
    }
    if (wanted("newDocument")) {
        if (QObject* d = find("newDocumentDialog")) {
            QMetaObject::invokeMethod(d, "open");
            wait(400);
            shot("newDocument", QString("dialog h=%1").arg(d->property("height").toDouble()));
            closePopups();
        }
    }

    // A document, with the page sidebar as the window's width decides (and shown, to see it)
    ASSERT_TRUE(controller->openPath(path("pages.xopp")));
    wait(600);
    const bool sidebarDefault = window->property("sidebarShown").toBool();
    if (wanted("doc")) {
        shot("doc", QString("sidebarDefault=%1; %2").arg(sidebarDefault).arg(toolbarFit()));
    }
    if (wanted("docSidebar") && !sidebarDefault) {
        QMetaObject::invokeMethod(window, "showSidebar", Q_ARG(QVariant, true));  // (a binding: shown by its button)
        wait(300);
        shot("docSidebar", toolbarFit());
        QMetaObject::invokeMethod(window, "showSidebar", Q_ARG(QVariant, false));  // (a binding: shown by its button)
    }
    // The sidebar's tabs that list more than its pages
    if (wanted("sidebarTabs")) {
        ASSERT_TRUE(controller->openPath(path("talk.xopp")));
        wait(800);  // (its recordings are looked for a moment later)
        QMetaObject::invokeMethod(window, "showSidebar", Q_ARG(QVariant, true));
        wait(300);
        for (const char* tab: {"Pages", "Library", "Todos", "Recordings", "Annotations", "Layers", "History"}) {
            if (auto* b = findItem(QString("sidebar%1Button").arg(tab)); b && b->isVisible()) {
                QMetaObject::invokeMethod(b, "clicked");
                shot(QString("sidebar%1").arg(tab).toUtf8().constData());
            }
        }
        QMetaObject::invokeMethod(window, "showSidebar", Q_ARG(QVariant, sidebarDefault));
        if (QObject* d = find("recordingsDialog")) {
            QMetaObject::invokeMethod(d, "open");
            shot("recordingsDialog");
            closePopups();
        }
        ASSERT_TRUE(controller->openPath(path("pages.xopp")));
        wait(300);
    }
    // The ⋮ menu, opened as a user does: the tool bar scrolled to its end first
    if (wanted("moreMenu")) {
        if (auto* more = findItem("moreButton")) {
            QQuickItem* flick = more->parentItem();
            while (flick && !flick->inherits("QQuickFlickable")) {
                flick = flick->parentItem();
            }
            if (flick) {
                flick->setProperty("contentX", std::max(0.0, flick->property("contentWidth").toDouble() - flick->width()));
                flick->setProperty("contentY",
                                   std::max(0.0, flick->property("contentHeight").toDouble() - flick->height()));
                wait(100);
            }
            QMetaObject::invokeMethod(more, "clicked");
            wait(400);
            shot("moreMenu", menuFit(find("moreMenu")));
            closePopups();
            if (flick) {
                flick->setProperty("contentX", 0);
                flick->setProperty("contentY", 0);
            }
        }
    }
    if (wanted("layoutMenu")) {
        if (auto* b = findItem("layoutButton")) {
            QMetaObject::invokeMethod(b, "pressAndHold");
            wait(350);
            shot("layoutMenu", menuFit(find("layoutMenu")));
            closePopups();
        }
    }
    if (wanted("search")) {
        if (QObject* bar = find("searchBar")) {
            QMetaObject::invokeMethod(bar, "openBar");
            wait(300);
            shot("search");
            QMetaObject::invokeMethod(bar, "closeBar");
            wait(200);
        }
    }
    if (wanted("pageGrid")) {
        QTest::keyClick(window, Qt::Key_G, Qt::ControlModifier | Qt::AltModifier);
        wait(700);
        shot("pageGrid");
        closePopups();
        if (auto* grid = find("pageGrid"); grid && grid->property("visible").toBool()) {
            QMetaObject::invokeMethod(grid, "close");
        }
        wait(200);
    }
    if (wanted("dialogs")) {
        if (QObject* d = find("insertPagesDialog")) {
            QMetaObject::invokeMethod(d, "openAt", Q_ARG(QVariant, 1));
            wait(400);
            shot("insertPages", QString("dialog h=%1 implicit=%2 y=%3")
                                        .arg(d->property("height").toDouble())
                                        .arg(d->property("implicitHeight").toDouble())
                                        .arg(d->property("y").toDouble()));
            closePopups();
        }
        if (QObject* d = findType("PageSizeDialog")) {
            QMetaObject::invokeMethod(d, "openFor", Q_ARG(QVariant, QVariantList{0}));
            wait(400);
            shot("pageSize", QString("dialog h=%1 y=%2").arg(d->property("height").toDouble()).arg(d->property("y").toDouble()));
            closePopups();
        }
    }
    if (wanted("settings")) {
        if (QObject* sheet = find("settingsPage")) {
            QMetaObject::invokeMethod(sheet, "open");
            wait(500);
            shot("settings");
            closePopups();
        }
    }

    // More documents: the tab strip full, the tab overview, the reference beside the notes
    ASSERT_TRUE(controller->openPath(path("lecture.pdf")));
    ASSERT_TRUE(controller->openPath(path("A lecture with a very long title about Kalman filters and control.pdf")));
    ASSERT_TRUE(controller->openPath(path("notes.xopp")));
    wait(500);
    if (wanted("tabs")) {
        shot("tabs", toolbarFit());
    }
    // The phone chrome (qt/phone-chrome): the sheet of all tools, the documents used lately, the pages from the dock
    auto* dockTools = findItem("dockToolsButton");
    if (wanted("allTools") && dockTools && dockTools->isVisible()) {
        QMetaObject::invokeMethod(dockTools, "clicked");
        wait(500);
        shot("allTools");
        closePopups();
    }
    auto* appBar = findItem("phoneAppBar");
    if (wanted("recentTabs") && appBar && appBar->isVisible()) {
        QMetaObject::invokeMethod(appBar, "recentRequested");
        wait(500);
        shot("recentTabs");
        closePopups();
    }
    auto* dockPage = findItem("dockPageButton");
    if (wanted("dockPages") && dockPage && dockPage->isVisible()) {
        QMetaObject::invokeMethod(dockPage, "clicked");
        wait(700);
        shot("dockPages");
        if (auto* grid = find("pageGrid"); grid && grid->property("visible").toBool()) {
            QMetaObject::invokeMethod(grid, "close");
        }
        wait(200);
    }
    if (wanted("overview")) {
        if (QObject* o = find("tabOverview")) {
            QMetaObject::invokeMethod(o, "open");
            wait(700);
            shot("overview");
            closePopups();
        }
    }
    if (wanted("reference")) {
        controller->setProperty("currentTab", 0);
        wait(200);
        controller->reference().showTab(1);
        wait(700);
        shot("reference");
        controller->reference().close();
        wait(200);
    }

    // Full-screen chrome and presenting inside a normal window of this size (the author's step 2 and 3)
    if (wanted("chrome") || wanted("presenting")) {
        controller->setProperty("currentTab", 0);
        window->setProperty("fullScreenMode", true);
        wait(300);
        window->showNormal();
        window->resize(s.w, s.h);
        wait(500);
        shot("fullscreenChrome");
        QMetaObject::invokeMethod(window, "startPresenting", Q_ARG(QVariant, false));
        wait(300);
        window->showNormal();
        window->resize(s.w, s.h);
        wait(500);
        shot("presenting");
        window->setProperty("presentClean", true);
        wait(300);
        shot("presentClean");
        controller->setProperty("presenting", false);
        window->setProperty("fullScreenMode", false);
        wait(300);
        window->showNormal();
        window->resize(s.w, s.h);
        wait(300);
    }

    // Markdown: a .md being edited (the format bar), and the source panel beside the page
    if (wanted("markdown")) {
        ASSERT_TRUE(controller->openPath(path("kalman.md")));
        wait(700);
        if (auto* canvas = find<QQuickItem>("canvas")) {
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                              canvas->mapToScene(QPointF(canvas->width() / 2, canvas->height() / 3)).toPoint());
            wait(300);
        }
        auto* bar = qobject_cast<QQuickItem*>(findType("MarkdownFormatBar"));
        QString fit = "formatBar=none";
        if (bar) {
            QQuickItem* flick = nullptr;
            std::function<void(QQuickItem*)> first = [&](QQuickItem* i) {
                if (!flick && i->inherits("QQuickFlickable")) {
                    flick = i;
                }
                for (QQuickItem* c: i->childItems()) {
                    first(c);
                }
            };
            first(bar);
            fit = QString("formatBar visible=%1 h=%2 content=%3 view=%4")
                          .arg(bar->isVisible())
                          .arg(bar->height())
                          .arg(flick ? flick->property("contentWidth").toDouble() : -1)
                          .arg(flick ? flick->width() : -1);
        }
        shot("markdownDoc", fit + "; " + toolbarFit());
    }
    if (wanted("markdownPanel")) {
        controller->newDocument();
        wait(500);
        if (QObject* panel = find("markdownPanel")) {
            QMetaObject::invokeMethod(panel, "open", Q_ARG(QVariant, 0));
            wait(600);
            shot("markdownPanel");
            QMetaObject::invokeMethod(panel, "close", Q_ARG(QVariant, true));
            wait(300);
        }
    }
    // Back home with documents open: the tab strip over the library
    if (wanted("homeWithTabs")) {
        controller->setProperty("homeVisible", true);
        wait(500);
        shot("homeWithTabs");
    }
}

TEST_F(AdaptiveAuditTest, walkTheScreensAtAllSizes) {
    if (folder.isEmpty()) {
        GTEST_SKIP() << "set XQT_UI_AUDIT=<folder>";
    }
    const QString only = qEnvironmentVariable("XQT_UI_AUDIT_SIZES");
    for (const Size& s: xqt::uitest::auditSizes) {
        if (!only.isEmpty() && !only.split(',').contains(QString("%1x%2").arg(s.w).arg(s.h))) {
            continue;
        }
        openWindow(s);
        if (HasFatalFailure()) {
            return;
        }
        walk();
        closeApp();
    }
}
