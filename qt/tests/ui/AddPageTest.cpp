/*
 * xournal-qt: which page "Add page" adds (qt/docs/features/add-page.md) in the real window: the first tap asks, "Use
 * this from now on" makes a choice the document's (then a tap adds it at once), a template as the choice, the key, and
 * reading only.
 *
 * @license GNU GPLv2 or later
 */
#include <shared_mutex>

#include <QPointingDevice>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <gtest/gtest.h>

#include "canvas/CanvasView.h"
#include "model/Document.h"
#include "model/PageType.h"
#include "model/XojPage.h"
#include "session/DocumentSession.h"
#include "shell/RecentFiles.h"
#include "shell/Stickers.h"
#include "shell/TabManager.h"
#include "shell/ToolboxModel.h"

#include "AppController.h"
#include "UiFixture.h"

namespace {
class AddPageTest: public xqt::test::UiFixture {
protected:
    void SetUp() override {
        ASSERT_TRUE(tmp.isValid());
        root = fs::path(tmp.path().toStdString());
        fs::create_directories(root / "Library");
        xqt::stickers::setAppSet(root / "app-templates", xqt::stickers::Kind::Templates);
        makeController();
        qobject_cast<xqt::RecentFiles*>(controller->recentModel())->clear();
        controller->toolboxModel()->reset();
        controller->setLibraryRoot(root / "Library");
        ASSERT_NO_FATAL_FAILURE(loadWindow({.size = QSize(1920, 1080)}));
        controller->newDocument();
        until([&] { return shown(findItem("topApp_addPage")) || shown(findItem("railApp_addPage")); });
        wait(300);  // (the bars settle)
    }
    void TearDown() override {
        closeApp();
        xqt::stickers::setAppSet({}, xqt::stickers::Kind::Templates);
    }

    static bool shown(QQuickItem* i) { return i && i->isVisible() && i->width() > 0; }
    xqt::DocumentSession* current() const { return controller->tabManager().currentSession(); }
    size_t pageCount() const { return current()->getDocument()->getPageCount(); }
    PageTypeFormat formatOf(size_t page) const {
        Document* doc = current()->getDocument();
        std::shared_lock lock(*doc);
        return doc->getPage(page)->getBackgroundType().format;
    }
    QQuickItem* cell() const {
        QQuickItem* top = findItem("topApp_addPage");
        return shown(top) ? top : findItem("railApp_addPage");
    }
    QObject* choice() const { return find<QObject>("addPageChoiceMenu"); }
    bool opened() const { return choice()->property("opened").toBool(); }
    /// A tap on "Add page" that asks
    void ask() {
        click(cell());
        ASSERT_TRUE(waitOpened(choice(), true));
    }
    void choose(const char* kind, bool fromNowOn) {
        QObject* box = find<QObject>("addPageFromNowOn");
        ASSERT_NE(box, nullptr);
        box->setProperty("checked", fromNowOn);
        auto* entry = find<QQuickItem>(QString("addPageChoice_") + kind);
        ASSERT_TRUE(shown(entry));
        click(entry);
        ASSERT_TRUE(waitOpened(choice(), false));
    }

    QTemporaryDir tmp;
    fs::path root;
};
}  // namespace

TEST_F(AddPageTest, theFirstTapAsksUntilAPageIsChosenFromNowOn) {
    ASSERT_NO_FATAL_FAILURE(ask());
    EXPECT_EQ(pageCount(), 1u) << "nothing added yet";
    EXPECT_FALSE(find<QObject>("addPageFromNowOn")->property("checked").toBool());
    ASSERT_NO_FATAL_FAILURE(choose("graph", false));
    ASSERT_EQ(pageCount(), 2u);
    EXPECT_EQ(formatOf(1), PageTypeFormat::Graph);
    EXPECT_EQ(current()->getCurrentPageNo(), 1u);
    EXPECT_EQ(controller->addPageChoice(), "") << "this page only";

    ASSERT_NO_FATAL_FAILURE(ask());
    ASSERT_NO_FATAL_FAILURE(choose("ruled", true));
    ASSERT_EQ(pageCount(), 3u);
    EXPECT_EQ(formatOf(2), PageTypeFormat::Ruled);
    EXPECT_EQ(controller->addPageChoice(), "ruled");

    // From now on at once, whatever page is shown
    controller->goToPage(1);
    click(cell());
    EXPECT_EQ(pageCount(), 4u) << "at once";
    EXPECT_FALSE(opened());
    EXPECT_EQ(formatOf(2), PageTypeFormat::Ruled) << "after the squared page 2";
    EXPECT_EQ(formatOf(1), PageTypeFormat::Graph);
    controller->undoPages();
    EXPECT_EQ(pageCount(), 3u) << "one undo step";

    // Another document has a choice of its own
    controller->newDocument();
    EXPECT_EQ(controller->addPageChoice(), "");
}

TEST_F(AddPageTest, theOptionsChangeOrEndTheChoice) {
    ASSERT_TRUE(controller->addPageOf("dotted", true));
    EXPECT_EQ(formatOf(1), PageTypeFormat::Dotted);
    auto* options = find<QObject>("addPageMenu");
    QMetaObject::invokeMethod(find<QQuickItem>("addPageButton"), "pressAndHold");
    ASSERT_TRUE(waitOpened(options, true));
    auto* entry = find<QQuickItem>("addPageChoiceItem");
    ASSERT_TRUE(shown(entry));
    click(entry);
    ASSERT_TRUE(waitOpened(choice(), true));
    EXPECT_TRUE(find<QObject>("addPageFromNowOn")->property("checked").toBool());
    EXPECT_NE(find<QObject>("addPageChoice_dotted")->property("detail").toString(), "") << "marked";
    EXPECT_EQ(find<QObject>("addPageChoice_same")->property("detail").toString(), "");
    ASSERT_NO_FATAL_FAILURE(choose("plain", false));
    EXPECT_EQ(formatOf(2), PageTypeFormat::Plain);
    EXPECT_EQ(controller->addPageChoice(), "");
    ASSERT_NO_FATAL_FAILURE(ask()) << "asks again";
    // Tapping the check box leaves the menu open
    click(find<QQuickItem>("addPageFromNowOn"));
    wait(300);
    EXPECT_TRUE(opened());
    EXPECT_TRUE(find<QObject>("addPageFromNowOn")->property("checked").toBool());
    key(Qt::Key_Escape);
    ASSERT_TRUE(waitOpened(choice(), false));
    EXPECT_EQ(controller->addPageChoice(), "") << "nothing chosen, nothing kept";
    // A document with a choice of its own is the only one whose options offer to change it
    QMetaObject::invokeMethod(find<QQuickItem>("addPageButton"), "pressAndHold");
    ASSERT_TRUE(waitOpened(options, true));
    EXPECT_FALSE(find<QObject>("addPageChoiceItem")->property("offered").toBool());
}

TEST_F(AddPageTest, theKeyAsksWithTheSamePageMarked) {
    key(Qt::Key_N, Qt::ControlModifier);
    ASSERT_TRUE(waitOpened(choice(), true));
    key(Qt::Key_Return);
    ASSERT_TRUE(waitOpened(choice(), false));
    ASSERT_EQ(pageCount(), 2u);
    EXPECT_EQ(formatOf(1), formatOf(0));
    ASSERT_TRUE(controller->addPageOf("same", true));
    key(Qt::Key_N, Qt::ControlModifier);
    EXPECT_EQ(pageCount(), 4u) << "at once";
}

TEST_F(AddPageTest, aTemplateIsThePageToAdd) {
    ASSERT_TRUE(controller->addPageOf("graph", false));
    QSignalSpy saved(controller.get(), &AppController::templateSaved);
    ASSERT_TRUE(controller->saveTemplate(1, "Week", "Uni", true, true, false));
    until([&] { return saved.count() > 0; });
    const QString path = saved.first().at(0).toString();
    ASSERT_FALSE(path.isEmpty());
    controller->goToPage(0);

    ASSERT_NO_FATAL_FAILURE(ask());
    ASSERT_NO_FATAL_FAILURE(choose("template", true));
    auto* picker = find<QObject>("templatePicker");
    ASSERT_TRUE(waitOpened(picker, true));
    EXPECT_EQ(pageCount(), 2u);
    EXPECT_EQ(controller->addPageChoice(), "") << "no template chosen yet";
    QSignalSpy inserted(controller.get(), &AppController::templateInserted);
    QMetaObject::invokeMethod(picker, "choose", Q_ARG(QVariant, path));
    until([&] { return inserted.count() > 0; });
    ASSERT_TRUE(waitOpened(picker, false));
    ASSERT_EQ(pageCount(), 3u);
    EXPECT_EQ(formatOf(1), PageTypeFormat::Graph);
    EXPECT_EQ(controller->addPageChoice(), "template:library/Uni/Week.xopp");

    controller->goToPage(0);
    click(cell());
    until([&] { return inserted.count() > 1; });
    EXPECT_EQ(pageCount(), 4u);
    EXPECT_FALSE(opened());

    // Its file gone: it asks again, and says why
    fs::remove(path.toStdString());
    QSignalSpy said(controller.get(), &AppController::pageActionDone);
    ASSERT_NO_FATAL_FAILURE(ask());
    EXPECT_EQ(said.count(), 1);
    EXPECT_EQ(pageCount(), 4u);
}

TEST_F(AddPageTest, aChoiceFromTheFileNamesOnlyATemplateOfTheSets) {
    fs::create_directories(root / "Library" / "Templates");
    ASSERT_TRUE(current()->saveAs(root / "outside.xopp").ok);
    for (const char* choice: {"template:library/../../outside.xopp", "template:other/a.xopp", "template:", "nonsense"}) {
        current()->getDocument()->setAddPageChoice(choice);
        EXPECT_FALSE(controller->addPage()) << choice << ": asks";
        EXPECT_EQ(pageCount(), 1u);
    }
}

TEST_F(AddPageTest, readingOnlyAddsAndAsksNothing) {
    ASSERT_TRUE(controller->addPageOf("same", true));
    controller->tabManager().currentView()->setReadingOnly(true);
    QSignalSpy said(controller.get(), &AppController::pageActionDone);
    EXPECT_TRUE(controller->addPage());
    EXPECT_FALSE(controller->addPageOf("plain", false));
    EXPECT_EQ(pageCount(), 2u);
    EXPECT_EQ(said.count(), 1);
}

// On a phone the choice is a sheet: the same entries, and the check box, which stays there when tapped
TEST_F(AddPageTest, onAPhoneItIsASheet) {
    window->resize(412, 915);
    until([&] { return window->width() == 412; });
    wait(400);
    auto* sheet = find<QObject>("menuSheet");
    key(Qt::Key_N, Qt::ControlModifier);
    ASSERT_TRUE(waitOpened(sheet, true));
    QQuickItem* box = findInScene("addPageFromNowOn", true);
    ASSERT_TRUE(shown(box));
    EXPECT_GE(box->height(), 48);
    click(box);
    wait(200);
    EXPECT_TRUE(sheet->property("opened").toBool());
    EXPECT_TRUE(box->property("checked").toBool());
    QMetaObject::invokeMethod(find<QObject>("addPageChoice_plain"), "triggered");
    EXPECT_EQ(controller->addPageChoice(), "plain");
    EXPECT_EQ(pageCount(), 2u);
}
