/*
 * xournal-qt: the quick switcher (qt/docs/features/library.md, "Going to a document or a library"): Ctrl+P, or the menu
 * of the libraries, opens one field over the open and the recent documents, every document of every library and the
 * libraries.
 *
 * @license GNU GPLv2 or later
 */
#include <QCoreApplication>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTest>
#include <gtest/gtest.h>

#include "shell/Library.h"
#include "shell/LibraryModel.h"
#include "shell/QuickSwitch.h"
#include "shell/RecentFiles.h"
#include "shell/SystemApps.h"

#include "AppController.h"
#include "UiFixture.h"
#include "config-test.h"
#include "filesystem.h"

namespace {
/// Opens no window: which library was asked for
struct FakeWindows: xqt::SystemApps {
    QStringList opened;
    bool ownWindows = true;
    bool startLibraryWindow(const QString& folder) override {
        opened << folder;
        return true;
    }
    bool librariesInOwnWindows() override { return ownWindows; }
};

class QuickSwitcherTest: public xqt::test::UiFixture {
protected:
    void SetUp() override {
        ASSERT_TRUE(tmp.isValid());
        xqt::SystemApps::setInstance(&apps);
        const fs::path all = fs::path(tmp.path().toStdString()) / "libraries";
        uni = all / "Uni";
        home = all / "Home";
        note(uni / "Lectures" / "Mechanics" / "Week 01.xopp");
        note(uni / "Lectures" / "Mechanics" / "Week 02.xopp");
        note(uni / "Projects" / "Bridge.xopp");
        note(home / "Kitchen" / "Weekly menu.xopp");
        makeController();
        controller->keepLibrary(path(uni), true);
        controller->keepLibrary(path(home), true);
        controller->setLibraryRoot(uni);
        qobject_cast<xqt::RecentFiles*>(controller->recentModel())->clear();
        list = qobject_cast<xqt::QuickSwitchModel*>(controller->quickSwitchModel());
        QMetaObject::invokeMethod(controller->settingsModel(), "resetLayoutChoices");
        ASSERT_NO_FATAL_FAILURE(loadWindow({.activate = true}));
        dialog = find("quickSwitcher");
        ASSERT_NE(dialog, nullptr);
    }
    void TearDown() override {
        if (controller) {
            controller->keepLibrary(path(uni), false);
            controller->keepLibrary(path(home), false);
            QMetaObject::invokeMethod(controller->settingsModel(), "set", Q_ARG(QString, "touchProfile"),
                                      Q_ARG(QVariant, "auto"));
        }
        closeApp();
        xqt::SystemApps::setInstance(nullptr);
    }
    static void note(const fs::path& to) {
        fs::create_directories(to.parent_path());
        fs::copy_file(fs::path(GET_TESTFILE(u8"load/strokes.xopp")), to);
    }
    static QString path(const fs::path& p) { return QString::fromStdString(p.string()); }
    void resize(int w, int h) {
        window->resize(w, h);
        until([&] { return window->width() == w && window->height() == h; });
        wait(150);
    }
    bool ctrlP() {
        QTest::keyClick(window, Qt::Key_P, Qt::ControlModifier);
        return ready();
    }
    /// It is open, has the keys, and the libraries were read
    bool ready() {
        return waitOpened(dialog, true) && until([&] {
                   return !list->reading() && findInScene("quickSwitcherField")->hasActiveFocus();
               });
    }
    void type(const char* text) {
        for (const char* c = text; *c; ++c) {
            QTest::keyClick(window, *c);
        }
    }
    void press(int key) { QTest::keyClick(window, static_cast<Qt::Key>(key)); }
    QStringList names() const {
        QStringList out;
        for (int i = 0; i < list->rowCount(); ++i) {
            out << list->data(list->index(i), xqt::QuickSwitchModel::NameRole).toString();
        }
        return out;
    }
    int chosen() { return findInScene("quickSwitcherList")->property("currentIndex").toInt(); }

    QTemporaryDir tmp;
    fs::path uni, home;
    FakeWindows apps;
    xqt::QuickSwitchModel* list = nullptr;
    QObject* dialog = nullptr;
};
}  // namespace

// Ctrl+P, a few letters, Enter: in a document, and on the home screen
TEST_F(QuickSwitcherTest, aFewLettersAndEnter) {
    ASSERT_TRUE(ctrlP());
    EXPECT_FALSE(find("printDialog")->property("visible").toBool()) << "Print has another key now";
    EXPECT_TRUE(names().contains("Uni") && names().contains("Home")) << names().join(", ").toStdString();
    type("week 02");
    ASSERT_EQ(names(), QStringList({"Week 02"}));
    press(Qt::Key_Return);
    ASSERT_TRUE(waitOpened(dialog, false));
    EXPECT_EQ(controller->documentFile(), path(uni / "Lectures" / "Mechanics" / "Week 02.xopp"));
    EXPECT_FALSE(controller->homeVisible());

    // By the folder; a document of another library opens as a tab of this window
    ASSERT_TRUE(ctrlP());
    type("kitchen");
    ASSERT_EQ(names(), QStringList({"Weekly menu"}));
    press(Qt::Key_Return);
    ASSERT_TRUE(waitOpened(dialog, false));
    EXPECT_EQ(controller->documentFile(), path(home / "Kitchen" / "Weekly menu.xopp"));
    EXPECT_EQ(controller->tabCount(), 2);
    EXPECT_TRUE(apps.opened.isEmpty());

    // At once Enter: back to the document used before (as Alt+Tab)
    ASSERT_TRUE(ctrlP());
    press(Qt::Key_Return);
    ASSERT_TRUE(waitOpened(dialog, false));
    EXPECT_TRUE(controller->documentFile().endsWith("Week 02.xopp"));
    EXPECT_EQ(controller->tabCount(), 2);

    // The arrows; the open ones come first, then the documents
    ASSERT_TRUE(ctrlP());
    type("week");
    ASSERT_EQ(names(), QStringList({"Weekly menu.xopp", "Week 02.xopp", "Week 01"}));
    EXPECT_EQ(chosen(), 0);
    press(Qt::Key_Up);
    EXPECT_EQ(chosen(), 0);
    press(Qt::Key_Down);
    press(Qt::Key_Down);
    press(Qt::Key_Down);
    EXPECT_EQ(chosen(), 2);
    press(Qt::Key_Return);
    ASSERT_TRUE(waitOpened(dialog, false));
    EXPECT_TRUE(controller->documentFile().endsWith("Week 01.xopp"));

    // Esc closes it and nothing else; the page has the keys again
    ASSERT_TRUE(ctrlP());
    type("zzz");
    EXPECT_EQ(names(), QStringList());
    EXPECT_TRUE(findInScene("quickSwitcherEmpty")->isVisible());
    press(Qt::Key_Return);
    EXPECT_TRUE(dialog->property("visible").toBool()) << "nothing to go to";
    press(Qt::Key_Escape);
    ASSERT_TRUE(waitOpened(dialog, false));
    EXPECT_TRUE(controller->documentFile().endsWith("Week 01.xopp"));
    ASSERT_TRUE(ctrlP());
    EXPECT_EQ(findInScene("quickSwitcherField")->property("text").toString(), "") << "empty again";
}

// A library chosen: this window's shows its home screen, another one opens as from the menu of the libraries
TEST_F(QuickSwitcherTest, choosingALibrarySwitchesToIt) {
    ASSERT_TRUE(controller->openPath(path(uni / "Projects" / "Bridge.xopp")));
    ASSERT_TRUE(ctrlP());
    type("uni");
    ASSERT_EQ(names().last(), "Uni") << names().join(", ").toStdString();
    for (int i = 1; i < list->rowCount(); ++i) {
        press(Qt::Key_Down);
    }
    press(Qt::Key_Return);
    ASSERT_TRUE(waitOpened(dialog, false));
    EXPECT_TRUE(controller->homeVisible());
    EXPECT_TRUE(apps.opened.isEmpty());

    ASSERT_TRUE(ctrlP());
    type("home");
    ASSERT_EQ(names().last(), "Home");
    // (the row itself, tapped)
    QTest::qWait(50);
    QQuickItem* row = nullptr;
    QMetaObject::invokeMethod(findInScene("quickSwitcherList"), "itemAtIndex", Q_RETURN_ARG(QQuickItem*, row),
                              Q_ARG(int, list->rowCount() - 1));
    ASSERT_NE(row, nullptr);
    click(row);
    ASSERT_TRUE(waitOpened(dialog, false));
    EXPECT_EQ(apps.opened, QStringList({path(home)})) << "another library: a window of its own";
}

// A phone: from the menu of the libraries in the sidebar; a sheet from the bottom, nothing wider than it
TEST_F(QuickSwitcherTest, aSheetOnAPhone) {
    apps.ownWindows = false;
    QMetaObject::invokeMethod(controller->settingsModel(), "set", Q_ARG(QString, "touchProfile"), Q_ARG(QVariant, "on"));
    resize(412, 915);
    click(inLibrarySidebar("libraryMenuButton"));
    QObject* sheet = find("menuSheet");
    ASSERT_TRUE(waitOpened(sheet, true));
    QObject* entry = entryOf(findItem("librarySidebar")->findChild<QObject*>("libraryMenu"), "goToItem");
    ASSERT_NE(entry, nullptr);
    QMetaObject::invokeMethod(sheet, "close");
    ASSERT_TRUE(waitOpened(sheet, false));
    QMetaObject::invokeMethod(entry, "triggered");
    ASSERT_TRUE(ready());
    EXPECT_TRUE(until([&] { return !findItem("librarySidebar")->isVisible(); })) << "the drawer does not stay under it";
    EXPECT_EQ(dialog->property("placement").toString(), "bottom");
    EXPECT_LE(dialog->property("width").toDouble(), 412);
    type("week");
    ASSERT_EQ(list->rowCount(), 3);
    wait(100);
    QQuickItem* row = findInScene("quickSwitcherRow", true);
    ASSERT_NE(row, nullptr);
    EXPECT_GE(row->height(), 48) << "for a finger";
    const QRectF r = row->mapRectToScene(QRectF(0, 0, row->width(), row->height()));
    EXPECT_GE(r.left(), 0);
    EXPECT_LE(r.right(), 412);
    // A library: the window switches to it
    for (int i = 0; i < 4; ++i) {
        press(Qt::Key_Backspace);
    }
    type("home");
    ASSERT_EQ(names().last(), "Home");
    press(Qt::Key_PageDown);
    press(Qt::Key_Return);
    ASSERT_TRUE(waitOpened(dialog, false));
    EXPECT_TRUE(until([&] {
        return qobject_cast<xqt::LibraryModel*>(controller->libraryModel())->name() == "Home";
    }));
}
