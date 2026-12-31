/*
 * xournal-qt: Typst files in the real window (qt/docs/features/typst.md): the source beside its pages, written, found,
 * replaced, its errors, both ways between text and pages, one at a time on a narrow window, without the compiler.
 * With a fake compiler (tests/support/FakeTypesetter.h); "TypstRealUiTest" are those with the real one, skipped where
 * the Rust library is not there (qt/scripts/rust-build.sh builds it).
 *
 * XQT_TYPST_SHOTS=<folder> [with TypstRealUiTest.pictures]: pictures of the window at desktop, tablet and phone sizes
 * XQT_TYPST_BENCH=1 [with TypstRealUiTest.bench]: the time from a key to the new pages, and the memory
 * XQT_TYPST_PROJECT=<main.typ> [with TypstRealUiTest.aProjectWithPackages]: that document opened, its packages
 *   downloaded from Typst Universe for real (into TYPST_PACKAGE_CACHE_PATH, if set), and how it went;
 *   XQT_TYPST_REPOSITORIES="@local/name:1.0.0=https://github.com/owner/name ..." also those from their repositories
 *
 * @license GNU GPLv2 or later
 */
#include <QClipboard>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QImage>
#include <QInputMethodEvent>
#include <QQuickTextDocument>
#include <QSignalSpy>
#include <QTabletEvent>
#include <QTemporaryDir>
#include <QTest>
#include <QTextDocument>
#include <algorithm>
#include <cstdio>
#include <fstream>

#include <gtest/gtest.h>

#include "control/ToolEnums.h"
#include "model/Document.h"
#include "model/Layer.h"
#include "model/Stroke.h"
#include "model/XojPage.h"
#include "session/DocumentSession.h"
#include "session/HybridPdf.h"
#include "session/TextFile.h"
#include "shell/SystemApps.h"
#include "shell/TabManager.h"
#include "undo/InsertUndoAction.h"
#include "undo/UndoRedoHandler.h"
#include "support/FakeNet.h"
#include "support/FakeTypesetter.h"
#include "support/TestSupport.h"
#include "typst/TypstLibrary.h"
#include "typst/TypstPackages.h"

#include "AppController.h"
#include "CanvasView.h"
#include "PenHover.h"
#include "TypstControl.h"
#include "UiFixture.h"
#include "ViewController.h"

using namespace xqt;
using xqt::test::FakeTypesetter;
using xqt::test::readFile;
using xqt::test::writeFile;

namespace {
namespace {
struct Bin: xqt::SystemApps {
    std::vector<QString> got;
    bool moveToTrash(const QString& path) override {
        got.push_back(QFileInfo(path).fileName());
        std::error_code ec;
        fs::remove_all(fs::path(path.toStdString()), ec);
        return true;
    }
};
}  // namespace

class TypstUiTest: public xqt::test::UiFixture {
protected:
    void SetUp() override {
        ASSERT_TRUE(tmp.isValid());
        TypstControl::setFactory(FakeTypesetter::factory());
        TypstDocument::setPause(20);
        // (packages are only ever looked for and remembered in the test's folder)
        packagePath = qgetenv("TYPST_PACKAGE_PATH");
        qputenv("TYPST_PACKAGE_PATH", (tmp.path() + "/packages").toUtf8());
        file = fs::path(tmp.path().toStdString()) / "Library" / "report.typ";
        writeFile(file, "First page\nmore of it\n#pagebreak()\nSecond page\n");
    }
    void TearDown() override {
        closeApp();
        TypstControl::setFactory({});
        TypstDocument::setPause(250);
        if (packagePath.isEmpty()) {
            qunsetenv("TYPST_PACKAGE_PATH");
        } else {
            qputenv("TYPST_PACKAGE_PATH", packagePath);
        }
    }
    QByteArray packagePath;
    void show(QSize size, bool open = true) {
        makeController();
        controller->setLibraryRoot(file.parent_path());
        ASSERT_NO_FATAL_FAILURE(loadWindow({.size = size, .activate = true}));
        if (open) {
            ASSERT_TRUE(controller->openPath(test::qstr(file)));
            ASSERT_TRUE(until([&] { return document() != nullptr; }));
        }
    }
    TypstControl& typst() const { return *qobject_cast<TypstControl*>(controller->typstObject()); }
    TypstDocument* document() const { return typst().current(); }
    DocumentSession& session() const { return *controller->tabManager().currentSession(); }
    size_t pages() const { return session().getDocument()->getPageCount(); }
    bool made(size_t count) {
        return until([&] { return document()->state() == "ok" && !document()->pending() && pages() == count; }, 20000);
    }
    /// The current file's text field.
    QQuickItem* area() const { return findItem("typstArea", true); }
    QString text() const { return area()->property("text").toString(); }
    int cursor() const { return area()->property("cursorPosition").toInt(); }
    void setCursor(int at) const { area()->setProperty("cursorPosition", at); }
    /// Where a place of a page is in the window.
    QPoint at(int page, QPointF place) const {
        auto* canvas = window->findChild<QQuickItem*>("canvas");
        QRectF r;
        QMetaObject::invokeMethod(canvas, "pageRectToItem", Q_RETURN_ARG(QRectF, r), Q_ARG(int, page),
                                  Q_ARG(QRectF, QRectF(place, QSizeF(1, 1))));
        return canvas->mapToScene(r.topLeft()).toPoint();
    }
    /// A click that is not the second one of a double click.
    void clickPage(int page, QPointF place) {
        wait(600);
        QTest::mouseClick(window, Qt::LeftButton, {}, at(page, place));
    }
    QTemporaryDir tmp;
    fs::path file;
};

class TypstRealUiTest: public TypstUiTest {
protected:
    void SetUp() override {
        TypstUiTest::SetUp();
        QString why;
        if (!typst::library(&why)) {
            GTEST_SKIP() << "The Rust library is not here (qt/scripts/rust-build.sh builds it): " << why.toStdString();
        }
        TypstControl::setFactory({});
        const fs::path documents = XQT_TYPST_DOCUMENTS;
        fs::copy(documents, file.parent_path(), fs::copy_options::recursive | fs::copy_options::overwrite_existing);
    }
};
}  // namespace

TEST_F(TypstUiTest, theSourceStandsBesideItsPages) {
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
    ASSERT_TRUE(made(2));
    QQuickItem* panel = findItem("typstPanel", true);
    auto* canvas = find<QQuickItem>("canvas");
    ASSERT_TRUE(panel && canvas && area());
    EXPECT_EQ(text(), "First page\nmore of it\n#pagebreak()\nSecond page\n");
    nextFrame();
    EXPECT_LE(sceneRect(panel).right(), sceneRect(canvas).left() + 1);
    EXPECT_GT(panel->width(), 350);
    EXPECT_GT(canvas->width(), 450);
    EXPECT_FALSE(findItem("typstShowSource", true));
    EXPECT_FALSE(findItem("typstMessages", true));
    // Its edge dragged: the share stays
    const QPoint edge(static_cast<int>(sceneRect(panel).right()), 500);
    QTest::mousePress(window, Qt::LeftButton, {}, edge);
    for (int i = 1; i <= 10; ++i) {
        QTest::mouseMove(window, edge + QPoint(12 * i, 0), 5);
    }
    QTest::mouseRelease(window, Qt::LeftButton, {}, edge + QPoint(120, 0));
    nextFrame();
    EXPECT_NEAR(sceneRect(panel).right(), edge.x() + 120, 20);
}

TEST_F(TypstUiTest, typingChangesThePagesAndIsUndoneAndSaved) {
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
    ASSERT_TRUE(made(2));
    area()->forceActiveFocus();
    setCursor(5);
    type("ly");
    EXPECT_EQ(text().left(12), "Firstly page");
    EXPECT_TRUE(session().isModified());
    ASSERT_TRUE(until([&] { return !document()->pending(); }));
    EXPECT_TRUE(controller->canUndo());
    key(Qt::Key_Z, Qt::ControlModifier);
    EXPECT_TRUE(text().startsWith("First page")) << text().toStdString();
    EXPECT_FALSE(session().isModified()) << "the text of the file again";
    controller->redo();  // (the window's button)
    EXPECT_TRUE(text().startsWith("Firstly page"));
    ASSERT_TRUE(controller->save());
    EXPECT_FALSE(session().isModified());
    EXPECT_EQ(readFile(file), "Firstly page\nmore of it\n#pagebreak()\nSecond page\n");
    // A page less
    area()->setProperty("text", "Only this\n");
    ASSERT_TRUE(made(1));
}

TEST_F(TypstUiTest, theSourceOrThePagesAlone) {
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
    ASSERT_TRUE(made(2));
    QQuickItem* panel = findItem("typstPanel", true);
    QQuickItem* canvas = find<QQuickItem>("canvas");
    const qreal split = panel->width(), pages = sceneRect(canvas).width();
    click(findItem("sourceViewButton", true));
    ASSERT_TRUE(until([&] { return panel->width() > split + 300; })) << "the source alone";
    nextFrame();
    click(findItem("typstSourceView", true));
    ASSERT_TRUE(until([&] { return !panel->isVisible(); })) << "the pages alone";
    nextFrame();
    EXPECT_GT(sceneRect(canvas).width(), pages + 300);
    EXPECT_EQ(findItem("typstShowSource", true), nullptr) << "one way back";
    click(findItem("sourceViewButton", true));
    ASSERT_TRUE(until([&] { return panel->isVisible() && std::abs(panel->width() - split) < 2; })) << "both";
    // The source alone, then its place in the pages: both again
    click(findItem("sourceViewButton", true));
    ASSERT_TRUE(until([&] { return panel->width() > split + 300; }));
    nextFrame();
    click(findItem("typstShowPages", true));
    ASSERT_TRUE(until([&] { return std::abs(panel->width() - split) < 2; }));
}

TEST_F(TypstUiTest, theKeysOfASource) {
    writeFile(file, "");
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
    area()->forceActiveFocus();
    type("- one");
    key(Qt::Key_Return);
    type("two");
    EXPECT_EQ(text(), "- one\n- two");
    key(Qt::Key_Return);
    key(Qt::Key_Return);
    key(Qt::Key_Tab);
    type("in");
    EXPECT_EQ(text(), "- one\n- two\n  in");
    key(Qt::Key_Backtab);
    EXPECT_EQ(text(), "- one\n- two\nin");
    key(Qt::Key_Slash, Qt::ControlModifier);
    EXPECT_EQ(text(), "- one\n- two\n// in");
    key(Qt::Key_Slash, Qt::ControlModifier);
    QMetaObject::invokeMethod(area(), "selectAll");
    key(Qt::Key_B, Qt::ControlModifier);
    EXPECT_EQ(text(), "*- one\n- two\nin*");
    // The buttons do the same, and the text keeps the keys
    click(findItem("typstStrong", true));
    EXPECT_EQ(text(), "- one\n- two\nin");
    EXPECT_TRUE(area()->hasActiveFocus());
}

TEST_F(TypstUiTest, theOnScreenKeyboardsTextIsTaken) {
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
    ASSERT_TRUE(made(2));
    area()->forceActiveFocus();
    setCursor(0);
    QInputMethodEvent preedit("Schön", {});
    QCoreApplication::sendEvent(area(), &preedit);
    EXPECT_TRUE(session().currentText().starts_with("First")) << "not yet a part of the text";
    QInputMethodEvent commit;
    commit.setCommitString("Schön ");
    QCoreApplication::sendEvent(area(), &commit);
    EXPECT_TRUE(session().currentText().starts_with("Schön First"));
}

TEST_F(TypstUiTest, anErrorIsListedAndATapGoesThere) {
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
    ASSERT_TRUE(made(2));
    area()->setProperty("text", "First page\nsome #error here\n");
    ASSERT_TRUE(until([&] { return document()->state() == "errors"; }));
    EXPECT_EQ(pages(), 2u) << "the last good pages stay";
    ASSERT_TRUE(until([&] { return findItem("typstDiagnostic0", true) != nullptr; }));
    EXPECT_TRUE(findItem("typstPagesNote", true)) << "it is said that they are old";
    EXPECT_TRUE(findItem("typstPagesNoteText", true)->property("text").toString().startsWith("Older pages"));
    EXPECT_EQ(document()->markedLines(), (QHash<int, int>{{1, 2}}));
    setCursor(0);
    nextFrame();
    click(findItem("typstDiagnostic0", true));
    EXPECT_EQ(cursor(), 16);
    EXPECT_TRUE(area()->hasActiveFocus());
    area()->setProperty("text", "First page\nsome #warning here\n");
    ASSERT_TRUE(made(1));
    EXPECT_FALSE(findItem("typstPagesNote", true));
    EXPECT_EQ(document()->warningCount(), 1);
}

TEST_F(TypstUiTest, missingPackagesAreDownloadedOnlyWhenTheUserAgrees) {
    test::FakeNet net;
    std::vector<QString> unpacked;
    net.answer = [](const QUrl& url) { return test::FakeNet::ok("archive of " + url.fileName().toUtf8()); };
    typst::setPackageInstaller([&](const QString& spec, const QByteArray& archive, bool, QString*) {
        EXPECT_TRUE(archive.startsWith("archive of "));
        FakeTypesetter::install(spec);
        QMetaObject::invokeMethod(qApp, [&unpacked, spec] { unpacked.push_back(spec); });
        return true;
    });
    FakeTypesetter::uninstallAll();
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
    ASSERT_TRUE(made(2));
    area()->setProperty("text",
                        "#import \"@preview/glossarium:0.5.10\": *\n#import \"@local/kit:0.2.2\": *\n"
                        "#import \"@preview/unify:0.7.0\": *\nText\n");
    ASSERT_TRUE(until([&] { return document()->packagesState() == "asking"; }));
    EXPECT_EQ(document()->downloadablePackages(), (QStringList{"@preview/glossarium:0.5.10", "@preview/unify:0.7.0"}));
    EXPECT_EQ(document()->otherPackages(), QStringList{"@local/kit:0.2.2"});
    ASSERT_TRUE(until([&] { return findItem("typstPackagesDownload", true) != nullptr; }));
    EXPECT_TRUE(findItem("typstPackageList", true)->property("text").toString().contains("@preview/unify:0.7.0"));
    EXPECT_TRUE(findItem("typstOtherPackages", true));
    EXPECT_TRUE(findItem("typstPackageRepository0", true)) << "a field for its repository";
    // (typing goes on: still nothing is fetched)
    area()->setProperty("text", area()->property("text").toString() + "more\n");
    ASSERT_TRUE(until([&] { return !document()->pending(); }));
    EXPECT_TRUE(net.calls.empty()) << "nothing before the user agreed";

    click(findItem("typstPackagesDownload", true));
    ASSERT_TRUE(until([&] { return unpacked.size() == 2 && document()->packagesState() == "asking"; }));
    ASSERT_EQ(net.calls.size(), 2u);
    EXPECT_EQ(net.calls[0].url.toString(), "https://packages.typst.org/preview/glossarium-0.5.10.tar.gz");
    EXPECT_EQ(net.calls[1].url.toString(), "https://packages.typst.org/preview/unify-0.7.0.tar.gz");
    // the pages were made again: only the one that cannot be downloaded is left
    EXPECT_TRUE(document()->downloadablePackages().isEmpty());
    EXPECT_EQ(document()->otherPackages(), QStringList{"@local/kit:0.2.2"});
    EXPECT_FALSE(findItem("typstPackagesDownload", true));
    click(findItem("typstPackagesNotNow", true));
    EXPECT_EQ(document()->packagesState(), "");
    area()->setProperty("text", area()->property("text").toString() + "and more\n");
    ASSERT_TRUE(until([&] { return !document()->pending(); }));
    EXPECT_EQ(document()->packagesState(), "") << "not asked again for the same list";

    FakeTypesetter::install("@local/kit:0.2.2");
    document()->refresh();
    ASSERT_TRUE(made(1));
    EXPECT_FALSE(findItem("typstPackages", true));
    typst::setPackageInstaller({});
    FakeTypesetter::uninstallAll();
}

TEST_F(TypstUiTest, aFailedDownloadSaysWhyAndCanBeTriedAgain) {
    test::FakeNet net;  // (404 for everything)
    typst::setPackageInstaller([](const QString& spec, const QByteArray&, bool, QString*) {
        FakeTypesetter::install(spec);
        return true;
    });
    FakeTypesetter::uninstallAll();
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
    ASSERT_TRUE(made(2));
    area()->setProperty("text", "#import \"@preview/subpar:0.2.2\": *\nText\n");
    ASSERT_TRUE(until([&] { return document()->packagesState() == "asking"; }));
    document()->downloadPackages();
    ASSERT_TRUE(until([&] { return document()->packagesState() == "failed"; }));
    EXPECT_TRUE(document()->packagesMessage().contains("@preview/subpar:0.2.2"));
    EXPECT_TRUE(document()->packagesMessage().contains("not found"));
    net.answer = [](const QUrl&) { return test::FakeNet::ok("archive"); };
    document()->downloadPackages();
    ASSERT_TRUE(made(1));
    EXPECT_EQ(document()->packagesState(), "");
    typst::setPackageInstaller({});
    FakeTypesetter::uninstallAll();
}

TEST_F(TypstUiTest, aLocalPackageComesFromTheTagOfARepositoryAndItsAddressIsKept) {
    test::FakeNet net;
    net.answer = [](const QUrl& url) {
        // (the repository's tag is "0.2.2", not "v0.2.2")
        return url.path().endsWith("/0.2.2.tar.gz") ? test::FakeNet::ok("archive") : test::FakeNet::Reply{url, 404, {}, "not found"};
    };
    std::vector<bool> fromRepository;
    typst::setPackageInstaller([&](const QString& spec, const QByteArray&, bool repo, QString*) {
        FakeTypesetter::install(spec);
        QMetaObject::invokeMethod(qApp, [&fromRepository, repo] { fromRepository.push_back(repo); });
        return true;
    });
    FakeTypesetter::uninstallAll();
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
    ASSERT_TRUE(made(2));
    area()->setProperty("text", "#import \"@local/kinetic-kit:0.2.2\": *\nText\n");
    ASSERT_TRUE(until([&] { return findItem("typstPackageRepository0", true) != nullptr; }));
    EXPECT_FALSE(findItem("typstPackagesDownload", true)) << "nothing of Typst Universe";
    EXPECT_EQ(findItem("typstPackageRepository0", true)->property("text").toString(), "");
    EXPECT_FALSE(document()->downloadFromRepository("@local/kinetic-kit:0.2.2", "not an address"));
    EXPECT_EQ(document()->packagesState(), "failed");
    EXPECT_TRUE(net.calls.empty());

    findItem("typstPackageRepository0", true)->setProperty("text", "github.com/ll-nick/kinetic-kit.git");
    nextFrame();  // (the message above it changed: the box is laid out anew)
    click(findItem("typstPackageGet0", true));
    ASSERT_TRUE(made(1)) << document()->packagesState().toStdString() << ": " << document()->packagesMessage().toStdString()
                         << ", calls " << net.calls.size() << ", state " << document()->state().toStdString();
    ASSERT_EQ(net.calls.size(), 2u);
    EXPECT_EQ(net.calls[0].url.toString(), "https://github.com/ll-nick/kinetic-kit/archive/refs/tags/v0.2.2.tar.gz");
    EXPECT_EQ(net.calls[1].url.toString(), "https://github.com/ll-nick/kinetic-kit/archive/refs/tags/0.2.2.tar.gz");
    EXPECT_EQ(fromRepository, std::vector<bool>{true});
    // the next version: offered from there
    EXPECT_EQ(document()->rememberedRepository("@local/kinetic-kit:0.3.0"), "github.com/ll-nick/kinetic-kit.git");
    area()->setProperty("text", "#import \"@local/kinetic-kit:0.3.0\": *\nText\n");
    ASSERT_TRUE(until([&] { return findItem("typstPackageRepository0", true) != nullptr; }));
    EXPECT_EQ(findItem("typstPackageRepository0", true)->property("text").toString(), "github.com/ll-nick/kinetic-kit.git");
    EXPECT_EQ(net.calls.size(), 2u) << "still nothing without Get";
    typst::setPackageInstaller({});
    FakeTypesetter::uninstallAll();
}

TEST(TypstPackages, theArchivesOfARepositorysTag) {
    using typst::repositoryArchives;
    const auto strings = [](const QList<QUrl>& urls) {
        QStringList out;
        for (const QUrl& u: urls) out << u.toString();
        return out;
    };
    EXPECT_EQ(strings(repositoryArchives("https://github.com/o/kit/", "@local/kit:1.2.3")),
              (QStringList{"https://github.com/o/kit/archive/refs/tags/v1.2.3.tar.gz",
                           "https://github.com/o/kit/archive/refs/tags/1.2.3.tar.gz"}));
    EXPECT_EQ(strings(repositoryArchives("gitlab.example.org/group/sub/kit.git", "@local/kit:1.2.3")).first(),
              "https://gitlab.example.org/group/sub/kit/-/archive/v1.2.3/kit-v1.2.3.tar.gz");
    EXPECT_EQ(strings(repositoryArchives("codeberg.org/o/kit", "@mine/kit:1.2.3")).first(),
              "https://codeberg.org/o/kit/archive/v1.2.3.tar.gz");
    for (const char* bad: {"http://github.com/o/kit", "https://user:pw@github.com/o/kit", "https://github.com/kit",
                           "https://github.com/o/kit?x=1", "https://github.com/o/../kit", "https://github.com:8443/o/kit",
                           "file:///home/o/kit", ""}) {
        EXPECT_TRUE(repositoryArchives(bad, "@local/kit:1.2.3").isEmpty()) << bad;
    }
    EXPECT_TRUE(repositoryArchives("https://github.com/o/kit", "@preview/kit:1.2.3").isEmpty()) << "Typst Universe's";
    EXPECT_TRUE(repositoryArchives("https://github.com/o/kit", "@local/kit:1.2").isEmpty());
}

TEST(TypstPackages, onlyPlainSpecsOfTypstUniverseHaveAnAddress) {
    EXPECT_EQ(typst::packageUrl("@preview/cetz:0.4.0").toString(), "https://packages.typst.org/preview/cetz-0.4.0.tar.gz");
    EXPECT_FALSE(typst::packageUrl("@local/kit:0.2.2").isValid());
    EXPECT_FALSE(typst::packageUrl("@preview/../x:1.0.0").isValid());
    EXPECT_FALSE(typst::packageUrl("@preview/cetz:0.4").isValid());
    EXPECT_FALSE(typst::packageUrl("@preview/cetz:0.4.0?x").isValid());
}

TEST_F(TypstUiTest, aClickOnThePagesGoesToTheTextAndTheCursorIsShownThere) {
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
    ASSERT_TRUE(made(2));
    setCursor(3);
    ASSERT_TRUE(until([&] { return document()->spotPage() == 0; }));
    ASSERT_TRUE(until([&] { return findItem("typstSpot", true) != nullptr; }));
    const size_t steps = pages();
    // The second page
    controller->tabManager().currentView()->getViewController().scrollToPage(1);
    nextFrame();
    clickPage(1, {80, 92});
    ASSERT_TRUE(until([&] { return cursor() == 34; })) << cursor();
    ASSERT_TRUE(until([&] { return document()->spotPage() == 1; }));
    EXPECT_EQ(pages(), steps) << "nothing is drawn on the pages";
    EXPECT_FALSE(session().isModified());
    nextFrame();
    const QRectF spot = sceneRect(findItem("typstSpot", true));
    EXPECT_TRUE(spot.contains(at(1, {80, 92}))) << spot.x() << " " << spot.y();
}

// Whatever tool is in hand (it stays from the document before), with the mouse, the pen and a finger
TEST_F(TypstUiTest, aTapOnThePagesGoesToTheTextWithEveryTool) {
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
    ASSERT_TRUE(made(2));
    static QPointingDevice pen("test pen", 4711, QInputDevice::DeviceType::Stylus, QPointingDevice::PointerType::Pen,
                               QInputDevice::Capability::Position | QInputDevice::Capability::Pressure, 1, 3);
    static QPointingDevice* finger = QTest::createTouchDevice(QInputDevice::DeviceType::TouchScreen);
    const auto tablet = [&](QEvent::Type type, QPoint to, Qt::MouseButtons buttons, double pressure) {
        QTabletEvent e(type, &pen, QPointF(to), window->mapToGlobal(QPointF(to)), pressure, 0.f, 0.f, 0.f, 0.0, 0.f,
                       Qt::NoModifier, Qt::LeftButton, buttons);
        QCoreApplication::sendEvent(window, &e);
    };
    int page = 0;
    for (size_t i = 1; i < toolNames.size(); ++i) {
        const std::string name(toolNames[i]);
        if (name == "showFloatingToolbox") {
            continue;  // (no tool to hold)
        }
        controller->selectTool(QString::fromStdString(name));
        for (const char* with: {"mouse", "pen", "finger"}) {
            // The two pages in turn: never the second tap of a double one
            page = 1 - page;
            controller->tabManager().currentView()->getViewController().scrollToPage(static_cast<size_t>(page));
            nextFrame();
            const QPoint to = at(page, {80, 92});
            if (with[0] == 'm') {
                QTest::mouseClick(window, Qt::LeftButton, {}, to);
            } else if (with[0] == 'p') {
                tablet(QEvent::TabletPress, to, Qt::LeftButton, 0.4);
                tablet(QEvent::TabletRelease, to, Qt::NoButton, 0.0);
            } else {
                QTest::touchEvent(window, finger).press(0, to);
                QTest::touchEvent(window, finger).release(0, to);
            }
            EXPECT_TRUE(until([&] { return page == 1 ? cursor() == 34 : cursor() < 22; }, 1000))
                    << with << " with the tool " << name << ": the cursor is at " << cursor();
        }
    }
    EXPECT_FALSE(session().isModified());
    PenHover::instance().reset();
    controller->selectTool("pen");
}

TEST_F(TypstUiTest, thePagesFollowTheCursorButNotTheTyping) {
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
    ASSERT_TRUE(made(2));
    ViewController& view = controller->tabManager().currentView()->getViewController();
    const double top = view.scrollPosition().y();
    area()->forceActiveFocus();
    setCursor(40);  // (the second page's text)
    ASSERT_TRUE(until([&] { return view.scrollPosition().y() > top + 100; })) << "its place comes into view";
    ASSERT_TRUE(until([&] { return !document()->pending(); }));
    wait(400);  // (the scrolling there is animated)
    // Scrolled away by hand: typing leaves the pages there
    view.scrollToPage(0);
    const double away = view.scrollPosition().y();
    const double zoom = view.zoom();
    type("abc");
    ASSERT_TRUE(until([&] { return !document()->pending(); }));
    wait(100);
    EXPECT_DOUBLE_EQ(view.scrollPosition().y(), away);
    EXPECT_DOUBLE_EQ(view.zoom(), zoom);
}

// The place is at the lower edge of the view, just to be seen: the new pages do not move it to the middle
TEST_F(TypstUiTest, thePagesStayWhereTheyAreWhileThePlaceIsInView) {
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
    ASSERT_TRUE(made(2));
    CanvasView& canvas = *controller->tabManager().currentView();
    ViewController& view = canvas.getViewController();
    area()->forceActiveFocus();
    setCursor(40);  // (the second page's text)
    ASSERT_TRUE(until([&] { return document()->spotPage() == 1 && !document()->pending(); }));
    wait(100);
    const QRectF spot = document()->spotRect();
    const double below = canvas.pageViewRect(1).y() + spot.center().y() * view.zoom() - view.viewSize().height() + 15;
    view.setScrollPosition(view.scrollPosition() + QPointF(0, below));
    wait(100);
    ASSERT_TRUE(canvas.showsPlace(1, document()->spotRect()));
    const double y = view.scrollPosition().y();
    type("abc");
    ASSERT_TRUE(until([&] { return !document()->pending(); }));
    wait(100);
    ASSERT_TRUE(canvas.showsPlace(1, document()->spotRect()));
    EXPECT_DOUBLE_EQ(view.scrollPosition().y(), y);
}

TEST_F(TypstUiTest, findAndReplaceWorkOnTheSource) {
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
    ASSERT_TRUE(made(2));
    area()->forceActiveFocus();
    setCursor(0);
    key(Qt::Key_H, Qt::ControlModifier);
    QQuickItem* field = findItem("searchField", true);
    ASSERT_TRUE(field);
    ASSERT_TRUE(until([&] { return field->hasActiveFocus(); }));
    type("page");
    key(Qt::Key_Return);
    ASSERT_TRUE(until([&] { return area()->property("selectedText").toString() == "page"; }));
    EXPECT_TRUE(findItem("searchStatus", true)->property("text").toString().endsWith("/ 3"));
    EXPECT_EQ(area()->property("selectionStart").toInt(), 6);
    key(Qt::Key_Return);
    EXPECT_EQ(area()->property("selectionStart").toInt(), 23) << "(#pagebreak)";
    key(Qt::Key_Return, Qt::ShiftModifier);
    EXPECT_EQ(area()->property("selectionStart").toInt(), 6);
    QQuickItem* with = findItem("replaceField", true);
    ASSERT_TRUE(with);
    click(findItem("replaceWholeWord", true));
    with->forceActiveFocus();
    type("leaf");
    click(findItem("replaceAllButton", true));
    EXPECT_EQ(text(), "First leaf\nmore of it\n#pagebreak()\nSecond leaf\n");
    controller->undo();
    EXPECT_EQ(text(), "First page\nmore of it\n#pagebreak()\nSecond page\n") << "one step";
}

TEST_F(TypstUiTest, onAPhoneTheSourceOrThePagesAreShown) {
    ASSERT_NO_FATAL_FAILURE(show({390, 800}));
    ASSERT_TRUE(made(2));
    nextFrame();
    EXPECT_FALSE(findItem("typstPanel", true)) << "a file with text: its pages";
    QQuickItem* toSource = findItem("typstShowSource", true);
    ASSERT_TRUE(toSource);
    // A tap on the pages says where, "Source" goes there
    controller->tabManager().currentView()->getViewController().scrollToPage(1);
    nextFrame();
    clickPage(1, {80, 92});
    ASSERT_TRUE(until([&] { return document()->spotPage() == 1; }));
    click(toSource);
    ASSERT_TRUE(until([&] { return findItem("typstPanel", true) != nullptr; }));
    EXPECT_EQ(cursor(), 34);
    EXPECT_TRUE(area()->hasActiveFocus());
    auto* panel = findItem("typstPanel", true);
    EXPECT_NEAR(panel->width(), find<QQuickItem>("canvas")->width(), 1);
    type("X");
    EXPECT_TRUE(text().contains("#pagebreak()X"));
    click(findItem("typstShowPages", true));
    ASSERT_TRUE(until([&] { return findItem("typstPanel", true) == nullptr; }));
    ASSERT_TRUE(until([&] { return document()->spotPage() == 1 && !document()->pending(); }));
}

TEST_F(TypstUiTest, eachFileKeepsItsHistoryAndItsPlace) {
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
    ASSERT_TRUE(made(2));
    area()->forceActiveFocus();
    setCursor(5);
    type("ly");
    const fs::path second = file.parent_path() / "second.typ";
    writeFile(second, "Another\n");
    ASSERT_TRUE(controller->openPath(test::qstr(second)));
    ASSERT_TRUE(until([&] { return area() && text() == "Another\n"; }));
    EXPECT_FALSE(controller->canUndo());
    ASSERT_TRUE(made(1));
    controller->tabManager().setCurrentIndex(controller->tabManager().indexOfFile(file));
    ASSERT_TRUE(until([&] { return area() && text().startsWith("Firstly"); }));
    EXPECT_EQ(cursor(), 7);
    controller->undo();
    EXPECT_TRUE(text().startsWith("First page"));
    // Another kind of document: neither the source nor its marks
    controller->newDocument();
    EXPECT_FALSE(findItem("typstPanel", true));
    EXPECT_FALSE(findItem("typstPages", true));
}

TEST_F(TypstUiTest, readOnlyShowsThePagesOnly) {
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
    ASSERT_TRUE(made(2));
    controller->setReadingMode(true);
    EXPECT_FALSE(document()->editable());
    EXPECT_FALSE(controller->canUndo());
    controller->setReadingMode(false);
    EXPECT_TRUE(document()->editable());
}

TEST_F(TypstUiTest, withoutTheCompilerTheWindowSaysSo) {
    TypstControl::setFactory(FakeTypesetter::missing("The library was not found."));
    for (const QSize size: {QSize(1400, 900), QSize(390, 800)}) {
        ASSERT_NO_FATAL_FAILURE(show(size));
        ASSERT_TRUE(until([&] { return document()->state() == "missing"; }));
        nextFrame();
        EXPECT_TRUE(findItem("typstMissing", true));
        if (size.width() < 720) {
            click(findItem("typstShowSource", true));
        }
        ASSERT_TRUE(until([&] { return findItem("typstState", true) != nullptr; }));
        EXPECT_TRUE(findItem("typstState", true)->property("text").toString().contains("not available"));
        area()->forceActiveFocus();
        setCursor(0);
        type("Z");
        ASSERT_TRUE(controller->save());
        EXPECT_TRUE(readFile(file).starts_with("ZF") || readFile(file).starts_with("ZZF"));
        closeApp();
    }
}

TEST_F(TypstUiTest, aTextThatDoesNotEndCanBeStoppedAndTheWindowClosed) {
    writeFile(file, "#endless\n");
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
    ASSERT_TRUE(until([&] { return findItem("typstStop", true) != nullptr; }));
    nextFrame();
    click(findItem("typstStop", true));
    ASSERT_TRUE(until([&] { return document()->state() == "stopped"; }));
    ASSERT_TRUE(until([&] { return findItem("typstAgain", true) != nullptr; }));
    click(findItem("typstAgain", true));
    ASSERT_TRUE(until([&] { return document()->working(); }));
    QElapsedTimer time;
    time.start();
    closeApp();
    EXPECT_LT(time.elapsed(), 3000);
}

TEST_F(TypstUiTest, aNewTypstDocumentIsMadeInTheLibrary) {
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}, false));
    ASSERT_TRUE(until([&] { return find("newTypstItem") != nullptr; }));
    QMetaObject::invokeMethod(find("newTypstItem"), "triggered");
    QObject* dialog = find("textFileDialog");
    ASSERT_TRUE(waitOpened(dialog, true));
    find("textFileName")->setProperty("text", "letter");
    QMetaObject::invokeMethod(dialog, "accept");
    ASSERT_TRUE(until([&] { return document() && area(); }));
    EXPECT_TRUE(fs::exists(file.parent_path() / "letter.typ"));
    EXPECT_EQ(text(), "");
    ASSERT_TRUE(made(1));
    area()->forceActiveFocus();
    type("Dear");
    EXPECT_EQ(text(), "Dear");
}

// --- with the real compiler ------------------------------------------------------------------------------

TEST_F(TypstRealUiTest, aProjectWithPackages) {
    const QString project = qEnvironmentVariable("XQT_TYPST_PROJECT");
    if (project.isEmpty()) {
        GTEST_SKIP() << "XQT_TYPST_PROJECT=<main.typ> (downloads its packages)";
    }
    file = fs::path(project.toStdString());
    if (!packagePath.isEmpty()) {
        qputenv("TYPST_PACKAGE_PATH", packagePath);  // (the caller's)
    }
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
    const auto settled = [&] { return document()->state() != "waiting" && !document()->pending(); };
    for (int round = 0; round < 5; ++round) {
        ASSERT_TRUE(until(settled, 300000));
        const QStringList wanted = document()->downloadablePackages();
        std::printf("round %d: %s, %d errors; to download: %s; others: %s\n", round,
                    qPrintable(document()->state()), document()->errorCount(), qPrintable(wanted.join(", ")),
                    qPrintable(document()->otherPackages().join(", ")));
        QString from, spec;
        for (const QString& pair: qEnvironmentVariable("XQT_TYPST_REPOSITORIES").split(u' ', Qt::SkipEmptyParts)) {
            if (document()->otherPackages().contains(pair.section(u'=', 0, 0))) {
                spec = pair.section(u'=', 0, 0);
                from = pair.section(u'=', 1);
            }
        }
        if (!from.isEmpty()) {
            ASSERT_TRUE(document()->downloadFromRepository(spec, from));
        } else if (wanted.isEmpty()) {
            break;
        } else {
            document()->downloadPackages();
        }
        ASSERT_TRUE(until([&] { return document()->packagesState() != "downloading"; }, 300000));
        if (document()->packagesState() == "failed") {
            FAIL() << document()->packagesMessage().toStdString();
        }
        ASSERT_TRUE(until([&] { return document()->pending(); }, 5000) || settled());
    }
    for (const QVariant& d: document()->diagnostics()) {
        const QVariantMap m = d.toMap();
        std::printf("  %s %s:%d %s\n", m["error"].toBool() ? "error" : "warning", qPrintable(m["file"].toString()),
                    m["line"].toInt(), qPrintable(m["message"].toString()));
    }
    std::printf("pages: %zu, a part of: '%s'\n", pages(), qPrintable(document()->mainName()));
    // Review on it: frozen pages, their places found through its texts (nothing of it is left in the project after)
    const fs::path reviews = fs::path(project.toStdString()).parent_path() / ".review";
    const bool hadReviews = fs::exists(reviews);
    Bin bin;
    xqt::SystemApps::setInstance(&bin);
    QElapsedTimer took;
    took.start();
    ASSERT_TRUE(typst().enterReview());
    std::printf("review copy: %lld ms\n", static_cast<long long>(took.elapsed()));
    TypstDocument* d = document();
    ASSERT_TRUE(until([&] { return d->isFrozen(); }, 120000));
    const int at = static_cast<int>(text().size() / 2);
    setCursor(at);
    EXPECT_TRUE(until([&] { return d->spotPage() >= 0; }, 120000)) << "the cursor's place on the frozen pages";
    std::printf("frozen spot: page %d, %lld ms\n", d->spotPage(), static_cast<long long>(took.elapsed()));
    ASSERT_TRUE(typst().resolveReview(typst().reviewPath()));
    closeApp();
    xqt::SystemApps::setInstance(nullptr);
    if (!hadReviews) {
        fs::remove_all(reviews);
    }
}

TEST_F(TypstUiTest, anIncludedFileShowsThePagesOfItsDocument) {
    const fs::path folder = file.parent_path() / "thesis";
    writeFile(folder / "main.typ", "Title page\n#pagebreak()\n#include \"content/one.typ\"\n");
    writeFile(folder / "content" / "one.typ", "= One\nThe first chapter\n");
    file = folder / "content" / "one.typ";
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
    EXPECT_EQ(document()->mainName(), "../main.typ");
    ASSERT_TRUE(made(2)) << "the document's two pages, not the chapter's one";
    ASSERT_TRUE(findItem("typstPartOf", true)) << "it is said";
    // On its own again
    click(findItem("typstCompileAlone", true));
    EXPECT_FALSE(findItem("typstPartOf", true));
    EXPECT_EQ(document()->mainName(), "");
    ASSERT_TRUE(made(1));
}

TEST_F(TypstUiTest, theFilesOfOneDocumentShareItsPages) {
    const fs::path folder = file.parent_path() / "thesis";
    const fs::path chapter = folder / "content" / "one.typ";
    writeFile(folder / "main.typ", "Title page\n#pagebreak()\n#include \"content/one.typ\"\n");
    writeFile(chapter, "= One\nThe first chapter\n");
    file = folder / "main.typ";
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
    ASSERT_TRUE(made(2));
    TypstDocument* main = document();
    const int before = FakeTypesetter::runs;
    ASSERT_TRUE(controller->openPath(test::qstr(chapter)));
    ASSERT_TRUE(until([&] { return document() != main && document()->state() == "ok" && pages() == 2; }));
    EXPECT_EQ(document()->mainName(), "../main.typ");
    EXPECT_EQ(FakeTypesetter::runs, before) << "the pages of the open document are taken, not made again";
    // A change in the chapter: made once, and both have it
    // (the fake leaves #include as it is: what counts is how often it is made)
    area()->setProperty("text", "= One\nThe first chapter, changed\n");
    ASSERT_TRUE(until([&] { return FakeTypesetter::runs > before && !main->pending() && !document()->pending(); }));
    wait(300);
    EXPECT_EQ(FakeTypesetter::runs, before + 1) << "made once for both";
    EXPECT_EQ(document()->state(), "ok");
}

TEST_F(TypstUiTest, aFileIncludedByNothingIsItsOwnDocument) {
    writeFile(file.parent_path() / "other.typ", "#include \"elsewhere.typ\"\n");
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
    EXPECT_EQ(document()->mainName(), "");
    ASSERT_TRUE(made(2));
}

TEST_F(TypstRealUiTest, theplacesOfAnIncludedFileGoBothWays) {
    const fs::path folder = file.parent_path() / "thesis";
    writeFile(folder / "main.typ", "#set page(height: 10cm)\nTitle page\n#pagebreak()\n#include \"content/one.typ\"\n");
    const std::string chapter = "= One\n\nThe first chapter has some words.\n\n#pagebreak()\nAnd a second page of it.\n";
    writeFile(folder / "content" / "one.typ", chapter);
    file = folder / "content" / "one.typ";
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
    ASSERT_EQ(document()->mainName(), "../main.typ");
    ASSERT_TRUE(until([&] { return document()->state() == "ok" && !document()->pending(); }, 30000));
    EXPECT_EQ(pages(), 3u);
    ViewController& view = controller->tabManager().currentView()->getViewController();
    for (const auto& [word, page]: {std::pair{QString("words"), 1}, {QString("second"), 2}}) {
        const int from = static_cast<int>(text().indexOf(word));
        area()->forceActiveFocus();
        setCursor(from + 1);
        wait(100);  // (the spot of the cursor before may be on that page too)
        ASSERT_TRUE(until([&] { return document()->spotPage() == page && document()->spotCaret() >= 0; }))
                << word.toStdString() << " " << document()->spotPage();
        const QRectF box = document()->spotRect();
        const qreal caret = document()->spotCaret();
        setCursor(0);
        wait(100);
        view.scrollToPageRect(static_cast<size_t>(page), box);
        nextFrame();
        clickPage(page, {box.x() + std::max<qreal>(caret, 1), box.center().y()});
        EXPECT_TRUE(until([&] { return std::abs(cursor() - from) <= word.size(); }))
                << word.toStdString() << " is at " << from << ", the cursor went to " << cursor();
    }
    // An error typed in it is listed at its place, not saved
    area()->setProperty("text", text() + "#nothing-like-this\n");
    ASSERT_TRUE(until([&] { return document()->state() == "errors" && !document()->pending(); }, 30000));
    const QVariantMap e = document()->diagnostics().value(0).toMap();
    EXPECT_EQ(e["file"].toString(), "") << "in this file";
    EXPECT_GT(e["line"].toInt(), 5);
}

TEST_F(TypstRealUiTest, aClickOnTheTextOfAnIncludedFileOpensItThere) {
    const fs::path folder = file.parent_path() / "thesis";
    const std::string chapter = "= One\n\nThe first chapter.\n\n#pagebreak()\nAnd a second page of it.\n";
    writeFile(folder / "main.typ", "#set page(height: 10cm)\nTitle page\n#pagebreak()\n#include \"content/one.typ\"\n");
    writeFile(folder / "content" / "one.typ", chapter);
    file = folder / "main.typ";
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
    ASSERT_TRUE(until([&] { return document()->state() == "ok" && !document()->pending(); }, 30000));
    TypstDocument* main = document();
    const auto there = main->result()->forFile("content/one.typ", QString::fromStdString(chapter))
                               ->pageOf(static_cast<qsizetype>(chapter.find("second") + 1));
    ASSERT_TRUE(there && there->page == 2);
    ViewController& view = controller->tabManager().currentView()->getViewController();
    view.scrollToPageRect(2, there->box);
    nextFrame();
    clickPage(2, {there->box.x() + std::max<qreal>(there->caret, 1), there->box.center().y()});
    ASSERT_TRUE(until([&] { return document() != main && document()->hasPages(); }, 30000));
    EXPECT_EQ(document()->mainName(), "../main.typ");
    EXPECT_TRUE(until([&] { return document()->spotPage() == 2; })) << "the cursor is at that line";
    EXPECT_TRUE(until([&] {
        return controller->tabManager().currentView()->showsPlace(2, document()->spotRect());
    })) << "and the pages show it";
}

TEST_F(TypstRealUiTest, inReviewATapOnTheTextOfAnIncludedFileOpensItBesideTheFrozenPages) {
    Bin bin;
    xqt::SystemApps::setInstance(&bin);
    const fs::path folder = file.parent_path() / "thesis";
    const std::string chapter = "= One\n\nThe first chapter.\n\n#pagebreak()\nAnd a second page of it.\n";
    writeFile(folder / "main.typ", "#set page(height: 10cm)\nTitle page\n#pagebreak()\n#include \"content/one.typ\"\n");
    writeFile(folder / "content" / "one.typ", chapter);
    file = folder / "main.typ";
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
    ASSERT_TRUE(until([&] { return document()->state() == "ok" && !document()->pending(); }, 30000));
    TypstDocument* main = document();
    const auto there = main->result()->forFile("content/one.typ", QString::fromStdString(chapter))
                               ->pageOf(static_cast<qsizetype>(chapter.find("second") + 1));
    ASSERT_TRUE(there && there->page == 2);
    ASSERT_TRUE(typst().enterReview());
    ASSERT_TRUE(until([&] { return main->isFrozen(); }, 30000));
    const QString copy = typst().reviewPath();
    ASSERT_TRUE(until([&] { return main->frozenReady(); }, 30000));
    // A tap on the chapter's text on the frozen pages
    ASSERT_TRUE(main->goToSource(2, there->box.center()));
    ASSERT_TRUE(until([&] { return document() != main && document()->ownFile().filename() == "one.typ"; }, 30000))
            << "the chapter in the source panel";
    EXPECT_TRUE(typst().reviewing()) << "still the frozen pages";
    EXPECT_EQ(typst().reviewPath(), copy);
    EXPECT_TRUE(document()->isFrozen());
    EXPECT_TRUE(until([&] { return document()->spotPage() == 2; })) << "the cursor at that line, on the frozen pages";
    EXPECT_TRUE(text().contains("second page")) << "its text";
    closeApp();
    xqt::SystemApps::setInstance(nullptr);
}

TEST_F(TypstRealUiTest, theFrozenPagesAndThePagesNowShowTheSameTextOfAChapter) {
    Bin bin;
    xqt::SystemApps::setInstance(&bin);
    const fs::path folder = file.parent_path() / "thesis";
    std::string chapter = "= One\n\n";
    for (int i = 1; i <= 4; ++i) {
        chapter += "#pagebreak()\nPage " + std::to_string(i) + " of the chapter, with some words on it.\n";
    }
    writeFile(folder / "main.typ", "#set page(height: 10cm)\nTitle page\n#pagebreak()\n#include \"content/one.typ\"\n");
    writeFile(folder / "content" / "one.typ", chapter);
    file = folder / "main.typ";
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
    ASSERT_TRUE(until([&] { return document()->state() == "ok" && !document()->pending(); }, 30000));
    const int sourceTab = controller->tabManager().currentIndex();
    ASSERT_TRUE(typst().enterReview());
    ASSERT_TRUE(until([&] { return document()->frozenReady(); }, 30000));
    const int copyTab = controller->tabManager().currentIndex();
    // Two pages more in front of the chapter
    area()->setProperty("text", QString("#set page(height: 10cm)\nTitle page\n#pagebreak()\nNew\n#pagebreak()\nNewer\n"
                                        "#pagebreak()\n#include \"content/one.typ\"\n"));
    ASSERT_TRUE(until([&] { return !document()->pending() && document()->state() == "ok"; }, 30000));
    wait(200);
    ViewController& frozenView = controller->tabManager().view(copyTab)->getViewController();
    ViewController& nowView = controller->tabManager().view(sourceTab)->getViewController();
    frozenView.scrollToPage(4);
    nextFrame();
    const size_t frozenPage = frozenView.pageInView();
    controller->tabManager().setCurrentIndex(sourceTab);
    EXPECT_TRUE(until([&] { return nowView.pageInView() == frozenPage + 2; }))
            << "the same text, two pages further back: " << frozenPage << " → " << nowView.pageInView();
    closeApp();
    xqt::SystemApps::setInstance(nullptr);
}

// Go to a heading (Ctrl+Shift+O, qt/docs/features/navigation.md): the headings of the whole document, those of an
// included file among them; the chosen one's file is shown with the cursor at it, and Back returns.
TEST_F(TypstRealUiTest, goToAHeadingListsTheHeadingsOfAllFilesAndOpensTheOneItIsIn) {
    const fs::path folder = file.parent_path() / "book";
    writeFile(folder / "main.typ", "#set page(height: 10cm)\n= Start\nTitle page\n#pagebreak()\n#include \"content/one.typ\"\n");
    const std::string chapter = "= One\nWords.\n#pagebreak()\n#pagebreak()\n== Deep down\nMore words.\n"
                                "#figure(rect(), caption: [A sleepy cat]) <fig:cat>\n";
    writeFile(folder / "content" / "one.typ", chapter);
    file = folder / "main.typ";
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
    ASSERT_TRUE(until([&] { return document()->state() == "ok" && !document()->pending(); }, 30000));
    const auto headings = [&] {
        QVariantList h;
        QMetaObject::invokeMethod(controller->outlineModel(), "headings", Q_RETURN_ARG(QVariantList, h));
        return h.size();
    };
    ASSERT_TRUE(until([&] { return headings() == 3; })) << "also those folded in the contents";
    area()->forceActiveFocus();
    key(Qt::Key_O, Qt::ControlModifier | Qt::ShiftModifier);
    ASSERT_TRUE(until([&] { return findItem("headingsField", true) && findItem("headingsField")->hasActiveFocus(); }));
    QQuickItem* list = findItem("headingsList", true);
    EXPECT_EQ(list->property("count").toInt(), 3) << "Start, One, Deep down: of both files";
    if (qEnvironmentVariableIsSet("XQT_HEADING_SHOT")) {
        wait(300);
        window->grabWindow().save(qEnvironmentVariable("XQT_HEADING_SHOT"));
    }
    // On the screen: room for its rows, below the window's bars, in its middle
    ASSERT_TRUE(until([&] { return list->height() >= 3 * 30; })) << "rows shown: " << list->height();
    const QRectF box(list->mapToScene(QPointF(0, 0)), QSizeF(list->width(), list->height()));
    EXPECT_GE(box.top(), findItem("tabStrip")->height() + 40) << "below the bars, not over them";
    EXPECT_NEAR(box.center().x(), window->width() / 2.0, 20) << "in the window's middle";
    type("deep");
    EXPECT_EQ(list->property("count").toInt(), 1);
    key(Qt::Key_Return);
    ASSERT_TRUE(until([&] { return document() && document()->session() &&
                                   document()->session()->documentFile().filename() == "one.typ"; }));
    const int heading = static_cast<int>(QString::fromStdString(chapter).indexOf("== Deep down"));
    EXPECT_TRUE(until([&] {
        const int at = document()->cursorPosition();
        return at >= heading && at <= heading + 12;
    })) << "the cursor at the heading: " << document()->cursorPosition() << ", it is at " << heading;
    EXPECT_EQ(controller->pageNumber(), 4) << "its page";
    controller->navigateBack();
    EXPECT_TRUE(until([&] { return document()->session()->documentFile().filename() == "main.typ"; }));

    // Searching: labels and figures too, after the headings; not before typing
    area()->forceActiveFocus();
    key(Qt::Key_O, Qt::ControlModifier | Qt::ShiftModifier);
    ASSERT_TRUE(until([&] { return findItem("headingsField", true) && findItem("headingsField")->hasActiveFocus(); }));
    EXPECT_EQ(list->property("count").toInt(), 3) << "headings only, before typing";
    type("o");
    EXPECT_EQ(list->property("count").toInt(), 2) << "One and Deep down match, the figure does not";
    key(Qt::Key_Backspace);
    type("cat");
    ASSERT_EQ(list->property("count").toInt(), 1) << "the figure, by its caption and its label";
    key(Qt::Key_Return);
    ASSERT_TRUE(until([&] { return document()->session()->documentFile().filename() == "one.typ"; }));
    const int figure = static_cast<int>(QString::fromStdString(chapter).indexOf("#figure"));
    EXPECT_TRUE(until([&] {
        const int at = document()->cursorPosition();
        return at >= figure && at <= static_cast<int>(chapter.size());
    })) << "the cursor at the figure: " << document()->cursorPosition() << ", it is at " << figure;
}

TEST_F(TypstRealUiTest, theReportIsShownAndItsPlacesAreFoundBothWays) {
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
    ASSERT_TRUE(until([&] { return !document()->pending(); }, 30000));
    ASSERT_EQ(document()->state(), "ok")
            << document()->diagnostics().value(0).toMap()["message"].toString().toStdString();
    const QString source = text();
    ViewController& view = controller->tabManager().currentView()->getViewController();
    int back = 0;
    // Headings, a paragraph, a formula, a page further back
    const QStringList words{"Introduction", "measurements", "rho", "Evaluation", "numbered\n"};
    for (const QString& word: words) {
        const int from = static_cast<int>(source.lastIndexOf(word));
        ASSERT_GE(from, 0) << word.toStdString();
        area()->forceActiveFocus();
        setCursor(from + 1);
        ASSERT_TRUE(until([&] { return document()->spotPage() >= 0; })) << word.toStdString();
        wait(100);
        const int page = document()->spotPage();
        const QRectF box = document()->spotRect();
        const qreal caret = document()->spotCaret();
        back = std::max(back, page);
        nextFrame();
        EXPECT_TRUE(controller->tabManager().currentView()->showsPlace(static_cast<size_t>(page), box))
                << "the pages follow: " << word.toStdString();
        // Somewhere else, then a click there
        setCursor(0);
        wait(100);
        view.scrollToPage(static_cast<size_t>(page));
        view.scrollToPageRect(static_cast<size_t>(page), box);
        nextFrame();
        clickPage(page, {box.x() + std::max<qreal>(caret, 1), box.center().y()});
        EXPECT_TRUE(until([&] { return std::abs(cursor() - from) <= word.size(); }))
                << word.toStdString() << " is at " << from << ", the cursor went to " << cursor();
    }
    EXPECT_GE(back, 1) << "one of them is on a page further back";
}

TEST_F(TypstRealUiTest, theFrozenPagesOfAReviewLeadToTheTextAsItIsNow) {
    Bin bin;
    xqt::SystemApps::setInstance(&bin);
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
    ASSERT_TRUE(until([&] { return !document()->pending(); }, 30000));
    ASSERT_EQ(document()->state(), "ok");
    TypstDocument* d = document();
    setCursor(static_cast<int>(text().lastIndexOf("Evaluation")) + 1);
    wait(300);  // (its place found)
    ASSERT_GE(d->spotPage(), 1) << "a page further back";
    const int page = d->spotPage();
    ASSERT_TRUE(typst().enterReview());
    ASSERT_TRUE(until([&] { return d->isFrozen() && d->spotPage() == page; }, 30000)) << "on the frozen pages";
    // Two pages more in front: on the pages now it is two further back, on the frozen ones where it was
    area()->setProperty("text", "#pagebreak()\n#pagebreak()\n" + text());
    const int now = static_cast<int>(text().lastIndexOf("Evaluation"));
    setCursor(now + 1);
    wait(300);
    EXPECT_EQ(d->spotPage(), page);
    const QRectF box = d->spotRect();
    QSignalSpy cursorTo(d, &TypstDocument::cursorRequested);
    ASSERT_TRUE(d->goToSource(page, box.center()));
    ASSERT_EQ(cursorTo.size(), 1);
    EXPECT_LE(std::abs(cursorTo.at(0).at(0).toInt() - now), 12) << "a tap there: in the text now";
    closeApp();
    xqt::SystemApps::setInstance(nullptr);
}

TEST_F(TypstRealUiTest, anErrorOfTheCompilerIsAtItsPlace) {
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
    ASSERT_TRUE(until([&] { return document()->state() == "ok"; }, 30000));
    const size_t before = pages();
    area()->setProperty("text", text() + "\n#nothing-of-this-name\n");
    ASSERT_TRUE(until([&] { return document()->state() == "errors"; }, 30000));
    EXPECT_EQ(pages(), before);
    ASSERT_TRUE(document()->goToDiagnostic(0));
    EXPECT_EQ(text().mid(cursor(), 7), "nothing");
}

TEST_F(TypstRealUiTest, anErrorOfAnIncludedFileOpensIt) {
    const fs::path chapter = file.parent_path() / "chapter.typ";
    ASSERT_TRUE(fs::exists(chapter));
    writeFile(chapter, readFile(chapter) + "\n#not-there\n");
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
    ASSERT_TRUE(until([&] { return document()->state() == "errors"; }, 30000));
    EXPECT_FALSE(document()->hasPages());
    ASSERT_TRUE(until([&] { return findItem("typstDiagnostic0", true) != nullptr; }));
    nextFrame();
    click(findItem("typstDiagnostic0", true));
    ASSERT_TRUE(until([&] { return session().textFile()->path() == chapter && area(); }));
    EXPECT_EQ(text().mid(cursor(), 4), "#not");
    // Put right and saved: the document that includes it is made again
    controller->tabManager().setCurrentIndex(controller->tabManager().indexOfFile(file));
    std::string fixed = readFile(chapter);
    fixed.resize(fixed.size() - std::string("\n#not-there\n").size());
    writeFile(chapter, fixed);
    ASSERT_TRUE(until([&] { return document()->state() == "ok" && document()->hasPages(); }, 20000));
}

TEST_F(TypstRealUiTest, closingDoesNotWaitForARealTextWithoutEnd) {
    writeFile(file, "#for a in range(1000000) { for b in range(1000000) { let c = a * b } }\n");
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
    ASSERT_TRUE(until([&] { return document()->slow(); }, 10000));
    // The window goes on meanwhile
    area()->forceActiveFocus();
    type("a");
    EXPECT_TRUE(text().startsWith("a"));
    QElapsedTimer time;
    time.start();
    closeApp();
    EXPECT_LT(time.elapsed(), 3000);
}

TEST_F(TypstRealUiTest, pictures) {
    const QString folder = qEnvironmentVariable("XQT_TYPST_SHOTS");
    if (folder.isEmpty()) {
        GTEST_SKIP() << "XQT_TYPST_SHOTS=<folder> saves pictures of the window";
    }
    const std::string source = readFile(file);
    const auto save = [&](const QString& name) {
        nextFrame();
        wait(400);  // (the pages drawn at their zoom)
        EXPECT_TRUE(window->grabWindow().save(folder + "/typst-" + name + ".png"));
    };
    for (const auto& [name, size]: {std::pair{QStringLiteral("desktop"), QSize(1400, 900)},
                                    {QStringLiteral("tablet"), QSize(834, 1112)},
                                    {QStringLiteral("phone"), QSize(390, 844)}}) {
        writeFile(file, source);
        ASSERT_NO_FATAL_FAILURE(show(size));
        ASSERT_TRUE(until([&] { return document()->state() == "ok" && !document()->pending(); }, 30000));
        const bool phone = size.width() < 720;
        document()->setCursor(static_cast<int>(source.rfind("measurements")) + 3, true);
        QMetaObject::invokeMethod(document(), "cursorRequested",
                                  Q_ARG(int, static_cast<int>(source.rfind("measurements")) + 3));
        save(name);
        if (phone) {
            click(findItem("typstShowSource", true));
            save(name + "-source");
        }
        area()->forceActiveFocus();
        setCursor(static_cast<int>(text().indexOf("As @tunnel")));
        type("#wrong ");
        ASSERT_TRUE(until([&] { return document()->state() == "errors"; }, 30000));
        save(name + "-error");
        if (phone) {
            click(findItem("typstShowPages", true));
            save(name + "-error-pages");
        }
        closeApp();
    }
    TypstControl::setFactory(FakeTypesetter::missing("The Typst library (libxqt_rust.so) was not found."));
    writeFile(file, source);
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
    ASSERT_TRUE(until([&] { return document()->state() == "missing"; }));
    save("missing");
}

TEST_F(TypstRealUiTest, bench) {
    if (qEnvironmentVariableIsEmpty("XQT_TYPST_BENCH")) {
        GTEST_SKIP() << "XQT_TYPST_BENCH=1 measures";
    }
    const auto memory = [](const char* what) {
        std::ifstream status("/proc/self/status");
        for (std::string line; std::getline(status, line);) {
            if (line.starts_with(what)) {
                return std::stol(line.substr(line.find(':') + 1)) / 1024;
            }
        }
        return 0L;
    };
    TypstDocument::setPause(250);  // (as in the app)
    std::string big = "#set page(numbering: \"1\")\n#set heading(numbering: \"1.1\")\n#outline()\n";
    for (int i = 1; i <= 100; ++i) {
        big += "\n= Chapter " + std::to_string(i) + "\n";
        for (int k = 0; k < 3; ++k) {
            big += "#lorem(75)\n\n$ sum_(k=0)^n k = (n(n+1))/2 + " + std::to_string(i * k) + " $\n\n";
        }
        big += "#table(columns: 3, [a], [b], [c], [1], [2], [" + std::to_string(i) + "])\n#pagebreak(weak: true)\n";
    }
    for (const auto& [name, source]: {std::pair{"short", readFile(file)}, {"long", big}}) {
        writeFile(file, source);
        ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
        QElapsedTimer time;
        time.start();
        ASSERT_TRUE(until([&] { return document()->state() == "ok" && !document()->pending(); }, 60000));
        std::printf("%s: %zu pages, first shown after %lld ms\n", name, pages(),
                    static_cast<long long>(time.elapsed()));
        area()->forceActiveFocus();
        setCursor(static_cast<int>(text().size() / 2));
        while (cursor() < text().size() && text().at(cursor()) != u'\n') {
            setCursor(cursor() + 1);
        }
        setCursor(cursor() + 1);
        std::vector<qint64> ms, keys;
        for (int i = 0; i < 10; ++i) {
            QSignalSpy shown(document(), &TypstDocument::pagesUpdated);
            time.restart();
            type("x");
            keys.push_back(time.elapsed());
            ASSERT_TRUE(until([&] { return shown.count() > 0 || document()->state() == "errors"; }, 60000));
            ms.push_back(time.elapsed());
        }
        std::sort(ms.begin(), ms.end());
        std::sort(keys.begin(), keys.end());
        std::printf("%s: key to pages %lld ms (median), %lld ms (longest); the key itself %lld ms, %lld ms\n", name,
                    static_cast<long long>(ms[5]), static_cast<long long>(ms[9]), static_cast<long long>(keys[5]),
                    static_cast<long long>(keys[9]));
        for (const char* what: {"RssAnon", "RssFile"}) {
            std::printf("%s: %s %ld MB\n", name, what, memory(what));
        }
        std::printf("%s: memory %ld MB, at most %ld MB\n", name, memory("VmRSS"), memory("VmHWM"));
        closeApp();
    }
}

// --- writing help, buttons and figures (qt/docs/features/typst.md, "Writing help", "Figures") ------------------------

TEST_F(TypstRealUiTest, suggestionsComeWhileTypingAndOneIsTaken) {
    writeFile(file, "Some text\n");
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
    ASSERT_TRUE(until([&] { return document()->state() == "ok" && !document()->pending(); }, 30000));
    area()->forceActiveFocus();
    setCursor(static_cast<int>(text().size()));
    type("#hea");
    QQuickItem* list = nullptr;
    ASSERT_TRUE(until([&] { return (list = findItem("typstSuggestions", true)) != nullptr; }, 10000))
            << "the suggestions are shown";
    ASSERT_TRUE(findItem("typstSuggestion0", true));
    key(Qt::Key_Return);
    EXPECT_TRUE(text().contains("#heading")) << text().toStdString();
    EXPECT_FALSE(findItem("typstSuggestions", true)) << "and gone";
    // Escape closes them, and the keys stay with the text
    setCursor(static_cast<int>(text().size()));
    key(Qt::Key_Return);
    type("#tex");
    ASSERT_TRUE(until([&] { return findItem("typstSuggestions", true) != nullptr; }, 10000));
    key(Qt::Key_Escape);
    EXPECT_FALSE(findItem("typstSuggestions", true));
    EXPECT_TRUE(text().endsWith("#tex"));
    // In a call that is still open: its parameters
    type("t(");
    ASSERT_TRUE(until([&] { return findItem("typstSuggestions", true) != nullptr; }, 10000)) << "after (";
    type("fi");
    key(Qt::Key_Return);
    EXPECT_TRUE(text().contains("#text(fill: ")) << text().toStdString();
}

TEST_F(TypstRealUiTest, theReferenceButtonOffersTheKeysOfTheBibliography) {
    writeFile(file.parent_path() / "refs.bib",
              "@book{knuth1984, title={The TeXbook}, author={Knuth, Donald}, year={1984}, publisher={Addison-Wesley}}\n");
    writeFile(file, "= Intro <intro>\nAs said in \n\n#bibliography(\"refs.bib\")\n");
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
    ASSERT_TRUE(until([&] { return document()->state() == "ok" && !document()->pending(); }, 30000));
    area()->forceActiveFocus();
    setCursor(static_cast<int>(text().indexOf("in ") + 3));
    click(findItem("typstReference", true));
    ASSERT_TRUE(until([&] { return findItem("typstSuggestions", true) != nullptr; }, 10000));
    QStringList labels;
    for (int i = 0; i < 8; ++i) {
        if (QQuickItem* row = findItem(QStringLiteral("typstSuggestion%1").arg(i), true)) {
            labels << row->property("modelData").toMap().value("label").toString();
        }
    }
    EXPECT_TRUE(labels.contains("knuth1984")) << labels.join(", ").toStdString();
    EXPECT_TRUE(labels.contains("intro")) << labels.join(", ").toStdString();
    type("knu");
    key(Qt::Key_Return);
    EXPECT_TRUE(text().contains("As said in @knuth1984")) << text().toStdString();
}

TEST_F(TypstRealUiTest, f12GoesToTheDefinitionInAnotherFile) {
    writeFile(file.parent_path() / "lib.typ", "// Helpers\n\n#let greet(name) = [Hello #name]\n");
    writeFile(file, "#import \"lib.typ\": greet\n#greet(\"you\")\n");
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
    ASSERT_TRUE(until([&] { return document()->state() == "ok" && !document()->pending(); }, 30000));
    TypstDocument* main = document();
    area()->forceActiveFocus();
    setCursor(static_cast<int>(text().lastIndexOf("greet") + 2));
    key(Qt::Key_F12);
    ASSERT_TRUE(until([&] { return document() != main && document()->ownFile().filename() == "lib.typ"; }, 10000));
    EXPECT_TRUE(until([&] { return text().left(cursor()).count(u'\n') == 2; })) << "at its line";
}

TEST_F(TypstUiTest, theButtonsWriteHeadingsListsAndTables) {
    writeFile(file, "Intro\n");
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
    area()->forceActiveFocus();
    setCursor(2);
    click(findItem("typstHeading", true));
    EXPECT_EQ(text(), "= Intro\n");
    click(findItem("typstHeading", true));
    EXPECT_EQ(text(), "== Intro\n");
    click(findItem("typstBullets", true));
    EXPECT_EQ(text(), "- == Intro\n") << "(a list item may be anything)";
    key(Qt::Key_Z, Qt::ControlModifier);
    setCursor(static_cast<int>(text().size()));
    click(findItem("typstTable", true));
    EXPECT_TRUE(text().contains("#table(\n  columns: 2,")) << text().toStdString();
}

TEST_F(TypstUiTest, aPictureBecomesAFigureKeptInTheDocumentsFolder) {
    writeFile(file, "Text\n");
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
    // A picture from elsewhere: copied into figures/
    const fs::path elsewhere = fs::path(tmp.path().toStdString()) / "Downloads" / "My Photo.png";
    fs::create_directories(elsewhere.parent_path());
    QImage picture(20, 10, QImage::Format_RGB32);
    picture.fill(Qt::red);
    ASSERT_TRUE(picture.save(test::qstr(elsewhere)));
    area()->forceActiveFocus();
    setCursor(4);
    typst().insertFigure(area()->property("textDocument").value<QQuickTextDocument*>(), 4, 4,
                         QUrl::fromLocalFile(test::qstr(elsewhere)));
    EXPECT_TRUE(fs::exists(file.parent_path() / "figures" / "My Photo.png"));
    EXPECT_TRUE(text().contains("#figure(\n  image(\"/figures/My Photo.png\", width: 80%),\n  caption: [Caption],\n) <fig:my-photo>"))
            << text().toStdString();
    // A copied picture, pasted
    QGuiApplication::clipboard()->setImage(picture);
    setCursor(0);
    key(Qt::Key_V, Qt::ControlModifier);
    EXPECT_TRUE(text().startsWith("#figure(\n  image(\"/figures/pasted-")) << text().toStdString();
    bool saved = false;
    for (const auto& e: fs::directory_iterator(file.parent_path() / "figures")) {
        saved = saved || e.path().filename().string().starts_with("pasted-");
    }
    EXPECT_TRUE(saved);
    // A copied text is pasted as text
    QGuiApplication::clipboard()->setText("plain words");
    key(Qt::Key_V, Qt::ControlModifier);
    EXPECT_TRUE(text().contains("plain words"));
}

// --- review copies (qt/docs/features/typst.md, "Review copies") -------------------------------------------------------

namespace {
/// A stroke on a page of the current document, through the undo stack (the document is changed).
void drawStroke(DocumentSession& s, size_t pageNo) {
    auto page = s.getDocument()->getPage(pageNo);
    auto stroke = std::make_unique<Stroke>();
    stroke->setWidth(2);
    stroke->setColor(Color(0xffcc0000U));
    stroke->addPoint(Point(100, 100, 1.0));
    stroke->addPoint(Point(200, 180, 3.0));
    const Stroke* raw = stroke.get();
    Layer* layer = page->getSelectedLayer();
    s.getDocument()->lock();
    layer->addElement(std::move(stroke));
    s.getDocument()->unlock();
    s.getUndoRedoHandler()->addUndoAction(std::make_unique<InsertUndoAction>(page, layer, raw));
}
}  // namespace

TEST_F(TypstUiTest, reviewCopiesAreMadeListedOpenedCopiedAndDeleted) {
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
    ASSERT_TRUE(made(2));
    TypstDocument* source = document();
    // The sidebar has a tab for them in a Typst file
    QQuickItem* tab = nullptr;
    ASSERT_TRUE(until([&] { return (tab = findItem("sidebarReviewButton", true)) != nullptr; }))
            << "the Review copies tab of the sidebar";
    nextFrame();
    click(tab);
    ASSERT_TRUE(until([&] { return findItem("typstReviewsEmpty", true) != nullptr; })) << "none yet, and why to make one";
    click(findItem("typstMakeReview", true));
    const fs::path folder = file.parent_path() / ".review";
    ASSERT_TRUE(until([&] { return findItem("typstReview0", true) != nullptr; }));
    std::vector<fs::path> copies;
    for (const auto& e: fs::directory_iterator(folder)) {
        if (e.path().extension() == ".pdf") {
            copies.push_back(e.path());
        }
    }
    ASSERT_EQ(copies.size(), 1u);
    EXPECT_TRUE(fs::exists(fs::path(copies[0]).replace_extension(".source") / "report.typ"))
            << "the texts it was made of, for the way to the source later";
    const std::string name = copies[0].filename().string();
    EXPECT_TRUE(name.starts_with("report 20") && name.ends_with(".pdf")) << name;
    EXPECT_TRUE(HybridPdf::isHybrid(copies[0])) << "a PDF with notes, to be saved into itself";
    EXPECT_FALSE(typst().reviews().at(0).toMap().value("notes").toBool());
    // Another one in the same minute: a name of its own
    ASSERT_FALSE(typst().makeReviewCopy().isEmpty());
    ASSERT_EQ(typst().reviews().size(), 2);
    // Into the library, next to the document
    const QString first = typst().reviews().at(0).toMap().value("path").toString();
    const QString copied = typst().copyReviewToLibrary(first);
    ASSERT_FALSE(copied.isEmpty());
    EXPECT_EQ(fs::path(copied.toStdString()).parent_path(), file.parent_path());
    EXPECT_TRUE(fs::exists(copied.toStdString()));
    // Opened: a tab of its own, to write on
    ASSERT_TRUE(controller->openPath(first));
    ASSERT_TRUE(until([&] { return typst().reviewing(); })) << "the frozen pages, with the source beside them";
    EXPECT_EQ(typst().current(), source);
    EXPECT_EQ(controller->tabManager().currentSession()->getDocument()->getPageCount(), 2u) << "its pages";
    // Written on and saved: into itself, without a dialog
    EXPECT_TRUE(controller->savesWithoutDialog());
    drawStroke(*controller->tabManager().currentSession(), 0);
    ASSERT_TRUE(controller->save());
    until([&] { return !controller->anySaving(); }, 20000);
    EXPECT_FALSE(controller->modified());
    // Back to the source: deleted there
    controller->tabManager().setCurrentIndex(0);
    ASSERT_TRUE(until([&] { return document() == source; }));
    typst().refreshReviews();
    bool written = false;
    for (const QVariant& r: typst().reviews()) {
        written = written || (r.toMap().value("path") == first && r.toMap().value("notes").toBool());
    }
    EXPECT_TRUE(written) << "it says that it was written on";
    const QString second = typst().reviews().at(1).toMap().value("path").toString();
    EXPECT_TRUE(typst().resolveReview(second));
    EXPECT_EQ(typst().reviews().size(), 1);
    EXPECT_TRUE(typst().restoreReview()) << "Undo";
    EXPECT_EQ(typst().reviews().size(), 2);
}


TEST_F(TypstUiTest, reviewFreezesThePagesWhileTheSourceChangesAndIsResolved) {
    Bin bin;
    xqt::SystemApps::setInstance(&bin);
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
    ASSERT_TRUE(made(2));
    TypstDocument* source = document();
    const int sourceTab = controller->tabManager().currentIndex();
    // The mode switcher: Write → Review, a copy made as there is none, next to the source's tab
    QQuickItem* mode = findItem("docModeButton", true);
    ASSERT_NE(mode, nullptr);
    EXPECT_EQ(findItem("docModeButton", true)->property("mode").toString(), "write");
    click(mode);
    ASSERT_TRUE(until([&] { return typst().reviewing(); })) << "the frozen pages";
    EXPECT_EQ(controller->tabManager().currentIndex(), sourceTab + 1);
    EXPECT_EQ(typst().current(), source) << "its source beside them";
    EXPECT_EQ(findItem("docModeButton", true)->property("mode").toString(), "review");
    ASSERT_TRUE(until([&] { return findItem("typstReviewStrip", true) != nullptr; }));
    QQuickItem* chip = findItem("typstReviewStrip", true);
    EXPECT_EQ(findItem("typstReviewStripText", true)->property("text").toString(), "Review copy");
    EXPECT_LE(chip->height(), 28);
    nextFrame();
    EXPECT_GE(sceneRect(chip).left(), sceneRect(find<QQuickItem>("canvas")).center().x()) << "at the right, out of the way";
    QQuickItem* frozenButton = findItem("typstFrozenButton", true);
    ASSERT_NE(frozenButton, nullptr);
    EXPECT_TRUE(frozenButton->property("checked").toBool());
    ASSERT_TRUE(until([&] { return source->frozenReady(); }));
    // The source changes: a page in front of it. The frozen pages stay; their places are found in the text now.
    area()->setProperty("text", "A new beginning\n#pagebreak()\nFirst page\nmore of it\n#pagebreak()\nSecond page\n");
    EXPECT_EQ(controller->tabManager().currentSession()->getDocument()->getPageCount(), 2u) << "frozen";
    const QString now = text();
    setCursor(static_cast<int>(now.indexOf("more of it")));
    ASSERT_TRUE(until([&] { return source->spotPage() == 0; }))
            << "on the frozen pages: their first (on those now it is the second)";
    // Undo: of the notes on the frozen pages, where the pen was; of the source while it is written
    DocumentSession& notes = *controller->tabManager().currentSession();
    const auto strokes = [&] { return notes.getDocument()->getPage(0)->getSelectedLayer()->getElements().size(); };
    find<QQuickItem>("canvas")->forceActiveFocus();
    drawStroke(notes, 0);
    ASSERT_EQ(strokes(), 1u);
    EXPECT_TRUE(controller->canUndo());
    controller->undo();
    EXPECT_EQ(strokes(), 0u) << "the stroke";
    EXPECT_TRUE(text().startsWith("A new beginning")) << "not the source";
    controller->redo();
    EXPECT_EQ(strokes(), 1u);
    area()->forceActiveFocus();
    ASSERT_TRUE(typst().sourceFocused());
    setCursor(0);
    type("Q");
    ASSERT_TRUE(text().startsWith("QA new beginning"));
    controller->undo();
    EXPECT_TRUE(text().startsWith("A new beginning")) << "the source's last change";
    EXPECT_EQ(strokes(), 1u);
    // PDF only: the frozen pages as wide as the window, written on as any PDF; and the source beside them again
    QQuickItem* panel = findItem("typstPanel", true);
    ASSERT_NE(panel, nullptr);
    const qreal split = sceneRect(find<QQuickItem>("canvas")).width();
    click(findItem("typstReviewPdfOnly", true));
    ASSERT_TRUE(until([&] { return !panel->isVisible(); }));
    nextFrame();
    EXPECT_GT(sceneRect(find<QQuickItem>("canvas")).width(), split + 300) << "the pages take the room";
    EXPECT_TRUE(typst().reviewing());
    controller->undo();
    EXPECT_EQ(strokes(), 0u) << "undo: the notes";
    controller->redo();
    click(findItem("typstReviewPdfOnly", true));
    ASSERT_TRUE(until([&] { return panel->isVisible(); })) << "the source beside them again";
    // Saved: the notes on the frozen pages, and the source
    ASSERT_TRUE(controller->save());
    until([&] { return !controller->anySaving(); }, 20000);
    EXPECT_EQ(readFile(file).rfind("A new beginning", 0), 0u) << "the source too";
    QSignalSpy cursorTo(source, &TypstDocument::cursorRequested);
    ASSERT_TRUE(source->goToSource(1, QPointF(80, 90)));
    ASSERT_EQ(cursorTo.size(), 1);
    // (the fake's second page begins where the page break's line ends)
    EXPECT_EQ(cursorTo.at(0).at(0).toInt(), now.indexOf("\nSecond page")) << "a tap on the frozen pages, in the text now";
    // Back: Review → Read → Write, the source's tab
    click(mode);
    ASSERT_TRUE(until([&] {
        return findItem("docModeButton", true)->property("mode").toString() == "read";
    }));
    click(mode);
    ASSERT_TRUE(until([&] { return controller->tabManager().currentIndex() == sourceTab && !typst().reviewing(); }));
    EXPECT_FALSE(source->isFrozen()) << "the pages now again";
    // The pill's switch: to the frozen pages, at once
    frozenButton = findItem("typstFrozenButton", true);
    ASSERT_NE(frozenButton, nullptr) << "there is a review copy";
    click(frozenButton);
    ASSERT_TRUE(until([&] { return typst().reviewing(); }));
    // Resolved: the tab closes, the copy leaves the list; Undo brings it back
    const QString copy = typst().reviewPath();
    click(findItem("typstReviewResolved", true));
    ASSERT_TRUE(until([&] { return controller->tabManager().currentIndex() == sourceTab && !typst().reviewing(); }));
    EXPECT_TRUE(typst().reviews().isEmpty());
    EXPECT_FALSE(QFileInfo::exists(copy));
    EXPECT_TRUE(typst().restoreReview());
    EXPECT_TRUE(QFileInfo::exists(copy));
    ASSERT_EQ(typst().reviews().size(), 1);
    // Resolved for good: it goes to the bin (with its texts), when the next is resolved at the latest
    ASSERT_TRUE(typst().resolveReview(copy));
    const QString other = typst().makeReviewCopy();
    ASSERT_FALSE(other.isEmpty());
    ASSERT_TRUE(typst().resolveReview(other));
    EXPECT_EQ(bin.got.size(), 2u) << "the first copy and its texts";
    EXPECT_EQ(std::count_if(bin.got.begin(), bin.got.end(), [](const QString& n) { return n.endsWith(".pdf"); }), 1);
    closeApp();
    EXPECT_EQ(bin.got.size(), 4u) << "the last, when the window closes";
    xqt::SystemApps::setInstance(nullptr);
}

TEST_F(TypstUiTest, goingBetweenTheSourceAndItsFrozenPagesKeepsThePlaceInView) {
    Bin bin;
    xqt::SystemApps::setInstance(&bin);
    writeFile(file, "One\n#pagebreak()\nTwo\n#pagebreak()\nThree\n#pagebreak()\nFour\n#pagebreak()\nFive\n");
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
    ASSERT_TRUE(made(5));
    const int sourceTab = controller->tabManager().currentIndex();
    ASSERT_TRUE(typst().enterReview());
    ASSERT_TRUE(until([&] { return document()->frozenReady(); }));
    const int copyTab = controller->tabManager().currentIndex();
    ViewController& frozenView = controller->tabManager().view(copyTab)->getViewController();
    ViewController& nowView = controller->tabManager().view(sourceTab)->getViewController();
    // A page more in front of the source: on the pages now all of it is one further back
    area()->setProperty("text", "Zero\n#pagebreak()\n" + text());
    ASSERT_TRUE(until([&] { return !document()->pending(); }));
    wait(100);
    // The frozen pages at "Three", then to the source: there too
    frozenView.scrollToPage(2);
    nextFrame();
    ASSERT_EQ(frozenView.pageInView(), 2u);
    controller->tabManager().setCurrentIndex(sourceTab);
    ASSERT_TRUE(until([&] { return nowView.pageInView() == 3; })) << "the pages now at \"Three\": " << nowView.pageInView();
    // The pages now at "Five", then to the frozen pages: there too
    nowView.scrollToPage(5);
    nextFrame();
    controller->tabManager().setCurrentIndex(copyTab);
    ASSERT_TRUE(until([&] { return frozenView.pageInView() == 4; })) << "the frozen pages at \"Five\": " << frozenView.pageInView();
    closeApp();
    xqt::SystemApps::setInstance(nullptr);
}

TEST_F(TypstUiTest, aReviewCopyIsComparedBesideThePagesNow) {
    ASSERT_NO_FATAL_FAILURE(show({1400, 900}));
    ASSERT_TRUE(made(2));
    const QString copy = typst().makeReviewCopy();
    ASSERT_FALSE(copy.isEmpty());
    const int sourceTab = controller->tabManager().currentIndex();
    ASSERT_TRUE(controller->openAsReference(copy));
    EXPECT_TRUE(until([&] { return controller->tabManager().referenceOf(sourceTab) >= 0; }))
            << "the copy is the reference of the source's tab";
}
