/*
 * xournal-qt: the real main window (Main.qml) off-screen: keyboard shortcuts, settings sheet, tab overview.
 *
 * @license GNU GPLv2 or later
 */
#include <algorithm>
#include <filesystem>
#include <atomic>
#include <chrono>
#include <functional>
#include <map>
#include <future>
#include <memory>

#include <QGuiApplication>
#include <QStyleHints>
#include <QCoreApplication>
#include <cmath>

#include <QDir>
#include <fstream>

#include <QElapsedTimer>
#include <iostream>
#include <QDateTime>
#include <QFile>
#include <QRegularExpression>
#include <QFileInfo>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <shared_mutex>

#include <QClipboard>
#include <QMimeData>
#include <QPointer>
#include <QSignalSpy>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickTextDocument>
#include <set>

#include <QQuickWindow>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QTabletEvent>
#include <QWheelEvent>
#include <gtest/gtest.h>
#include <cairo-pdf.h>
#include <poppler.h>
#include <qpdf/DLL.h>
#include <qpdf/QPDF.hh>
#include <qpdf/QPDFObjectHandle.hh>
#include <qpdf/QPDFPageDocumentHelper.hh>
#include <qpdf/QPDFPageObjectHelper.hh>
#include <qpdf/QPDFWriter.hh>

#include "shell/CanvasActions.h"
#include "control/settings/PageTemplateSettings.h"
#include "control/settings/Settings.h"
#include "model/Document.h"
#include "model/DocumentHandler.h"
#include "model/Layer.h"
#include "model/Point.h"
#include "model/Stroke.h"
#include "undo/InsertUndoAction.h"
#include "undo/UndoRedoHandler.h"
#include "control/tools/EditSelection.h"
#include "model/Text.h"
#include "model/PageType.h"
#include "model/XojPage.h"
#include "model/NoteSpace.h"
#include "canvas/CanvasView.h"
#include "canvas/CanvasMemory.h"
#include "canvas/CanvasPage.h"
#include "markdown/MdBox.h"
#include "canvas/StickyNotes.h"
#include "markdown/MdBox.h"
#include "markdown/MdImages.h"
#include "session/TextFile.h"
#include "canvas/PenHover.h"
#include "canvas/ScreenCalibration.h"
#include "canvas/MarkdownEditor.h"
#include "canvas/TextEditor.h"
#include "render/RenderService.h"
#include "session/AppContext.h"
#include "session/DocumentSearch.h"
#include "session/DocumentSession.h"
#include "session/StickyNote.h"
#include "session/FuzzyQuery.h"
#include "session/IncrementalPdf.h"
#include "session/DocumentMode.h"
#include "session/HybridPdf.h"
#include "session/TextDocument.h"
#include "session/PdfPageKeeper.h"
#include "shell/DocumentFiles.h"
#include "shell/DocumentPlaces.h"
#include "shell/HitPages.h"
#include "shell/MdSnippets.h"
#include "shell/Library.h"
#include "shell/LibraryModel.h"
#include "shell/ZipFile.h"
#include "shell/PagesModel.h"
#include "shell/RecentFiles.h"
#include "shell/DocumentCovers.h"
#include "shell/SettingsModel.h"
#include "shell/SystemApps.h"
#include "shell/TabManager.h"
#include "shell/PageSketches.h"
#include "shell/Thumbnails.h"
#include "shell/ToolboxModel.h"
#include "util/PathUtil.h"

#include "AppController.h"
#include "AppServices.h"
#include "UiFixture.h"
#include "FlickableGlide.h"
#include "MarkdownFile.h"
#include "support/SearchHits.h"
#include "config-test.h"
#include "support/TestSupport.h"

using xqt::test::waitFor;
using xqt::test::fixturePath;

namespace {
class MainWindowTest: public xqt::test::UiFixture {
protected:
    void SetUp() override {
        makeController();
        prepareController();
        // (the tests of a run share the config: no layout chosen by hand in an earlier one, e.g. the sidebar hidden;
        // no tool variant or recent color remembered)
        QMetaObject::invokeMethod(controller->settingsModel(), "resetLayoutChoices");
        if (!restarting) {
            QMetaObject::invokeMethod(controller->settingsModel(), "set", Q_ARG(QString, "toolVariants"), Q_ARG(QVariant, ""));
            QMetaObject::invokeMethod(controller->settingsModel(), "set", Q_ARG(QString, "recentColors"), Q_ARG(QVariant, ""));
        }
        ASSERT_NO_FATAL_FAILURE(loadWindow({.activate = true}));
        wait(100);
    }

    /// The toolbox (qt/docs/features/toolbox.md): the id of its `n`th entry of a type ("pen", "highlighter", "eraser",
    /// "shape", "text", "sticky", "laser", "snip"), and its button on the rail
    QString toolEntryId(const QString& type, int n = 0) const {
        for (const QVariant& v: controller->toolboxModel()->tools()) {
            if (v.toMap().value("type") == type && n-- == 0) {
                return v.toMap().value("id").toString();
            }
        }
        return {};
    }
    QQuickItem* toolEntry(const QString& id) const { return findItem(("toolEntry_" + id).toUtf8().constData()); }
    /// The entry's button on the rail, if it is shown
    QQuickItem* onRail(const QString& id) const {
        QQuickItem* b = toolEntry(id);
        return b && b->isVisible() ? b : nullptr;
    }

    /// Opens the ⋮ menu down to the entry `name`: through its submenu when it is in one (Document, Export, Page,
    /// View). Returns the entry once it is shown (nullptr if it is not there).
    QQuickItem* openMoreMenuAt(const char* name) {
        QObject* more = find("moreMenu");
        if (!more) {
            return nullptr;
        }
        QMetaObject::invokeMethod(find("moreButton"), "clicked");
        if (!waitOpened(more, true)) {
            return nullptr;
        }
        auto* item = find<QQuickItem>(name);
        if (!item) {
            return nullptr;
        }
        auto* submenu = item->property("menu").value<QObject*>();
        if (submenu && submenu != more) {
            const int count = more->property("count").toInt();
            for (int i = 0; i < count; ++i) {
                QQuickItem* entry = nullptr;
                QMetaObject::invokeMethod(more, "itemAt", Q_RETURN_ARG(QQuickItem*, entry), Q_ARG(int, i));
                if (entry && entry->property("subMenu").value<QObject*>() == submenu) {
                    click(entry);
                    break;
                }
            }
            if (!waitOpened(submenu, true)) {
                return nullptr;
            }
        }
        until([&] { return item->isVisible(); });
        return item;
    }

    /// Before the window is loaded. Most tests are about a document (the app starts on the home screen).
    virtual void prepareController() { controller->newDocument(); }
    /// The app closed and started again within a test: what it remembers stays
    void restart() {
        restarting = true;
        TearDown();
        SetUp();
        restarting = false;
    }

    bool restarting = false;
};
}  // namespace

TEST_F(MainWindowTest, ctrlTabSwitchesTabs) {
    controller->newDocument();
    controller->newDocument();
    ASSERT_EQ(controller->tabCount(), 3);
    ASSERT_EQ(controller->currentTab(), 2);
    key(Qt::Key_Tab, Qt::ControlModifier);
    EXPECT_EQ(controller->currentTab(), 0) << "Ctrl+Tab wraps around to the first tab";
    key(Qt::Key_Tab, Qt::ControlModifier);
    EXPECT_EQ(controller->currentTab(), 1);
    key(Qt::Key_Backtab, Qt::ControlModifier | Qt::ShiftModifier);
    EXPECT_EQ(controller->currentTab(), 0) << "Ctrl+Shift+Tab goes back";
    key(Qt::Key_PageDown, Qt::ControlModifier);
    EXPECT_EQ(controller->currentTab(), 1);
}

// Beside the overview button: the previous and the next document, like Ctrl+PgUp / Ctrl+PgDown (round the ends)
TEST_F(MainWindowTest, arrowsBesideTheOverviewSwitchTabs) {
    auto* previous = findItem("previousTabButton");
    auto* next = findItem("nextTabButton");
    auto* overview = findItem("overviewButton");
    ASSERT_NE(previous, nullptr);
    ASSERT_NE(next, nullptr);
    ASSERT_NE(overview, nullptr);
    ASSERT_EQ(controller->tabCount(), 1);
    EXPECT_FALSE(previous->isVisible()) << "one document: nothing to switch to";
    EXPECT_FALSE(next->isVisible());

    controller->newDocument();
    controller->newDocument();
    wait(50);
    ASSERT_EQ(controller->tabCount(), 3);
    ASSERT_EQ(controller->currentTab(), 2);
    EXPECT_TRUE(previous->isVisible());
    EXPECT_TRUE(next->isVisible());
    const auto sceneX = [](QQuickItem* i) { return i->mapToScene(QPointF(0, 0)).x(); };
    EXPECT_LT(std::abs(sceneX(next) - sceneX(overview)), 120) << "next to the overview button";
    EXPECT_LT(sceneX(previous), sceneX(next)) << "previous on the left";

    click(next);
    EXPECT_EQ(controller->currentTab(), 0) << "past the last one: the first, as Ctrl+PgDown";
    click(previous);
    EXPECT_EQ(controller->currentTab(), 2) << "before the first one: the last, as Ctrl+PgUp";
    click(previous);
    EXPECT_EQ(controller->currentTab(), 1);
}

TEST_F(MainWindowTest, tabOverviewSwitchesAndCloses) {
    controller->newDocument();
    controller->newDocument();
    ASSERT_EQ(controller->tabCount(), 3);
    QObject* overview = find("tabOverview");
    ASSERT_NE(overview, nullptr);

    key(Qt::Key_E, Qt::ControlModifier | Qt::ShiftModifier);
    ASSERT_TRUE(waitOpened(overview, true));
    auto* grid = find<QQuickItem>("tabGrid");
    ASSERT_NE(grid, nullptr);
    EXPECT_EQ(grid->property("count").toInt(), 3);

    // Tap the first card.
    QQuickItem* first = nullptr;
    QMetaObject::invokeMethod(grid, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, first), Q_ARG(int, 0));
    ASSERT_NE(first, nullptr);
    const QPointF center = first->mapToScene(QPointF(first->width() / 2, first->height() / 2));
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, center.toPoint());
    EXPECT_TRUE(waitOpened(overview, false));
    EXPECT_EQ(controller->currentTab(), 0);

    // Keyboard: open, go right, Enter.
    key(Qt::Key_E, Qt::ControlModifier | Qt::ShiftModifier);
    ASSERT_TRUE(waitOpened(overview, true));
    key(Qt::Key_Right);
    key(Qt::Key_Return);
    EXPECT_TRUE(waitOpened(overview, false));
    EXPECT_EQ(controller->currentTab(), 1);

    // Delete closes the highlighted (unmodified) document.
    key(Qt::Key_E, Qt::ControlModifier | Qt::ShiftModifier);
    ASSERT_TRUE(waitOpened(overview, true));
    key(Qt::Key_Delete);
    EXPECT_EQ(controller->tabCount(), 2);

    // Escape closes it, and types nothing into the search (its text is a control character)
    auto* search = find<QQuickItem>("overviewSearchField");
    ASSERT_NE(search, nullptr);
    key(Qt::Key_Escape);
    EXPECT_TRUE(waitOpened(overview, false)) << "Escape closes the overview";
    EXPECT_EQ(search->property("text").toString(), QString());
    // A letter still starts the search
    key(Qt::Key_E, Qt::ControlModifier | Qt::ShiftModifier);
    ASSERT_TRUE(waitOpened(overview, true));
    key(Qt::Key_A);
    EXPECT_EQ(search->property("text").toString(), QStringLiteral("a"));
}

// Palm rejection: touch does not wait after the pen by default; the height up to which the pen counts as near can
// be chosen, but is only offered once the pen has told its height.
TEST_F(MainWindowTest, penHeightIsOfferedOnceThePenTellsIt) {
    auto* settings = qobject_cast<xqt::SettingsModel*>(controller->settingsModel());
    ASSERT_NE(settings, nullptr);
    EXPECT_EQ(settings->get("palmRejectionTimeout").toInt(), 0) << "no wait after the pen by default";
    EXPECT_EQ(settings->get("palmNearHeight").toInt(), 100) << "all of the pen's range by default";
    xqt::PenHover::instance().reset();
    QObject* sheet = find("settingsPage");
    key(Qt::Key_Comma, Qt::ControlModifier);
    ASSERT_TRUE(waitOpened(sheet, true));
    click(findItem("touchTab"));
    auto* row = findItem("palmNearHeightRow");
    ASSERT_NE(row, nullptr);
    EXPECT_FALSE(row->isVisible()) << "a pen that has not told its height: not offered";

    // The pen hovers at a quarter of its range
    static QPointingDevice pen("test pen", 3001, QInputDevice::DeviceType::Stylus, QPointingDevice::PointerType::Pen,
                               QInputDevice::Capability::Position | QInputDevice::Capability::ZPosition, 1, 3);
    xqt::PenHover::instance().setProximity(true);
    QTabletEvent hover(QEvent::TabletMove, &pen, QPointF(10, 10), QPointF(10, 10), 0.0, 0.f, 0.f, 0.f, 0.0,
                       static_cast<float>(0.25 * xqt::PenHover::MAX_Z), Qt::NoModifier, Qt::NoButton, Qt::NoButton);
    xqt::PenHover::instance().record(hover);
    until([&] { return row->isVisible(); });
    EXPECT_TRUE(row->isVisible()) << "offered now";
    ASSERT_TRUE(settings->set("palmNearHeight", 40));
    EXPECT_EQ(settings->get("palmNearHeight").toInt(), 40);
    key(Qt::Key_Escape);
    ASSERT_TRUE(waitOpened(sheet, false));
    xqt::PenHover::instance().reset();
}

// The pointer over the page (qt/docs/features/hover-cursors.md): a small dot by default, the crosshair as a setting
// (Settings -> Pen); the canvas follows at once.
TEST_F(MainWindowTest, thePointerOverThePageIsADotOrTheCrosshair) {
    auto* settings = qobject_cast<xqt::SettingsModel*>(controller->settingsModel());
    ASSERT_NE(settings, nullptr);
    EXPECT_EQ(settings->get("hoverPointer").toString(), "dot") << "the dot by default";
    controller->newDocument();
    auto* canvas = find<QQuickItem>("canvas");
    ASSERT_NE(canvas, nullptr);
    EXPECT_EQ(canvas->cursor().shape(), Qt::BitmapCursor) << "the dot (a cursor of its own)";

    QObject* sheet = find("settingsPage");
    key(Qt::Key_Comma, Qt::ControlModifier);
    ASSERT_TRUE(waitOpened(sheet, true));
    auto* row = findItem("hoverPointerRow");
    ASSERT_NE(row, nullptr);
    until([&] { return row->isVisible(); });
    EXPECT_TRUE(row->isVisible()) << "on the Pen tab";
    QQuickItem* combo = nullptr;
    for (QQuickItem* c: row->childItems()) {
        combo = c->inherits("QQuickComboBox") ? c : combo;
    }
    ASSERT_NE(combo, nullptr);
    EXPECT_EQ(combo->property("currentText").toString(), "Dot");
    ASSERT_TRUE(settings->set("hoverPointer", "crosshair"));
    EXPECT_EQ(combo->property("currentText").toString(), "Crosshair");
    EXPECT_EQ(canvas->cursor().shape(), Qt::CrossCursor) << "at once";
    key(Qt::Key_Escape);
    ASSERT_TRUE(waitOpened(sheet, false));
    settings->set("hoverPointer", "dot");
    EXPECT_EQ(canvas->cursor().shape(), Qt::BitmapCursor);
    const int dot = canvas->cursor().pixmap().deviceIndependentSize().toSize().width();

    // The eraser from the tool bar: the eraser's square instead, bigger with a bigger eraser
    controller->selectTool("eraser");
    const int eraser = canvas->cursor().pixmap().deviceIndependentSize().toSize().width();
    EXPECT_GT(eraser, dot) << "the eraser's outline";
    controller->selectTool("pen");
    EXPECT_EQ(canvas->cursor().pixmap().deviceIndependentSize().toSize().width(), dot) << "the pen: the dot again";
}

// Drawing with the finger: a toggle in the tool bar and the same setting in Settings -> Touch (off on the desktop).
TEST_F(MainWindowTest, fingerDrawingIsAToggleInTheToolboxAndASetting) {
    auto* settings = qobject_cast<xqt::SettingsModel*>(controller->settingsModel());
    ASSERT_NE(settings, nullptr);
    EXPECT_FALSE(settings->get("touchDrawing").toBool()) << "off by default";
    window->resize(1920, 1200);  // (the rail has room for every fixed tool on its own)
    controller->newDocument();
    auto* button = find<QQuickItem>("touchDrawingButton");
    ASSERT_NE(button, nullptr);
    until([&] { return button->isVisible(); });
    EXPECT_FALSE(button->property("checked").toBool());
    click(button);
    EXPECT_TRUE(settings->get("touchDrawing").toBool());
    EXPECT_TRUE(button->property("checked").toBool());

    QObject* sheet = find("settingsPage");
    key(Qt::Key_Comma, Qt::ControlModifier);
    ASSERT_TRUE(waitOpened(sheet, true));
    click(findItem("touchTab"));
    auto* row = findItem("touchDrawingSwitch");
    ASSERT_NE(row, nullptr);
    until([&] { return row->isVisible(); });
    QQuickItem* toggle = nullptr;
    for (QQuickItem* child: row->childItems()) {
        if (QString(child->metaObject()->className()).contains("Switch")) {
            toggle = child;
        }
    }
    ASSERT_NE(toggle, nullptr);
    EXPECT_TRUE(toggle->property("checked").toBool()) << "the same setting";
    click(toggle);
    EXPECT_FALSE(settings->get("touchDrawing").toBool());
    key(Qt::Key_Escape);
    ASSERT_TRUE(waitOpened(sheet, false));
    EXPECT_FALSE(button->property("checked").toBool());

    // The first start on a phone without a pen turns it on, once; the user's choice stays after that
    controller->setFingerDrawingDefault(true);
    EXPECT_TRUE(settings->get("touchDrawing").toBool());
    settings->set("touchDrawing", false);
    controller->setFingerDrawingDefault(true);
    EXPECT_FALSE(settings->get("touchDrawing").toBool()) << "only once";
}

TEST_F(MainWindowTest, documentsOpenWithTheHandIfSoSet) {
    auto* settings = qobject_cast<xqt::SettingsModel*>(controller->settingsModel());
    ASSERT_NE(settings, nullptr);
    EXPECT_FALSE(settings->get("handWhenOpening").toBool()) << "off on the desktop (on by default on Android)";
    controller->selectTool("pen");
    controller->newDocument();
    EXPECT_EQ(controller->tool(), "pen") << "the tool stays as it was";

    settings->set("handWhenOpening", true);
    controller->newDocument();
    EXPECT_EQ(controller->tool(), "hand") << "one finger scrolls in a document just opened";
    controller->selectTool("pen");  // the user chooses the pen to write
    controller->tabManager().setCurrentIndex(0);
    EXPECT_EQ(controller->tool(), "pen") << "switching tabs opens nothing: the pen stays";
    controller->tabManager().closeTab(0);
    EXPECT_EQ(controller->tool(), "pen") << "neither does closing one";
    controller->newDocument();
    EXPECT_EQ(controller->tool(), "hand");

    // The switch in Settings -> Touch
    QObject* sheet = find("settingsPage");
    key(Qt::Key_Comma, Qt::ControlModifier);
    ASSERT_TRUE(waitOpened(sheet, true));
    click(findItem("touchTab"));
    auto* row = findItem("handWhenOpeningSwitch");
    ASSERT_NE(row, nullptr);
    until([&] { return row->isVisible(); });
    key(Qt::Key_Escape);
    ASSERT_TRUE(waitOpened(sheet, false));
    settings->set("handWhenOpening", false);  // (the tests share the config: the next ones open with the pen)
}

TEST_F(MainWindowTest, settingsSheetAppliesAndSavesOnClose) {
    auto* settings = qobject_cast<xqt::SettingsModel*>(controller->settingsModel());
    ASSERT_NE(settings, nullptr);
    QObject* sheet = find("settingsPage");
    ASSERT_NE(sheet, nullptr);
    const QString file = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) +
                         "/xournal-qt/settings.xml";

    key(Qt::Key_Comma, Qt::ControlModifier);
    ASSERT_TRUE(waitOpened(sheet, true));
    ASSERT_TRUE(settings->set("pressureMultiplier", 2.5));
    EXPECT_DOUBLE_EQ(settings->get("pressureMultiplier").toDouble(), 2.5) << "applies immediately";
    QFile::remove(file);
    ASSERT_TRUE(settings->set("autosaveMinutes", 7));
    EXPECT_FALSE(QFile::exists(file)) << "saved only when the sheet closes";

    key(Qt::Key_Escape);
    ASSERT_TRUE(waitOpened(sheet, false));
    QFile f(file);
    ASSERT_TRUE(f.open(QIODevice::ReadOnly)) << file.toStdString();
    const QByteArray xml = f.readAll();
    EXPECT_TRUE(xml.contains("name=\"pressureMultiplier\" value=\"2.5")) << xml.left(400).toStdString();
    EXPECT_TRUE(xml.contains("name=\"autosaveTimeout\" value=\"7\""));
}

// Settings -> Display: a ruler on the screen that the slider (or a drag, with the mouse or a finger) stretches until
// it matches a real one; saved, it calibrates this screen (only this one), and 100 % (Ctrl+1) is the real size from
// then on.
TEST_F(MainWindowTest, theScreenIsCalibratedInTheSettings) {
    namespace SC = xqt::ScreenCalibration;
    Settings& settings = *controller->context().getSettings();
    const auto display = SC::displayOf(window->screen(), window->devicePixelRatio());
    ASSERT_FALSE(display.key.isEmpty());
    xqt::CanvasView* view = controller->tabManager().currentView();
    ASSERT_NE(view, nullptr);
    auto& vc = view->getViewController();
    const double defaultDpi = SC::defaultPpi(display) / display.dpr;
    EXPECT_DOUBLE_EQ(vc.zoom100(), defaultDpi / 72.0) << "not calibrated: what the screen says (or 96 dpi)";
    EXPECT_FALSE(SC::storedPpi(settings, display.key).has_value());

    QObject* sheet = find("settingsPage");
    key(Qt::Key_Comma, Qt::ControlModifier);
    ASSERT_TRUE(waitOpened(sheet, true));
    click(findItem("displayTab"));
    QQuickItem* ruler = findItem("calibrationRuler");
    QQuickItem* slider = findItem("calibrationSlider");
    ASSERT_NE(ruler, nullptr);
    ASSERT_NE(slider, nullptr);
    until([&] { return ruler->isVisible() && slider->isVisible(); });
    nextFrame();
    EXPECT_NEAR(ruler->property("dpi").toDouble(), defaultDpi, 1e-6);
    EXPECT_NEAR(ruler->property("pixelsPerCm").toDouble(), defaultDpi / 2.54, 1e-6);

    // The slider stretches the ruler
    const double before = ruler->property("dpi").toDouble();
    click(slider);  // (the middle of the slider: (40 + 400) / 2 dpi)
    const double moved = ruler->property("dpi").toDouble();
    EXPECT_NE(moved, before);
    EXPECT_NEAR(moved, slider->property("value").toDouble(), 1e-6);
    EXPECT_NEAR(moved, 220.0, 15.0);
    EXPECT_NEAR(ruler->property("pixelsPerCm").toDouble(), moved / 2.54, 1e-6);

    // ... and so does a drag on the ruler, from its 0 mark: 10 % further out is 10 % more pixels per inch
    const double zeroX = ruler->property("zeroX").toDouble();
    const QPointF grab = ruler->mapToScene(QPointF(zeroX + 200, ruler->height() / 2));
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, grab.toPoint());
    for (int step = 1; step <= 5; ++step) {
        QTest::mouseMove(window, (grab + QPointF(4 * step, 0)).toPoint());
    }
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, (grab + QPointF(20, 0)).toPoint());
    wait(50);
    const double dragged = ruler->property("dpi").toDouble();
    EXPECT_NEAR(dragged, moved * 1.1, moved * 0.01);

    // ... and a finger (Android): from 220 px to 200 px, a tenth shorter
    static QPointingDevice* finger = QTest::createTouchDevice();
    const QPoint touch = ruler->mapToScene(QPointF(zeroX + 220, ruler->height() / 2)).toPoint();
    QTest::touchEvent(window, finger).press(1, touch);
    for (int step = 1; step <= 5; ++step) {
        QTest::touchEvent(window, finger).move(1, touch - QPoint(4 * step, 0));
    }
    QTest::touchEvent(window, finger).release(1, touch - QPoint(20, 0));
    wait(50);
    const double touched = ruler->property("dpi").toDouble();
    EXPECT_NEAR(touched, dragged * 200.0 / 220.0, dragged * 0.01);
    EXPECT_FALSE(SC::storedPpi(settings, display.key).has_value()) << "nothing is stored before it is saved";
    EXPECT_DOUBLE_EQ(vc.zoom100(), defaultDpi / 72.0);

    // Saved: for this screen, as the panel's pixels per inch; the view takes it at once
    const double zoom = vc.zoom();
    QQuickItem* save = findItem("calibrationSave");
    scrollIntoView(save);
    click(save);
    ASSERT_TRUE(SC::storedPpi(settings, display.key).has_value());
    EXPECT_NEAR(*SC::storedPpi(settings, display.key), touched * display.dpr, 0.01);
    std::string stored;
    settings.getCustomElement("xournalQt").getString("screenCalibration", stored);
    EXPECT_EQ(QString::fromStdString(stored).count('='), 1) << "one screen: " << stored;
    EXPECT_NEAR(vc.zoom100(), touched / 72.0, 1e-3);
    EXPECT_DOUBLE_EQ(vc.zoom(), zoom) << "the page stays as large as it was; only what is called 100 % changes";
    EXPECT_EQ(controller->zoomPercent(), static_cast<int>(std::lround(zoom / vc.zoom100() * 100)));

    key(Qt::Key_Escape);
    ASSERT_TRUE(waitOpened(sheet, false));
    QFile file(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/xournal-qt/settings.xml");
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    EXPECT_TRUE(file.readAll().contains("screenCalibration")) << "written when the sheet closes";

    // Real size: Ctrl+1
    key(Qt::Key_1, Qt::ControlModifier);
    EXPECT_EQ(controller->zoomPercent(), 100);
    EXPECT_NEAR(vc.zoom(), touched / 72.0, 1e-3);

    // Back to what the screen says
    key(Qt::Key_Comma, Qt::ControlModifier);
    ASSERT_TRUE(waitOpened(sheet, true));
    QQuickItem* reset = findItem("calibrationReset");
    scrollIntoView(reset);
    click(reset);
    EXPECT_FALSE(SC::storedPpi(settings, display.key).has_value());
    EXPECT_NEAR(ruler->property("dpi").toDouble(), defaultDpi, 1e-6);
    EXPECT_DOUBLE_EQ(vc.zoom100(), defaultDpi / 72.0);
    key(Qt::Key_Escape);
    ASSERT_TRUE(waitOpened(sheet, false));
}

// The Fold 7 unfolded (900 x 1000, the touch profile), two columns of A4 pages: Ctrl+minus zooms out until both
// pages of a row are seen whole, even with "Smallest zoom" at its highest (the author, 2026-10-06: "on my fold the
// 30 percent limit is too much a cannot fit two pages side by side when unfolded"). The setting is in Settings →
// Display.
TEST_F(MainWindowTest, twoA4PagesSideBySideOnTheUnfoldedFold) {
    QObject* model = controller->settingsModel();
    const auto set = [&](const char* key, const QVariant& v) {
        QMetaObject::invokeMethod(model, "set", Q_ARG(QString, key), Q_ARG(QVariant, v));
    };
    const QSize before = window->size();
    // (the tests of a run share the settings: back as they were, also when an assertion ends the test early)
    struct Restore {
        std::function<void()> undo;
        ~Restore() { undo(); }
    } restore{[&] {
        set("touchProfile", "auto");
        set("smallestZoom", 20);
        controller->setViewColumns(1);
        window->resize(before);
        until([&] { return window->size() == before; });
    }};
    set("touchProfile", "on");
    set("smallestZoom", 50);
    window->resize(900, 1000);
    until([&] { return window->width() == 900 && window->height() == 1000; });
    controller->newDocument();
    ASSERT_TRUE(controller->insertPages(0, 0, 4, false, 4));  // (A4)
    controller->setViewColumns(2);
    wait(300);
    xqt::CanvasView* view = controller->tabManager().currentView();
    ASSERT_NE(view, nullptr);
    auto& vc = view->getViewController();
    const auto& layout = view->documentLayout();
    ASSERT_EQ(layout.columns(), 2u);
    ASSERT_NEAR(layout.pageSize(0).width(), 595.3, 0.5);
    ASSERT_NEAR(layout.pageSize(1).height(), 841.9, 0.5);
    EXPECT_DOUBLE_EQ(vc.smallestZoom(), 0.5);

    for (int i = 0; i < 30; ++i) {
        key(Qt::Key_Minus, Qt::ControlModifier);
    }
    if (vc.zoom() > vc.minZoom()) {  // (the shortcut's key may differ on this platform: the same command)
        for (int i = 0; i < 30; ++i) {
            controller->keyTarget().zoomOut();
        }
    }
    EXPECT_DOUBLE_EQ(vc.zoom(), vc.minZoom());
    vc.scrollToPage(0);
    wait(50);
    const QRectF canvas(QPointF(0, 0), vc.screenSize());
    EXPECT_LE(canvas.width(), 900);
    for (const size_t p: {size_t(0), size_t(1)}) {
        const QRectF r = view->pageViewRect(p);
        EXPECT_TRUE(canvas.adjusted(-0.01, -0.01, 0.01, 0.01).contains(r))
                << "page " << p + 1 << " at " << r.x() << ", " << r.y() << " " << r.width() << " x " << r.height()
                << " in the canvas " << canvas.width() << " x " << canvas.height() << " at "
                << controller->zoomPercent() << " %";
    }
    EXPECT_NEAR(view->pageViewRect(0).top(), view->pageViewRect(1).top(), 0.5) << "side by side";

    // The setting: Settings → Display → Zoom
    QObject* sheet = find("settingsPage");
    key(Qt::Key_Comma, Qt::ControlModifier);
    ASSERT_TRUE(waitOpened(sheet, true));
    click(findItem("displayTab"));
    QQuickItem* row = findItem("smallestZoomRow");
    ASSERT_NE(row, nullptr);
    until([&] { return row->isVisible(); });
    EXPECT_TRUE(row->isVisible());
    EXPECT_EQ(row->property("key").toString(), "smallestZoom");
    set("smallestZoom", 20);
    EXPECT_DOUBLE_EQ(vc.smallestZoom(), 0.2) << "the view follows at once";
    key(Qt::Key_Escape);
    ASSERT_TRUE(waitOpened(sheet, false));
}

// Settings → Stabilizer: with the arithmetic mean the buffer size slider ends at 20, the sizes that help, over its
// whole length (testers, xournalpp/xournalpp#7770); with the Gaussian weights it goes to 100 as in Xournal++
TEST_F(MainWindowTest, theStabilizersArithmeticMeanEndsAt20) {
    QObject* model = controller->settingsModel();
    ASSERT_NE(model, nullptr);
    const auto set = [&](const char* key, const QVariant& v) {
        QMetaObject::invokeMethod(model, "set", Q_ARG(QString, key), Q_ARG(QVariant, v));
    };
    QObject* sheet = find("settingsPage");
    key(Qt::Key_Comma, Qt::ControlModifier);
    ASSERT_TRUE(waitOpened(sheet, true));
    click(findItem("stabilizerTab"));
    set("stabilizerAveraging", 1);
    QQuickItem* row = findItem("stabilizerBuffersizeRow");
    ASSERT_NE(row, nullptr);
    until([&] { return row->isVisible(); });
    EXPECT_DOUBLE_EQ(row->property("to").toDouble(), 20);
    EXPECT_DOUBLE_EQ(row->property("from").toDouble(), 2);
    set("stabilizerAveraging", 2);
    EXPECT_DOUBLE_EQ(row->property("to").toDouble(), 100);
    set("stabilizerAveraging", 0);
    key(Qt::Key_Escape);
    ASSERT_TRUE(waitOpened(sheet, false));
}

namespace {
/// An ordinary text (as Xournal++ writes them, not Markdown) on a page of the current document, in its selected layer
void addXournalText(AppController& c, size_t pageNo, double x, double y, const std::string& text) {
    Document* doc = c.tabManager().currentSession()->getDocument();
    auto t = std::make_unique<Text>();
    t->setText(text);
    t->setFont(XojFont("Sans", 12));
    t->setColor(Color(0, 0, 0));
    t->move(x, y);
    PageRef page;
    {
        std::unique_lock lock(*doc);
        page = doc->getPage(pageNo);
        page->getSelectedLayer()->addElement(std::move(t));
    }
    page->firePageChanged();
}
}  // namespace

TEST_F(MainWindowTest, searchBarFindsAndSteps) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    auto* bar = find<QQuickItem>("searchBar");
    ASSERT_NE(bar, nullptr);
    EXPECT_FALSE(bar->isVisible());
    key(Qt::Key_F, Qt::ControlModifier);
    EXPECT_TRUE(bar->isVisible());
    type("p1");
    key(Qt::Key_Return);  // search now
    ASSERT_TRUE(waitFor([&] { return controller->searchHitCount() == 3 && !controller->searchRunning(); }));
    EXPECT_EQ(controller->searchCurrent(), 1);
    key(Qt::Key_Return);
    EXPECT_EQ(controller->searchCurrent(), 2);
    EXPECT_EQ(controller->pageNumber(), 10);
    key(Qt::Key_Return, Qt::ShiftModifier);
    EXPECT_EQ(controller->searchCurrent(), 1);
    key(Qt::Key_Escape);
    EXPECT_FALSE(bar->isVisible());
    EXPECT_EQ(controller->searchQuery(), "");
}

// Find and replace (qt/docs/features/md-editor.md, "Find and replace"): Ctrl+H opens the search bar with its replace
// row in a .md; Enter replaces the current hit and goes to the next, Ctrl+Enter replaces all (one undo step, a snackbar
// with how many and Undo); the options are the search's while the row is shown. A document without text that can be
// written has no replace row and no ⋮ entry.
TEST_F(MainWindowTest, findAndReplaceInAMarkdownFile) {
    QTemporaryDir dir;
    const fs::path file = fs::path(dir.path().toStdString()) / "cats.md";
    std::ofstream(file, std::ios::binary) << "# Cats\n\nOne cat, two Cats, a concatenation and a cat.\n";
    ASSERT_TRUE(controller->openPath(QString::fromStdString(file.string())));
    xqt::DocumentSession* s = controller->tabManager().currentSession();
    ASSERT_NE(s, nullptr);
    EXPECT_TRUE(controller->canReplace());
    auto* bar = find<QQuickItem>("searchBar");
    auto* row = findItem("replaceRow");
    ASSERT_NE(bar, nullptr);
    ASSERT_NE(row, nullptr);

    key(Qt::Key_H, Qt::ControlModifier);
    ASSERT_TRUE(bar->isVisible());
    EXPECT_TRUE(row->isVisible());
    EXPECT_TRUE(controller->replacing());
    EXPECT_TRUE(find<QQuickItem>("searchField")->hasActiveFocus()) << "nothing to find yet: the search field";
    type("cat");
    key(Qt::Key_Return);
    ASSERT_TRUE(waitFor([&] { return controller->searchHitCount() == 5 && !controller->searchRunning(); }));
    click(findItem("replaceWholeWord"));
    EXPECT_TRUE(controller->searchWholeWord());
    ASSERT_TRUE(waitFor([&] { return controller->searchHitCount() == 2; })) << "whole words: cat, cat";
    click(findItem("replaceCaseSensitive"));
    click(findItem("replaceWholeWord"));
    ASSERT_TRUE(waitFor([&] { return controller->searchHitCount() == 3; })) << "case: not Cats";

    key(Qt::Key_H, Qt::ControlModifier);  // (again: the field to replace with)
    auto* replaceField = find<QQuickItem>("replaceField");
    ASSERT_NE(replaceField, nullptr);
    EXPECT_TRUE(replaceField->hasActiveFocus());
    type("dog");
    key(Qt::Key_Return);  // the current hit, then the next
    EXPECT_EQ(s->currentText(), "# Cats\n\nOne dog, two Cats, a concatenation and a cat.\n");
    ASSERT_TRUE(waitFor([&] { return controller->searchHitCount() == 2; }));
    key(Qt::Key_Return, Qt::ControlModifier);  // all of them, one undo step
    EXPECT_EQ(s->currentText(), "# Cats\n\nOne dog, two Cats, a condogenation and a dog.\n");
    auto* snackbarText = findItem("snackbarText");
    ASSERT_NE(snackbarText, nullptr);
    until([&] { return find<QQuickItem>("snackbar")->isVisible(); });
    EXPECT_TRUE(snackbarText->property("text").toString().contains("2")) << snackbarText->property("text").toString().toStdString();
    controller->undo();
    EXPECT_EQ(s->currentText(), "# Cats\n\nOne dog, two Cats, a concatenation and a cat.\n");

    // Closed: the search is plain again
    key(Qt::Key_Escape);
    EXPECT_FALSE(bar->isVisible());
    EXPECT_FALSE(controller->replacing());

    // A document without Markdown text: the search alone
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    EXPECT_FALSE(controller->canReplace());
    key(Qt::Key_H, Qt::ControlModifier);
    EXPECT_TRUE(bar->isVisible());
    EXPECT_FALSE(row->isVisible());
    EXPECT_FALSE(controller->replacing());
    EXPECT_FALSE(findItem("replaceToggle")->isVisible());
    key(Qt::Key_Escape);
}

TEST_F(MainWindowTest, tabOverviewSearchesAllDocuments) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    ASSERT_TRUE(controller->openPath(fixturePath(u8"packaged_xopp/pdfBackground/old.xopp")));
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/strokes.xopp")));
    ASSERT_EQ(controller->tabCount(), 3);
    QObject* overview = find("tabOverview");
    key(Qt::Key_E, Qt::ControlModifier | Qt::ShiftModifier);
    ASSERT_TRUE(waitOpened(overview, true));

    // Typing in the grid starts the search in all documents.
    type("page");
    key(Qt::Key_Return);
    auto* tabs = qobject_cast<QAbstractItemModel*>(controller->tabsModel());
    auto hits = [&](int row) { return tabs->index(row, 0).data(xqt::TabManager::SearchHitsRole).toInt(); };
    auto running = [&](int row) { return tabs->index(row, 0).data(xqt::TabManager::SearchRunningRole).toBool(); };
    ASSERT_TRUE(waitFor([&] { return !running(0) && !running(1) && !running(2); }));
    EXPECT_EQ(hits(0), 0) << "pages.xopp: only p1..p11";
    EXPECT_GE(hits(1), 1) << "old.xopp: \"Page 2\" in the PDF";
    EXPECT_EQ(hits(2), 0);

    // Opening the document with hits shows its search, at its first hit.
    auto* grid = find<QQuickItem>("tabGrid");
    QQuickItem* card = nullptr;
    QMetaObject::invokeMethod(grid, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, card), Q_ARG(int, 1));
    ASSERT_NE(card, nullptr);
    const QPointF center = card->mapToScene(QPointF(card->width() / 2, card->height() / 2));
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, center.toPoint());
    ASSERT_TRUE(waitOpened(overview, false));
    EXPECT_EQ(controller->currentTab(), 1);
    EXPECT_EQ(controller->searchQuery(), "page");
    EXPECT_EQ(controller->searchCurrent(), 1);
    EXPECT_TRUE(find<QQuickItem>("searchBar")->isVisible());
    EXPECT_EQ(controller->pageNumber(), 2) << "scrolled to the hit on page 2";
}

TEST_F(MainWindowTest, pageGridZoomsAndJumpsToAPage) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    auto* gridPanel = find<QQuickItem>("pageGrid");
    ASSERT_NE(gridPanel, nullptr);
    key(Qt::Key_G, Qt::ControlModifier | Qt::AltModifier);
    ASSERT_TRUE(gridPanel->isVisible());
    auto* grid = find<QQuickItem>("pageGridView");
    ASSERT_NE(grid, nullptr);
    EXPECT_EQ(grid->property("count").toInt(), 11);

    const int columns = gridPanel->property("columns").toInt();
    ASSERT_GE(columns, 2);
    key(Qt::Key_Plus);  // bigger previews: one column less
    EXPECT_EQ(gridPanel->property("columns").toInt(), columns - 1);
    key(Qt::Key_Minus);
    key(Qt::Key_Minus);
    EXPECT_EQ(gridPanel->property("columns").toInt(), columns + 1);

    wait(50);
    QQuickItem* cell = nullptr;
    QMetaObject::invokeMethod(grid, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, cell), Q_ARG(int, 4));
    ASSERT_NE(cell, nullptr);
    const QPointF center = cell->mapToScene(QPointF(cell->width() / 2, cell->height() / 2));
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, center.toPoint());
    wait(50);
    EXPECT_FALSE(gridPanel->isVisible());
    EXPECT_EQ(controller->pageNumber(), 5);
}

// Tapping pages in the overview with a finger must select exactly the page that was tapped.
TEST_F(MainWindowTest, tappingPagesInTheOverviewSelectsThem) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    auto* gridPanel = find<QQuickItem>("pageGrid");
    ASSERT_NE(gridPanel, nullptr);
    key(Qt::Key_G, Qt::ControlModifier | Qt::AltModifier);
    ASSERT_TRUE(gridPanel->isVisible());
    auto* grid = find<QQuickItem>("pageGridView");
    ASSERT_NE(grid, nullptr);
    gridPanel->setProperty("selectionMode", true);  // "Select" in the overview: taps select
    wait(50);
    auto* pagesModel = controller->property("pages").value<QObject*>();
    ASSERT_NE(pagesModel, nullptr);
    const auto isSelected = [&](int page) {
        bool result = false;
        QMetaObject::invokeMethod(pagesModel, "isSelected", Q_RETURN_ARG(bool, result), Q_ARG(int, page));
        return result;
    };
    const auto cellCenter = [&](int index) {
        QQuickItem* cell = nullptr;
        QMetaObject::invokeMethod(grid, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, cell), Q_ARG(int, index));
        return cell ? cell->mapToScene(QPointF(cell->width() / 2, cell->height() / 2)).toPoint() : QPoint();
    };

    static QPointingDevice* finger = QTest::createTouchDevice();
    for (int page: {0, 3, 7}) {
        const QPoint at = cellCenter(page);
        ASSERT_FALSE(at.isNull());
        QTest::touchEvent(window, finger).press(1, at);
        QTest::touchEvent(window, finger).release(1, at);
        wait(60);
        EXPECT_TRUE(isSelected(page)) << "tapped page " << page + 1;
    }
    EXPECT_EQ(pagesModel->property("selectionCount").toInt(), 3) << "and no others";

    // A finger never holds perfectly still: a tap that slides a few pixels still selects that page
    const QPoint at = cellCenter(5);
    QTest::touchEvent(window, finger).press(1, at);
    QTest::touchEvent(window, finger).move(1, at + QPoint(4, 5));
    QTest::touchEvent(window, finger).release(1, at + QPoint(4, 5));
    wait(60);
    EXPECT_TRUE(isSelected(5)) << "a tap with a little movement still selects";
    EXPECT_EQ(pagesModel->property("selectionCount").toInt(), 4);

    // A slow tap (a finger easily rests longer than the press-and-hold time) must not throw the selection away:
    // dragging pages only starts once the finger really moves.
    const QPoint slow = cellCenter(9);
    QTest::touchEvent(window, finger).press(1, slow);
    wait(600);
    QTest::touchEvent(window, finger).release(1, slow);
    wait(80);
    EXPECT_TRUE(isSelected(9)) << "the page that was held is selected";
    EXPECT_EQ(pagesModel->property("selectionCount").toInt(), 5) << "the pages selected before stay selected";
    EXPECT_FALSE(controller->canUndoPages()) << "holding a page still must not move any page";
}

TEST_F(MainWindowTest, pageGridCanShowOnlyPagesWithHits) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    controller->setSearchQuery("p1");
    ASSERT_TRUE(waitFor([&] { return controller->searchHitCount() == 3 && !controller->searchRunning(); }));
    key(Qt::Key_G, Qt::ControlModifier | Qt::AltModifier);
    auto* grid = find<QQuickItem>("pageGridView");
    ASSERT_NE(grid, nullptr);
    EXPECT_EQ(grid->property("count").toInt(), 11);

    // The filter chip of the grid (the sidebar has one too: take the visible one inside the grid).
    QQuickItem* chip = nullptr;
    for (auto* c: find<QQuickItem>("pageGrid")->findChildren<QQuickItem*>("searchFilterChip")) {
        if (c->isVisible()) {
            chip = c;
        }
    }
    ASSERT_NE(chip, nullptr);
    const QPointF p = chip->mapToScene(QPointF(chip->width() / 2, chip->height() / 2));
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, p.toPoint());
    wait(50);
    EXPECT_EQ(grid->property("count").toInt(), 3);
    auto* sidebarList = find<QQuickItem>("sidebarList");
    ASSERT_NE(sidebarList, nullptr);
    EXPECT_EQ(sidebarList->property("count").toInt(), 3) << "the sidebar shares the filter";

    // The second page shown is page 10.
    QQuickItem* cell = nullptr;
    QMetaObject::invokeMethod(grid, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, cell), Q_ARG(int, 1));
    ASSERT_NE(cell, nullptr);
    const QPointF c = cell->mapToScene(QPointF(cell->width() / 2, cell->height() / 2));
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, c.toPoint());
    wait(50);
    EXPECT_EQ(controller->pageNumber(), 10);
}

TEST_F(MainWindowTest, theHitsFilterLeavesTheWindowAsItIs) {
    // The author: pressing "N pages with hits" (sidebar or page grid) made the maximized window half as high
    window->showMaximized();
    until([&] { return window->visibility() == QWindow::Maximized; });
    wait(1700);  // (past the settling of the window state)
    const QRect before = window->geometry();
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    controller->setSearchQuery("p1");
    ASSERT_TRUE(waitFor([&] { return controller->searchHitCount() == 3 && !controller->searchRunning(); }));
    wait(100);
    ASSERT_EQ(window->visibility(), QWindow::Maximized);
    const auto clickChip = [&](QQuickItem* root) {
        QQuickItem* chip = nullptr;
        for (auto* c: root->findChildren<QQuickItem*>("searchFilterChip")) {
            if (c->isVisible()) {
                chip = c;
            }
        }
        if (!chip) {
            return;  // (the sidebar is hidden in a narrow window)
        }
        const QPointF p = chip->mapToScene(QPointF(chip->width() / 2, chip->height() / 2));
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, p.toPoint());
        wait(200);
    };
    clickChip(window->contentItem());  // the sidebar's
    EXPECT_EQ(window->visibility(), QWindow::Maximized) << "sidebar chip";
    EXPECT_EQ(window->geometry(), before) << "sidebar chip";
    key(Qt::Key_G, Qt::ControlModifier | Qt::AltModifier);
    wait(200);
    clickChip(find<QQuickItem>("pageGrid"));
    EXPECT_EQ(window->visibility(), QWindow::Maximized) << "grid chip";
    EXPECT_EQ(window->geometry(), before) << "grid chip";
}

TEST_F(MainWindowTest, pageGridKeepsScrollingAfterTouchpadLift) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    for (int i = 0; i < 80; ++i) {
        controller->addPageAfterCurrent();  // a long document: room to keep scrolling
    }
    key(Qt::Key_G, Qt::ControlModifier | Qt::AltModifier);
    auto* grid = find<QQuickItem>("pageGridView");
    ASSERT_NE(grid, nullptr);
    wait(50);
    static QPointingDevice touchpad("test touchpad", 2003, QInputDevice::DeviceType::TouchPad,
                                    QPointingDevice::PointerType::Finger,
                                    QInputDevice::Capability::Position | QInputDevice::Capability::Scroll, 2, 0);
    const QPointF pos = grid->mapToScene(QPointF(grid->width() / 2, grid->height() / 2));
    auto wheel = [&](int dy, Qt::ScrollPhase phase) {
        QWheelEvent e(pos, window->mapToGlobal(pos), QPoint(0, dy), QPoint(0, dy * 4), Qt::NoButton, Qt::NoModifier,
                      phase, false, Qt::MouseEventNotSynthesized, &touchpad);
        QCoreApplication::sendEvent(window, &e);
    };
    const double start = grid->property("contentY").toDouble();
    wheel(-20, Qt::ScrollBegin);
    for (int i = 0; i < 8; ++i) {
        wait(10);
        wheel(-20, Qt::ScrollUpdate);
    }
    const double atLift = grid->property("contentY").toDouble();
    EXPECT_GT(atLift, start + 100) << "two-finger scrolling moves the grid";
    const double end = grid->property("contentHeight").toDouble() - grid->height();
    ASSERT_LT(atLift, end - 200) << "not at the end of the grid already";
    wheel(0, Qt::ScrollEnd);
    // Momentum: the grid keeps moving after the fingers are lifted (a loaded machine is slow, and a short flick
    // may already be over when we look, so the flick itself counts too)
    auto moved = [&] {
        return grid->property("contentY").toDouble() > atLift + 50 || grid->property("flicking").toBool();
    };
    until(moved, 3000);
    EXPECT_TRUE(moved()) << "no momentum after lifting the fingers";
}

namespace {
/// A swipe of two fingers on the touchpad over `list`, as a platform sends it: the begin, moves and the end, or
/// (X11) moves that look like a fine wheel's. True if the list went on after the last move.
bool glides(QQuickWindow* window, QQuickItem* list, const QPointingDevice* device, bool phases, QPoint angle) {
    const QPointF pos = list->mapToScene(QPointF(list->width() / 2, list->height() / 2));
    auto wheel = [&](QPoint d, Qt::ScrollPhase phase) {
        QWheelEvent e(pos, window->mapToGlobal(pos), phases ? d / 12 : QPoint(), d, Qt::NoButton, Qt::NoModifier, phase,
                      false, Qt::MouseEventNotSynthesized, device);
        QCoreApplication::sendEvent(window, &e);
    };
    QMetaObject::invokeMethod(list, "cancelFlick");
    if (phases) {
        wheel({}, Qt::ScrollBegin);
        wheel({}, Qt::ScrollBegin);  // (Wayland's come twice)
    }
    for (int i = 0; i < 6; ++i) {
        wheel(angle, phases ? Qt::ScrollUpdate : Qt::NoScrollPhase);
        QTest::qWait(10);
    }
    const double atLift = list->property("contentY").toDouble();
    if (phases) {
        wheel({}, Qt::ScrollEnd);
        wheel({}, Qt::ScrollEnd);
    }
    return QTest::qWaitFor([&] { return list->property("contentY").toDouble() > atLift + 50; }, 3000);
}
/// The glide of this list (TouchpadMomentum.qml)
xqt::FlickableGlide* glideOf(QQuickWindow* window, QQuickItem* list) {
    for (auto* g: window->findChildren<xqt::FlickableGlide*>()) {
        if (g->flickable() == list) {
            return g;
        }
    }
    return nullptr;
}
}  // namespace

// Qt names the core pointer (a mouse) as the device of a touchpad's scroll on Wayland, and X11 sends no phases
TEST_F(MainWindowTest, gridsGlideWhateverTheDeviceAndThePhases) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    for (int i = 0; i < 80; ++i) {
        controller->addPageAfterCurrent();
    }
    key(Qt::Key_G, Qt::ControlModifier | Qt::AltModifier);
    auto* grid = find<QQuickItem>("pageGridView");
    ASSERT_NE(grid, nullptr);
    wait(50);
    static QPointingDevice corePointer("core pointer", 2004, QInputDevice::DeviceType::Mouse,
                                       QPointingDevice::PointerType::Generic, QInputDevice::Capability::Position, 1, 3);
    grid->setProperty("contentY", 0);
    EXPECT_TRUE(glides(window, grid, &corePointer, true, QPoint(0, -240))) << "Wayland";
    auto* glide = glideOf(window, grid);
    ASSERT_NE(glide, nullptr);
    glide->setProperty("withoutPhases", true);
    grid->setProperty("contentY", 0);
    EXPECT_TRUE(glides(window, grid, &corePointer, false, QPoint(0, -83))) << "X11";
}

namespace {
/// A finger over `list`, by these steps (px); how far the list scrolled by the time it is lifted
double dragList(QQuickWindow* window, QQuickItem* list, const std::vector<QPoint>& steps) {
    static QPointingDevice* finger = QTest::createTouchDevice();
    QMetaObject::invokeMethod(list, "cancelFlick");
    const double before = list->property("contentY").toDouble();
    QPoint at = list->mapToScene(QPointF(list->width() / 2, list->height() / 2)).toPoint();
    QTest::touchEvent(window, finger).press(1, at);
    for (const QPoint& step: steps) {
        QTest::qWait(8);
        at += step;
        QTest::touchEvent(window, finger).move(1, at);
    }
    const double moved = list->property("contentY").toDouble() - before;
    QTest::touchEvent(window, finger).release(1, at);
    return moved;
}
const std::vector<QPoint> SIDEWAYS_THEN_UP{{12, -1}, {12, -4}, {12, -20}, {5, -30}, {5, -30}, {5, -30},
                                           {5, -30}, {5, -30}, {5, -30},  {5, -30}};
const std::vector<QPoint> UP{{1, -12}, {2, -20}, {2, -30}, {2, -30}, {2, -30}, {2, -30}, {2, -30}, {2, -30}};
}  // namespace

// As the canvas: a finger that started sideways does not scroll the grid when it strays up later
TEST_F(MainWindowTest, aFingerThatStartedSidewaysLeavesThePageGridWhereItIs) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    for (int i = 0; i < 80; ++i) {
        controller->addPageAfterCurrent();
    }
    key(Qt::Key_G, Qt::ControlModifier | Qt::AltModifier);
    auto* grid = find<QQuickItem>("pageGridView");
    ASSERT_NE(grid, nullptr);
    wait(50);
    grid->setProperty("contentY", 200);
    EXPECT_NEAR(dragList(window, grid, SIDEWAYS_THEN_UP), 0, 0.5);
    EXPECT_TRUE(grid->property("interactive").toBool()) << "lifted: it scrolls again";
    wait(50);
    ASSERT_TRUE(grid->isVisible()) << "the swipe came off on the page it began on: that is no tap on it";
    EXPECT_GT(dragList(window, grid, UP), 60);
}

namespace {
QQuickItem* itemAt(QQuickItem* view, int row) {
    QQuickItem* item = nullptr;
    QMetaObject::invokeMethod(view, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, item), Q_ARG(int, row));
    return item;
}
/// The visible items at the center of `target` (diagnostics).
std::string itemsAt(QQuickWindow* window, QQuickItem* target) {
    const QPointF p = target->mapToScene(QPointF(target->width() / 2, target->height() / 2));
    std::string list;
    for (QQuickItem* c: window->contentItem()->childItems()) {
        if (c->isVisible() && c->contains(c->mapFromScene(p))) {
            list += std::string(c->metaObject()->className()) + "(" + c->objectName().toStdString() +
                    ", z " + std::to_string(c->z()) + ") ";
        }
    }
    return list;
}
QPoint centerOf(QQuickItem* item) { return item->mapToScene(QPointF(item->width() / 2, item->height() / 3)).toPoint(); }
}  // namespace

TEST_F(MainWindowTest, sidebarSelectCopyPasteDeleteWithPageUndo) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    auto* list = find<QQuickItem>("sidebarList");
    ASSERT_NE(list, nullptr);
    wait(100);
    auto* pagesModel = qobject_cast<xqt::PagesModel*>(controller->pagesModel());

    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centerOf(itemAt(list, 0)));
    QTest::mouseClick(window, Qt::LeftButton, Qt::ShiftModifier, centerOf(itemAt(list, 1)));
    EXPECT_EQ(pagesModel->selectedPages(), QList<int>({0, 1})) << "Shift+click from the clicked page";
    QTest::mouseClick(window, Qt::LeftButton, Qt::ControlModifier, centerOf(itemAt(list, 1)));  // off
    QTest::mouseClick(window, Qt::LeftButton, Qt::ControlModifier, centerOf(itemAt(list, 2)));  // on
    ASSERT_EQ(pagesModel->selectedPages(), QList<int>({0, 2}));

    key(Qt::Key_C, Qt::ControlModifier);
    EXPECT_EQ(controller->copiedPages(), 2);
    key(Qt::Key_V, Qt::ControlModifier);
    EXPECT_EQ(controller->pageCount(), 13) << "pasted after the selection";

    key(Qt::Key_Delete);
    EXPECT_EQ(controller->pageCount(), 11) << "the pasted (selected) pages are deleted";
    auto* snackbar = find<QQuickItem>("snackbar");
    ASSERT_NE(snackbar, nullptr);
    EXPECT_TRUE(snackbar->isVisible());
    key(Qt::Key_Z, Qt::ControlModifier);  // page undo (the sidebar has the focus)
    EXPECT_EQ(controller->pageCount(), 13);

    // On the canvas, Ctrl+Z is the annotation undo again.
    auto* canvas = find<QQuickItem>("canvas");
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                      canvas->mapToScene(QPointF(canvas->width() / 2, canvas->height() / 2)).toPoint());
    EXPECT_TRUE(canvas->hasActiveFocus()) << "under the click: " << itemsAt(window, canvas);
    key(Qt::Key_Z, Qt::ControlModifier);
    EXPECT_EQ(controller->pageCount(), 13) << "no page undo from the canvas";
}

TEST_F(MainWindowTest, pageGridDragAndDropMovesSelectedPages) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    auto* session = controller->tabManager().currentSession();
    const auto original = session->pageOrder();
    key(Qt::Key_G, Qt::ControlModifier | Qt::AltModifier);
    auto* grid = find<QQuickItem>("pageGridView");
    ASSERT_NE(grid, nullptr);
    wait(100);
    auto* pagesModel = qobject_cast<xqt::PagesModel*>(controller->pagesModel());
    pagesModel->selectPages({0, 1});

    // Press and hold on page 1, drag to the right half of page 4 (index 3), drop.
    const QPoint from = centerOf(itemAt(grid, 0));
    QQuickItem* targetCell = itemAt(grid, 3);
    const QPoint to = targetCell->mapToScene(QPointF(targetCell->width() * 0.8, targetCell->height() / 2)).toPoint();
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, from);
    wait(600);  // press and hold
    for (int i = 1; i <= 10; ++i) {
        QTest::mouseMove(window, from + (to - from) * i / 10);
        wait(10);
    }
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, to);
    wait(50);
    const auto order = session->pageOrder();
    EXPECT_EQ(order[2], original[0]);
    EXPECT_EQ(order[3], original[1]);
    EXPECT_EQ(order[1], original[3]);
    EXPECT_EQ(pagesModel->selectedPages(), QList<int>({2, 3}));
    EXPECT_TRUE(find<QQuickItem>("pageGrid")->isVisible()) << "dragging does not open the page";

    controller->undoPages();
    EXPECT_EQ(session->pageOrder(), original);
}

namespace {
/// The page previews of a view hold for this long (ms) before a held finger selects (the app: 400)
/// (the delegates are the view's items, not its QObject children)
void shortenHolds(QQuickItem* item, int ms = 150) {
    if (item->objectName() == QLatin1String("pageArea")) {
        item->setProperty("pressAndHoldInterval", ms);
    }
    for (QQuickItem* child: item->childItems()) {
        shortenHolds(child, ms);
    }
}
}  // namespace

// The author: "long pressing on pages in grid overview or side panel should enable the selection mode and select the
// page which is long pressed". A finger held on a page in the grid turns "Select" on with that page; taps then select;
// a held finger that moves drags the selected pages. The mouse is as before.
TEST_F(MainWindowTest, holdingAPageInTheGridSelectsIt) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    auto* session = controller->tabManager().currentSession();
    const auto original = session->pageOrder();
    auto* gridPanel = find<QQuickItem>("pageGrid");
    ASSERT_NE(gridPanel, nullptr);
    key(Qt::Key_G, Qt::ControlModifier | Qt::AltModifier);
    auto* grid = find<QQuickItem>("pageGridView");
    ASSERT_NE(grid, nullptr);
    wait(100);
    shortenHolds(grid);
    auto* pagesModel = qobject_cast<xqt::PagesModel*>(controller->pagesModel());

    // The mouse: held still and let go is a click (it opens the page), no selection
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, centerOf(itemAt(grid, 3)));
    wait(300);
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, centerOf(itemAt(grid, 3)));
    wait(50);
    EXPECT_FALSE(gridPanel->isVisible()) << "a held mouse click opens the page";
    EXPECT_EQ(controller->pageNumber(), 4);
    EXPECT_EQ(pagesModel->selectionCount(), 0);

    key(Qt::Key_G, Qt::ControlModifier | Qt::AltModifier);
    ASSERT_TRUE(gridPanel->isVisible());
    wait(100);
    shortenHolds(grid);
    static QPointingDevice* finger = QTest::createTouchDevice();
    const auto hold = [&](int index) {
        const QPoint at = centerOf(itemAt(grid, index));
        QTest::touchEvent(window, finger).press(1, at);
        wait(300);
        return at;
    };
    QPoint at = hold(1);
    EXPECT_TRUE(gridPanel->property("selectionMode").toBool()) << "selecting while the finger is still down";
    EXPECT_EQ(pagesModel->selectedPages(), QList<int>({1}));
    QTest::touchEvent(window, finger).release(1, at);
    wait(60);
    EXPECT_TRUE(gridPanel->isVisible()) << "letting go does not open the page";
    EXPECT_TRUE(gridPanel->property("selectionMode").toBool());
    EXPECT_EQ(pagesModel->selectedPages(), QList<int>({1}));
    EXPECT_TRUE(find<QQuickItem>("pageActionBar")->isVisible());
    EXPECT_EQ(controller->pageNumber(), 4) << "still on the page it was on";

    // A tap now selects another page
    at = centerOf(itemAt(grid, 4));
    QTest::touchEvent(window, finger).press(1, at);
    QTest::touchEvent(window, finger).release(1, at);
    wait(60);
    EXPECT_EQ(pagesModel->selectedPages(), QList<int>({1, 4}));

    // Holding a page that is selected keeps it so
    at = hold(4);
    QTest::touchEvent(window, finger).release(1, at);
    wait(60);
    EXPECT_EQ(pagesModel->selectedPages(), QList<int>({1, 4}));
    EXPECT_FALSE(controller->canUndoPages()) << "holding still moves no page";

    // Held, then moved: page 7 joins the selection and the three go behind page 9 (index 8)
    at = hold(6);
    EXPECT_EQ(pagesModel->selectedPages(), QList<int>({1, 4, 6}));
    QQuickItem* targetCell = itemAt(grid, 8);
    const QPoint to = targetCell->mapToScene(QPointF(targetCell->width() * 0.8, targetCell->height() / 2)).toPoint();
    for (int i = 1; i <= 10; ++i) {
        QTest::touchEvent(window, finger).move(1, at + (to - at) * i / 10);
        wait(10);
    }
    QTest::touchEvent(window, finger).release(1, to);
    wait(60);
    const auto order = session->pageOrder();
    ASSERT_EQ(order.size(), original.size());
    EXPECT_EQ(order[6], original[1]);
    EXPECT_EQ(order[7], original[4]);
    EXPECT_EQ(order[8], original[6]);
    EXPECT_EQ(order[5], original[8]);
    EXPECT_TRUE(gridPanel->isVisible());
    controller->undoPages();
    EXPECT_EQ(session->pageOrder(), original);
}

// The same in the sidebar, which had no selection mode: a held finger starts it (a bar says how many pages are
// selected, with their menu and a way out); taps select until it ends.
TEST_F(MainWindowTest, holdingAPageInTheSidebarSelectsIt) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    auto* sidebar = find<QQuickItem>("sidebar");
    auto* list = find<QQuickItem>("sidebarList");
    ASSERT_NE(sidebar, nullptr);
    ASSERT_NE(list, nullptr);
    ASSERT_TRUE(list->isVisible());
    wait(100);
    shortenHolds(list);
    // A page scrolled into the list first (going to a page scrolls the list; with other fonts the first page can be
    // above what it shows, and a touch at its centre would land elsewhere: Debian 13's CI, 2026-10-05)
    const auto shown = [&](int row) {
        QMetaObject::invokeMethod(list, "positionViewAtIndex", Q_ARG(int, row), Q_ARG(int, 4 /* ListView.Contain */));
        wait(50);
        return itemAt(list, row);
    };
    auto* pagesModel = qobject_cast<xqt::PagesModel*>(controller->pagesModel());
    auto* bar = find<QQuickItem>("sidebarSelectionBar");
    ASSERT_NE(bar, nullptr);
    EXPECT_FALSE(bar->isVisible());

    // The mouse held still: a click (goes to the page)
    const QPoint third = centerOf(shown(2));
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, third);
    wait(300);
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, third);
    wait(50);
    EXPECT_EQ(controller->pageNumber(), 3);
    EXPECT_FALSE(sidebar->property("selectionMode").toBool());

    static QPointingDevice* finger = QTest::createTouchDevice();
    QPoint at = centerOf(shown(1));
    QTest::touchEvent(window, finger).press(1, at);
    wait(300);
    EXPECT_TRUE(sidebar->property("selectionMode").toBool());
    QTest::touchEvent(window, finger).release(1, at);
    wait(60);
    EXPECT_EQ(pagesModel->selectedPages(), QList<int>({1}));
    EXPECT_EQ(controller->pageNumber(), 3) << "holding does not go to the page";
    EXPECT_TRUE(bar->isVisible());

    at = centerOf(shown(0));
    QTest::touchEvent(window, finger).press(1, at);
    QTest::touchEvent(window, finger).release(1, at);
    wait(60);
    EXPECT_EQ(pagesModel->selectedPages(), QList<int>({0, 1})) << "a tap selects in the selection mode";
    EXPECT_EQ(controller->pageNumber(), 3);

    // Its menu acts on the selection
    auto* more = find<QQuickItem>("sidebarSelectionMenu");
    ASSERT_NE(more, nullptr);
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centerOf(more));
    wait(100);
    auto* menu = sidebar->findChild<QObject*>("pageMenu");
    ASSERT_NE(menu, nullptr);
    EXPECT_TRUE(menu->property("visible").toBool());
    EXPECT_EQ(menu->property("what").toString(), "2 pages");
    QMetaObject::invokeMethod(menu, "close");
    ASSERT_TRUE(waitOpened(menu, false));

    // Done: the selection goes, a tap goes to a page again
    auto* done = find<QQuickItem>("sidebarSelectionDone");
    ASSERT_NE(done, nullptr);
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centerOf(done));
    wait(60);
    EXPECT_EQ(pagesModel->selectionCount(), 0);
    EXPECT_FALSE(sidebar->property("selectionMode").toBool());
    EXPECT_FALSE(bar->isVisible());
    at = centerOf(shown(0));
    QTest::touchEvent(window, finger).press(1, at);
    QTest::touchEvent(window, finger).release(1, at);
    wait(60);
    EXPECT_EQ(controller->pageNumber(), 1);

    // Unselecting the last page ends the mode too
    at = centerOf(shown(2));
    QTest::touchEvent(window, finger).press(1, at);
    wait(300);
    QTest::touchEvent(window, finger).release(1, at);
    wait(60);
    ASSERT_TRUE(sidebar->property("selectionMode").toBool());
    QTest::touchEvent(window, finger).press(1, at);
    QTest::touchEvent(window, finger).release(1, at);
    wait(60);
    EXPECT_EQ(pagesModel->selectionCount(), 0);
    EXPECT_FALSE(sidebar->property("selectionMode").toBool());
}

// XQT_SHOTS=<folder>: writes the pictures for the README (off-screen, so no display is needed).
//   XQT_SHOTS=/tmp/shots ./xqt-ui-tests --gtest_filter='*shot*:ShotOfTheCanvas.*'
namespace {
bool wantShots() { return qEnvironmentVariableIsSet("XQT_SHOTS"); }

void saveShot(QQuickWindow* window, const char* name) {
    const QString folder = qEnvironmentVariable("XQT_SHOTS");
    QDir().mkpath(folder);
    const QImage picture = window->grabWindow();
    ASSERT_FALSE(picture.isNull());
    ASSERT_TRUE(picture.save(folder + '/' + QLatin1String(name) + ".png"));
    std::cerr << "shot " << name << ": " << picture.width() << "x" << picture.height() << "\n";
}
/// No tool tip over the tool bar in the picture: the pointer leaves the buttons and comes to rest on the page
void restPointer(QQuickWindow* window) {
    for (const QPoint& p: {QPoint(window->width() / 2, 300), QPoint(window->width() / 2, window->height() - 60),
                           QPoint(window->width() / 2, window->height() - 30)}) {
        QTest::mouseMove(window, p);
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
}

/// A curve as a hand draws it, from `origin` to the right
void drawCurve(QQuickWindow* window, QPoint origin, int width, int height, double turns) {
    auto at = [&](double t) {
        return origin + QPoint(static_cast<int>(t * width),
                               static_cast<int>(-std::sin(t * turns * 2 * M_PI) * height / 2 * (1 - 0.6 * t)));
    };
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, at(0));
    for (int i = 1; i <= 60; ++i) {
        QTest::mouseMove(window, at(static_cast<double>(i) / 60));
    }
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, at(1));
}
}  // namespace

// A page of notes: Markdown written on the page, a curve drawn by hand, the pages beside it - on a desktop, an upright
// Surface (two rows of tools) and a phone (the app bar and the dock): the README's picture of the adaptive layout.
namespace {
class ShotOfTheCanvas: public MainWindowTest {
protected:
    void canvasShot(int w, int h, const char* name) {
        window->resize(w, h);
        restPointer(window);  // (no tool tip of a hovered button in the picture)
        wait(200);
        ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
        if (w >= 1280) {
            QMetaObject::invokeMethod(window, "showSidebar", Q_ARG(QVariant, true));  // (a binding: shown by its button)
        }
        controller->goToPage(7);  // squared paper
        wait(600);

        // The note where the page is seen, and the curve under it
        auto* panel = find<QQuickItem>("markdownPanel");
        ASSERT_NE(panel, nullptr);
        QMetaObject::invokeMethod(panel, "openBox", Q_ARG(QVariant, 7), Q_ARG(QVariant, 60.0), Q_ARG(QVariant, 300.0));
        wait(200);
        find<QQuickItem>("markdownArea")
                ->setProperty("text", QStringLiteral("## Damped oscillation\n\n"
                                                     "Measured on the shaker at 12 Hz. The envelope follows `exp(-t/tau)`, "
                                                     "with tau about 0.8 s.\n\n"
                                                     "- [x] set up the sensor\n- [ ] repeat it with the heavier mass\n"));
        wait(500);
        QMetaObject::invokeMethod(panel, "close", Q_ARG(QVariant, true));
        wait(1200);  // (closing puts the zoom back to what it was before it opened)
        controller->goToPage(7);
        wait(600);

        auto* canvas = findItem("canvas");
        ASSERT_NE(canvas, nullptr);
        // (in the page's points: above the note, the same on every size)
        xqt::CanvasView* view = controller->tabManager().currentView();
        const double zoom = view->getViewController().zoom();
        const QPointF page = view->pageViewRect(7).topLeft();
        auto onPage = [&](double x, double y) { return canvas->mapToScene(page + QPointF(x, y) * zoom).toPoint(); };
        const QPoint origin = onPage(190, 190);
        const int width = static_cast<int>(320 * zoom);
        drawCurve(window, origin, width, static_cast<int>(110 * zoom), 2.5);
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, onPage(170, 190));  // the axis
        QTest::mouseMove(window, onPage(530, 190));
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, onPage(530, 190));
        restPointer(window);
        wait(900);  // (the thumbnails of the pages follow)
        saveShot(window, name);
    }
};
}  // namespace

TEST_F(ShotOfTheCanvas, onADesktop) {
    if (!wantShots()) {
        GTEST_SKIP() << "set XQT_SHOTS";
    }
    canvasShot(1440, 900, "canvas");
}
TEST_F(ShotOfTheCanvas, onAnUprightTablet) {
    if (!wantShots()) {
        GTEST_SKIP() << "set XQT_SHOTS";
    }
    canvasShot(960, 1392, "canvas-tablet");
}
TEST_F(ShotOfTheCanvas, onAPhone) {
    if (!wantShots()) {
        GTEST_SKIP() << "set XQT_SHOTS";
    }
    canvasShot(412, 915, "canvas-phone");
}

// Markdown written on a page, formatted while it is typed (the block with the cursor shows its marks), with the
// formatting bar above the page.
TEST_F(MainWindowTest, shotOfMarkdown) {
    if (!wantShots()) {
        GTEST_SKIP() << "set XQT_SHOTS";
    }
    window->resize(1440, 900);
    restPointer(window);  // (no tool tip of a hovered button in the picture)
    wait(200);
    controller->newDocument();
    while (controller->tabCount() > 1) {
        controller->closeTab(0);
    }
    QMetaObject::invokeMethod(window, "showSidebar", Q_ARG(QVariant, false));  // (a binding: shown by its button)
    ASSERT_TRUE(controller->writeMarkdownOnPage());
    until([&] { return controller->markdownOnPage(); });
    auto* canvas = find<QQuickItem>("canvas");
    ASSERT_NE(canvas, nullptr);
    bool inserted = false;
    QMetaObject::invokeMethod(canvas, "insertText", Q_RETURN_ARG(bool, inserted), Q_ARG(QString, QStringLiteral(
            "# Seminar, week 3\n\n"
            "Wave equation, **separation of variables**. The ansatz $u(x,t) = X(x)\\,T(t)$ gives two problems of one "
            "variable each, with $\\lambda_k = (k\\pi / L)^2$.\n\n"
            "## To do\n\n"
            "- [x] read chapter 4\n"
            "- [ ] exercise 4.2 (the boundary conditions!)\n"
            "- [ ] ask about the third eigenvalue\n\n"
            "> The eigenvalues are what the boundary asks for, not what the equation gives.\n\n"
            "```python\n"
            "def modes(n, L):\n"
            "    return [k * pi / L for k in range(1, n + 1)]\n"
            "```\n\n"
            "| mode | n | note |\n| --- | --- | --- |\n| fundamental | 1 | drawn below |\n| first | 2 | node in the middle |\n\n"
            "The modes, drawn by hand:")));
    ASSERT_TRUE(inserted);
    restPointer(window);
    wait(1200);
    saveShot(window, "markdown");
    controller->endMarkdownOnPage();
}

// All pages of a document at once.
TEST_F(MainWindowTest, shotOfThePageGrid) {
    if (!wantShots()) {
        GTEST_SKIP() << "set XQT_SHOTS";
    }
    window->resize(1440, 900);
    restPointer(window);  // (no tool tip of a hovered button in the picture)
    wait(200);
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    wait(400);
    key(Qt::Key_G, Qt::ControlModifier | Qt::AltModifier);
    restPointer(window);
    wait(1200);
    saveShot(window, "page-grid");
}

// The open documents, and the search over all of them with the pages that have hits.
TEST_F(MainWindowTest, shotOfTheOverview) {
    if (!wantShots()) {
        GTEST_SKIP() << "set XQT_SHOTS";
    }
    window->resize(1440, 900);
    restPointer(window);  // (no tool tip of a hovered button in the picture)
    wait(200);
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    ASSERT_TRUE(controller->openPath(fixturePath(u8"packaged_xopp/pdfBackground/old.xopp")));
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/strokes.xopp")));
    wait(600);
    key(Qt::Key_E, Qt::ControlModifier | Qt::ShiftModifier);
    QObject* overview = find("tabOverview");
    ASSERT_TRUE(waitOpened(overview, true));
    type("page");
    key(Qt::Key_Return);
    wait(800);
    if (!overview->property("extendedView").toBool()) {
        click(find<QQuickItem>("overviewExtendedButton"));
    }
    restPointer(window);
    wait(1200);
    saveShot(window, "overview");
}

// --- the home screen: library and recent documents ---
namespace {
class HomeScreenTest: public MainWindowTest {
protected:
    void prepareController() override {
        ASSERT_TRUE(tmp.isValid());
        root = fs::path(tmp.path().toStdString());
        const fs::path pdf = fs::path(GET_TESTFILE(u8"packaged_xopp/pdfBackground/old.xopp.bg.pdf"));
        fs::create_directories(root / "Physics");
        fs::copy_file(pdf, root / "Physics" / "sheet.pdf");
        fs::copy_file(pdf, root / "lecture.pdf");
        fs::copy_file(fs::path(GET_TESTFILE(u8"load/strokes.xopp")), root / "notes.xopp");
        controller->setLibraryRoot(root);
        qobject_cast<xqt::RecentFiles*>(controller->recentModel())->clear();  // (tests share the config folder)
    }
    QQuickItem* grid() const { return find<QQuickItem>("libraryGrid"); }
    int gridCount() const { return grid()->property("count").toInt(); }
    QQuickItem* card(int row) const { return itemAt(grid(), row); }
    int rowOf(const char* name) const {
        return qobject_cast<xqt::LibraryModel*>(controller->libraryModel())
                ->rowOf(QString::fromStdString((root / name).string()));
    }
    void click(QQuickItem* item, Qt::KeyboardModifiers m = Qt::NoModifier) {
        ASSERT_NE(item, nullptr);
        QTest::mouseClick(window, Qt::LeftButton, m,
                          item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
        wait(50);
    }
    QTemporaryDir tmp;
    fs::path root;
};
}  // namespace

TEST_F(HomeScreenTest, startsOnTheLibraryAndOpensDocuments) {
    EXPECT_EQ(controller->tabCount(), 0);
    auto* home = find<QQuickItem>("homeView");
    ASSERT_NE(home, nullptr);
    EXPECT_TRUE(home->isVisible());
    ASSERT_NE(grid(), nullptr);
    ASSERT_EQ(gridCount(), 3);  // Physics, lecture, notes

    click(card(rowOf("Physics")));  // into the folder
    EXPECT_EQ(controller->libraryModel()->property("folder").toString(), "Physics");
    EXPECT_EQ(gridCount(), 1);
    key(Qt::Key_Backspace);  // up again
    EXPECT_EQ(controller->libraryModel()->property("folder").toString(), "");
    ASSERT_EQ(gridCount(), 3);

    click(card(rowOf("notes.xopp")));  // opens it
    EXPECT_EQ(controller->tabCount(), 1);
    EXPECT_FALSE(controller->homeVisible());
    EXPECT_FALSE(home->isVisible());
    EXPECT_EQ(controller->title(), "notes.xopp");

    click(find<QQuickItem>("homeTab"));  // back to the library; the document stays open
    EXPECT_TRUE(home->isVisible());
    EXPECT_EQ(controller->tabCount(), 1);
    EXPECT_EQ(controller->recentModel()->property("count").toInt(), 1);
}

TEST_F(HomeScreenTest, newMarkdownAndTextFilesAreMadeInTheFolderAndOpened) {
    for (const char* item: {"newMarkdownItem", "newTextItem"}) {
        click(find<QQuickItem>("newDocumentButton"));
        QObject* menu = find("newMenu");
        ASSERT_TRUE(waitOpened(menu, true));
        click(findItem(item));
        QObject* dialog = find("textFileDialog");
        ASSERT_NE(dialog, nullptr);
        ASSERT_TRUE(waitOpened(dialog, true));
        type("Ideas");
        key(Qt::Key_Return);
        EXPECT_TRUE(waitOpened(dialog, false));
        wait(50);
        type("First line");
        ASSERT_TRUE(controller->save());
        controller->setHomeVisible(true);
        wait(50);
    }
    EXPECT_EQ(controller->tabCount(), 2);
    for (const char* name: {"Ideas.md", "Ideas.txt"}) {
        std::ifstream in(root / name, std::ios::binary);
        ASSERT_TRUE(in) << name;
        EXPECT_EQ(std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()), "First line")
                << name;
    }
    // A name that is taken: the next free one
    EXPECT_TRUE(controller->createTextFile("Ideas", ".md"));
    EXPECT_TRUE(fs::exists(root / "Ideas (2).md"));
    EXPECT_EQ(controller->title(), "Ideas (2).md");
    EXPECT_EQ(controller->textDocument(), "markdown");
}

// The new tile (the author, 2026-12-16: "the empty new note/document placeholder UI element could exist in the library
// as well, not just the tab overview. here it could offer new file but also import and has a small hint text saying
// that you can drag and drop files/folders"): the first free cell after the last card of the library, and after the
// last tab of the tab overview. "Note" makes a document of notes in the current folder, "Markdown" a Markdown file;
// the overview closes after it. Not while searching or selecting.
TEST_F(HomeScreenTest, theNewTileFollowsTheLastCardAndMakesANoteOrAMarkdownFile) {
    window->resize(1280, 800);
    wait(150);
    auto* tile = findItem("libraryNewTile");
    ASSERT_NE(tile, nullptr);
    until([&] { return tile->isVisible() && gridCount() == 3; });
    ASSERT_TRUE(tile->isVisible());
    const int columns = grid()->property("columns").toInt();
    const double cellWidth = grid()->property("cellWidth").toDouble();
    QQuickItem* last = card(gridCount() - 1);
    ASSERT_NE(last, nullptr);
    const QPointF lastAt = last->mapToScene(QPointF(0, 0)), tileAt = tile->mapToScene(QPointF(0, 0));
    if (gridCount() % columns != 0) {
        EXPECT_NEAR(tileAt.x(), lastAt.x() + cellWidth, 1) << "the cell after the last card";
        EXPECT_NEAR(tileAt.y(), lastAt.y(), 1) << "in its row";
    } else {
        EXPECT_GT(tileAt.y(), lastAt.y()) << "a row of its own";
    }
    for (const char* name: {"newTileNote", "newTileText", "newTileMarkdown", "newTilePaper", "newTileImport", "newTileImportFolder"}) {
        auto* b = findItem(name);
        EXPECT_TRUE(b && b->isVisible()) << name;
    }
    if (wantShots()) {
        saveShot(window, "library-new-tile");
    }

    // Searching: no tile
    controller->libraryModel()->setProperty("searchQuery", "lecture");
    until([&] { return !tile->isVisible(); });
    EXPECT_FALSE(tile->isVisible()) << "not while searching";
    controller->libraryModel()->setProperty("searchQuery", QString());
    until([&] { return tile->isVisible(); });

    // Note: a document of notes in this folder, opened
    click(findItem("newTileNote"));
    until([&] { return controller->tabCount() == 1; });
    EXPECT_EQ(controller->tabCount(), 1);
    EXPECT_FALSE(controller->homeVisible());
    EXPECT_TRUE(fs::exists(root / "Untitled.xopp"));

    // The tab overview: the tile after the last tab; Markdown makes a Markdown file and closes the overview
    QObject* overview = find("tabOverview");
    QMetaObject::invokeMethod(overview, "open");
    ASSERT_TRUE(waitOpened(overview, true));
    auto* overviewTile = findItem("overviewNewTile");
    ASSERT_NE(overviewTile, nullptr);
    until([&] { return overviewTile->isVisible() && overviewTile->width() > 0; });
    EXPECT_TRUE(overviewTile->isVisible());
    EXPECT_EQ(findItem("overviewNewButton"), nullptr) << "the tile in place of the header's \"new\"";
    if (wantShots()) {
        saveShot(window, "overview-new-tile");
    }
    auto inTile = [&](const char* name) -> QQuickItem* {
        for (auto* c: findItem("overviewNewTile")->findChildren<QQuickItem*>()) {
            if (c->objectName() == name) {
                return c;
            }
        }
        return nullptr;
    };
    // "Markdown · .md": a plain Markdown file, whatever Settings → Documents says
    ASSERT_NE(inTile("newTileMarkdown"), nullptr);
    click(inTile("newTileMarkdown"));
    ASSERT_TRUE(waitOpened(overview, false));
    until([&] { return controller->tabCount() == 2; });
    EXPECT_EQ(controller->tabCount(), 2);
    EXPECT_TRUE(fs::exists(root / "Untitled (2).md")) << "(a name free for every kind of document)";
    // "Text · PDF": Markdown text kept in a PDF with notes
    QMetaObject::invokeMethod(overview, "open");
    ASSERT_TRUE(waitOpened(overview, true));
    until([&] { return inTile("newTileText") && inTile("newTileText")->isVisible(); });
    click(inTile("newTileText"));
    ASSERT_TRUE(waitOpened(overview, false));
    until([&] { return controller->tabCount() == 3; });
    EXPECT_EQ(controller->tabCount(), 3);
    EXPECT_TRUE(fs::exists(root / "Untitled (3).pdf"));
}

// A new text document in PDF files mode (qt/docs/features/md-pdf.md): the menu offers "New text document…", which makes
// "name.pdf", a PDF with notes, and opens it with the cursor in its text and the formatting bar; typing writes into
// the text, the pen stays the pen, and ⋮ offers "Export as Markdown".
TEST_F(HomeScreenTest, aNewTextDocumentIsAPdfInPdfFilesMode) {
    Settings& settings = *controller->context().getSettings();
    struct Back {  // (the tests share the config folder)
        Settings& s;
        ~Back() { xqt::DocumentMode::store(s, xqt::DocumentMode::Mode::Unset); }
    } back{settings};
    xqt::DocumentMode::store(settings, xqt::DocumentMode::Mode::Pdf);
    Q_EMIT controller->context().settingsChanged();  // (as Settings do)
    click(find<QQuickItem>("newDocumentButton"));
    QObject* menu = find("newMenu");
    ASSERT_TRUE(waitOpened(menu, true));
    QQuickItem* item = findItem("newMarkdownItem");
    ASSERT_NE(item, nullptr);
    EXPECT_EQ(item->property("text").toString(), QString::fromUtf8("New text document…"));
    click(item);
    QObject* dialog = find("textFileDialog");
    ASSERT_NE(dialog, nullptr);
    ASSERT_TRUE(waitOpened(dialog, true));
    EXPECT_EQ(dialog->property("title").toString(), "New text document");
    type("Report");
    key(Qt::Key_Return);
    EXPECT_TRUE(waitOpened(dialog, false));
    wait(50);
    EXPECT_EQ(controller->title(), "Report.pdf");
    EXPECT_TRUE(xqt::HybridPdf::isHybrid(root / "Report.pdf"));
    EXPECT_FALSE(fs::exists(root / "Report.md"));
    EXPECT_TRUE(controller->textNotes());
    // (the pens on the toolbox, to write on it; its formatting there while the text is written, no bar of its own)
    auto formatting = [&] {
        QQuickItem* bold = findItem("railApp_mdBold");
        return bold && bold->isVisible();
    };
    const QString tool = controller->tool();
    type("Hello");
    until(formatting);
    EXPECT_TRUE(formatting()) << "while the text is written";
    EXPECT_FALSE(findItem("markdownFormatBar")->isVisible());
    key(Qt::Key_Escape);  // (done writing)
    EXPECT_EQ(controller->tool(), tool) << "the tools stay the notes' tools";
    type(" world");  // (again, without a click)
    key(Qt::Key_Escape);
    until([&] { return !formatting(); });
    EXPECT_FALSE(formatting()) << "done writing: the pens again";
    EXPECT_TRUE(controller->modified());
    ASSERT_TRUE(controller->save());
    auto loaded = xqt::DocumentSession::loadFile(root / "Report.pdf");
    ASSERT_TRUE(loaded.document);
    {
        std::shared_lock lock(*loaded.document);
        EXPECT_EQ(xqt::TextDocument::flowText(*loaded.document), "Hello world");
    }
    // ⋮ → Export → Export as Markdown is there (a .md's Document → "Open as PDF document" is not)
    auto* exportItem = openMoreMenuAt("exportMarkdownItem");
    ASSERT_NE(exportItem, nullptr);
    EXPECT_TRUE(exportItem->isVisible());
    EXPECT_FALSE(find<QQuickItem>("openAsPdfDocumentItem")->property("offered").toBool());
    key(Qt::Key_Escape);
    key(Qt::Key_Escape);
}

TEST_F(HomeScreenTest, severalDocumentsAreSelectedAndMovedIntoAFolder) {
    ASSERT_EQ(gridCount(), 3);
    click(card(rowOf("lecture.pdf")), Qt::ControlModifier);
    click(card(rowOf("notes.xopp")), Qt::ControlModifier);
    auto* bar = find<QQuickItem>("homeSelectionBar");
    ASSERT_NE(bar, nullptr);
    EXPECT_TRUE(bar->isVisible());
    EXPECT_EQ(controller->libraryModel()->property("selectionCount").toInt(), 2);
    EXPECT_EQ(controller->tabCount(), 0) << "Ctrl+click selects, it does not open";

    click(find<QQuickItem>("moveSelectedButton"));
    QObject* dialog = find("transferDialog");
    ASSERT_NE(dialog, nullptr);
    ASSERT_TRUE(waitOpened(dialog, true));
    auto* folders = find<QQuickItem>("transferFolders");
    ASSERT_NE(folders, nullptr);
    wait(50);
    ASSERT_EQ(folders->property("count").toInt(), 2);  // the library, Physics
    click(itemAt(folders, 1));
    EXPECT_TRUE(waitOpened(dialog, false));
    EXPECT_TRUE(fs::exists(root / "Physics" / "lecture.pdf"));
    EXPECT_TRUE(fs::exists(root / "Physics" / "notes.xopp"));
    EXPECT_FALSE(fs::exists(root / "notes.xopp"));
    EXPECT_EQ(gridCount(), 1);
    EXPECT_FALSE(bar->isVisible());
}

TEST_F(HomeScreenTest, newDocumentIsSavedInTheLibrary) {
    click(find<QQuickItem>("newDocumentButton"));
    QObject* menu = find("newMenu");
    ASSERT_NE(menu, nullptr);
    ASSERT_TRUE(waitOpened(menu, true));
    click(findItem("newDocumentItem"));
    QObject* dialog = find("newDocumentDialog");
    ASSERT_NE(dialog, nullptr);
    ASSERT_TRUE(waitOpened(dialog, true));
    type("Week");
    key(Qt::Key_Return);
    EXPECT_TRUE(waitOpened(dialog, false));
    EXPECT_EQ(controller->tabCount(), 1);
    EXPECT_FALSE(controller->homeVisible());
    EXPECT_TRUE(fs::exists(root / "Week.xopp"));
    EXPECT_EQ(controller->title(), "Week.xopp");
}

// A phone-wide window (411 px, the Fold 7 folded): nothing of the home screen is wider than the window. The header is
// one row that fits (the library's name, View, Settings; qt/adaptive-home), the search has a row of its own, the
// buttons of an empty folder stand one below the other, and the new document dialog fits.
TEST_F(HomeScreenTest, aPhoneWideWindowFitsTheHomeScreenAndTheNewDocumentDialog) {
    auto* search = find<QQuickItem>("librarySearchField");
    auto* header = find<QQuickItem>("homeHeader");
    auto* settingsButton = find<QQuickItem>("homeSettingsButton");
    ASSERT_NE(search, nullptr);
    ASSERT_NE(header, nullptr);
    ASSERT_NE(settingsButton, nullptr);
    const double wideSearchY = search->mapToScene(QPointF(0, 0)).y();
    EXPECT_LE(header->width(), window->width()) << "(a header wider than the window scrolls)";

    window->resize(411, 820);
    wait(150);
    auto rightEdge = [](QQuickItem* item) { return item->mapToScene(QPointF(item->width(), 0)).x(); };
    EXPECT_LE(rightEdge(search), window->width()) << "the search field fits";
    EXPECT_GT(search->mapToScene(QPointF(0, 0)).y(), wideSearchY + 30) << "in a row of its own, below";
    EXPECT_LE(rightEdge(header), window->width() + 0.5);
    EXPECT_FALSE(header->property("interactive").toBool()) << "the header fits: no scrolling sideways";
    EXPECT_LE(rightEdge(settingsButton), window->width()) << "its last button is inside the window";
    EXPECT_TRUE(findItem("newDocumentFab")->isVisible()) << "\"+\" floats at the bottom";
    if (wantShots()) {
        saveShot(window, "phone-home");
    }

    // An empty folder: the new tile in its first cell, everything of it inside the window
    fs::create_directories(root / "Empty");
    controller->libraryModel()->setProperty("folder", "Empty");
    wait(100);
    ASSERT_EQ(controller->libraryModel()->property("folder").toString(), "Empty");
    ASSERT_EQ(gridCount(), 0);
    auto* newTile = findItem("libraryNewTile");
    ASSERT_NE(newTile, nullptr);
    EXPECT_TRUE(newTile->isVisible());
    for (const char* name: {"newTileNote", "newTileText", "newTileMarkdown", "newTilePaper", "newTileImport", "newTileImportFolder"}) {
        auto* b = findItem(name);
        ASSERT_NE(b, nullptr) << name;
        EXPECT_TRUE(b->isVisible()) << name;
        EXPECT_LE(rightEdge(b), window->width()) << name;
        EXPECT_GE(b->mapToScene(QPointF(0, 0)).x(), 0) << name;
    }
    if (wantShots()) {
        saveShot(window, "phone-empty-folder");
    }

    // The new document dialog: nothing in it is wider than the window
    QObject* dialog = find("newDocumentDialog");
    ASSERT_NE(dialog, nullptr);
    QMetaObject::invokeMethod(dialog, "open");
    ASSERT_TRUE(waitOpened(dialog, true));
    wait(400);
    for (const char* name: {"newDocumentName", "landscapeButton", "saveInLibrary", "paperBox"}) {
        auto* item = findItem(name);
        ASSERT_NE(item, nullptr) << name;
        EXPECT_LE(rightEdge(item), window->width()) << name;
    }
    if (wantShots()) {
        saveShot(window, "phone-new-document");
    }
    key(Qt::Key_Escape);
    EXPECT_TRUE(waitOpened(dialog, false));
    window->resize(1280, 900);
}

TEST_F(MainWindowTest, tabStripUsesTheWholeWidthForManyTabs) {
    auto* list = find<QQuickItem>("tabList");
    auto* plus = find<QQuickItem>("newTabButton");
    ASSERT_NE(list, nullptr);
    ASSERT_NE(plus, nullptr);
    const double few = list->width();
    EXPECT_GT(few, 0);
    for (int i = 0; i < 20; ++i) {
        controller->newDocument();
    }
    wait(100);
    EXPECT_GT(list->property("contentWidth").toDouble(), window->width()) << "more tabs than room";
    EXPECT_GT(plus->mapToScene(QPointF(plus->width(), 0)).x(), window->width() - 60)
            << "the + button follows the tabs to the right end";
    EXPECT_GT(list->width(), window->width() * 0.7);  // (beside: back and forward, the library, the tab buttons, +)
}

TEST_F(MainWindowTest, shortSearchTextsWaitForEnter) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    key(Qt::Key_F, Qt::ControlModifier);
    type("p1");
    wait(400);
    EXPECT_EQ(controller->searchQuery(), "") << "fewer than 4 characters: not while typing";
    key(Qt::Key_Return);
    EXPECT_EQ(controller->searchQuery(), "p1");
    EXPECT_GT(controller->searchHitCount() + (controller->searchRunning() ? 1 : 0), 0);
    type("0 x");  // "p10 x": long enough
    until([&] { return controller->searchQuery() == "p10 x"; });  // (once the typing paused)
    EXPECT_EQ(controller->searchQuery(), "p10 x");
}

namespace {
/// A PDF of `pages` pages full of text, "search" three times per page: its search takes a while.
void makeLongTextPdf(const std::string& file, int pages) {
    cairo_surface_t* surface = cairo_pdf_surface_create(file.c_str(), 595, 842);
    cairo_t* cr = cairo_create(surface);
    cairo_select_font_face(cr, "sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 10);
    for (int p = 0; p < pages; ++p) {
        for (int line = 0; line < 60; ++line) {
            cairo_move_to(cr, 40, 40 + line * 12.5);
            cairo_show_text(cr, line % 20 == 7 ? "a line to search for in the long text of this page"
                                               : "lorem ipsum dolor sit amet, consectetur adipiscing elit, sed do");
        }
        cairo_show_page(cr);
    }
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
}
}  // namespace

// The author: with a search, the page grid kept jumping back to the start while scrolling down. The hit places of
// the pages scrolled into view arrive as search updates, and each one moved the grid to the current hit's page.
TEST_F(MainWindowTest, thePageGridStaysWhereItIsScrolledWhileSearchResultsArrive) {
    QTemporaryDir tmp;
    const std::string pdf = tmp.filePath("long.pdf").toStdString();
    makeLongTextPdf(pdf, 120);
    ASSERT_TRUE(controller->openPath(QString::fromStdString(pdf)));
    controller->setSearchQuery("search");
    ASSERT_TRUE(waitFor([&] { return controller->searchHitCount() == 120 * 3 && !controller->searchRunning(); }, 8000));
    ASSERT_GT(controller->searchCurrent(), 0) << "a current hit, near the start";
    key(Qt::Key_G, Qt::ControlModifier | Qt::AltModifier);
    auto* grid = find<QQuickItem>("pageGridView");
    ASSERT_NE(grid, nullptr);
    until([&] { return grid->isVisible(); });
    wait(300);
    const qreal far = grid->property("contentHeight").toReal() * 0.6;
    ASSERT_GT(far, grid->height());
    grid->setProperty("contentY", far);  // scrolled down, away from the current hit
    wait(1200);  // the pages now in view get their hit places
    EXPECT_NEAR(grid->property("contentY").toReal(), far, 1.0) << "the grid stays where it was scrolled";
}

// Typing on while the search for what was typed before still runs: the field used to be set back to the text of
// that search whenever its results came in (the field's text was bound to the query), and the letters typed
// meanwhile were gone. Whatever is typed stays; the results are those of the text in the field.
TEST_F(MainWindowTest, theSearchFieldsKeepWhatIsTypedWhileASearchRuns) {
    QTemporaryDir tmp;
    const std::string pdf = tmp.filePath("long.pdf").toStdString();
    makeLongTextPdf(pdf, 400);
    ASSERT_TRUE(controller->openPath(QString::fromStdString(pdf)));
    wait(50);
    key(Qt::Key_F, Qt::ControlModifier);
    auto* field = find<QQuickItem>("searchField");
    ASSERT_NE(field, nullptr);
    until([&] { return field->hasActiveFocus(); });
    type("sear");
    ASSERT_TRUE(waitFor([&] { return controller->searchQuery() == "sear"; }));
    // The search for "sear" has started; typing goes on, key by key
    for (const char c: std::string("ch fo")) {
        QTest::keyClick(window, c);
        wait(15);
        EXPECT_TRUE(field->property("text").toString().endsWith(QChar(c == ' ' ? ' ' : c)))
                << "typed '" << c << "', the field has \"" << field->property("text").toString().toStdString() << '"';
    }
    EXPECT_EQ(field->property("text").toString(), QStringLiteral("search fo"));
    ASSERT_TRUE(waitFor([&] { return controller->searchQuery() == "search fo" && !controller->searchRunning(); },
                        20000));
    wait(100);
    EXPECT_EQ(field->property("text").toString(), QStringLiteral("search fo")) << "nothing typed is lost";
    EXPECT_EQ(controller->searchHitCount(), 400 * 3) << "the hits of the text in the field";
    key(Qt::Key_Escape);

    // The search over all open documents
    QObject* overview = find("tabOverview");
    key(Qt::Key_E, Qt::ControlModifier | Qt::ShiftModifier);
    ASSERT_TRUE(waitOpened(overview, true));
    auto* overviewField = find<QQuickItem>("overviewSearchField");
    ASSERT_NE(overviewField, nullptr);
    overviewField->forceActiveFocus();
    type("line");
    wait(350);
    for (const char c: std::string(" to s")) {
        QTest::keyClick(window, c);
        wait(15);
    }
    EXPECT_EQ(overviewField->property("text").toString(), QStringLiteral("line to s"));
    auto* tabs = qobject_cast<QAbstractItemModel*>(controller->tabsModel());
    const auto hits = [&] { return tabs->index(0, 0).data(xqt::TabManager::SearchHitsRole).toInt(); };
    const auto running = [&] { return tabs->index(0, 0).data(xqt::TabManager::SearchRunningRole).toBool(); };
    ASSERT_TRUE(waitFor([&] { return controller->searchQuery() == "line to s" && !running(); }, 20000));
    EXPECT_EQ(overviewField->property("text").toString(), QStringLiteral("line to s"));
    EXPECT_EQ(hits(), 400 * 3);
}

namespace {
/// A PDF of three pages; "turbine" on the first and the third.
void makeTurbinePdf(const std::string& file) {
    cairo_surface_t* surface = cairo_pdf_surface_create(file.c_str(), 595, 842);
    cairo_t* cr = cairo_create(surface);
    cairo_select_font_face(cr, "sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 14);
    for (const char* line: {"The turbine blades turn in the wind.", "Nothing to see on this page.",
                            "A second turbine stands by the river."}) {
        cairo_move_to(cr, 60, 100);
        cairo_show_text(cr, line);
        cairo_show_page(cr);
    }
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
}
}  // namespace

// "Fuzzy" in the search bar of a document (the author, 2026-09-26): the text is read with the fuzzy search's syntax,
// typos tolerated; a tap searches it again in the other mode and sets the app-wide setting. A search handed over from
// the library or the tab overview with Fuzzy on shows it on (the bar used to show no sign of it). Its help opens on a
// long press, as in the library.
TEST_F(MainWindowTest, theSearchBarHasAFuzzyToggle) {
    auto* library = qobject_cast<xqt::LibraryModel*>(controller->libraryModel());
    library->setFuzzySearch(false);  // (the tests share the config folder)
    QTemporaryDir tmp;
    const QString pdf = tmp.filePath("turbines.pdf");
    makeTurbinePdf(pdf.toStdString());
    ASSERT_TRUE(controller->openPath(pdf));
    key(Qt::Key_F, Qt::ControlModifier);
    auto* toggle = find<QQuickItem>("searchFuzzy");
    ASSERT_NE(toggle, nullptr);
    until([&] { return toggle->isVisible(); });
    EXPECT_FALSE(toggle->property("checked").toBool());

    // Misspelled: nothing plain, the pages with "turbine" fuzzy
    type("tbine");
    ASSERT_TRUE(waitFor([&] { return controller->searchQuery() == "tbine" && !controller->searchRunning(); }, 8000));
    EXPECT_EQ(controller->searchHitCount(), 0) << "plain: no such text";
    click(toggle);
    EXPECT_TRUE(toggle->property("checked").toBool());
    EXPECT_TRUE(library->fuzzySearch()) << "the app-wide setting";
    EXPECT_TRUE(controller->property("searchFuzzy").toBool());
    ASSERT_TRUE(waitFor([&] { return controller->searchHitCount() == 2 && !controller->searchRunning(); }))
            << "searched again, fuzzy";
    EXPECT_EQ(controller->searchQuery(), "tbine");
    EXPECT_EQ(controller->searchHitPageCount(), 2) << "pages 1 and 3";
    EXPECT_EQ(controller->searchCurrent(), 1);
    EXPECT_TRUE(find<QQuickItem>("searchField")->hasActiveFocus()) << "the field keeps the keys";
    if (qEnvironmentVariableIsSet("XQT_TEST_SHOT")) {
        wait(800);
        window->grabWindow().save(qEnvironmentVariable("XQT_TEST_SHOT"));
    }

    // The syntax, as in the library; typing on keeps the mode
    struct Case {
        const char* query;
        int hits;
    };
    for (const Case& c: {Case{"turbnie", 2},      // a typo
                         Case{"'tbine", 0},       // exactly these letters
                         Case{"'turbine'", 2},    // the whole word
                         Case{"^turb", 2},        // a word that starts with it
                         Case{"bine$", 2},        // a word that ends with it
                         Case{"tbine river", 3},  // every hit of both terms
                         Case{"tbine !river", 2}}) {
        controller->setSearchQuery(QString::fromUtf8(c.query));
        ASSERT_TRUE(waitFor([&] { return !controller->searchRunning(); })) << c.query;
        EXPECT_TRUE(controller->property("searchFuzzy").toBool()) << c.query;
        EXPECT_EQ(controller->searchHitCount(), c.hits) << c.query;
    }
    auto* hint = find<QQuickItem>("searchSyntaxHint");
    ASSERT_NE(hint, nullptr);
    EXPECT_FALSE(hint->isVisible());
    controller->setSearchQuery("(tbine");
    until([&] { return hint->isVisible(); });
    EXPECT_TRUE(hint->isVisible()) << "a ( not closed: searched as plain text, and it says so";

    // Off again: plain
    controller->setSearchQuery("tbine");
    click(toggle);
    EXPECT_FALSE(toggle->property("checked").toBool());
    EXPECT_FALSE(library->fuzzySearch());
    ASSERT_TRUE(waitFor([&] { return controller->searchHitCount() == 0 && !controller->searchRunning(); }));
    EXPECT_FALSE(hint->isVisible());

    // Handed over from the library with Fuzzy on: the bar shows it on
    key(Qt::Key_Escape);
    library->setFuzzySearch(true);
    ASSERT_TRUE(controller->openSearchHit(pdf, "tbine"));
    library->setFuzzySearch(false);  // turned off in the library meanwhile: this document's search stays fuzzy
    until([&] { return find<QQuickItem>("searchBar")->isVisible(); });
    EXPECT_TRUE(toggle->property("checked").toBool()) << "the handed-over search is fuzzy";
    ASSERT_TRUE(waitFor([&] { return controller->searchHitCount() == 2 && !controller->searchRunning(); }));
    // ... and from the tab overview
    controller->clearSearch();
    EXPECT_FALSE(toggle->property("checked").toBool()) << "no search: the setting";
    library->setFuzzySearch(true);
    controller->searchAllTabs("tbine");
    EXPECT_TRUE(toggle->property("checked").toBool());
    library->setFuzzySearch(false);
    controller->searchAllTabs("tbine");
    EXPECT_FALSE(toggle->property("checked").toBool());
    EXPECT_EQ(controller->searchHitCount(), 0);

    // The help: a long press (not toggled)
    key(Qt::Key_F, Qt::ControlModifier);
    QObject* help = find("searchFuzzyHelp");
    ASSERT_NE(help, nullptr);
    const QPoint center = toggle->mapToScene(QPointF(toggle->width() / 2, toggle->height() / 2)).toPoint();
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, center);
    wait(QGuiApplication::styleHints()->mousePressAndHoldInterval() + 300);
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, center);
    ASSERT_TRUE(waitOpened(help, true)) << "opened by a long press";
    EXPECT_FALSE(library->fuzzySearch()) << "not toggled by it";
    key(Qt::Key_Escape);
    ASSERT_TRUE(waitOpened(help, false));
    library->setFuzzySearch(false);

    // A phone-wide window: the bar fits (its field gives way)
    window->resize(420, 800);
    nextFrame();
    auto* bar = find<QQuickItem>("searchBar");
    const QRectF shown = bar->mapRectToScene(QRectF(0, 0, bar->width(), bar->height()));
    EXPECT_GE(shown.left(), 0);
    EXPECT_LE(shown.right(), window->width());
    const QRectF toggleShown = toggle->mapRectToScene(QRectF(0, 0, toggle->width(), toggle->height()));
    EXPECT_LE(toggleShown.right(), shown.right());
    if (qEnvironmentVariableIsSet("XQT_TEST_SHOT")) {
        wait(500);
        window->grabWindow().save(qEnvironmentVariable("XQT_TEST_SHOT").replace(".png", "-narrow.png"));
    }
}

TEST_F(HomeScreenTest, theLibraryGridGlidesAfterTouchpadLift) {
    for (int i = 0; i < 60; ++i) {
        fs::copy_file(root / "notes.xopp", root / ("copy" + std::to_string(i) + ".xopp"));
    }
    QMetaObject::invokeMethod(controller->libraryModel(), "refresh");
    ASSERT_TRUE(waitFor([&] { return gridCount() > 60; }));
    EXPECT_TRUE(glides(window, grid(), QPointingDevice::primaryPointingDevice(), true, QPoint(0, -180)));
}

TEST_F(HomeScreenTest, aFingerThatStartedSidewaysLeavesTheLibraryGridWhereItIs) {
    for (int i = 0; i < 60; ++i) {
        fs::copy_file(root / "notes.xopp", root / ("copy" + std::to_string(i) + ".xopp"));
    }
    QMetaObject::invokeMethod(controller->libraryModel(), "refresh");
    ASSERT_TRUE(waitFor([&] { return gridCount() > 60; }));
    wait(50);
    EXPECT_NEAR(dragList(window, grid(), SIDEWAYS_THEN_UP), 0, 0.5);
    EXPECT_GT(dragList(window, grid(), UP), 60);
}

// Typing on the library starts a search, but keys that only have a control character as their text do not type it.
TEST_F(HomeScreenTest, onlyVisibleCharactersStartTheLibrarySearch) {
    auto* grid = find<QQuickItem>("libraryGrid");
    auto* field = find<QQuickItem>("librarySearchField");
    ASSERT_NE(grid, nullptr);
    ASSERT_NE(field, nullptr);
    grid->forceActiveFocus();
    key(Qt::Key_Escape);
    key(Qt::Key_Delete);
    key(Qt::Key_Tab);
    grid->forceActiveFocus();
    EXPECT_EQ(field->property("text").toString(), QString()) << "no control characters in the search";
    key(Qt::Key_L);
    EXPECT_EQ(field->property("text").toString(), QStringLiteral("l")) << "a letter starts the search";
}

// As the search in a document: typing on while the search for the text before runs keeps every letter.
TEST_F(HomeScreenTest, theLibrarySearchFieldKeepsWhatIsTyped) {
    auto* field = find<QQuickItem>("librarySearchField");
    ASSERT_NE(field, nullptr);
    QObject* library = controller->libraryModel();
    field->forceActiveFocus();
    type("lect");
    ASSERT_TRUE(waitFor([&] { return library->property("searchQuery").toString() == "lect"; }));
    for (const char c: std::string("ure")) {
        QTest::keyClick(window, c);
        wait(15);
    }
    EXPECT_EQ(field->property("text").toString(), QStringLiteral("lecture"));
    ASSERT_TRUE(waitFor([&] { return library->property("searchQuery").toString() == "lecture"; }));
    wait(50);
    EXPECT_EQ(field->property("text").toString(), QStringLiteral("lecture"));
}

// "Names" next to the library search: the reduced search over names only.
TEST_F(HomeScreenTest, theLibrarySearchCanBeLimitedToNames) {
    auto* button = find<QQuickItem>("searchNamesOnly");
    ASSERT_NE(button, nullptr);
    QObject* library = controller->libraryModel();
    EXPECT_FALSE(library->property("namesOnly").toBool());
    click(button);
    EXPECT_TRUE(library->property("namesOnly").toBool()) << "names only";
    EXPECT_TRUE(button->property("checked").toBool());
    click(button);
    EXPECT_FALSE(library->property("namesOnly").toBool()) << "the full search again";
}

// "Fuzzy" in the library search: fzf's syntax, names matched fuzzily with their matched letters highlighted, a hint
// for an expression that is not valid. An app-wide setting, off by default.
TEST_F(HomeScreenTest, theLibrarySearchHasAFuzzyToggle) {
    auto* button = find<QQuickItem>("librarySearchFuzzy");
    ASSERT_NE(button, nullptr);
    auto* library = qobject_cast<xqt::LibraryModel*>(controller->libraryModel());
    library->setFuzzySearch(false);  // (the tests share the config folder)
    EXPECT_FALSE(button->property("checked").toBool());
    library->setSearchQuery("lctr");
    EXPECT_EQ(gridCount(), 0) << "not fuzzy: no such text";

    click(button);
    EXPECT_TRUE(library->fuzzySearch());
    EXPECT_TRUE(button->property("checked").toBool());
    ASSERT_TRUE(waitFor([&] { return gridCount() == 1; }));
    QQuickItem* name = nullptr;
    until([&] {
        QQuickItem* c = card(0);
        if (!c) {
            return false;
        }
        for (auto* item: c->findChildren<QQuickItem*>()) {
            if (item->objectName() == "cardName") {
                name = item;
            }
        }
        return name != nullptr;
    });
    ASSERT_NE(name, nullptr);
    EXPECT_TRUE(name->property("text").toString().contains("<font")) << name->property("text").toString().toStdString();
    EXPECT_EQ(name->property("textFormat").toInt(), 4) << "Text.StyledText";
    if (qEnvironmentVariableIsSet("XQT_TEST_SHOT")) {
        wait(800);
        window->grabWindow().save(qEnvironmentVariable("XQT_TEST_SHOT"));
    }

    auto* hint = find<QQuickItem>("librarySyntaxHint");
    ASSERT_NE(hint, nullptr);
    EXPECT_FALSE(hint->isVisible());
    library->setSearchQuery("(lecture");
    until([&] { return hint->isVisible(); });
    EXPECT_TRUE(hint->isVisible()) << "a ( that is not closed";
    EXPECT_FALSE(hint->property("text").toString().isEmpty());

    click(button);
    EXPECT_FALSE(library->fuzzySearch()) << "off again";
    until([&] { return !hint->isVisible(); });
    EXPECT_FALSE(hint->isVisible());
    library->setSearchQuery("");
}

// The fuzzy search's help: a long press on the "Fuzzy" button (which does not toggle it then), a right click, or the
// help button in Settings → Search; it tells the typo tolerance as it is set, and closes with Escape.
TEST_F(HomeScreenTest, theFuzzySearchButtonOpensItsHelp) {
    auto* button = find<QQuickItem>("librarySearchFuzzy");
    ASSERT_NE(button, nullptr);
    auto* library = qobject_cast<xqt::LibraryModel*>(controller->libraryModel());
    library->setFuzzySearch(false);  // (the tests share the config folder)
    QObject* help = find("librarySearchFuzzyHelp");
    ASSERT_NE(help, nullptr);

    // A long press
    const QPoint center = button->mapToScene(QPointF(button->width() / 2, button->height() / 2)).toPoint();
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, center);
    wait(QGuiApplication::styleHints()->mousePressAndHoldInterval() + 300);
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, center);
    ASSERT_TRUE(waitOpened(help, true)) << "opened by a long press";
    EXPECT_FALSE(library->fuzzySearch()) << "not toggled by it";
    auto* rows = findItem("fuzzyHelpRows");
    ASSERT_NE(rows, nullptr);
    EXPECT_EQ(rows->property("count").toInt(), 12) << "the syntax, a row each (tag: too)";
    if (qEnvironmentVariableIsSet("XQT_TEST_SHOT")) {
        wait(800);
        window->grabWindow().save(qEnvironmentVariable("XQT_TEST_SHOT"));
    }
    auto* settings = qobject_cast<xqt::SettingsModel*>(controller->settingsModel());
    settings->set("fuzzyTypos", 0);
    EXPECT_TRUE(help->property("typoText").toString().contains("not tolerated"));
    settings->set("fuzzyTypos", 1);
    EXPECT_TRUE(help->property("typoText").toString().contains("5 or more"));
    key(Qt::Key_Escape);
    ASSERT_TRUE(waitOpened(help, false));

    // A right click
    QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier, center);
    ASSERT_TRUE(waitOpened(help, true)) << "opened by a right click";
    EXPECT_FALSE(library->fuzzySearch());
    key(Qt::Key_Escape);
    ASSERT_TRUE(waitOpened(help, false));
    click(button);
    EXPECT_TRUE(library->fuzzySearch()) << "a tap still toggles";
    EXPECT_FALSE(help->property("visible").toBool());
    library->setFuzzySearch(false);

    // From Settings → Search
    QObject* sheet = find("settingsPage");
    key(Qt::Key_Comma, Qt::ControlModifier);
    ASSERT_TRUE(waitOpened(sheet, true));
    click(findItem("searchTab"));
    auto* helpButton = findItem("fuzzyHelpButton");
    ASSERT_NE(helpButton, nullptr);
    until([&] { return helpButton->isVisible(); });
    click(helpButton);
    QObject* fromSettings = find("settingsFuzzyHelp");
    ASSERT_NE(fromSettings, nullptr);
    ASSERT_TRUE(waitOpened(fromSettings, true));
    key(Qt::Key_Escape);
    ASSERT_TRUE(waitOpened(fromSettings, false));
    EXPECT_TRUE(sheet->property("visible").toBool()) << "back in the settings";
    key(Qt::Key_Escape);
    ASSERT_TRUE(waitOpened(sheet, false));
}

// The library has a button for the settings (no tool bar there, and not everybody has a keyboard at hand).
TEST_F(HomeScreenTest, theSettingsOpenFromTheLibrary) {
    auto* button = find<QQuickItem>("homeSettingsButton");
    ASSERT_NE(button, nullptr);
    QObject* sheet = find("settingsPage");
    ASSERT_NE(sheet, nullptr);
    if (qEnvironmentVariableIsSet("XQT_TEST_SHOT")) {
        wait(800);
        window->grabWindow().save(qEnvironmentVariable("XQT_TEST_SHOT"));
    }
    click(button);
    EXPECT_TRUE(waitOpened(sheet, true));
}

// Settings → Storage: what the library's cache takes, moving it into the app's cache folder and back, and removing
// all its cache folders (the window closes then, so the app does not build them again right away).
TEST_F(HomeScreenTest, theStorageSettingsMoveAndRemoveTheLibraryCache) {
    auto* library = qobject_cast<xqt::LibraryModel*>(controller->libraryModel());
    library->searchIndex()->flush();
    ASSERT_TRUE(fs::exists(root / "Physics" / ".xournal_library" / "notes.pack"));
    QObject* sheet = find("settingsPage");
    ASSERT_NE(sheet, nullptr);
    click(find<QQuickItem>("homeSettingsButton"));
    ASSERT_TRUE(waitOpened(sheet, true));
    click(findItem("storageTab"));
    auto* size = findItem("cacheSizeLabel");
    ASSERT_NE(size, nullptr);
    until([&] { return size->property("text").toString().contains("files"); });
    EXPECT_TRUE(size->property("text").toString().contains("files")) << size->property("text").toString().toStdString();
    if (qEnvironmentVariableIsSet("XQT_TEST_SHOT")) {
        wait(500);
        window->grabWindow().save(qEnvironmentVariable("XQT_TEST_SHOT"));
    }

    auto* toApp = findItem("cacheInAppSwitch");
    ASSERT_NE(toApp, nullptr);
    click(toApp);
    EXPECT_TRUE(library->cacheInAppCache());
    EXPECT_FALSE(fs::exists(root / "Physics" / ".xournal_library")) << "moved into the app cache";
    EXPECT_TRUE(toApp->property("checked").toBool());
    click(toApp);
    EXPECT_FALSE(library->cacheInAppCache());
    EXPECT_TRUE(fs::exists(root / "Physics" / ".xournal_library" / "notes.pack")) << "and back";

    click(findItem("removeCachesButton"));
    QObject* dialog = find("removeCachesDialog");
    ASSERT_NE(dialog, nullptr);
    ASSERT_TRUE(waitOpened(dialog, true));
    click(findItem("removeCachesConfirm"));
    EXPECT_TRUE(library->cacheRemoved());
    EXPECT_FALSE(fs::exists(root / "Physics" / ".xournal_library"));
    EXPECT_FALSE(fs::exists(root / ".xournal_library"));
    until([&] { return !window->isVisible(); });
    EXPECT_FALSE(window->isVisible()) << "the window closes";
}

// A document read in the app shows on its card when and at which page; "Last read first" sorts by that.
TEST_F(HomeScreenTest, cardsShowWhenAndWhereADocumentWasLastRead) {
    const QString lecture = QString::fromStdString((root / "lecture.pdf").string());
    ASSERT_TRUE(controller->openPath(lecture));
    controller->goToPage(1);
    wait(50);
    controller->closeTab(controller->currentTab());
    controller->setHomeVisible(true);
    wait(80);
    const int row = rowOf("lecture.pdf");
    ASSERT_GE(row, 0);
    until([&] { return card(row) != nullptr; });
    QQuickItem* tag = nullptr;
    QQuickItem* text = nullptr;
    for (auto* c: card(row)->findChildren<QQuickItem*>()) {
        if (c->objectName() == "lastReadTag") tag = c;
        if (c->objectName() == "lastReadText") text = c;
    }
    ASSERT_NE(tag, nullptr);
    ASSERT_NE(text, nullptr);
    until([&] { return tag->isVisible(); });
    EXPECT_TRUE(tag->isVisible()) << "read just now";
    if (qEnvironmentVariableIsSet("XQT_TEST_SHOT")) {
        wait(1000);
        window->grabWindow().save(qEnvironmentVariable("XQT_TEST_SHOT"));
    }
    EXPECT_TRUE(text->property("text").toString().endsWith("p.2")) << text->property("text").toString().toStdString();
    QQuickItem* notesTag = nullptr;
    for (auto* c: card(rowOf("notes.xopp"))->findChildren<QQuickItem*>()) {
        if (c->objectName() == "lastReadTag") notesTag = c;
    }
    ASSERT_NE(notesTag, nullptr);
    EXPECT_FALSE(notesTag->isVisible()) << "never read in the app";

    auto* library = qobject_cast<xqt::LibraryModel*>(controller->libraryModel());
    library->setSortBy("read");
    EXPECT_EQ(library->data(library->index(0), xqt::LibraryModel::IsFolderRole).toBool(), true) << "Physics";
    EXPECT_EQ(library->data(library->index(1), xqt::LibraryModel::NameRole).toString(), "lecture")
            << "the one read last comes first";
    library->setSortBy("name");
}

TEST_F(HomeScreenTest, shortLibrarySearchWaitsForEnter) {
    auto* field = find<QQuickItem>("librarySearchField");
    ASSERT_NE(field, nullptr);
    field->forceActiveFocus();
    type("le");
    wait(400);
    EXPECT_EQ(controller->libraryModel()->property("searchQuery").toString(), "");
    key(Qt::Key_Return);
    EXPECT_EQ(controller->libraryModel()->property("searchQuery").toString(), "le");
}

TEST_F(HomeScreenTest, searchFindsFoldersAndOpensThem) {
    auto* field = find<QQuickItem>("librarySearchField");
    ASSERT_NE(field, nullptr);
    field->forceActiveFocus();
    type("physics");
    until([&] { return controller->libraryModel()->property("searchQuery").toString() == "physics"; });
    ASSERT_EQ(controller->libraryModel()->property("searchQuery").toString(), "physics");
    ASSERT_GE(gridCount(), 1);
    auto* first = card(0);
    ASSERT_NE(first, nullptr);
    EXPECT_TRUE(first->property("isFolder").toBool());
    click(first);
    EXPECT_EQ(controller->libraryModel()->property("folder").toString(), "Physics");
    EXPECT_EQ(controller->libraryModel()->property("searchQuery").toString(), "");
    EXPECT_EQ(field->property("text").toString(), "");
    EXPECT_EQ(gridCount(), 1);  // sheet.pdf
}

// Library menu → "Export library as archive…": the dialog explains it, never into the library, then in the background
// with progress, and a summary at the end.
TEST_F(HomeScreenTest, exportLibraryAsArchive) {
    ASSERT_NE(find("exportLibraryArchiveItem"), nullptr);
    QObject* dialog = find("libraryArchiveDialog");
    ASSERT_NE(dialog, nullptr);
    QMetaObject::invokeMethod(dialog, "open");
    ASSERT_TRUE(waitOpened(dialog, true));
    const QString text = findItem("libraryArchiveExplanation")->property("text").toString();
    EXPECT_TRUE(text.contains("PDF/A-3") && text.contains("copied") && text.contains("not changed")) << text.toStdString();
    EXPECT_TRUE(findItem("archiveWholeLibrary")->property("checked").toBool());
    EXPECT_FALSE(findItem("archiveThisFolder")->property("enabled").toBool()) << "at the library's top";
    QMetaObject::invokeMethod(dialog, "close");
    ASSERT_TRUE(waitOpened(dialog, false));

    EXPECT_FALSE(controller->exportLibraryArchive(QUrl::fromLocalFile(QString::fromStdString((root / "Physics").string())),
                                                  false))
            << "never into the library";
    QObject* messageDialog = find("messageDialog");
    ASSERT_TRUE(waitOpened(messageDialog, true));
    QMetaObject::invokeMethod(messageDialog, "close");
    ASSERT_TRUE(waitOpened(messageDialog, false));

    QTemporaryDir out;
    QObject* summary = find("libraryArchiveSummary");
    ASSERT_NE(summary, nullptr);
    ASSERT_TRUE(controller->exportLibraryArchive(QUrl::fromLocalFile(out.path()), false));
    EXPECT_TRUE(find("libraryArchiveProgress")->property("visible").toBool());
    EXPECT_NE(findItem("libraryArchiveCancel"), nullptr);
    ASSERT_TRUE(waitOpened(summary, true, 60000));
    EXPECT_FALSE(find("libraryArchiveProgress")->property("visible").toBool());
    const QVariantMap result = summary->property("summary").toMap();
    EXPECT_EQ(result["archived"].toInt(), 3) << "sheet, lecture, notes";
    EXPECT_TRUE(findItem("libraryArchiveSummaryText")->property("text").toString().startsWith("3 archived"));
    const fs::path target(result["target"].toString().toStdString());
    EXPECT_EQ(target.parent_path(), fs::path(out.path().toStdString()));
    for (const char* f: {"Physics/sheet.pdf", "lecture.pdf", "notes.pdf", "README.txt"}) {
        EXPECT_TRUE(fs::exists(target / f)) << f;
    }
    EXPECT_TRUE(xqt::HybridPdf::isArchive(target / "notes.pdf"));
    QMetaObject::invokeMethod(summary, "close");
    ASSERT_TRUE(waitOpened(summary, false));
}

TEST_F(HomeScreenTest, shareLibraryAsZipAndOpenItInTheLibrary) {
    // (qt/docs/features/library.md, "Sharing a folder or the library")
    ASSERT_NE(find("shareLibraryItem"), nullptr);
    QObject* share = find("shareZip");
    ASSERT_NE(share, nullptr);
    QMetaObject::invokeMethod(share, "openFor", Q_ARG(QVariant, QString()));
    QObject* dialog = find("shareZipDialog");
    ASSERT_TRUE(waitOpened(dialog, true));
    EXPECT_TRUE(findItem("shareZipFormatApp")->property("checked").toBool());
    EXPECT_TRUE(findItem("shareZipReadings")->property("checked").toBool()) << "readings and previews: on";
    EXPECT_FALSE(findItem("shareZipPdfText")->property("checked").toBool()) << "PDF text: off";
    EXPECT_FALSE(findItem("shareZipHistory")->property("checked").toBool()) << "version history: off";
    EXPECT_TRUE(findItem("shareZipRecordings")->property("checked").toBool()) << "recordings: on";
    EXPECT_FALSE(findItem("shareZipPassword")->property("checked").toBool()) << "no password";
    EXPECT_EQ(findItem("shareZipPassword")->property("visible").toBool(), xqt::Zip::aesAvailable());
    EXPECT_TRUE(QTest::qWaitFor(
            [&] { return findItem("shareZipRecordings")->property("text").toString().contains("none"); }, 10000))
            << "the survey counted the recordings: none here";
    click(findItem("shareZipFormatPdf"));
    EXPECT_FALSE(findItem("shareZipReadings")->property("visible").toBool()) << "only for xournal-qt";
    click(findItem("shareZipFormatApp"));
    QObject* summary = find("shareZipSummary");
    ASSERT_NE(summary, nullptr);
    QMetaObject::invokeMethod(dialog, "accept");
    ASSERT_TRUE(waitOpened(summary, true, 60000));
    const QVariantMap result = summary->property("outcome").toMap();
    const fs::path zip(result["zip"].toString().toStdString());
    ASSERT_TRUE(fs::exists(zip)) << zip;
    EXPECT_FALSE(result["cancelled"].toBool());
    const std::string top = root.filename().string();
    std::set<std::string> names;
    const xqt::Zip::Reader reader(zip);
    for (const auto& e: reader.entries()) {
        names.insert(e.name);
    }
    for (const std::string f: {"/Physics/sheet.pdf", "/lecture.pdf", "/notes.xopp"}) {
        EXPECT_TRUE(names.count(top + f)) << f;
    }
    EXPECT_TRUE(findItem("shareZipSummaryText")->property("text").toString().startsWith(
            QString::fromStdString(zip.filename().string())));
    EXPECT_NE(findItem("shareZipSaveCopy"), nullptr);
    QMetaObject::invokeMethod(summary, "close");
    ASSERT_TRUE(waitOpened(summary, false));

    // Opened with the app: "Open in library…", into the Inbox by default
    controller->openPath(QString::fromStdString(zip.string()));
    QObject* open = find("openZipDialog");
    ASSERT_NE(open, nullptr);
    ASSERT_TRUE(waitOpened(open, true));
    EXPECT_TRUE(findItem("openZipText")->property("text").toString().contains("with the library's readings"));
    EXPECT_EQ(findItem("openZipFolder")->property("currentValue").toString(), "Inbox");
    EXPECT_FALSE(findItem("openZipPassword")->property("visible").toBool());
    QMetaObject::invokeMethod(open, "accept");
    const QString folder = QString::fromStdString("Inbox/" + top);
    EXPECT_TRUE(QTest::qWaitFor(
            [&] { return controller->libraryModel()->property("folder").toString() == folder; }, 20000));
    EXPECT_TRUE(fs::exists(root / "Inbox" / top / "Physics" / "sheet.pdf"));
    EXPECT_TRUE(fs::exists(root / "Inbox" / top / "notes.xopp"));
    EXPECT_GT(gridCount(), 0);
}

TEST_F(HomeScreenTest, libraryMenuMarksThisLibraryWithoutToggles) {
    click(inLibrarySidebar("libraryMenuButton"));
    QObject* menu = find("libraryMenu");
    ASSERT_NE(menu, nullptr);
    ASSERT_TRUE(waitOpened(menu, true));
    int current = 0;
    const int n = menu->property("count").toInt();
    for (int i = 0; i < n; ++i) {
        QQuickItem* item = nullptr;
        QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem*, item), Q_ARG(int, i));
        ASSERT_NE(item, nullptr);
        EXPECT_FALSE(item->property("checkable").toBool()) << "no toggles: " << item->property("text").toString().toStdString();
        if (item->property("current").toBool()) {
            ++current;
            EXPECT_TRUE(item->property("text").toString().contains(QString::fromStdString(root.filename().string())));
            click(item);  // this library: stays in this window
        }
    }
    EXPECT_EQ(current, 1) << "this window's library is marked";
    EXPECT_TRUE(waitOpened(menu, false));
    EXPECT_TRUE(controller->homeVisible());
}

TEST_F(HomeScreenTest, extendedSearchShowsHitPagesAndOpensThePage) {
    auto* lib = controller->libraryModel();
    QElapsedTimer t;
    t.start();
    while (lib->property("indexing").toBool() && t.elapsed() < 5000) {
        wait(20);
    }
    click(find<QQuickItem>("extendedSearchButton"));
    auto* field = find<QQuickItem>("librarySearchField");
    ASSERT_NE(field, nullptr);
    field->forceActiveFocus();
    type("page 2");
    key(Qt::Key_Return);
    wait(100);
    const int row = rowOf("lecture.pdf");
    ASSERT_GE(row, 0);
    QQuickItem* lecture = card(row);
    ASSERT_NE(lecture, nullptr);
    QQuickItem* strip = nullptr;
    for (auto* c: lecture->findChildren<QQuickItem*>()) {
        if (c->objectName() == "hitPageStrip") {
            strip = c;
        }
    }
    ASSERT_NE(strip, nullptr);
    EXPECT_TRUE(strip->isVisible());
    ASSERT_EQ(strip->property("count").toInt(), 1) << "page 2 has the hit";
    wait(100);
    QQuickItem* page = itemAt(strip, 0);
    ASSERT_NE(page, nullptr);
    EXPECT_GT(grid()->property("cellHeight").toDouble(), grid()->property("cellWidth").toDouble())
            << "taller cells for the page row";

    click(page);  // opens the document at that page, with the search
    EXPECT_FALSE(controller->homeVisible());
    EXPECT_EQ(controller->title(), "lecture.pdf");
    EXPECT_EQ(controller->pageNumber(), 2);
    EXPECT_EQ(controller->searchQuery(), "page 2");

    // Zoom: fewer, bigger cells (+ in the header; in a window too narrow for every button of the header: in View)
    click(find<QQuickItem>("homeTab"));
    const int columns = grid()->property("columns").toInt();
    if (find<QQuickItem>("zoomInButton")->isVisible()) {
        click(find<QQuickItem>("zoomInButton"));
    } else {
        click(find<QQuickItem>("homeViewButton"));
        ASSERT_TRUE(waitOpened(find("homeViewMenu"), true));
        click(findItem("viewZoomInButton"));
        key(Qt::Key_Escape);
    }
    EXPECT_EQ(grid()->property("columns").toInt(), std::max(1, columns - 1));
}

namespace {
/// A library with a Markdown file: "needle" in a paragraph under "Lecture 3 › Kalman filter" and far down in it.
class HomeScreenMarkdownTest: public HomeScreenTest {
protected:
    void prepareController() override {
        ASSERT_TRUE(tmp.isValid());
        root = fs::path(tmp.path().toStdString());
        std::string text = "# Lecture 3\n\n## Kalman filter\n\nThe needle is here.\n\n";
        for (int i = 0; i < 100; ++i) {
            text += "Paragraph " + std::to_string(i) + " about the prediction step of the filter.\n\n";
        }
        text += "## Update\n\nAnother needle at the end.\n";
        std::ofstream(root / "kalman.md") << text;
        controller->setLibraryRoot(root);
        qobject_cast<xqt::RecentFiles*>(controller->recentModel())->clear();
    }
};
}  // namespace

TEST_F(HomeScreenMarkdownTest, extendedSearchShowsSnippetCardsAndOpensTheFileThere) {
    auto* lib = controller->libraryModel();
    QElapsedTimer t;
    t.start();
    while (lib->property("indexing").toBool() && t.elapsed() < 5000) {
        wait(20);
    }
    ASSERT_EQ(gridCount(), 1);
    click(find<QQuickItem>("extendedSearchButton"));
    auto* field = find<QQuickItem>("librarySearchField");
    ASSERT_NE(field, nullptr);
    field->forceActiveFocus();
    type("needle");
    key(Qt::Key_Return);
    wait(100);
    QQuickItem* md = card(rowOf("kalman.md"));
    ASSERT_NE(md, nullptr);
    QQuickItem* strip = nullptr;
    QQuickItem* pages = nullptr;
    for (auto* c: md->findChildren<QQuickItem*>()) {
        if (c->objectName() == "hitPassageStrip") {
            strip = c;
        } else if (c->objectName() == "hitPageStrip") {
            pages = c;
        }
    }
    ASSERT_NE(strip, nullptr);
    EXPECT_TRUE(strip->isVisible());
    EXPECT_FALSE(pages->isVisible()) << "cards, not pages";
    ASSERT_EQ(strip->property("count").toInt(), 2);
    wait(100);
    QQuickItem* first = itemAt(strip, 0);
    ASSERT_NE(first, nullptr);
    QString headings;
    for (auto* c: first->findChildren<QQuickItem*>()) {
        if (c->objectName() == "hitPassageHeadings") {
            headings = c->property("text").toString();
        }
    }
    EXPECT_EQ(headings, "Lecture 3 › Kalman filter");

    // The second card: the file opens at its page, with the search on its hit, to be edited (no read-only note)
    QMetaObject::invokeMethod(strip, "positionViewAtIndex", Q_ARG(int, 1), Q_ARG(int, 0));  // (ListView.Beginning)
    wait(100);
    QQuickItem* second = itemAt(strip, 1);
    ASSERT_NE(second, nullptr);
    click(second);
    EXPECT_FALSE(controller->homeVisible());
    EXPECT_EQ(controller->title(), "kalman.md");
    EXPECT_GT(controller->pageNumber(), 1);
    EXPECT_EQ(controller->searchQuery(), "needle");
    wait(50);
    auto* note = find<QQuickItem>("shownFileNote");
    ASSERT_NE(note, nullptr);
    EXPECT_FALSE(note->isVisible());
    EXPECT_EQ(controller->textDocument(), "markdown");
    EXPECT_TRUE(controller->textEditable());
}

TEST_F(HomeScreenMarkdownTest, aMarkdownFileIsNotWrittenOn) {
    auto draw = [&] {
        auto* canvas = find<QQuickItem>("canvas");
        const QPoint from = canvas->mapToScene(QPointF(canvas->width() * 0.4, canvas->height() * 0.4)).toPoint();
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, from);
        for (int i = 1; i <= 10; ++i) {
            QTest::mouseMove(window, from + QPoint(8 * i, 5 * i));
            wait(10);
        }
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, from + QPoint(80, 50));
        wait(50);
    };
    ASSERT_TRUE(controller->openPath(QString::fromStdString((root / "kalman.md").string())));
    wait(100);
    controller->selectTool("pen");  // (the tool is app-wide: an earlier test in the same process may have left another)
    ASSERT_EQ(controller->tool(), "pen");
    draw();
    EXPECT_FALSE(controller->modified()) << "a text file: the pen puts the cursor into the text, it does not write";
    EXPECT_EQ(controller->beginMarkdown(0), "") << "(it is written on its pages, not beside them)";
    controller->newDocument();
    wait(100);
    draw();
    EXPECT_TRUE(controller->modified()) << "(a new document is written on)";
}

TEST_F(HomeScreenMarkdownTest, aMarkdownFileIsWrittenInAndSavedBack) {
    const fs::path file = root / "kalman.md";
    std::string original;
    {
        std::ifstream in(file, std::ios::binary);
        original.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    ASSERT_TRUE(controller->openPath(QString::fromStdString(file.string())));
    wait(100);
    EXPECT_FALSE(find<QQuickItem>("toolbox")->isVisible()) << "no ink tools for a text file";
    auto* canvas = find<QQuickItem>("canvas");
    click(canvas);  // the cursor goes where the page was clicked
    type("Hello");
    EXPECT_TRUE(controller->modified());
    ASSERT_TRUE(controller->save());
    std::string saved;
    {
        std::ifstream in(file, std::ios::binary);
        saved.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    const size_t at = saved.find("Hello");
    ASSERT_NE(at, std::string::npos);
    EXPECT_EQ(saved.substr(0, at) + saved.substr(at + 5), original) << "only the typed text is new";
    EXPECT_FALSE(controller->modified());
    EXPECT_FALSE(fs::exists(root / "kalman.xopp"));

    // Changed by another app while it has changes here: asked, and reloaded
    type("X");
    std::ofstream(file, std::ios::binary) << "# Changed elsewhere\n";
    controller->checkTextFiles();
    auto* dialog = find<QObject>("textChangedDialog");
    ASSERT_NE(dialog, nullptr);
    ASSERT_TRUE(waitOpened(dialog, true));
    click(find<QQuickItem>("textReloadButton"));
    ASSERT_TRUE(waitOpened(dialog, false));
    EXPECT_FALSE(controller->modified());
    EXPECT_EQ(controller->tabManager().currentSession()->currentText(), "# Changed elsewhere\n");
    // Without changes here it is read again without asking
    std::ofstream(file, std::ios::binary) << "# Third\n";
    controller->checkTextFiles();
    wait(50);
    EXPECT_FALSE(dialog->property("visible").toBool());
    EXPECT_EQ(controller->tabManager().currentSession()->currentText(), "# Third\n");
}

// The undo and redo buttons go step by step through the text being written, as Ctrl+Z and Ctrl+Shift+Z do, and say
// what they can do. Redo was greyed out after an undo: the buttons asked only the document's undo stack, which holds
// the whole edit as one step while the text is written (the steps are the editor's own), and nothing told them when
// the editor's steps changed.
TEST_F(HomeScreenMarkdownTest, theUndoAndRedoButtonsFollowTheTextBeingWritten) {
    ASSERT_TRUE(controller->openPath(QString::fromStdString((root / "kalman.md").string())));
    wait(100);
    auto* canvas = find<QQuickItem>("canvas");
    auto* view = qobject_cast<xqt::CanvasView*>(canvas->property("view").value<QObject*>());
    ASSERT_NE(view, nullptr);
    click(canvas);
    xqt::MarkdownEditor* editor = view->getMarkdownEditor();
    ASSERT_NE(editor, nullptr);
    const std::string before = editor->text();
    auto* undoButton = find<QQuickItem>("formatUndoButton");
    auto* redoButton = find<QQuickItem>("formatRedoButton");
    ASSERT_NE(undoButton, nullptr);
    ASSERT_NE(redoButton, nullptr);
    ASSERT_TRUE(redoButton->isVisible()) << "a text document: at the start of its format bar (its commands are there)";
    EXPECT_FALSE(find<QQuickItem>("toolUndoButton")->isVisible()) << "one place at a time";
    EXPECT_FALSE(find<QQuickItem>("redoButton")->isVisible()) << "not in the view pill either";
    EXPECT_FALSE(controller->canRedo());

    type("Hello");
    EXPECT_TRUE(undoButton->isEnabled());
    EXPECT_FALSE(redoButton->isEnabled()) << "nothing undone yet";
    click(undoButton);
    ASSERT_EQ(view->getMarkdownEditor(), editor) << "still writing";
    EXPECT_EQ(editor->text(), before) << "the word typed is undone";
    EXPECT_TRUE(controller->canRedo());
    EXPECT_TRUE(redoButton->isEnabled()) << "and offered to be redone";
    click(redoButton);
    EXPECT_NE(editor->text().find("Hello"), std::string::npos) << "redone";
    EXPECT_FALSE(redoButton->isEnabled());

    // The buttons follow the keys
    key(Qt::Key_Z, Qt::ControlModifier);
    EXPECT_EQ(editor->text(), before);
    EXPECT_TRUE(redoButton->isEnabled());
    key(Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
    EXPECT_NE(editor->text().find("Hello"), std::string::npos);
    EXPECT_FALSE(redoButton->isEnabled());
    EXPECT_TRUE(undoButton->isEnabled());
}

TEST_F(HomeScreenMarkdownTest, aTxtFileIsEditedAsPlainText) {
    const fs::path file = root / "todo.txt";
    std::ofstream(file, std::ios::binary) << "# not a heading\n**not bold**\n";
    ASSERT_TRUE(controller->openPath(QString::fromStdString(file.string())));
    wait(100);
    EXPECT_EQ(controller->textDocument(), "plain");
    EXPECT_TRUE(controller->textEditable());
    EXPECT_FALSE(find<QQuickItem>("shownFileNote")->isVisible());
    click(find<QQuickItem>("canvas"));
    key(Qt::Key_End, Qt::ControlModifier);
    type("done");
    ASSERT_TRUE(controller->save());
    std::ifstream in(file, std::ios::binary);
    EXPECT_EQ(std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()),
              "# not a heading\n**not bold**\ndone");
}

TEST_F(HomeScreenMarkdownTest, textFilesAreOnPagesOrOnOneContinuousPage) {
    ASSERT_TRUE(controller->openPath(QString::fromStdString((root / "kalman.md").string())));
    wait(100);
    EXPECT_FALSE(controller->textContinuous()) << "pages by default";
    EXPECT_GT(controller->pageCount(), 2);
    auto* layout = find<QQuickItem>("layoutButton");
    QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier,
                      layout->mapToScene(QPointF(layout->width() / 2, layout->height() / 2)).toPoint());
    auto* menu = find<QObject>("layoutMenu");
    ASSERT_TRUE(waitOpened(menu, true));
    QQuickItem* continuous = nullptr;
    for (auto* c: menu->findChildren<QQuickItem*>()) {
        if (c->objectName() == "textContinuousItem") {
            continuous = c;
        }
    }
    ASSERT_NE(continuous, nullptr);
    ASSERT_TRUE(continuous->isVisible());
    click(continuous);
    wait(50);
    EXPECT_TRUE(controller->textContinuous());
    EXPECT_EQ(controller->pageCount(), 1);
    EXPECT_FALSE(controller->modified());
    // Another text file opens the same way (a setting); notes are not affected
    const fs::path other = root / "other.md";
    std::ofstream(other, std::ios::binary) << "# Other\n";
    ASSERT_TRUE(controller->openPath(QString::fromStdString(other.string())));
    wait(50);
    EXPECT_TRUE(controller->textContinuous());
    controller->setTextContinuous(false);
    EXPECT_FALSE(controller->textContinuous());
    controller->setCurrentTab(0);
    wait(50);
    EXPECT_TRUE(controller->textContinuous()) << "the other tab stays as it was laid out";
    controller->setTextContinuous(false);
    EXPECT_GT(controller->pageCount(), 2);
}

TEST_F(HomeScreenMarkdownTest, otherTextFilesAreEditedOnlyAfterAWarning) {
    const fs::path file = root / "script.py";
    std::ofstream(file, std::ios::binary) << "def f():\r\n    return 1\r\n";
    ASSERT_TRUE(controller->openPath(QString::fromStdString(file.string())));
    wait(100);
    EXPECT_EQ(controller->textDocument(), "") << "read-only, as before";
    EXPECT_TRUE(controller->canEditAnyway());
    auto* button = find<QQuickItem>("editAnywayButton");
    ASSERT_NE(button, nullptr);
    ASSERT_TRUE(button->isVisible());
    auto* dialog = find<QObject>("editAnywayDialog");
    ASSERT_NE(dialog, nullptr);
    // Cancel: it stays read-only
    click(button);
    ASSERT_TRUE(waitOpened(dialog, true));
    QMetaObject::invokeMethod(dialog, "reject");
    ASSERT_TRUE(waitOpened(dialog, false));
    EXPECT_EQ(controller->textDocument(), "");
    // OK: edited as plain text, in the same tab
    click(button);
    ASSERT_TRUE(waitOpened(dialog, true));
    QMetaObject::invokeMethod(dialog, "accept");
    ASSERT_TRUE(waitOpened(dialog, false));
    EXPECT_EQ(controller->textDocument(), "plain");
    EXPECT_TRUE(controller->textEditable());
    EXPECT_EQ(controller->tabCount(), 1);
    EXPECT_EQ(controller->title(), "script.py");
    click(find<QQuickItem>("canvas"));
    key(Qt::Key_End, Qt::ControlModifier);
    type("# end");
    ASSERT_TRUE(controller->save());
    {
        std::ifstream in(file, std::ios::binary);
        EXPECT_EQ(std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()),
                  "def f():\r\n    return 1\r\n# end");
    }
    // Opened again later: edited at once, no warning (once per file)
    controller->closeTab(0);
    ASSERT_TRUE(controller->openPath(QString::fromStdString(file.string())));
    wait(50);
    EXPECT_EQ(controller->textDocument(), "plain");
    EXPECT_FALSE(dialog->property("visible").toBool());
    // Another file is asked about again
    const fs::path other = root / "data.json";
    std::ofstream(other, std::ios::binary) << "{}\n";
    ASSERT_TRUE(controller->openPath(QString::fromStdString(other.string())));
    wait(50);
    EXPECT_EQ(controller->textDocument(), "");
    EXPECT_FALSE(controller->editAnyway());
    ASSERT_TRUE(waitOpened(dialog, true));
    QMetaObject::invokeMethod(dialog, "reject");
}

namespace {
/// Records what would be handed to the system (nothing is started).
struct FakeSystemApps: xqt::SystemApps {
    QStringList opened, shown, libraries, trashed, shared;
    bool share(const QStringList& files) override {
        shared << files;
        return true;
    }
    /// (removed instead: never the user's trash)
    bool moveToTrash(const QString& path) override {
        trashed << path;
        return QFileInfo(path).isDir() ? QDir(path).removeRecursively() : QFile::remove(path);
    }
    bool openWithSystemApp(const QString& path) override {
        opened << path;
        return true;
    }
    bool showInFileManager(const QString& path) override {
        shown << path;
        return true;
    }
    bool startLibraryWindow(const QString& folder) override {
        libraries << folder;
        return true;
    }
};

/// A library with a text file and an Office file next to the documents.
class HomeScreenFilterTest: public HomeScreenTest {
protected:
    void prepareController() override {
        xqt::SystemApps::setInstance(&fake);
        ASSERT_TRUE(tmp.isValid());
        root = fs::path(tmp.path().toStdString());
        std::ofstream(root / "report.docx") << "PK";
        std::ofstream(root / "kalman.py") << "def predict(state):\n    return state\n";
        HomeScreenTest::prepareController();
    }
    void TearDown() override {
        HomeScreenTest::TearDown();
        xqt::SystemApps::setInstance(nullptr);
    }
    /// A child of an item or popup by its objectName
    static QQuickItem* child(QObject* parent, const char* name) {
        for (auto* c: parent->findChildren<QQuickItem*>()) {
            if (c->objectName() == name) {
                return c;
            }
        }
        return nullptr;
    }
    FakeSystemApps fake;
};
}  // namespace

// A sync app's conflict copy is a badge on its document's card (not a card of its own); the badge opens "compare /
// keep one", and keeping the document moves the copy to the trash.
TEST_F(HomeScreenFilterTest, aSyncConflictIsABadgeOnItsDocument) {
    const fs::path copy = root / "notes.sync-conflict-20240312-101530-ABCDEFG.xopp";
    fs::copy_file(root / "notes.xopp", copy);
    controller->libraryModel()->setProperty("folder", QString());
    QMetaObject::invokeMethod(controller->libraryModel(), "refresh");
    wait(100);
    EXPECT_EQ(gridCount(), 3) << "no card of its own";
    QQuickItem* notes = card(rowOf("notes.xopp"));
    ASSERT_NE(notes, nullptr);
    QQuickItem* badge = child(notes, "conflictBadge");
    ASSERT_NE(badge, nullptr);
    EXPECT_TRUE(badge->isVisible());
    EXPECT_FALSE(child(card(rowOf("lecture.pdf")), "conflictBadge")->isVisible());
    click(badge);
    auto* dialog = find<QObject>("conflictDialog");
    ASSERT_NE(dialog, nullptr);
    ASSERT_TRUE(waitOpened(dialog, true));
    EXPECT_EQ(controller->tabCount(), 0) << "the badge does not open the document";
    EXPECT_EQ(dialog->property("items").toList().size(), 2);
    // (the buttons are delegates of a Repeater: found in the tree of items, not of objects)
    std::function<QQuickItem*(QQuickItem*)> button = [&](QQuickItem* item) -> QQuickItem* {
        if (item->objectName() == "conflictKeepDocumentButton" && item->isVisible()) {
            return item;
        }
        for (QQuickItem* c: item->childItems()) {
            if (QQuickItem* found = button(c)) {
                return found;
            }
        }
        return nullptr;
    };
    click(button(window->contentItem()));
    ASSERT_TRUE(waitOpened(dialog, false));
    EXPECT_EQ(fake.trashed, QStringList{QString::fromStdString(copy.string())});
    EXPECT_FALSE(fs::exists(copy));
    EXPECT_TRUE(fs::exists(root / "notes.xopp"));
    wait(50);
    EXPECT_FALSE(child(card(rowOf("notes.xopp")), "conflictBadge")->isVisible());
}

TEST_F(HomeScreenFilterTest, theShowButtonChoosesTheKindsOfFilesShown) {
    ASSERT_EQ(gridCount(), 3) << "Physics, lecture, notes: text and other files are not shown by default";
    window->resize(1920, 900);  // (room for every button of the header; narrower: View → Kinds of files shown)
    wait(100);
    auto* button = find<QQuickItem>("showButton");
    ASSERT_NE(button, nullptr);
    EXPECT_FALSE(button->property("checked").toBool());
    click(button);
    QObject* popup = find("showPopup");
    ASSERT_NE(popup, nullptr);
    ASSERT_TRUE(waitOpened(popup, true));
    EXPECT_TRUE(child(popup, "showNotes")->property("checked").toBool());
    EXPECT_FALSE(child(popup, "showOther")->property("checked").toBool());
    EXPECT_FALSE(child(popup, "showOnlyPdfsWithNotes")->property("checked").toBool());

    click(child(popup, "showOther"));
    EXPECT_EQ(gridCount(), 4);
    EXPECT_TRUE(button->property("checked").toBool()) << "marked while not the default";
    click(child(popup, "showText"));
    EXPECT_EQ(gridCount(), 5);
    EXPECT_TRUE(popup->property("opened").toBool()) << "stays open for more toggles";
    // The Office file: an icon of its type, its extension, its size
    wait(100);
    QQuickItem* docx = card(rowOf("report.docx"));
    ASSERT_NE(docx, nullptr);
    EXPECT_TRUE(child(docx, "fileTypeIcon")->isVisible());
    EXPECT_EQ(child(docx, "kindBadgeText")->property("text").toString(), "DOCX");
    EXPECT_EQ(child(docx, "cardName")->property("text").toString(), "report.docx");
    EXPECT_EQ(child(card(rowOf("kalman.py")), "kindBadgeText")->property("text").toString(), "PY");

    // Only PDFs with notes: the lone PDF goes
    click(child(popup, "showOnlyPdfsWithNotes"));
    EXPECT_EQ(gridCount(), 4);
    EXPECT_LT(rowOf("lecture.pdf"), 0);
    click(child(popup, "showDefaults"));
    EXPECT_EQ(gridCount(), 3);
    EXPECT_FALSE(button->property("checked").toBool());
}

namespace {
/// The library of HomeScreenFilterTest with a PDF with notes ("memo.pdf") and a PDF text document ("essay.pdf") next to
/// the plain "lecture.pdf"
class HomeScreenKindsTest: public HomeScreenFilterTest {
protected:
    void prepareController() override {
        ASSERT_TRUE(tmp.isValid());
        root = fs::path(tmp.path().toStdString());
        {
            DocumentHandler handler;
            Document doc(&handler);
            auto page = std::make_shared<XojPage>(595, 842);
            auto stroke = std::make_unique<Stroke>();
            stroke->setWidth(2);
            stroke->addPoint(Point(100, 100, 1.0));
            stroke->addPoint(Point(300, 200, 1.0));
            page->getSelectedLayer()->addElement(std::move(stroke));
            doc.addPage(page);
            ASSERT_TRUE(xqt::HybridPdf::write(doc, root / "memo.pdf").ok);
        }
        auto text = xqt::MarkdownFile::notesDocument("# An essay\n\nWritten, not drawn.\n");
        ASSERT_TRUE(xqt::HybridPdf::write(*text, root / "essay.pdf").ok);
        HomeScreenFilterTest::prepareController();
    }
    QString badgeOf(const char* file) const {
        QQuickItem* c = card(rowOf(file));
        return c ? child(c, "kindBadgeText")->property("text").toString() : QString("<no card>");
    }
};
}  // namespace

// The kinds of PDFs at a glance (qt/docs/features/library.md, "Kinds of PDFs"): a plain PDF, a PDF with notes and a PDF
// text document have badges of their own (the text document's in another colour), said in words in the tooltip; "Only
// PDF text documents" shows only those.
TEST_F(HomeScreenKindsTest, theCardsTellPlainPdfsPdfsWithNotesAndTextDocumentsApart) {
    ASSERT_TRUE(waitFor([&] { return badgeOf("essay.pdf") == "PDF MD"; }, 20000)) << badgeOf("essay.pdf").toStdString();
    EXPECT_EQ(badgeOf("lecture.pdf"), "PDF");
    EXPECT_EQ(badgeOf("memo.pdf"), "PDF ✎");
    EXPECT_FALSE(child(card(rowOf("notes.xopp")), "kindBadge")->isVisible()) << "notes alone: no badge";
    QQuickItem* plain = child(card(rowOf("lecture.pdf")), "kindBadge");
    QQuickItem* notes = child(card(rowOf("memo.pdf")), "kindBadge");
    QQuickItem* text = child(card(rowOf("essay.pdf")), "kindBadge");
    EXPECT_EQ(text->property("description").toString(), "PDF text document");
    EXPECT_EQ(notes->property("description").toString(), "PDF with notes");
    EXPECT_EQ(plain->property("description").toString(), "PDF");
    EXPECT_NE(text->property("color"), notes->property("color")) << "told apart by colour too";
    EXPECT_EQ(notes->property("color"), plain->property("color")) << "(both red: PDFs)";
    if (qEnvironmentVariableIsSet("XQT_SHOTS")) {
        saveShot(window, "library-kinds");
    }

    // Only PDF text documents
    window->resize(1920, 900);  // (the Show button in the header)
    wait(100);
    auto* button = find<QQuickItem>("showButton");
    click(button);
    QObject* popup = find("showPopup");
    ASSERT_TRUE(waitOpened(popup, true));
    click(child(popup, "showOnlyTextDocuments"));
    EXPECT_GE(rowOf("essay.pdf"), 0);
    EXPECT_LT(rowOf("memo.pdf"), 0);
    EXPECT_LT(rowOf("lecture.pdf"), 0);
    EXPECT_GE(rowOf("notes.xopp"), 0) << "notes are not PDFs";
    click(child(popup, "showDefaults"));
    EXPECT_GE(rowOf("lecture.pdf"), 0);
}

TEST_F(HomeScreenFilterTest, anOtherFileOpensWithItsAppAndIsShownInTheFileManager) {
    QMetaObject::invokeMethod(controller->libraryModel(), "setShown", Q_ARG(QString, "other"), Q_ARG(bool, true));
    wait(50);
    ASSERT_EQ(gridCount(), 4);
    const QString docx = QString::fromStdString((root / "report.docx").string());
    click(card(rowOf("report.docx")));
    EXPECT_EQ(fake.opened, QStringList{docx}) << "a tap hands it to its app";
    EXPECT_EQ(controller->tabCount(), 0);
    EXPECT_TRUE(controller->homeVisible());

    // Its menu: open with the system app, show in the file manager
    click(child(card(rowOf("report.docx")), "cardMenuButton"));
    QObject* menu = find("homeItemMenu");
    ASSERT_TRUE(waitOpened(menu, true));
    QQuickItem* openWith = child(menu, "openWithSystemAppItem");
    ASSERT_NE(openWith, nullptr);
    EXPECT_TRUE(openWith->isVisible());
    click(child(menu, "showInFileManagerItem"));
    EXPECT_EQ(fake.shown, QStringList{docx});
    ASSERT_TRUE(waitOpened(menu, false)) << "the menu closes (Qt 6.8: a tap while it is closing goes to it)";
    // A document has no "Open externally"
    click(child(card(rowOf("notes.xopp")), "cardMenuButton"));
    ASSERT_TRUE(waitOpened(menu, true));
    EXPECT_FALSE(child(menu, "openWithSystemAppItem")->isVisible());
}

TEST_F(HomeScreenFilterTest, textFilesAndImagesOpenExternally) {
    // A read-only text file: the button in the tool bar hands it over
    const QString py = QString::fromStdString((root / "kalman.py").string());
    ASSERT_TRUE(controller->openPath(py));
    wait(50);
    auto* button = findItem("openExternallyButton");
    ASSERT_NE(button, nullptr);
    ASSERT_TRUE(button->isVisible());
    click(button);
    EXPECT_EQ(fake.opened, QStringList{py});

    // A .md with unsaved changes: asked to save first; saved, then handed over
    const fs::path md = root / "draft.md";
    std::ofstream(md, std::ios::binary) << "# Draft\n";
    ASSERT_TRUE(controller->openPath(QString::fromStdString(md.string())));
    wait(50);
    click(find<QQuickItem>("canvas"));
    type("x");
    ASSERT_TRUE(controller->modified());
    // (a .md being written: its top bar is the end of the format bar's row, which scrolls; the button at the top bar's
    // end; ⋮ → Document has it too)
    auto* external = find<QQuickItem>("openExternallyButton");
    ASSERT_NE(external, nullptr);
    ASSERT_TRUE(external->isVisible());
    QMetaObject::invokeMethod(external, "clicked");
    auto* dialog = find<QObject>("externalSaveDialog");
    ASSERT_NE(dialog, nullptr);
    ASSERT_TRUE(waitOpened(dialog, true));
    EXPECT_EQ(fake.opened.size(), 1) << "not before it is saved";
    click(find<QQuickItem>("externalSaveButton"));
    until([&] { return fake.opened.size() == 2; });
    ASSERT_EQ(fake.opened.size(), 2);
    EXPECT_EQ(fake.opened.last(), QString::fromStdString(md.string()));
    EXPECT_FALSE(controller->modified());
    // The other app changes it: shown as it is when the window is looked at again
    std::ofstream(md, std::ios::binary) << "# Draft, edited elsewhere\n";
    controller->checkTextFiles();
    EXPECT_EQ(controller->tabManager().currentSession()->currentText(), "# Draft, edited elsewhere\n");

    // Notes have no "Open externally"
    controller->newDocument();
    wait(50);
    EXPECT_FALSE(findItem("openExternallyButton")->isVisible());
    EXPECT_EQ(controller->externalFileOf(QString::fromStdString((root / "notes.xopp").string())), "");
    EXPECT_EQ(controller->externalFileOf(QString::fromStdString((root / "lecture.pdf").string())), "");
    EXPECT_EQ(controller->externalFileOf(py), py);
    EXPECT_EQ(controller->externalFileOf(QString::fromStdString(md.string())), QString::fromStdString(md.string()));
}

TEST_F(HomeScreenFilterTest, aTextDocumentIsSharedAsTheFileItself) {
    const fs::path md = root / "share.md";
    std::ofstream(md, std::ios::binary) << "# Share\n";
    ASSERT_TRUE(controller->openPath(QString::fromStdString(md.string())));
    wait(50);
    click(find<QQuickItem>("canvas"));
    type("x");
    ASSERT_TRUE(controller->modified());
    auto* dialog = find<QObject>("shareDialog");
    ASSERT_NE(dialog, nullptr);
    QMetaObject::invokeMethod(dialog, "openFor", Q_ARG(QVariant, QString()));
    ASSERT_TRUE(waitOpened(dialog, true));
    EXPECT_FALSE(findItem("sharePdfChoice")->isVisible()) << "no PDF with notes for a text file";
    EXPECT_FALSE(findItem("shareXournalChoice")->isVisible());
    ASSERT_TRUE(findItem("shareTextFileChoice")->isVisible());
    click(findItem("shareTextFileChoice"));
    until([&] { return !fake.shared.isEmpty(); });
    EXPECT_EQ(fake.shared, QStringList{QString::fromStdString(md.string())});
    EXPECT_FALSE(controller->modified()) << "saved first";
    EXPECT_FALSE(fs::exists(root / "share.pdf"));
    EXPECT_FALSE(fs::exists(root / "share.xopp"));
    EXPECT_EQ(controller->shareStep(), "text");
    EXPECT_FALSE(controller->sharePdfCopy(QUrl(), true));
    // No Save as (with its file types) for a text file: it is saved as itself
    EXPECT_FALSE(controller->saveAs(QUrl::fromLocalFile(QString::fromStdString((root / "share.pdf").string()))));
    EXPECT_FALSE(fs::exists(root / "share.pdf"));
}

TEST_F(HomeScreenFilterTest, aFolderOpensAsALibraryInAWindowOfItsOwn) {
    // The menu of a folder card: "Open as library" opens it in a window of its own
    click(child(card(rowOf("Physics")), "cardMenuButton"));
    QObject* menu = find("homeItemMenu");
    ASSERT_TRUE(waitOpened(menu, true));
    QQuickItem* openAsLibrary = child(menu, "openAsLibraryItem");
    ASSERT_NE(openAsLibrary, nullptr);
    ASSERT_TRUE(openAsLibrary->isVisible());
    click(openAsLibrary);
    EXPECT_EQ(fake.libraries, QStringList{QString::fromStdString((root / "Physics").string())});
    EXPECT_TRUE(waitOpened(menu, false));
    // A document's menu has none
    click(child(card(rowOf("notes.xopp")), "cardMenuButton"));
    ASSERT_TRUE(waitOpened(menu, true));
    EXPECT_FALSE(child(menu, "openAsLibraryItem")->isVisible());
    QMetaObject::invokeMethod(menu, "close");
}

TEST_F(HomeScreenFilterTest, recentLibrariesOpenAgain) {
    QObject* menu = find("homeItemMenu");
    // A library opened before is in the Recent grid: a folder with the library mark; a tap opens it again
    QTemporaryDir other;
    const QString otherPath = other.path();
    auto* recent = qobject_cast<xqt::RecentFiles*>(controller->recentModel());
    recent->addLibrary(fs::path(otherPath.toStdString()));
    find<QQuickItem>("homeView")->setProperty("page", 1);
    wait(100);
    auto* recentGrid = find<QQuickItem>("recentGrid");
    ASSERT_EQ(recentGrid->property("count").toInt(), 1);
    QQuickItem* libraryCard = itemAt(recentGrid, 0);
    ASSERT_NE(libraryCard, nullptr);
    EXPECT_TRUE(child(libraryCard, "libraryMark")->isVisible());
    EXPECT_EQ(child(libraryCard, "cardName")->property("text").toString(), QFileInfo(otherPath).fileName());
    click(libraryCard);
    EXPECT_EQ(fake.libraries, QStringList{otherPath});
    // Its menu: no rename, copy, move or trash of a whole library from here
    click(child(libraryCard, "cardMenuButton"));
    ASSERT_TRUE(waitOpened(menu, true));
    EXPECT_FALSE(child(menu, "renameItem")->isVisible());
    EXPECT_FALSE(child(menu, "trashItem")->isVisible());
    EXPECT_FALSE(child(menu, "moveToItem")->isVisible());
    QMetaObject::invokeMethod(menu, "close");
    recent->clear();
}

// Windows (2026-09-24): the Downloads entry of the library menu made its URL as "file://" + path, which with a drive
// letter is a network path ("cannot open c//"). The entry hands over the path itself now.
TEST_F(HomeScreenFilterTest, theLibraryMenuOpensTheDownloadsFolderByItsPath) {
    QTemporaryDir dl;
    const QString config = qEnvironmentVariable("XDG_CONFIG_HOME");
    fs::create_directories(config.toStdString());
    {
        QFile dirs(config + "/user-dirs.dirs");
        ASSERT_TRUE(dirs.open(QIODevice::WriteOnly));
        dirs.write(("XDG_DOWNLOAD_DIR=\"" + dl.path().toStdString() + "\"\n").c_str());
    }
    QObject* menu = find("libraryMenu");
    ASSERT_NE(menu, nullptr);
    QMetaObject::invokeMethod(menu, "open");
    ASSERT_TRUE(waitOpened(menu, true));
    QObject* downloads = nullptr;
    for (auto* item: menu->findChildren<QQuickItem*>()) {
        if (item->objectName() == "libraryMenuEntry" &&
            item->property("modelData").toMap().value("downloads").toBool()) {
            downloads = item;
        }
    }
    ASSERT_NE(downloads, nullptr) << "the Downloads folder is in the menu";
    QMetaObject::invokeMethod(downloads, "triggered");
    ASSERT_FALSE(fake.libraries.isEmpty());
    EXPECT_EQ(fake.libraries.last(), dl.path());
    QMetaObject::invokeMethod(menu, "close");
    QFile::remove(config + "/user-dirs.dirs");
}

// A folder elsewhere opened as library (the test's library is a temporary folder) is marked as such: a folder icon in
// the header and in the library menu, with its path under its name; the menu keeps it in the list (it stays there
// after the window closes) or takes it out again (the author, 2026-12-16: "for external libraries mark them somehow as
// external and visualize their path somehow so the user knows where that library lives"). A folder given at the
// start is offered once to be kept (the home screen's snackbar).
TEST_F(HomeScreenFilterTest, aFolderElsewhereIsMarkedWithItsPathAndCanBeKeptInTheList) {
    auto* lib = qobject_cast<xqt::LibraryModel*>(controller->libraryModel());
    ASSERT_TRUE(lib->property("external").toBool()) << "a temporary folder is a folder elsewhere";
    EXPECT_EQ(find("libraryPageButton")->property("iconName").toString(), "xqt-folder");
    const QString rootPath = lib->property("rootPath").toString();

    auto entryOfThisLibrary = [&](QObject* menu) -> QObject* {
        for (auto* item: menu->findChildren<QQuickItem*>()) {
            if (item->objectName() == "libraryMenuEntry" &&
                item->property("modelData").toMap().value("current").toBool()) {
                return item;
            }
        }
        return nullptr;
    };
    QObject* menu = find("libraryMenu");
    ASSERT_NE(menu, nullptr);
    QMetaObject::invokeMethod(menu, "open");
    ASSERT_TRUE(waitOpened(menu, true));
    QObject* entry = entryOfThisLibrary(menu);
    ASSERT_NE(entry, nullptr);
    EXPECT_TRUE(entry->property("modelData").toMap().value("external").toBool());
    EXPECT_FALSE(entry->property("modelData").toMap().value("kept").toBool());
    EXPECT_EQ(entry->property("detail").toString(), "This window · " + controller->displayPath(rootPath))
            << "its path under its name";
    QObject* keep = find("keepLibraryItem");
    ASSERT_NE(keep, nullptr);
    EXPECT_TRUE(keep->property("offered").toBool());
    EXPECT_FALSE(find("unkeepLibraryItem")->property("offered").toBool());
    QMetaObject::invokeMethod(keep, "triggered");
    QMetaObject::invokeMethod(menu, "close");
    ASSERT_TRUE(waitOpened(menu, false));

    // Kept: in the list, and the menu offers to take it out
    bool kept = false;
    for (const QVariant& v: controller->libraries()) {
        const QVariantMap m = v.toMap();
        if (m.value("path").toString() == rootPath) {
            kept = m.value("kept").toBool();
        }
    }
    EXPECT_TRUE(kept);
    QMetaObject::invokeMethod(menu, "open");
    ASSERT_TRUE(waitOpened(menu, true));
    EXPECT_FALSE(find("keepLibraryItem")->property("offered").toBool());
    QObject* unkeep = find("unkeepLibraryItem");
    EXPECT_TRUE(unkeep->property("offered").toBool());
    QMetaObject::invokeMethod(unkeep, "triggered");
    QMetaObject::invokeMethod(menu, "close");
    ASSERT_TRUE(waitOpened(menu, false));
    for (const QVariant& v: controller->libraries()) {
        EXPECT_FALSE(v.toMap().value("kept").toBool()) << "out of the list again";
    }

    // The offer at the start: once, for a folder given at the start
    EXPECT_FALSE(controller->takeKeepLibraryOffer()) << "not started for a folder";
    controller->setKeepLibraryOffer(true);
    EXPECT_TRUE(controller->takeKeepLibraryOffer());
    EXPECT_FALSE(controller->takeKeepLibraryOffer()) << "once";
}

TEST_F(MainWindowTest, tabsCloseOnlyOnPurposeAndAllAtOnce) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    controller->newDocument();
    wait(50);
    ASSERT_EQ(controller->tabManager().count(), 2);

    // A tap (or a middle click) on a tab only shows it; it must not close it
    auto* tab = findItem("tabList");
    ASSERT_NE(tab, nullptr);
    QQuickItem* first = itemAt(tab, 0);
    ASSERT_NE(first, nullptr);
    QTest::mouseClick(window, Qt::MiddleButton, Qt::NoModifier,
                      first->mapToScene(QPointF(first->width() / 2, first->height() / 2)).toPoint());
    wait(50);
    EXPECT_EQ(controller->tabManager().count(), 2) << "the middle button does not close tabs";
    static QPointingDevice* screen = QTest::createTouchDevice(QInputDevice::DeviceType::TouchScreen);
    const QPoint p = first->mapToScene(QPointF(first->width() / 2, first->height() / 2)).toPoint();
    { auto touch = QTest::touchEvent(window, screen); touch.press(0, p); }
    wait(30);
    { auto touch = QTest::touchEvent(window, screen); touch.release(0, p); }
    wait(80);
    EXPECT_EQ(controller->tabManager().count(), 2) << "a finger on a tab does not close it";
    EXPECT_EQ(controller->currentTab(), 0) << "it shows that document";

    // All at once, from the overview (more than one: it asks first)
    auto* overview = find<QObject>("tabOverview");
    QMetaObject::invokeMethod(overview, "open");
    until([&] { return overview->property("visible").toBool(); });
    click(findItem("closeAllButton"));
    auto* dialog = find<QObject>("closeAllDialog");
    ASSERT_NE(dialog, nullptr);
    until([&] { return dialog->property("visible").toBool(); });
    EXPECT_TRUE(dialog->property("visible").toBool()) << "it asks before closing several documents";
    QMetaObject::invokeMethod(dialog, "accept");
    until([&] { return controller->tabManager().count() == 0; });
    EXPECT_EQ(controller->tabManager().count(), 0);
    EXPECT_TRUE(controller->homeVisible()) << "no documents left: the home screen";
}

TEST_F(MainWindowTest, draggingATabOffTheStripSaysWhatHappens) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    controller->newDocument();
    wait(50);
    controller->services().setWindowFactory({});  // no window is made in this test
    auto* list = findItem("tabList");
    ASSERT_NE(list, nullptr);
    QQuickItem* tab = itemAt(list, 0);
    ASSERT_NE(tab, nullptr);
    auto* hint = find<QQuickItem>("tabDragHint");
    ASSERT_NE(hint, nullptr);
    EXPECT_FALSE(hint->isVisible());

    const QPoint start = tab->mapToScene(QPointF(tab->width() / 2, tab->height() / 2)).toPoint();
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, start);
    for (int dy = 10; dy <= 160; dy += 15) {
        QTest::mouseMove(window, start + QPoint(0, dy));
        wait(20);
    }
    EXPECT_TRUE(hint->isVisible()) << "the window says what letting go does";
    EXPECT_TRUE(hint->property("willMove").toBool());

    const int before = controller->tabManager().count();
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, start + QPoint(0, 160));
    wait(100);
    EXPECT_EQ(controller->tabManager().count(), before - 1) << "the document went to a window of its own";
    EXPECT_FALSE(hint->isVisible());
}

TEST_F(MainWindowTest, aTabGetsAWindowOfItsOwn) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    controller->newDocument();
    wait(50);
    ASSERT_EQ(controller->tabManager().count(), 2);

    // The windows are made like in main(): the same QML with the new controller as "app"
    std::vector<QPointer<QQuickWindow>> made;
    controller->services().setWindowFactory([this, &made](AppController* w) {
        auto* context = new QQmlContext(engine->rootContext(), w);
        context->setContextProperty("app", w);
        auto* component = new QQmlComponent(engine.get(), QStringLiteral("XournalQt"), QStringLiteral("Main"), w);
        QObject* object = component->create(context);
        if (!object) {
            qWarning("%s", qPrintable(component->errorString()));
            return;
        }
        object->setParent(w);
        made.push_back(qobject_cast<QQuickWindow*>(object));
    });

    controller->undockTab(0);
    wait(200);
    ASSERT_EQ(made.size(), 1u);
    ASSERT_NE(made[0], nullptr);
    EXPECT_EQ(controller->tabManager().count(), 1) << "the document left the main window";
    ASSERT_EQ(controller->documentWindows().size(), 1u);
    AppController* second = controller->documentWindows().front();
    EXPECT_EQ(second->tabManager().count(), 1);
    // It shows documents only: no home tab
    auto* homeTab = made[0]->findChild<QQuickItem*>("homeTab");
    ASSERT_NE(homeTab, nullptr);
    EXPECT_FALSE(homeTab->isVisible());
    EXPECT_FALSE(second->homeVisible());

    // Back to the main window: the second window asks to be closed
    QSignalSpy closing(second, &AppController::closeWindowRequested);
    second->dockTab(0);
    wait(50);
    EXPECT_EQ(controller->tabManager().count(), 2) << "the document is back in the main window";
    EXPECT_EQ(closing.count(), 1);
    // the window without documents closes itself, with its controller
    until([&] { return controller->documentWindows().empty() && made[0].isNull(); });
    EXPECT_TRUE(controller->documentWindows().empty());
    EXPECT_TRUE(made[0].isNull()) << "the window is gone";
    controller->services().setWindowFactory({});
}

TEST_F(MainWindowTest, fourOrFiveFingersShowThePagesOrTheDocuments) {
    static QPointingDevice* screen = QTest::createTouchDevice(QInputDevice::DeviceType::TouchScreen);
    auto* grid = find<QQuickItem>("pageGrid");
    auto* overview = find<QObject>("tabOverview");  // a Popup is no Item
    ASSERT_NE(grid, nullptr);
    ASSERT_NE(overview, nullptr);
    auto overviewShown = [&] { return overview->property("visible").toBool(); };
    auto tap = [&](int fingers) {
        {
            auto down = QTest::touchEvent(window, screen);
            for (int i = 0; i < fingers; ++i) {
                down.press(i, QPoint(300 + i * 40, 300));
            }
        }
        wait(30);
        {
            auto up = QTest::touchEvent(window, screen);
            for (int i = 0; i < fingers; ++i) {
                up.release(i, QPoint(300 + i * 40, 300));
            }
        }
        wait(80);
    };

    tap(4);  // the pages of the document
    EXPECT_TRUE(grid->isVisible());
    tap(4);
    until([&] { return !grid->isVisible(); });
    EXPECT_FALSE(grid->isVisible()) << "the same gesture closes it again";

    tap(5);  // all open documents
    until([&] { return overviewShown(); });
    EXPECT_TRUE(overviewShown());
    tap(5);
    until([&] { return !overviewShown(); });
    EXPECT_FALSE(overviewShown());

    tap(3);  // fewer fingers are for the canvas (undo / redo), not for the overviews
    EXPECT_FALSE(grid->isVisible());
    EXPECT_FALSE(overviewShown());
}

// The toolbox docked at the left or right side, or the top (⋮ → View → Toolbox position; the right by default); the
// page sidebar stays right of it at the left.
TEST_F(MainWindowTest, theToolboxMovesToTheLeftOrRightOrTheTop) {
    auto* box = find<QQuickItem>("toolbox");
    auto* canvas = find<QQuickItem>("canvas");
    ASSERT_NE(box, nullptr);
    until([&] { return box->isVisible(); });
    auto sceneX = [](QQuickItem* i) { return i->mapToScene(QPointF(0, 0)).x(); };
    EXPECT_GT(sceneX(box), window->width() - 80) << "the right by default";
    EXPECT_LE(sceneX(canvas) + canvas->width(), sceneX(box) + 1);
    const double canvasWidthAtTheRight = canvas->width();

    QMetaObject::invokeMethod(window, "chooseToolboxEdge", Q_ARG(QVariant, QString("left")));
    until([&] { return sceneX(box) < 10; });
    EXPECT_LT(sceneX(box), 10);
    EXPECT_GT(box->mapToScene(QPointF(0, 0)).y(), 0) << "below the tab strip, not in the header";
    EXPECT_GE(sceneX(find<QQuickItem>("sidebar")), box->width() - 1) << "the page sidebar right of the tools";
    EXPECT_GE(sceneX(canvas), box->width() - 1);

    QMetaObject::invokeMethod(window, "chooseToolboxEdge", Q_ARG(QVariant, QString("top")));
    until([&] { return box->width() > window->width() / 2; });
    EXPECT_GT(canvas->width(), canvasWidthAtTheRight) << "the whole width for the pages";
    EXPECT_GE(canvas->mapToScene(QPointF(0, 0)).y(), box->mapToScene(QPointF(0, box->height())).y() - 1);

    QMetaObject::invokeMethod(window, "chooseToolboxEdge", Q_ARG(QVariant, QString("right")));
    until([&] { return sceneX(box) > window->width() - 80; });
    EXPECT_DOUBLE_EQ(canvas->width(), canvasWidthAtTheRight);
}

// Full screen (F11): no tab strip, command bar or page sidebar; the toolbox floats over the page and the view pill
// stays. A tool is taken there as in the window.
TEST_F(MainWindowTest, fullScreenShowsTheToolboxFloatingOverThePage) {
    auto* box = find<QQuickItem>("toolbox");
    ASSERT_NE(box, nullptr);
    until([&] { return box->isVisible(); });
    EXPECT_FALSE(box->property("floating").toBool());
    key(Qt::Key_F11);
    EXPECT_TRUE(window->property("fullScreenMode").toBool());
    until([&] { return box->isVisible() && box->property("floating").toBool(); });
    EXPECT_TRUE(box->isVisible());
    EXPECT_TRUE(box->property("floating").toBool());
    EXPECT_FALSE(find<QQuickItem>("sidebar")->isVisible());
    EXPECT_FALSE(find<QQuickItem>("topTools")->isVisible()) << "the commands are put away";
    EXPECT_TRUE(find<QQuickItem>("viewPill")->isVisible()) << "page number, zoom and the page grid stay";

    // A tap on a tool of the floating rail takes it (on a short screen its sections are folded into stacks: the one of
    // the tool in hand lists the others)
    controller->takeToolOfType("eraser");
    EXPECT_EQ(controller->tool(), "eraser");
    const QString pen = toolEntryId("pen");
    const QString eraser = toolEntryId("eraser");
    until([&] { return onRail(pen) != nullptr || onRail(eraser) != nullptr; });
    if (QQuickItem* b = onRail(pen)) {
        click(b);
    } else {
        click(onRail(eraser));  // (a tap on the stack of the tool in hand: its list)
        QQuickItem* inList = nullptr;
        until([&] { return (inList = findItem(("stackEntry_" + pen).toUtf8().constData())) && inList->isVisible(); });
        ASSERT_NE(inList, nullptr);
        click(inList);
    }
    EXPECT_EQ(controller->tool(), "pen");
    EXPECT_EQ(controller->toolboxModel()->active(), pen);

    key(Qt::Key_Escape);  // leaves full screen
    EXPECT_FALSE(window->property("fullScreenMode").toBool());
    until([&] { return !box->property("floating").toBool(); });
    EXPECT_FALSE(box->property("floating").toBool()) << "docked again";
    EXPECT_TRUE(find<QQuickItem>("topTools")->isVisible());
}

// Full screen from a button (the view pill's), and back out with the finger alone (no F11, no Escape)
TEST_F(MainWindowTest, fullScreenButtonAndBackByTouch) {
    window->setWidth(2000);
    wait(100);
    auto* button = findItem("pillFullScreenButton");
    ASSERT_NE(button, nullptr);
    EXPECT_TRUE(button->isVisible());
    ASSERT_LT(button->mapToScene(QPointF(button->width(), 0)).x(), window->width()) << "in sight";
    static QPointingDevice* finger = QTest::createTouchDevice();
    const auto tap = [&](QQuickItem* item) {
        const QPoint at = item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint();
        QTest::touchEvent(window, finger).press(1, at);
        QTest::touchEvent(window, finger).release(1, at);
        wait(80);
    };
    tap(button);
    until([&] { return window->property("fullScreenMode").toBool(); });
    ASSERT_TRUE(window->property("fullScreenMode").toBool()) << "the button goes full screen";

    // The way back: the same switch, on now; ⋯ of the floating toolbox does not offer it too
    until([&] { return button->isVisible(); });
    ASSERT_TRUE(button->isVisible());
    EXPECT_TRUE(button->property("checked").toBool());
    auto* more = find<QQuickItem>("toolboxMoreButton");
    ASSERT_NE(more, nullptr);
    until([&] { return more->isVisible(); });
    tap(more);
    QObject* menu = find("toolboxMoreMenu");
    ASSERT_TRUE(waitOpened(menu, true));
    auto* leave = qobject_cast<QQuickItem*>(entryOf(menu, "toolboxLeaveFullScreenItem"));
    EXPECT_TRUE(leave == nullptr || !leave->isVisible()) << "not twice";
    QMetaObject::invokeMethod(menu, "close");
    wait(300);
    tap(button);
    until([&] { return !window->property("fullScreenMode").toBool(); });
    EXPECT_FALSE(window->property("fullScreenMode").toBool()) << "left full screen by touch";
}

TEST_F(MainWindowTest, leavingFullScreenGoesBackToTheWindowState) {
    // Maximized before: maximized after Escape (it came back as a small window)
    window->showMaximized();
    until([&] { return window->visibility() == QWindow::Maximized; });
    ASSERT_EQ(window->visibility(), QWindow::Maximized);
    window->setProperty("fullScreenMode", true);
    until([&] { return window->visibility() == QWindow::FullScreen; });
    ASSERT_EQ(window->visibility(), QWindow::FullScreen);
    QTest::keyClick(window, Qt::Key_Escape);
    until([&] { return window->visibility() == QWindow::Maximized; });
    EXPECT_FALSE(window->property("fullScreenMode").toBool());
    EXPECT_EQ(window->visibility(), QWindow::Maximized) << "back to maximized";

    // A compositor that gives back the size from before it was maximized when full screen ends (KWin on Wayland
    // was seen doing so): the window asks for maximized once more
    window->setProperty("fullScreenMode", true);
    until([&] { return window->visibility() == QWindow::FullScreen; });
    QTest::keyClick(window, Qt::Key_Escape);
    window->showNormal();  // what the compositor did
    until([&] { return window->visibility() == QWindow::Maximized; });
    EXPECT_EQ(window->visibility(), QWindow::Maximized) << "maximized again after the compositor's normal size";

    // Not maximized before (made smaller by the user): the same size after
    window->showNormal();
    until([&] { return window->visibility() == QWindow::Windowed; });
    until([&] { return !window->property("leavingFullScreen").toBool(); }, 2000);
    ASSERT_EQ(window->property("windowedVisibility").toInt(), int(QWindow::Windowed)) << "the user's choice is kept";
    window->setProperty("fullScreenMode", true);
    until([&] { return window->visibility() == QWindow::FullScreen; });
    QTest::keyClick(window, Qt::Key_Escape);
    until([&] { return window->visibility() == QWindow::Windowed; });
    EXPECT_EQ(window->visibility(), QWindow::Windowed) << "back to the window as it was";
}

TEST_F(MainWindowTest, contentsInTheSidebarAndTheOverview) {
    // A 6-page PDF with an outline: "Chapter 1" p.1 (with "Section 1.1" p.3), "Chapter 2" p.5
    QTemporaryDir tmp;
    const std::string pdf = tmp.filePath("book.pdf").toStdString();
    {
        cairo_surface_t* s = cairo_pdf_surface_create(pdf.c_str(), 300, 400);
        cairo_t* cr = cairo_create(s);
        for (int p = 0; p < 6; ++p) {
            cairo_show_page(cr);
        }
        const int ch1 = cairo_pdf_surface_add_outline(s, CAIRO_PDF_OUTLINE_ROOT, "Chapter 1", "page=1", CAIRO_PDF_OUTLINE_FLAG_OPEN);
        cairo_pdf_surface_add_outline(s, ch1, "Section 1.1", "page=3", CAIRO_PDF_OUTLINE_FLAG_OPEN);
        cairo_pdf_surface_add_outline(s, CAIRO_PDF_OUTLINE_ROOT, "Chapter 2", "page=5", CAIRO_PDF_OUTLINE_FLAG_OPEN);
        cairo_destroy(cr);
        cairo_surface_destroy(s);
    }
    ASSERT_TRUE(controller->openPath(QString::fromStdString(pdf)));
    wait(100);

    // Sidebar: Contents
    click(findItem("sidebarContentsButton"));
    auto* outlineList = find<QQuickItem>("outlineList");
    ASSERT_NE(outlineList, nullptr);
    until([&] { return outlineList->isVisible() && outlineList->property("count").toInt() == 3; });
    EXPECT_TRUE(outlineList->isVisible());
    ASSERT_EQ(outlineList->property("count").toInt(), 3);
    until([&] { return itemAt(outlineList, 2) != nullptr; });
    click(itemAt(outlineList, 2));  // Chapter 2
    until([&] { return controller->pageNumber() == 5; });
    EXPECT_EQ(controller->pageNumber(), 5);

    // Overview: the pages of each heading; a page opens there. All pages (the page number of the view pill) have its
    // switch, "Chapters", beside Select; the overview has it on, to go back to all pages.
    click(find<QQuickItem>("pageNumberButton"));
    auto* grid = find<QQuickItem>("pageGrid");
    until([&] { return grid->isVisible(); });
    auto* contentsButton = find<QQuickItem>("pageGridContentsButton");
    ASSERT_NE(contentsButton, nullptr);
    EXPECT_FALSE(contentsButton->property("checked").toBool());
    int tocButtonsInTheSidebar = 0;
    for (auto* i: find<QQuickItem>("sidebar")->findChildren<QQuickItem*>()) {
        if (i->property("iconName").toString() == QStringLiteral("xqt-toc")) {
            ++tocButtonsInTheSidebar;
        }
    }
    EXPECT_EQ(tocButtonsInTheSidebar, 0) << "not a second button for it beside the pages";
    click(contentsButton);
    auto* overview = find<QQuickItem>("contentsOverview");
    ASSERT_NE(overview, nullptr);
    until([&] { return overview->isVisible(); });
    ASSERT_TRUE(overview->isVisible());
    EXPECT_FALSE(grid->isVisible()) << "in place of all pages";
    auto* chapters = find<QQuickItem>("contentsChaptersButton");
    ASSERT_NE(chapters, nullptr);
    EXPECT_TRUE(chapters->property("checked").toBool()) << "its switch on";
    click(chapters);
    until([&] { return grid->isVisible(); });
    EXPECT_FALSE(overview->isVisible()) << "off: all pages again";
    EXPECT_TRUE(chapters->property("checked").toBool());
    click(contentsButton);
    until([&] { return overview->isVisible(); });
    auto* list = find<QQuickItem>("contentsList");
    until([&] { return itemAt(list, 1) != nullptr; });
    QQuickItem* section = itemAt(list, 1);  // Section 1.1: pages 3, 4
    ASSERT_NE(section, nullptr);
    QQuickItem* strip = nullptr;
    for (auto* c: section->findChildren<QQuickItem*>()) {
        if (c->objectName() == "contentsPages") {
            strip = c;
        }
    }
    ASSERT_NE(strip, nullptr);
    EXPECT_EQ(strip->property("count").toInt(), 2);
    until([&] { return itemAt(strip, 1) != nullptr; });
    QQuickItem* page4 = itemAt(strip, 1);
    ASSERT_NE(page4, nullptr);
    click(page4);
    until([&] { return !overview->isVisible() && controller->pageNumber() == 4; });
    EXPECT_FALSE(overview->isVisible());
    EXPECT_EQ(controller->pageNumber(), 4);
}

TEST_F(MainWindowTest, pageAndLayoutShortcutsInThePill) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    wait(50);
    const int pages = controller->pageCount();

    // Ctrl+N asks which page (AddPageTest); Enter takes the first, a page as this one
    key(Qt::Key_N, Qt::ControlModifier);
    auto* choice = find<QObject>("addPageChoiceMenu");
    ASSERT_NE(choice, nullptr);
    ASSERT_TRUE(waitOpened(choice, true));
    EXPECT_EQ(controller->pageCount(), pages) << "nothing is added before the answer";
    key(Qt::Key_Return);
    EXPECT_EQ(controller->pageCount(), pages + 1) << "Ctrl+N adds a page after the current one";
    ASSERT_TRUE(waitOpened(choice, false));

    // A tap on the layout button switches between one page and two side by side
    auto* layout = find<QQuickItem>("layoutButton");
    ASSERT_NE(layout, nullptr);
    EXPECT_FALSE(controller->pairedPages());
    click(layout);
    EXPECT_TRUE(controller->pairedPages());
    click(layout);
    EXPECT_FALSE(controller->pairedPages()) << "and back";

    // Fitting: the whole page is smaller than the width of one
    controller->keyTarget().fitWidth();
    wait(30);
    const int wide = controller->zoomPercent();
    controller->fitHeight();
    wait(30);
    EXPECT_LT(controller->zoomPercent(), wide) << "the height of a portrait page needs less zoom";
    controller->fitPage();
    wait(30);
    EXPECT_LE(controller->zoomPercent(), wide);
    // A quick tap with a finger must switch the layout, not open the menu
    auto* menuOnTouch = find<QObject>("layoutMenu");
    ASSERT_NE(menuOnTouch, nullptr);
    static QPointingDevice* finger = QTest::createTouchDevice(QInputDevice::DeviceType::TouchScreen);
    const QPoint onLayout = layout->mapToScene(QPointF(layout->width() / 2, layout->height() / 2)).toPoint();
    const bool paired = controller->pairedPages();
    { auto down = QTest::touchEvent(window, finger); down.press(0, onLayout); }
    wait(30);
    { auto up = QTest::touchEvent(window, finger); up.release(0, onLayout); }
    wait(120);
    EXPECT_NE(controller->pairedPages(), paired) << "a tap switches the layout";
    EXPECT_FALSE(menuOnTouch->property("visible").toBool()) << "and opens no menu";
    click(layout);  // back

    // Right click does what press and hold does
    auto* layoutMenu = find<QObject>("layoutMenu");
    ASSERT_NE(layoutMenu, nullptr);
    QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier,
                      layout->mapToScene(QPointF(layout->width() / 2, layout->height() / 2)).toPoint());
    until([&] { return layoutMenu->property("visible").toBool(); });
    EXPECT_TRUE(layoutMenu->property("visible").toBool()) << "the layout menu on right click";
    QMetaObject::invokeMethod(layoutMenu, "close");
    until([&] { return !layoutMenu->property("visible").toBool(); });

}

// The zoom percentage of the view pill (small; no − / + beside it): a tap opens the fits once the double-tap time is
// over (so a double tap does not flash the menu); a double click fits the page, with no menu; a finger held on it fits
// the page too. The menu's entries do what they say; Ctrl+plus / minus / 0 still zoom.
TEST_F(MainWindowTest, zoomPercentageTapDoubleTapAndHold) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    wait(100);
    auto* zoomButton = find<QQuickItem>("zoomButton");
    auto* fitMenu = find<QObject>("fitMenu");
    ASSERT_NE(zoomButton, nullptr);
    ASSERT_NE(fitMenu, nullptr);
    const QPoint at = zoomButton->mapToScene(QPointF(zoomButton->width() / 2, zoomButton->height() / 2)).toPoint();
    const int interval = QGuiApplication::styleHints()->mouseDoubleClickInterval();
    int noToolButtons = 0;  // (no − / + beside it)
    for (auto* i: find<QQuickItem>("viewPill")->findChildren<QQuickItem*>()) {
        const QString text = i->property("text").toString();
        noToolButtons += i->isVisible() && i->inherits("QQuickAbstractButton") && (text == QStringLiteral("−") || text == "+");
    }
    EXPECT_EQ(noToolButtons, 0) << "no − / + in the pill";

    // A tap: the menu, after the double-tap time
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, at);
    wait(interval / 3);
    EXPECT_FALSE(fitMenu->property("visible").toBool()) << "not at once: it waits for a second tap";
    until([&] { return fitMenu->property("visible").toBool(); }, interval + 1500);
    ASSERT_TRUE(fitMenu->property("visible").toBool()) << "the fits after the double-tap time";
    // At its button: the pill sits at the bottom, so the menu opens above it
    EXPECT_LT(fitMenu->property("y").toDouble(), 0);
    EXPECT_GT(fitMenu->property("y").toDouble(), -window->height());
    // Its entries: fit the width, 100 %, fit the height, fit the page
    controller->setZoomPercent(300);
    wait(50);
    QMetaObject::invokeMethod(find<QObject>("fitWidthItem"), "triggered");
    wait(50);
    const int wide = controller->zoomPercent();
    EXPECT_LT(wide, 300) << "fit the width";
    QMetaObject::invokeMethod(fitMenu, "close");
    until([&] { return !fitMenu->property("visible").toBool(); });
    QMetaObject::invokeMethod(find<QObject>("fitHeightItem"), "triggered");
    wait(50);
    const int high = controller->zoomPercent();
    EXPECT_LT(high, wide) << "the height of a portrait page needs less zoom";
    QMetaObject::invokeMethod(find<QObject>("realSizeItem"), "triggered");
    wait(50);
    EXPECT_NE(controller->zoomPercent(), high) << "100 %";
    QMetaObject::invokeMethod(find<QObject>("fitPageItem"), "triggered");
    wait(50);
    const int page = controller->zoomPercent();
    EXPECT_LE(page, high) << "the whole page";

    // A double click: the whole page, no menu
    controller->setZoomPercent(250);
    wait(50);
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, at);
    wait(30);
    QTest::mouseDClick(window, Qt::LeftButton, Qt::NoModifier, at);
    wait(interval + 300);
    EXPECT_FALSE(fitMenu->property("visible").toBool()) << "a double click opens no menu";
    EXPECT_EQ(controller->zoomPercent(), page) << "a double click fits the page";

    // A finger held on it: the whole page too
    controller->setZoomPercent(250);
    wait(50);
    static QPointingDevice* finger = QTest::createTouchDevice(QInputDevice::DeviceType::TouchScreen);
    QTest::touchEvent(window, finger).press(0, at);
    wait(QGuiApplication::styleHints()->mousePressAndHoldInterval() + 300);
    QTest::touchEvent(window, finger).release(0, at);
    wait(interval + 300);
    EXPECT_EQ(controller->zoomPercent(), page) << "held: fits the page";
    EXPECT_FALSE(fitMenu->property("visible").toBool()) << "and opens no menu";

    // The keys still zoom
    key(Qt::Key_0, Qt::ControlModifier);
    wait(50);
    // (the finger above switched to the touch profile, whose toolbox is 4 px wider)
    EXPECT_NEAR(controller->zoomPercent(), wide, 1) << "Ctrl+0: the width";
}

// The command bar is put away by the tab on its edge, and back by a slim strip; the toolbox stays where it is
TEST_F(MainWindowTest, theToolBarCanBePutAway) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    wait(50);
    auto* search = find<QQuickItem>("searchButton");  // a button of the command bar
    auto* box = find<QQuickItem>("toolbox");
    ASSERT_NE(search, nullptr);
    until([&] { return search->isVisible() && box->isVisible(); });
    EXPECT_TRUE(search->isVisible());

    // The little tab at the end of the bar puts it away
    auto* toggle = find<QQuickItem>("toolbarToggle");
    auto* show = find<QQuickItem>("toolbarShow");
    ASSERT_NE(toggle, nullptr);
    ASSERT_NE(show, nullptr);
    EXPECT_TRUE(toggle->isVisible());
    EXPECT_FALSE(show->isVisible());
    click(toggle);
    until([&] { return controller->toolbarHidden(); });
    EXPECT_TRUE(controller->toolbarHidden());
    EXPECT_TRUE(show->isVisible()) << "a slim strip brings it back";
    EXPECT_FALSE(toggle->isVisible());
    click(show);
    until([&] { return !controller->toolbarHidden(); });
    EXPECT_FALSE(controller->toolbarHidden());

    controller->setToolbarHidden(true);
    wait(80);
    EXPECT_FALSE(search->isVisible()) << "the commands are away";
    EXPECT_FALSE(find<QQuickItem>("topTools")->isVisible());
    EXPECT_TRUE(box->isVisible()) << "the toolbox stays";
    EXPECT_FALSE(box->property("floating").toBool());

    controller->setToolbarHidden(false);
    wait(80);
    EXPECT_TRUE(search->isVisible());
}

// The little tab points up, towards the bar it puts away, and the strip that brings the bar back is at the top edge,
// pointing into the pages (where the bar will come from).
TEST_F(MainWindowTest, theToolBarTabAndStripFollowTheDockSide) {
    auto* toggle = find<QQuickItem>("toolbarToggle");
    auto* show = find<QQuickItem>("toolbarShow");
    ASSERT_NE(toggle, nullptr);
    ASSERT_NE(show, nullptr);
    // Where the chevron on it points, from the icon and its rotation (clockwise, y down)
    auto pointsTo = [](QQuickItem* item) -> std::string {
        QQuickItem* arrow = nullptr;
        std::function<void(QQuickItem*)> walk = [&](QQuickItem* i) {
            for (QQuickItem* c: i->childItems()) {
                if (c->property("source").isValid()) {
                    arrow = c;
                }
                walk(c);
            }
        };
        walk(item);
        if (!arrow) {
            return "no arrow";
        }
        const QString source = arrow->property("source").toUrl().toString();
        QPointF d = source.contains("chevron-up")      ? QPointF(0, -1)
                    : source.contains("chevron-down")  ? QPointF(0, 1)
                    : source.contains("chevron-right") ? QPointF(1, 0)
                    : source.contains("chevron-left")  ? QPointF(-1, 0)
                                                       : QPointF();
        const double a = arrow->rotation() * M_PI / 180.0;
        const QPointF r(d.x() * std::cos(a) - d.y() * std::sin(a), d.x() * std::sin(a) + d.y() * std::cos(a));
        if (r.y() < -0.5) return "up";
        if (r.y() > 0.5) return "down";
        if (r.x() < -0.5) return "left";
        if (r.x() > 0.5) return "right";
        return "nowhere";
    };
    QQuickItem* area = show->parentItem();  // the window below the tab strip
    ASSERT_NE(area, nullptr);
    const double w = area->width();
    const double h = area->height();
    struct Case {
        const char* position;
        const char* hideArrow;  // towards the bar
        const char* showArrow;  // from the bar into the pages
    };
    for (const Case c: {Case{"top", "up", "down"}}) {
        SCOPED_TRACE(c.position);
        controller->setToolbarHidden(false);
        wait(60);
        ASSERT_TRUE(toggle->isVisible());
        EXPECT_EQ(pointsTo(toggle), c.hideArrow) << "the tab points towards the bar it puts away";

        controller->setToolbarHidden(true);
        wait(60);
        ASSERT_TRUE(show->isVisible());
        EXPECT_EQ(pointsTo(show), c.showArrow) << "the strip points to where the bar comes in";
        const QRectF strip(show->mapToItem(area, QPointF(0, 0)), show->size());
        if (std::string(c.position) == "top") {
            EXPECT_NEAR(strip.top(), 0, 1) << "at the top edge";
            EXPECT_GT(strip.width(), strip.height()) << "lying along the top edge";
        } else {
            EXPECT_GT(strip.height(), strip.width()) << "standing along the side";
            EXPECT_GT(strip.top(), h / 4) << "about the middle of the side, not at the top";
            EXPECT_LT(strip.bottom(), h * 3 / 4);
            if (std::string(c.position) == "left") {
                EXPECT_NEAR(strip.left(), 0, 1) << "at the left edge";
            } else {
                EXPECT_NEAR(strip.right(), w, 1) << "at the right edge";
            }
        }
        click(show);
        until([&] { return !controller->toolbarHidden(); });
        EXPECT_FALSE(controller->toolbarHidden()) << "a tap on the strip brings the bar back";
    }
}

TEST_F(MainWindowTest, ctrlShiftShortcutsWork) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    wait(50);
    const int tabs = controller->tabCount();
    key(Qt::Key_N, Qt::ControlModifier | Qt::ShiftModifier);
    wait(50);
    EXPECT_EQ(controller->tabCount(), tabs + 1) << "Ctrl+Shift+N makes a document";

    auto* overview = find<QObject>("tabOverview");
    ASSERT_NE(overview, nullptr);
    key(Qt::Key_E, Qt::ControlModifier | Qt::ShiftModifier);
    until([&] { return overview->property("visible").toBool(); });
    EXPECT_TRUE(overview->property("visible").toBool()) << "Ctrl+Shift+E shows all documents";
    QMetaObject::invokeMethod(overview, "close");
    until([&] { return !overview->property("visible").toBool(); });

    key(Qt::Key_L, Qt::ControlModifier | Qt::ShiftModifier);
    wait(50);
    EXPECT_TRUE(controller->homeVisible()) << "Ctrl+Shift+L shows the library";
}

TEST_F(MainWindowTest, shortcutSheetAndCustomKeys) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    wait(50);
    auto* shortcuts = controller->shortcutsModel();
    ASSERT_NE(shortcuts, nullptr);

    // F1 shows them all
    key(Qt::Key_F1);
    auto* sheet = find<QObject>("shortcutSheet");
    ASSERT_NE(sheet, nullptr);
    until([&] { return sheet->property("visible").toBool(); });
    EXPECT_TRUE(sheet->property("visible").toBool());
    QMetaObject::invokeMethod(sheet, "close");
    until([&] { return !sheet->property("visible").toBool(); });  // (it is modal while it fades out)

    // Another key for "add a page", and it works
    // (a set page, so that the key adds it at once)
    controller->tabManager().currentSession()->getDocument()->setAddPageChoice("same");
    bool changedKeys = false;
    QStringList keys;
    QMetaObject::invokeMethod(shortcuts, "setKeys", Q_RETURN_ARG(bool, changedKeys), Q_ARG(QString, "addPage"),
                              Q_ARG(QString, "Ctrl+Alt+P"));
    ASSERT_TRUE(changedKeys);
    QMetaObject::invokeMethod(shortcuts, "keys", Q_RETURN_ARG(QStringList, keys), Q_ARG(QString, "addPage"));
    EXPECT_EQ(keys, QStringList{"Ctrl+Alt+P"});
    wait(50);
    const int before = controller->pageCount();
    key(Qt::Key_P, Qt::ControlModifier | Qt::AltModifier);
    EXPECT_EQ(controller->pageCount(), before + 1) << "the new keys add a page";
    key(Qt::Key_N, Qt::ControlModifier);
    EXPECT_EQ(controller->pageCount(), before + 1) << "the old ones do not";

    // A conflict is reported, and the defaults come back
    QString conflict;
    QMetaObject::invokeMethod(shortcuts, "conflict", Q_RETURN_ARG(QString, conflict), Q_ARG(QString, "addPage"),
                              Q_ARG(QString, "Ctrl+S"));
    EXPECT_FALSE(conflict.isEmpty()) << "Ctrl+S saves";
    QMetaObject::invokeMethod(shortcuts, "resetAll");
    wait(50);
    key(Qt::Key_N, Qt::ControlModifier);
    EXPECT_EQ(controller->pageCount(), before + 2) << "Ctrl+N again";
}

TEST_F(MainWindowTest, backgroundOfExistingPagesAndTheInsertDialog) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"packaged_xopp/pdfBackground/old.xopp")));
    wait(50);
    auto backgroundOf = [&](int page) {
        auto* s = controller->tabManager().currentSession();
        return s->getDocument()->getPage(static_cast<size_t>(page))->getBackgroundType().format;
    };
    ASSERT_TRUE(controller->pagesHavePdfBackground({0})) << "the fixture annotates a PDF";

    // The dialog warns before a PDF page is replaced
    auto* dialog = find<QObject>("backgroundDialog");
    ASSERT_NE(dialog, nullptr);
    QMetaObject::invokeMethod(dialog, "openFor", Q_ARG(QVariant, QVariant::fromValue(QVariantList{0})));
    until([&] { return dialog->property("visible").toBool(); });
    EXPECT_TRUE(dialog->property("overPdf").toBool());
    auto* warning = find<QQuickItem>("pdfWarning");
    ASSERT_NE(warning, nullptr);
    EXPECT_TRUE(warning->isVisible());
    QMetaObject::invokeMethod(dialog, "reject");
    wait(50);
    EXPECT_EQ(backgroundOf(0), PageTypeFormat::Pdf) << "cancelling changes nothing";

    // Graph paper instead, and back with one undo
    const int graph = controller->settingsModel()->property("pageBackgroundFormats").toStringList().indexOf("graph");
    ASSERT_GE(graph, 0);
    EXPECT_TRUE(controller->changePageBackground({0}, graph));
    EXPECT_EQ(backgroundOf(0), PageTypeFormat::Graph);
    controller->undoPages();
    EXPECT_EQ(backgroundOf(0), PageTypeFormat::Pdf);

    // The insert dialog still opens from the page menu (it is asked for through the controller)
    auto* insert = find<QObject>("insertPagesDialog");
    ASSERT_NE(insert, nullptr);
    QMetaObject::invokeMethod(insert, "openAt", Q_ARG(QVariant, QVariant::fromValue(1)));
    until([&] { return insert->property("visible").toBool(); });
    EXPECT_TRUE(insert->property("visible").toBool());
    QMetaObject::invokeMethod(insert, "reject");
}

// Space for notes beside slides (qt/docs/features/note-space.md): the dialog from the page menu and for all pages
TEST_F(MainWindowTest, spaceForNotesFromThePageMenuAndForAllPages) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"packaged_xopp/pdfBackground/old.xopp")));
    wait(80);
    auto* s = controller->tabManager().currentSession();
    auto pageOf = [&](size_t i) { return s->getDocument()->getPage(i); };
    const size_t pages = s->getDocument()->getPageCount();
    ASSERT_GE(pages, 2u);
    const double w = pageOf(0)->getWidth(), h = pageOf(0)->getHeight();

    auto* menu = find<QObject>("pageMenu");
    ASSERT_NE(menu, nullptr);
    menu->setProperty("page", 0);
    QMetaObject::invokeMethod(menu, "open");
    until([&] { return menu->property("opened").toBool(); });
    auto* item = find<QQuickItem>("pageMenuNoteSpace");
    ASSERT_NE(item, nullptr);
    EXPECT_TRUE(item->isEnabled());
    click(item);
    auto* dialog = find<QObject>("noteSpaceDialog");
    ASSERT_NE(dialog, nullptr);
    until([&] { return dialog->property("opened").toBool(); });
    ASSERT_TRUE(dialog->property("visible").toBool());
    EXPECT_EQ(dialog->property("scope").toInt(), 0) << "this page";

    // The preset: half the width on the right; the preview shows the slide in two thirds of the page
    click(find<QQuickItem>("noteSpacePresetRight"));
    auto* slide = find<QQuickItem>("noteSpaceSlide");
    ASSERT_NE(slide, nullptr);
    EXPECT_NEAR(slide->width() / slide->parentItem()->width(), 2.0 / 3, 0.02);
    EXPECT_NEAR(slide->x(), 0, 0.5);
    if (qEnvironmentVariableIsSet("XQT_TEST_SHOT")) {
        wait(400);
        window->grabWindow().save(qEnvironmentVariable("XQT_TEST_SHOT"));
    }
    click(find<QQuickItem>("noteSpaceApply"));
    until([&] { return !dialog->property("visible").toBool(); });
    EXPECT_EQ(pageOf(0)->getNoteSpace(), (NoteSpace{0, 0, std::round(w / 2), 0}));
    EXPECT_EQ(pageOf(0)->getWidth(), w + std::round(w / 2));
    EXPECT_TRUE(pageOf(1)->getNoteSpace().empty()) << "only this page";
    controller->undoPages();
    EXPECT_EQ(pageOf(0)->getWidth(), w) << "one step to undo";

    // All pages (the More menu opens it so): below each slide, as high as it; in cm the amounts are shown as such
    QMetaObject::invokeMethod(dialog, "openFor", Q_ARG(QVariant, QVariant::fromValue(QVariantList{0})),
                              Q_ARG(QVariant, true));
    until([&] { return dialog->property("opened").toBool(); });
    EXPECT_NE(dialog->property("scope").toInt(), 0) << "all pages";
    EXPECT_EQ(dialog->property("targets").toList().size(), static_cast<qsizetype>(pages));
    click(find<QQuickItem>("noteSpacePresetBelow"));
    click(find<QQuickItem>("noteSpaceCm"));
    auto* bottom = find<QQuickItem>("noteSpaceBottom");
    ASSERT_NE(bottom, nullptr);
    EXPECT_NEAR(bottom->property("value").toInt(), h * 25.4 / 72, 1) << "millimetres";
    click(find<QQuickItem>("noteSpaceApply"));
    until([&] { return !dialog->property("visible").toBool(); });
    for (size_t i = 0; i < pages; ++i) {
        EXPECT_NEAR(pageOf(i)->getNoteSpace().bottom, pageOf(i)->getHeight() / 2, 2) << i;
    }
    controller->undoPages();
    for (size_t i = 0; i < pages; ++i) {
        EXPECT_TRUE(pageOf(i)->getNoteSpace().empty()) << "all in one step: " << i;
    }
}

// Changing a page's size (qt/page-size-change): "Page size…" in the page menu opens the dialog for the page; A7 makes
// it a card (what no longer fits is counted in the dialog and kept), one undo step; then the selection and all pages
// The author: "rotate all pages / selected pages / current page by 90 degree left or right". The page menu turns the
// page or the selection, ⋮ → Page → Rotate this page or all; one undo step each; the thumbnail is drawn again. PDF
// pages turn in a .xopp too.
TEST_F(MainWindowTest, rotatingPagesFromTheMenus) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    wait(80);
    auto* s = controller->tabManager().currentSession();
    auto pageOf = [&](size_t i) { return s->getDocument()->getPage(i); };
    const size_t pages = s->getDocument()->getPageCount();
    std::vector<QSizeF> sizes;
    for (size_t i = 0; i < pages; ++i) {
        sizes.emplace_back(pageOf(i)->getWidth(), pageOf(i)->getHeight());
    }
    const auto turned = [&](size_t i) {
        return pageOf(i)->getWidth() == sizes[i].height() && pageOf(i)->getHeight() == sizes[i].width();
    };
    const auto upright = [&](size_t i) {
        return pageOf(i)->getWidth() == sizes[i].width() && pageOf(i)->getHeight() == sizes[i].height();
    };
    auto* pagesModel = qobject_cast<xqt::PagesModel*>(controller->pagesModel());
    const QString thumbnail = pagesModel->thumbnailUrl(1);

    // The page menu: this page
    auto* menu = find<QObject>("pageMenu");
    ASSERT_NE(menu, nullptr);
    menu->setProperty("page", 1);
    QMetaObject::invokeMethod(menu, "open");
    until([&] { return menu->property("opened").toBool(); });
    auto* right = find<QQuickItem>("pageMenuRotateRight");
    ASSERT_NE(right, nullptr);
    EXPECT_TRUE(right->isEnabled());
    EXPECT_FALSE(find<QQuickItem>("pageMenuRotateReason")->isVisible());
    click(right);
    wait(50);
    EXPECT_TRUE(turned(1));
    EXPECT_TRUE(upright(0)) << "only this page";
    EXPECT_NE(pagesModel->thumbnailUrl(1), thumbnail) << "its thumbnail is drawn again";
    EXPECT_TRUE(controller->canUndoPages());
    controller->undoPages();
    EXPECT_TRUE(upright(1));

    // The selection
    pagesModel->selectPages({2, 3});
    menu->setProperty("page", 2);
    QMetaObject::invokeMethod(menu, "open");
    until([&] { return menu->property("opened").toBool(); });
    EXPECT_EQ(menu->property("what").toString(), "2 pages");
    click(find<QQuickItem>("pageMenuRotateLeft"));
    wait(50);
    EXPECT_TRUE(turned(2));
    EXPECT_TRUE(turned(3));
    EXPECT_TRUE(upright(4));
    controller->undoPages();
    EXPECT_TRUE(upright(2));
    pagesModel->clearSelection();

    // ⋮ → Page → Rotate: this page, all pages
    controller->jumpToPage(4);
    wait(50);
    auto* thisRight = find<QObject>("rotatePageRightItem");
    ASSERT_NE(thisRight, nullptr);
    EXPECT_TRUE(thisRight->property("enabled").toBool());
    QMetaObject::invokeMethod(thisRight, "triggered");
    wait(50);
    EXPECT_TRUE(turned(4));
    controller->undoPages();
    QMetaObject::invokeMethod(find<QObject>("rotateAllLeftItem"), "triggered");
    wait(50);
    for (size_t i = 0; i < pages; ++i) {
        EXPECT_TRUE(turned(i)) << i;
    }
    controller->undoPages();
    for (size_t i = 0; i < pages; ++i) {
        EXPECT_TRUE(upright(i)) << "one step: " << i;
    }

    // A PDF in Xournal++ files mode (a .xopp when saved): its PDF pages turn as well (a turned copy in the hidden
    // pages PDF, the author's decision), nothing says they cannot
    QTemporaryDir dir;
    const std::string pdf = (dir.path() + "/slides.pdf").toStdString();
    cairo_surface_t* surface = cairo_pdf_surface_create(pdf.c_str(), 595, 842);
    cairo_t* cr = cairo_create(surface);
    cairo_show_page(cr);
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
    ASSERT_TRUE(controller->openPath(QString::fromStdString(pdf)));
    wait(80);
    EXPECT_EQ(controller->saveFormat(), "xopp");
    menu->setProperty("page", 0);
    QMetaObject::invokeMethod(menu, "open");
    until([&] { return menu->property("opened").toBool(); });
    EXPECT_TRUE(find<QQuickItem>("pageMenuRotateRight")->isEnabled());
    EXPECT_FALSE(find<QQuickItem>("pageMenuRotateReason")->isVisible());
    QMetaObject::invokeMethod(menu, "close");
    EXPECT_TRUE(find<QObject>("rotatePageRightItem")->property("enabled").toBool());
    EXPECT_FALSE(find<QObject>("rotateReasonItem")->property("offered").toBool());
    EXPECT_EQ(controller->rotatePages({0}, true), 1);
    EXPECT_NEAR(controller->tabManager().currentSession()->getDocument()->getPage(0)->getWidth(), 842, 0.5);
    controller->undoPages();
    EXPECT_NEAR(controller->tabManager().currentSession()->getDocument()->getPage(0)->getWidth(), 595, 0.5);
}

TEST_F(MainWindowTest, pageSizeFromThePageMenu) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    wait(80);
    auto* s = controller->tabManager().currentSession();
    auto pageOf = [&](size_t i) { return s->getDocument()->getPage(i); };
    auto sizeIs = [&](size_t i, QSizeF size) {
        return std::abs(pageOf(i)->getWidth() - size.width()) < 0.01 &&
               std::abs(pageOf(i)->getHeight() - size.height()) < 0.01;
    };
    const size_t pages = s->getDocument()->getPageCount();
    ASSERT_GE(pages, 3u);
    const QSizeF a4(pageOf(0)->getWidth(), pageOf(0)->getHeight());
    std::vector<QSizeF> sizes;  // (the last page is a small one)
    for (size_t i = 0; i < pages; ++i) {
        sizes.emplace_back(pageOf(i)->getWidth(), pageOf(i)->getHeight());
    }
    const QStringList formats = controller->settingsModel()->property("paperFormats").toStringList();
    const int a4Index = formats.indexOf("A4"), a7 = formats.indexOf("A7");
    ASSERT_GE(a7, 0);
    ASSERT_TRUE(sizeIs(0, xqt::SettingsModel::paperSize(a4Index)));
    {
        // A stroke at the right of the page: beyond an A7 card
        auto stroke = std::make_unique<Stroke>();
        stroke->setWidth(2);
        stroke->addPoint(Point(400, 100));
        stroke->addPoint(Point(450, 120));
        std::unique_lock lock(*s->getDocument());
        pageOf(0)->getSelectedLayer()->addElement(std::move(stroke));
    }

    auto* menu = find<QObject>("pageMenu");
    ASSERT_NE(menu, nullptr);
    menu->setProperty("page", 0);
    QMetaObject::invokeMethod(menu, "open");
    until([&] { return menu->property("opened").toBool(); });
    auto* item = find<QQuickItem>("pageMenuPageSize");
    ASSERT_NE(item, nullptr);
    EXPECT_TRUE(item->isEnabled());
    click(item);
    auto* dialog = find<QObject>("pageSizeDialog");
    ASSERT_NE(dialog, nullptr);
    until([&] { return dialog->property("opened").toBool(); });
    ASSERT_TRUE(dialog->property("visible").toBool());
    EXPECT_EQ(dialog->property("scope").toInt(), 0) << "this page";
    EXPECT_EQ(dialog->property("paper").toInt(), a4Index) << "the page's own format";
    EXPECT_FALSE(dialog->property("landscape").toBool());

    auto* paper = find<QQuickItem>("pageSizePaper");
    ASSERT_NE(paper, nullptr);
    EXPECT_EQ(paper->property("count").toInt(), formats.size()) << "an A4 page: no \"Other\"";
    paper->setProperty("currentIndex", a7);
    QMetaObject::invokeMethod(paper, "activated", Q_ARG(int, a7));
    EXPECT_EQ(dialog->property("paper").toInt(), a7);
    auto* outside = find<QQuickItem>("pageSizeOutside");
    ASSERT_NE(outside, nullptr);
    until([&] { return outside->isVisible(); });
    EXPECT_TRUE(outside->isVisible()) << "the stroke would be outside the card";
    EXPECT_TRUE(outside->property("text").toString().startsWith("1 element")) << outside->property("text").toString().toStdString();
    EXPECT_FALSE(find<QQuickItem>("pageSizePdfNote")->isVisible());
    if (qEnvironmentVariableIsSet("XQT_TEST_SHOT")) {
        wait(400);
        window->grabWindow().save(qEnvironmentVariable("XQT_TEST_SHOT"));
    }
    click(find<QQuickItem>("pageSizeApply"));
    until([&] { return !dialog->property("visible").toBool(); });
    EXPECT_TRUE(sizeIs(0, xqt::SettingsModel::paperSize(a7))) << "an A7 card";
    EXPECT_TRUE(sizeIs(1, a4)) << "only this page";
    controller->undoPages();
    EXPECT_TRUE(sizeIs(0, a4)) << "one step to undo";

    // The selected pages (from the page menu on a selection), landscape
    QMetaObject::invokeMethod(dialog, "openFor", Q_ARG(QVariant, QVariant::fromValue(QVariantList{1, 2})));
    until([&] { return dialog->property("opened").toBool(); });
    EXPECT_EQ(dialog->property("scope").toInt(), 1) << "the selection";
    click(find<QQuickItem>("pageSizeLandscape"));
    EXPECT_TRUE(dialog->property("landscape").toBool());
    click(find<QQuickItem>("pageSizeApply"));
    until([&] { return !dialog->property("visible").toBool(); });
    EXPECT_TRUE(sizeIs(0, a4));
    EXPECT_TRUE(sizeIs(1, a4.transposed()));
    EXPECT_TRUE(sizeIs(2, a4.transposed()));
    controller->undoPages();

    // All pages: A5
    QMetaObject::invokeMethod(dialog, "openFor", Q_ARG(QVariant, QVariant::fromValue(QVariantList{0})));
    until([&] { return dialog->property("opened").toBool(); });
    dialog->setProperty("scope", 2);
    EXPECT_EQ(dialog->property("targets").toList().size(), static_cast<qsizetype>(pages));
    const int a5 = formats.indexOf("A5");
    paper->setProperty("currentIndex", a5);
    QMetaObject::invokeMethod(paper, "activated", Q_ARG(int, a5));
    click(find<QQuickItem>("pageSizeApply"));
    until([&] { return !dialog->property("visible").toBool(); });
    for (size_t i = 0; i < pages; ++i) {
        EXPECT_TRUE(sizeIs(i, xqt::SettingsModel::paperSize(a5))) << i;
    }
    controller->undoPages();
    for (size_t i = 0; i < pages; ++i) {
        EXPECT_TRUE(sizeIs(i, sizes[i])) << "all in one step: " << i;
    }

    // A size that is none of the formats: offered as "Other", as it is
    ASSERT_EQ(controller->applyPageSize({0}, 300, 500), 1);
    QMetaObject::invokeMethod(dialog, "openFor", Q_ARG(QVariant, QVariant::fromValue(QVariantList{0})));
    until([&] { return dialog->property("opened").toBool(); });
    EXPECT_EQ(dialog->property("paper").toInt(), -1);
    EXPECT_EQ(paper->property("count").toInt(), formats.size() + 1);
    EXPECT_EQ(paper->property("currentIndex").toInt(), formats.size());
    EXPECT_EQ(paper->property("currentText").toString(), QString::fromUtf8("Other: 106 × 176 mm"));
    EXPECT_EQ(dialog->property("info").toMap().value("pages").toInt(), 0) << "its own size: nothing to change";
    QMetaObject::invokeMethod(dialog, "reject");
}

TEST_F(MainWindowTest, rightClickOffersPasteWhereItWasClicked) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    wait(50);
    auto* pill = find<QObject>("contextPill");
    ASSERT_NE(pill, nullptr);
    EXPECT_FALSE(pill->property("visible").toBool());

    // Something to paste
    QGuiApplication::clipboard()->setText("pasted here");
    auto* canvas = find<QQuickItem>("canvas");
    const QPoint at = canvas->mapToScene(QPointF(canvas->width() / 2, canvas->height() * 0.3)).toPoint();
    QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier, at);
    until([&] { return pill->property("visible").toBool(); });
    ASSERT_TRUE(pill->property("visible").toBool()) << "the pill appears where it was clicked";

    auto elements = [&] {  // on any page and layer: the click may be on the first or the second page
        auto* s = controller->tabManager().currentSession();
        size_t count = 0;
        for (size_t p = 0; p < s->getDocument()->getPageCount(); ++p) {
            for (const Layer* layer: s->getDocument()->getPage(p)->getLayersView()) {
                count += layer->getElementsView().size();
            }
        }
        return count;
    };
    const size_t before = elements();
    QQuickItem* pasteButton = findItem("contextPaste");
    ASSERT_NE(pasteButton, nullptr);
    QMetaObject::invokeMethod(pasteButton, "clicked");  // (a click in the overlay is unreliable off screen)
    until([&] { return elements() > before; });
    EXPECT_EQ(elements(), before + 1) << "the text went onto the page";
    until([&] { return !pill->property("visible").toBool(); });
    EXPECT_FALSE(pill->property("visible").toBool());
}

TEST_F(MainWindowTest, printingAsksWhatAndWhichPages) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    wait(50);
    auto* dialog = find<QObject>("printDialog");
    ASSERT_NE(dialog, nullptr);

    // Ctrl+Shift+P asks first (printer and copies come from the system afterwards)
    key(Qt::Key_P, Qt::ControlModifier | Qt::ShiftModifier);
    until([&] { return dialog->property("visible").toBool(); });
    EXPECT_TRUE(dialog->property("visible").toBool());
    EXPECT_EQ(dialog->property("range").toString(), QString()) << "everything by default";
    QMetaObject::invokeMethod(dialog, "reject");
    until([&] { return !dialog->property("visible").toBool(); });

    // Pages chosen in the overview come as a range
    QMetaObject::invokeMethod(dialog, "openFor",
                              Q_ARG(QVariant, QVariant::fromValue(QVariantList{0, 1, 2, 4})));
    until([&] { return dialog->property("visible").toBool(); });
    EXPECT_EQ(dialog->property("range").toString(), QString("1-3,5"));
    QMetaObject::invokeMethod(dialog, "reject");
    until([&] { return !dialog->property("visible").toBool(); });

    // The whole way of the "Print" button in the page overview: the pages selected there must arrive as page
    // numbers in the dialog (they came through as "QVariant()1,QVariant()1" before).
    click(find<QQuickItem>("pageNumberButton"));
    until([&] { return find<QQuickItem>("pageGrid")->isVisible(); });
    auto* pagesModel = controller->property("pages").value<QObject*>();
    ASSERT_NE(pagesModel, nullptr);
    const QList<int> firstAndThird{0, 2};
    QMetaObject::invokeMethod(pagesModel, "selectPages", Q_ARG(QList<int>, firstAndThird));
    auto* printSelected = find<QQuickItem>("printSelectedButton");
    ASSERT_NE(printSelected, nullptr);
    until([&] { return printSelected->isVisible(); });
    click(printSelected);
    until([&] { return dialog->property("visible").toBool(); });
    EXPECT_EQ(dialog->property("range").toString(), QString("1,3")) << "the pages that were chosen";
    QMetaObject::invokeMethod(dialog, "reject");
    until([&] { return !dialog->property("visible").toBool(); });

    // Two pages next to each other: one range
    const QList<int> lastTwo{3, 4};
    QMetaObject::invokeMethod(pagesModel, "selectPages", Q_ARG(QList<int>, lastTwo));
    click(printSelected);
    until([&] { return dialog->property("visible").toBool(); });
    EXPECT_EQ(dialog->property("range").toString(), QString("4-5"));
    QMetaObject::invokeMethod(dialog, "reject");
    until([&] { return !dialog->property("visible").toBool(); });
}

TEST_F(MainWindowTest, layersInTheSidebar) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    wait(50);
    click(findItem("sidebarLayersButton"));
    auto* list = findItem("layerList");
    ASSERT_NE(list, nullptr);
    until([&] { return list->property("count").toInt() > 0; });
    EXPECT_EQ(list->property("count").toInt(), 2) << "one layer and the background";

    click(findItem("addLayerButton"));
    until([&] { return list->property("count").toInt() == 3; });
    EXPECT_EQ(list->property("count").toInt(), 3);

    // The eye of the top layer hides it
    QQuickItem* first = itemAt(list, 0);
    ASSERT_NE(first, nullptr);
    QQuickItem* eye = nullptr;
    for (auto* i: first->findChildren<QQuickItem*>()) {
        if (i->objectName() == "layerVisibleButton") {
            eye = i;
        }
    }
    ASSERT_NE(eye, nullptr);
    click(eye);
    wait(50);
    // The list makes its delegates again when the layers change, so `first` must not be used any more
    first = itemAt(list, 0);
    ASSERT_NE(first, nullptr);
    EXPECT_FALSE(first->property("layerVisible").toBool());
    click(findItem("showAllLayersButton"));
    wait(50);
    EXPECT_TRUE(itemAt(list, 0)->property("layerVisible").toBool());
}

// The menu of a page: the everyday actions are icons, so it stays small (it used to be a list of sixteen lines).
TEST_F(MainWindowTest, thePageMenuIsSmallAndWorksByIcons) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    wait(80);
    auto* menu = find<QObject>("pageMenu");
    ASSERT_NE(menu, nullptr);
    menu->setProperty("page", 2);
    QMetaObject::invokeMethod(menu, "open");
    until([&] { return menu->property("opened").toBool(); });  // (after its opening animation: then it stands still)
    ASSERT_TRUE(menu->property("visible").toBool());
    const double height = menu->property("height").toDouble();
    EXPECT_GT(height, 100) << "it is there";
    EXPECT_LT(height, 320) << "and less than half of a line for every action (sixteen of them once)";
    EXPECT_LT(menu->property("width").toDouble(), 300) << "and not wide either";
    if (qEnvironmentVariableIsSet("XQT_TEST_SHOT")) {
        wait(700);
        window->grabWindow().save(qEnvironmentVariable("XQT_TEST_SHOT"));
    }

    // The icons do the work of the lines
    auto* paste = find<QQuickItem>("pageMenuPaste");
    ASSERT_NE(paste, nullptr);
    EXPECT_FALSE(paste->isEnabled()) << "nothing copied yet";
    click(find<QQuickItem>("pageMenuCopy"));
    until([&] { return !menu->property("visible").toBool(); });
    EXPECT_EQ(controller->copiedPages(), 1) << "the page was copied and the menu closed";

    // Moving the third page up puts it before the second one, as one page change to undo
    const int pageCount = controller->pageCount();
    QMetaObject::invokeMethod(menu, "open");
    until([&] { return menu->property("opened").toBool(); });  // (after its opening animation: then it stands still)
    auto* up = find<QQuickItem>("pageMenuUp");
    ASSERT_NE(up, nullptr);
    EXPECT_TRUE(up->isEnabled());
    click(up);
    wait(80);
    EXPECT_TRUE(controller->canUndoPages()) << "the page moved";
    EXPECT_EQ(controller->pageCount(), pageCount) << "and none was lost";

    // On the first page there is nowhere to move it up to
    menu->setProperty("page", 0);
    QMetaObject::invokeMethod(menu, "open");
    until([&] { return menu->property("opened").toBool(); });  // (after its opening animation: then it stands still)
    EXPECT_FALSE(find<QQuickItem>("pageMenuUp")->isEnabled());
    QMetaObject::invokeMethod(menu, "close");
}

// Scrolling through the document moves the highlight of the current page in the sidebar; that must not make its
// thumbnails load again (they blinked: the thicker border of the current page changed the size they were drawn at).
TEST_F(MainWindowTest, sidebarThumbnailsStayWhenTheCurrentPageChanges) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    wait(100);
    auto* list = find<QQuickItem>("sidebarList");
    ASSERT_NE(list, nullptr);
    until([&] { return itemAt(list, 1) != nullptr; });
    QQuickItem* second = itemAt(list, 1);
    ASSERT_NE(second, nullptr);
    QQuickItem* image = nullptr;
    for (auto* c: second->findChildren<QQuickItem*>()) {
        if (c->objectName() == "sidebarThumbnail") {
            image = c;
        }
    }
    ASSERT_NE(image, nullptr);
    QQuickItem* frame = image->parentItem();
    ASSERT_NE(frame, nullptr);
    // (logical pixels: Qt Quick asks the provider for them times the pixel ratio, see FractionalScaleTest)
    const auto drawnAtFrameWidth = [&] {
        return image->property("sourceSize").toSize().width() == qRound(frame->width());
    };
    EXPECT_TRUE(drawnAtFrameWidth());
    controller->goToPage(1);  // the second page becomes the current one: its frame gets the thick border
    until([&] { return image->width() < frame->width() - 4; });
    ASSERT_LT(image->width(), frame->width() - 4) << "the image is narrower now (the thick border)";
    EXPECT_TRUE(drawnAtFrameWidth()) << "but it is still drawn at the width of the frame: not drawn again";
    controller->goToPage(0);
    until([&] { return image->width() > frame->width() - 4; });
    EXPECT_TRUE(drawnAtFrameWidth());
}

// Flying through the sidebar shows every page at once as its sketch (drawn in advance); the sharp thumbnails are
// asked for when it slows down.
TEST_F(MainWindowTest, sidebarPagesShowTheirSketchAndGetSharpWhenTheListSlowsDown) {
    auto& sketches = xqt::PageSketches::instance();
    sketches.setDelays(0, 0);
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    until([&] { return sketches.idle(); }, 10000);
    auto* list = find<QQuickItem>("sidebarList");
    ASSERT_NE(list, nullptr);
    auto parts = [](QQuickItem* entry) {
        std::pair<QQuickItem*, QQuickItem*> p{nullptr, nullptr};  // sketch, sharp
        for (auto* c: entry->findChildren<QQuickItem*>()) {
            if (c->objectName() == "pageSketch") {
                p.first = c;
            } else if (c->objectName() == "pageSharp") {
                p.second = c;
            }
        }
        return p;
    };
    until([&] { return itemAt(list, 0) != nullptr; });
    auto [sketch, sharp] = parts(itemAt(list, 0));
    ASSERT_NE(sketch, nullptr);
    ASSERT_NE(sharp, nullptr);
    until([&] { return sketch->property("source").toUrl().toString().startsWith("image://sketch/"); });
    EXPECT_TRUE(sketch->property("source").toUrl().toString().startsWith("image://sketch/"));
    until([&] { return sharp->property("source").toUrl().toString().startsWith("image://thumbnail/"); });
    EXPECT_TRUE(sharp->property("source").toUrl().toString().startsWith("image://thumbnail/"));

    // Racing to the end: the pages that come into view have their sketch only
    auto* race = list->property("race").value<QObject*>();
    ASSERT_NE(race, nullptr);
    // The test says when the list races, not the speed of this machine: the watch neither looks at the moves (on
    // its way to the end the list moves more than once, and a small move a moment after the jump is no race) nor
    // calms down 150 ms after the last one (a test slowed down by load takes longer)
    race->property("moves").value<QObject*>()->setProperty("enabled", false);
    race->property("calm").value<QObject*>()->setProperty("interval", 60000);
    race->setProperty("racing", true);
    const int last = controller->pageCount() - 1;
    QMetaObject::invokeMethod(list, "positionViewAtIndex", Q_ARG(int, last), Q_ARG(int, 2 /* ListView.End */));
    until([&] { return itemAt(list, last) != nullptr; });
    auto [lastSketch, lastSharp] = parts(itemAt(list, last));
    ASSERT_NE(lastSketch, nullptr);
    EXPECT_TRUE(lastSketch->property("source").toUrl().toString().startsWith("image://sketch/"));
    EXPECT_TRUE(lastSharp->property("source").toUrl().isEmpty()) << "no sharp one while racing";
    race->setProperty("racing", false);
    EXPECT_TRUE(lastSharp->property("source").toUrl().toString().startsWith("image://thumbnail/")) << "slowed down";
    sketches.setDelays(400, 1500);
}

// A page that is not rendered yet shows its preview (drawn in advance) on the canvas, not a white page.
TEST_F(MainWindowTest, theCanvasShowsThePreviewUntilThePageIsRendered) {
    auto& sketches = xqt::PageSketches::instance();
    sketches.setDelays(0, 0);
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    until([&] { return sketches.idle(); }, 10000);
    auto* canvas = findItem("canvas");
    ASSERT_NE(canvas, nullptr);
    xqt::CanvasView* view = controller->tabManager().currentView();
    const size_t target = 6;
    until([&] { return !view->standIn(target).isNull(); }, 10000);
    ASSERT_FALSE(view->standIn(target).isNull()) << "page 7 has its preview";
    auto* render = controller->context().getRenderService();
    // Nothing is being rendered (page 7 in advance, landing after its buffer is gone, would show the page itself)
    render->waitForIdle();
    render->blockRerenderZoom(std::chrono::milliseconds(60000));  // (as if rendering took long)
    view->getPage(target)->deleteViewBuffer();
    controller->goToPage(static_cast<int>(target));
    int shown = 0;
    until([&] {
        QMetaObject::invokeMethod(canvas, "standInsShown", Q_RETURN_ARG(int, shown));
        return shown > 0;
    }, 10000);
    EXPECT_GE(shown, 1) << "the preview instead of a white page";
    render->blockRerenderZoom(std::chrono::milliseconds(0));
    until([&] { return view->getPage(target)->bufferInfo().valid; }, 10000);
    ASSERT_TRUE(view->getPage(target)->bufferInfo().valid);
    until([&] {
        QMetaObject::invokeMethod(canvas, "standInsShown", Q_RETURN_ARG(int, shown));
        return shown == 0;
    }, 10000);
    EXPECT_EQ(shown, 0) << "rendered: the page itself";
    sketches.setDelays(400, 1500);
}

// Scrolling fast must not compose and upload whole pages in one frame (that froze the canvas): only the tiles in
// view, a few per frame, with the page's preview under what is not composed yet.
TEST_F(MainWindowTest, fastScrollingComposesFewTilesPerFrameAndShowsPreviews) {
    auto& sketches = xqt::PageSketches::instance();
    sketches.setDelays(0, 0);
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    until([&] { return sketches.idle(); }, 10000);
    xqt::CanvasView* view = controller->tabManager().currentView();
    xqt::CanvasMemory::instance().planNow();
    until([&] { return view->getPage(view->pageCount() - 1)->bufferInfo().valid; }, 10000);
    auto* canvas = findItem("canvas");
    ASSERT_NE(canvas, nullptr);
    // Zoomed in, a page is many tiles (as on a big screen)
    view->getViewController().setZoom(3.0, QPointF(100, 100));
    wait(400);  // (renders wait until the zoom is stable)
    xqt::CanvasMemory::instance().planNow();
    until(
            [&] {
                for (size_t p = 0; p < view->pageCount(); ++p) {
                    if (view->getPage(p)->bufferInfo().zoom != 3.0) {
                        return false;
                    }
                }
                return true;
            },
            20000);
    ASSERT_DOUBLE_EQ(view->getPage(view->pageCount() - 1)->bufferInfo().zoom, 3.0);
    wait(100);
    QMetaObject::invokeMethod(canvas, "forgetTileCount");

    int previews = 0, tiles = 0;
    for (int page = 1; page < controller->pageCount(); ++page) {  // (as if the scroll bar were dragged)
        controller->goToPage(page);
        wait(16);
    }
    QMetaObject::invokeMethod(canvas, "mostTilesInAFrame", Q_RETURN_ARG(int, tiles));
    QMetaObject::invokeMethod(canvas, "framesWithStandIns", Q_RETURN_ARG(int, previews));
    EXPECT_LE(tiles, 64) << "never a whole page (about 120 tiles) at once";
    EXPECT_GT(previews, 0) << "the pages scrolled past show their preview while their tiles are missing";
    sketches.setDelays(400, 1500);
}

TEST_F(MainWindowTest, pagesAreAppendedFromTheSidebar) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    wait(50);
    const int before = controller->pageCount();
    auto* sidebarList = find<QQuickItem>("sidebarList");
    ASSERT_NE(sidebarList, nullptr);
    QMetaObject::invokeMethod(sidebarList, "positionViewAtEnd");
    until([&] { return findItem("appendButton") != nullptr; });

    click(findItem("appendMore"));
    click(findItem("appendMore"));  // three pages
    click(findItem("appendButton"));
    wait(80);
    EXPECT_EQ(controller->pageCount(), before + 3);
    controller->undoPages();  // one step for all of them
    wait(50);
    EXPECT_EQ(controller->pageCount(), before);
}

TEST_F(MainWindowTest, aPressOnTheCanvasClosesAnOpenMenu) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    wait(50);
    auto* layoutButton = find<QQuickItem>("layoutButton");
    ASSERT_NE(layoutButton, nullptr);
    const QPoint at =
            layoutButton->mapToScene(QPointF(layoutButton->width() / 2, layoutButton->height() / 2)).toPoint();
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, at);
    wait(1000);  // press and hold
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, at);
    auto* menu = find<QObject>("layoutMenu");
    ASSERT_NE(menu, nullptr);
    until([&] { return menu->property("visible").toBool(); });
    ASSERT_TRUE(menu->property("visible").toBool());

    auto elements = [&] {
        auto* s = controller->tabManager().currentSession();
        return s->getDocument()->getPage(0)->getSelectedLayer()->getElements().size();
    };
    const size_t before = elements();
    click(find<QQuickItem>("canvas"));  // a menu without a close button: touching the page closes it
    until([&] { return !menu->property("visible").toBool(); });
    EXPECT_FALSE(menu->property("visible").toBool());
    EXPECT_EQ(elements(), before) << "that press must not draw";
}

// A sticky note is a tool of the toolbox (its entry: a tap places a note in its color)
TEST_F(MainWindowTest, theToolboxHasAStickyNote) {
    window->resize(1920, 1200);  // (every tool of the rail on its own)
    const QString sticky = toolEntryId("sticky");
    ASSERT_FALSE(sticky.isEmpty());
    QQuickItem* button = nullptr;
    until([&] { return (button = toolEntry(sticky)) && button->isVisible(); });
    ASSERT_NE(button, nullptr);
    ASSERT_TRUE(button->isVisible());
    EXPECT_FALSE(controller->edit().noteSelected());
    click(button);
    until([&] { return controller->edit().noteSelected(); });
    EXPECT_TRUE(controller->edit().noteSelected()) << "a note is placed and selected";
}

TEST_F(MainWindowTest, theStickyNoteButtonPlacesANoteWithItsPill) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    wait(50);
    window->resize(1920, 1200);  // (the toolbox's sticky note in sight)
    wait(100);
    const QString sticky = toolEntryId("sticky");
    QQuickItem* item = nullptr;
    until([&] { return (item = toolEntry(sticky)) && item->isVisible(); });
    ASSERT_NE(item, nullptr);
    click(item);
    until([&] { return controller->edit().noteSelected(); });
    ASSERT_TRUE(controller->edit().noteSelected()) << "the new note is selected";
    EXPECT_EQ(controller->tool(), QStringLiteral("selectRect")) << "to be moved and resized right away";

    // Its pill: colors, cover, delete
    auto* pill = find<QQuickItem>("notePill");
    ASSERT_NE(pill, nullptr);
    until([&] { return pill->isVisible(); });
    EXPECT_TRUE(pill->isVisible());
    click(findItem("noteColor2"));
    EXPECT_EQ(controller->edit().noteColor(), controller->stickyNoteColors()[2].value<QColor>());
    auto* cover = find<QQuickItem>("noteCoverButton");
    click(cover);
    EXPECT_TRUE(controller->edit().noteCovers());
    EXPECT_TRUE(cover->property("checked").toBool());
    if (qEnvironmentVariableIsSet("XQT_TEST_SHOT")) {
        nextFrame();
        window->grabWindow().save(qEnvironmentVariable("XQT_TEST_SHOT"));
    }

    // The page pill hides and shows the notes of the page
    auto* pageNotes = find<QQuickItem>("pageNotesButton");
    ASSERT_NE(pageNotes, nullptr);
    until([&] { return pageNotes->isVisible(); });
    EXPECT_TRUE(pageNotes->isVisible()) << "a page with notes";
    click(pageNotes);
    EXPECT_TRUE(controller->pageNotesHidden());
    EXPECT_FALSE(controller->edit().noteSelected()) << "a hidden note is not selected";
    click(pageNotes);
    EXPECT_FALSE(controller->pageNotesHidden());

    // Deleted (and back with undo)
    controller->undo();  // (the cover)
    controller->undo();  // (the color)
    controller->undo();  // (the note)
    EXPECT_FALSE(controller->pageHasNotes());
    until([&] { return !pageNotes->isVisible(); });
    EXPECT_FALSE(pageNotes->isVisible());
    controller->redo();
    EXPECT_TRUE(controller->pageHasNotes());
}

// qt/sticky-containers: the note's pill writes the note's Markdown text ("Text": on the page, with the formatting bar)
// and puts an image on the note ("Image…": the window's file dialog, then insertImage)
TEST_F(MainWindowTest, theNotePillWritesTheNotesTextAndPutsAnImageOnIt) {
    xqt::CanvasView* view = controller->tabManager().currentView();
    ASSERT_NE(view, nullptr);
    ASSERT_TRUE(controller->insertStickyNote());
    auto* pill = find<QQuickItem>("notePill");
    ASSERT_NE(pill, nullptr);
    until([&] { return pill->isVisible(); });
    auto* textButton = find<QQuickItem>("noteTextButton");
    auto* imageButton = find<QQuickItem>("noteImageButton");
    ASSERT_NE(textButton, nullptr);
    ASSERT_NE(imageButton, nullptr);
    EXPECT_TRUE(imageButton->isEnabled());
    Layer* note = view->notes().selectedLayer();
    ASSERT_NE(note, nullptr);

    click(textButton);
    until([&] { return view->getMarkdownEditor() != nullptr; });
    ASSERT_NE(view->getMarkdownEditor(), nullptr);
    EXPECT_TRUE(controller->markdownOnPage()) << "written on the page, with the formatting bar";
    EXPECT_FALSE(controller->edit().noteSelected());
    type("Hello");
    EXPECT_EQ(view->getMarkdownEditor()->text(), "Hello");
    if (qEnvironmentVariableIsSet("XQT_TEST_SHOT")) {
        // (a longer text for the picture: it goes on below the note, which says so at its bottom right)
        type(" **world**, this is a note with a text that is longer than the note is high, so it goes on below it.\r"
             "- one\rtwo\rthree\rfour\rfive\rsix\rseven\reight\rnine\rten\releven\rtwelve\rthirteen\rfourteen\rfifteen");
        controller->endMarkdownOnPage();
        nextFrame();
        window->grabWindow().save(qEnvironmentVariable("XQT_TEST_SHOT"));
        return;
    }
    // Written on below the note's bottom (clipped there): a hint says so, until it is done
    auto* hint = find<QQuickItem>("noteTextHint");
    ASSERT_NE(hint, nullptr);
    EXPECT_FALSE(hint->isVisible());
    type("\r2\r3\r4\r5\r6\r7\r8\r9\r10\r11\r12\r13\r14");
    until([&] { return hint->isVisible(); });
    EXPECT_TRUE(hint->isVisible()) << "the cursor is below the note";
    const QRectF noteShown = view->noteTextHintBox();
    const QPointF hintAt = hint->mapToItem(find<QQuickItem>("canvas"), QPointF(0, 0));
    EXPECT_GT(hintAt.y(), noteShown.bottom()) << "below the note";
    controller->endMarkdownOnPage();
    until([&] { return !hint->isVisible(); });
    EXPECT_FALSE(hint->isVisible());
    ASSERT_NE(xqt::sticky::textOf(*note), nullptr);
    EXPECT_EQ(xqt::sticky::textOf(*note)->getText().rfind("Hello  \n2", 0), 0u);  // (Enter: a line break)
    EXPECT_TRUE(xqt::sticky::textOf(*note)->isMarkdown());

    // The image chosen in the dialog goes onto the selected note
    QTemporaryDir tmp;
    QImage picture(120, 90, QImage::Format_RGB32);
    picture.fill(Qt::darkBlue);
    ASSERT_TRUE(picture.save(tmp.filePath("picture.png")));
    view->notes().select(*view->getPage(0), note);
    const size_t before = note->getElementsView().size();
    ASSERT_TRUE(controller->edit().insertImage(QUrl::fromLocalFile(tmp.filePath("picture.png"))));
    controller->clearSelection();
    ASSERT_EQ(note->getElementsView().size(), before + 1);
    EXPECT_EQ(note->getElementsView().back()->getType(), ELEMENT_IMAGE);
}

// Sticky notes on the clipboard (qt/sticky-clipboard): the pill's Copy and Cut, and a note moved from the first page
// to the third with Ctrl+X, going there, Ctrl+V.
TEST_F(MainWindowTest, aStickyNoteIsMovedToAnotherPageByCutAndPaste) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    wait(50);
    auto* s = controller->tabManager().currentSession();
    ASSERT_GE(s->getDocument()->getPageCount(), 3u);
    auto notesOn = [&](size_t page) {
        std::vector<Layer*> notes;
        std::shared_lock lock(*s->getDocument());
        for (Layer* l: s->getDocument()->getPage(page)->getLayers()) {
            if (xqt::sticky::isNote(*l)) {
                notes.push_back(l);
            }
        }
        return notes;
    };
    auto clipboardHasNote = [] {
        const QMimeData* mime = QGuiApplication::clipboard()->mimeData();
        return mime && mime->hasFormat(xqt::sticky::CLIPBOARD_MIME);
    };
    ASSERT_TRUE(controller->insertStickyNote());
    until([&] { return controller->edit().noteSelected(); });
    auto* pill = find<QQuickItem>("notePill");
    ASSERT_NE(pill, nullptr);
    until([&] { return pill->isVisible(); });
    ASSERT_EQ(notesOn(0).size(), 1u);
    const auto look = *xqt::sticky::lookOf(*notesOn(0).front());

    // The pill's Copy: the note onto the clipboard, still selected
    QGuiApplication::clipboard()->clear();
    click(findItem("noteCopy"));
    EXPECT_TRUE(clipboardHasNote());
    EXPECT_TRUE(controller->edit().noteSelected());
    EXPECT_EQ(notesOn(0).size(), 1u);

    // Ctrl+X: off its page; on the third page Ctrl+V puts it there, at the same place, selected
    QGuiApplication::clipboard()->clear();
    key(Qt::Key_X, Qt::ControlModifier);
    EXPECT_TRUE(clipboardHasNote());
    EXPECT_EQ(notesOn(0).size(), 0u);
    EXPECT_FALSE(controller->edit().noteSelected());
    controller->goToPage(2);
    until([&] { return s->getCurrentPageNo() == 2; });
    ASSERT_EQ(s->getCurrentPageNo(), 2u);
    key(Qt::Key_V, Qt::ControlModifier);
    ASSERT_EQ(notesOn(2).size(), 1u);
    EXPECT_EQ(*xqt::sticky::lookOf(*notesOn(2).front()), look);
    EXPECT_TRUE(controller->edit().noteSelected());
    until([&] { return pill->isVisible(); });
    EXPECT_TRUE(pill->isVisible()) << "its pill, at the pasted note";

    // The pill's Cut: gone again, one undo step brings it back
    click(findItem("noteCut"));
    EXPECT_EQ(notesOn(2).size(), 0u);
    EXPECT_FALSE(controller->edit().noteSelected());
    controller->undo();
    EXPECT_EQ(notesOn(2).size(), 1u);
    controller->undo();  // (the paste)
    EXPECT_EQ(notesOn(2).size(), 0u);
    controller->undo();  // (the cut)
    EXPECT_EQ(notesOn(0).size(), 1u);

    // In the page sidebar (a page clicked there has the keys): Ctrl+V pastes the copied note onto that page, and
    // with the note selected Ctrl+C / Ctrl+X take the note, not the pages
    auto* list = find<QQuickItem>("sidebarList");
    ASSERT_NE(list, nullptr);
    const int pages = controller->pageCount();
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centerOf(itemAt(list, 1)));
    until([&] { return s->getCurrentPageNo() == 1; });
    ASSERT_TRUE(clipboardHasNote());
    key(Qt::Key_V, Qt::ControlModifier);
    EXPECT_EQ(notesOn(1).size(), 1u) << "the note pasted onto the page clicked";
    EXPECT_EQ(controller->pageCount(), pages) << "no pages pasted";
    ASSERT_TRUE(controller->edit().noteSelected());
    key(Qt::Key_C, Qt::ControlModifier);
    EXPECT_EQ(controller->copiedPages(), 0) << "the note copied, not the page";
    key(Qt::Key_X, Qt::ControlModifier);
    EXPECT_EQ(notesOn(1).size(), 0u) << "the note cut";
    EXPECT_EQ(controller->pageCount(), pages) << "not the page";
}

// Several sticky notes selected together (qt/sticky-select): the selection's pill (not the note's), its Copy and
// Delete; in the page sidebar Ctrl+V pastes them onto the page clicked, Ctrl+X cuts them (not the pages).
TEST_F(MainWindowTest, severalStickyNotesSelectedTogetherHaveTheSelectionsPill) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    wait(50);
    auto* s = controller->tabManager().currentSession();
    xqt::CanvasView* view = controller->tabManager().currentView();
    ASSERT_NE(view, nullptr);
    auto notesOn = [&](size_t page) {
        std::vector<Layer*> notes;
        std::shared_lock lock(*s->getDocument());
        for (Layer* l: s->getDocument()->getPage(page)->getLayers()) {
            if (xqt::sticky::isNote(*l)) {
                notes.push_back(l);
            }
        }
        return notes;
    };
    ASSERT_TRUE(controller->insertStickyNote());
    ASSERT_TRUE(controller->insertStickyNote());
    ASSERT_EQ(notesOn(0).size(), 2u);
    view->selectTogether(*view->getPage(0), notesOn(0), {});
    auto* selectionPill = find<QQuickItem>("selectionBar");
    auto* notePill = find<QQuickItem>("notePill");
    ASSERT_NE(selectionPill, nullptr);
    ASSERT_NE(notePill, nullptr);
    until([&] { return selectionPill->isVisible(); });
    EXPECT_TRUE(selectionPill->isVisible()) << "the selection's pill: copy, cut, delete";
    EXPECT_FALSE(notePill->isVisible()) << "no note's pill for several notes";
    EXPECT_TRUE(controller->notesSelectedTogether());

    QGuiApplication::clipboard()->clear();
    click(findItem("selectionCopy"));
    ASSERT_TRUE(QGuiApplication::clipboard()->mimeData()->hasFormat(xqt::sticky::GROUP_CLIPBOARD_MIME));
    click(findItem("selectionDelete"));
    EXPECT_EQ(notesOn(0).size(), 0u);
    until([&] { return !selectionPill->isVisible(); });
    controller->undo();
    EXPECT_EQ(notesOn(0).size(), 2u) << "one undo step";

    // The sidebar has the keys: Ctrl+V pastes both onto the page clicked (not pages)
    auto* list = find<QQuickItem>("sidebarList");
    ASSERT_NE(list, nullptr);
    const int pages = controller->pageCount();
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centerOf(itemAt(list, 1)));
    until([&] { return s->getCurrentPageNo() == 1; });
    key(Qt::Key_V, Qt::ControlModifier);
    EXPECT_EQ(notesOn(1).size(), 2u) << "both notes pasted onto the page clicked";
    EXPECT_EQ(controller->pageCount(), pages) << "no pages pasted";
    ASSERT_TRUE(controller->notesSelectedTogether());
    key(Qt::Key_X, Qt::ControlModifier);
    EXPECT_EQ(notesOn(1).size(), 0u) << "both cut, not the page";
    EXPECT_EQ(controller->pageCount(), pages);
}

// qt/touch-multiselect: "Select more" in the pills of a selection (with the rectangle or lasso), highlighted while on,
// and the count of what is selected
TEST_F(MainWindowTest, thePillsOfASelectionOfferSelectMoreAndCountWhatIsSelected) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    wait(50);
    auto* s = controller->tabManager().currentSession();
    xqt::CanvasView* view = controller->tabManager().currentView();
    ASSERT_NE(view, nullptr);
    ASSERT_TRUE(controller->insertStickyNote());
    ASSERT_TRUE(controller->insertStickyNote());
    std::vector<Layer*> notes;
    {
        std::shared_lock lock(*s->getDocument());
        for (Layer* l: s->getDocument()->getPage(0)->getLayers()) {
            if (xqt::sticky::isNote(*l)) {
                notes.push_back(l);
            }
        }
    }
    ASSERT_EQ(notes.size(), 2u);
    // (side by side)
    for (size_t i = 0; i < notes.size(); ++i) {
        const auto look = *xqt::sticky::lookOf(*notes[i]);
        auto to = look;
        to.rect = {60.0 + 200.0 * static_cast<double>(i), 80, 120, 90};
        xqt::sticky::changeLook(*s->getDocument(), s->getDocument()->getPage(0), *notes[i], look, to);
    }
    controller->selectTool("selectRect");
    view->selectTogether(*view->getPage(0), {notes[0]}, {});
    auto* notePill = find<QQuickItem>("notePill");
    auto* selectionPill = find<QQuickItem>("selectionBar");
    ASSERT_NE(notePill, nullptr);
    ASSERT_NE(selectionPill, nullptr);
    until([&] { return notePill->isVisible(); });

    // One note, the rectangle tool: its pill offers it (not highlighted), without a count
    auto* noteMore = findItem("noteSelectMore");
    ASSERT_NE(noteMore, nullptr);
    EXPECT_TRUE(noteMore->isVisible());
    EXPECT_FALSE(noteMore->property("checked").toBool());
    EXPECT_FALSE(findItem("noteCount")->isVisible());
    controller->selectTool("selectObject");
    wait(20);
    EXPECT_FALSE(noteMore->isVisible()) << "only with the rectangle or the lasso";
    controller->selectTool("selectRegion");
    wait(20);
    EXPECT_TRUE(noteMore->isVisible());

    // On: highlighted, the count (one)
    click(noteMore);
    EXPECT_TRUE(controller->edit().selectingMore());
    EXPECT_TRUE(noteMore->property("checked").toBool());
    EXPECT_TRUE(findItem("noteCount")->isVisible());
    EXPECT_EQ(findItem("noteCount")->property("text").toString(), "1");

    // A tap on the other note: both, the selection's pill with the count and select more still on
    ASSERT_TRUE(view->toggleAt(*view->getPage(0), 320, 120));
    until([&] { return selectionPill->isVisible(); });
    EXPECT_FALSE(notePill->isVisible());
    auto* more = findItem("selectionMore");
    auto* count = findItem("selectionCount");
    ASSERT_NE(more, nullptr);
    ASSERT_NE(count, nullptr);
    EXPECT_TRUE(more->isVisible());
    EXPECT_TRUE(more->property("checked").toBool());
    EXPECT_TRUE(count->isVisible());
    EXPECT_EQ(count->property("text").toString(), "2");

    // Tapped again: off (the selection stays)
    click(more);
    EXPECT_FALSE(controller->edit().selectingMore());
    EXPECT_FALSE(more->property("checked").toBool());
    EXPECT_TRUE(selectionPill->isVisible());
    EXPECT_EQ(count->property("text").toString(), "2");
    click(more);
    EXPECT_TRUE(more->property("checked").toBool());

    // Another tool: it ends; a tool that is no select tool ends the selection too
    controller->selectTool("selectRect");
    wait(20);
    EXPECT_FALSE(controller->edit().selectingMore());
    EXPECT_FALSE(more->property("checked").toBool());
    controller->selectTool("pen");
    until([&] { return !selectionPill->isVisible(); });
    EXPECT_FALSE(selectionPill->isVisible());
    EXPECT_FALSE(notePill->isVisible());
}

// Groups (qt/docs/features/groups.md): the selection's pill shows Group for loose elements and Ungroup (in its place)
// for one group, both for a group with loose elements; Ctrl+G and Ctrl+Shift+G do the same, one undo step each
TEST_F(MainWindowTest, theSelectionsPillGroupsAndUngroups) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    wait(50);
    auto* s = controller->tabManager().currentSession();
    xqt::CanvasView* view = controller->tabManager().currentView();
    ASSERT_NE(view, nullptr);
    std::vector<Element*> strokes;
    {
        std::unique_lock lock(*s->getDocument());
        Layer* layer = s->getDocument()->getPage(0)->getSelectedLayer();
        for (int i = 0; i < 3; ++i) {
            auto st = std::make_unique<Stroke>();
            st->setWidth(2);
            st->addPoint(Point(100, 100 + 40 * i));
            st->addPoint(Point(200, 100 + 40 * i));
            strokes.push_back(st.get());
            layer->addElement(std::move(st));
        }
    }
    s->getUndoRedoHandler()->clearContents();
    controller->selectAllOnPage();
    auto* selectionPill = find<QQuickItem>("selectionBar");
    ASSERT_NE(selectionPill, nullptr);
    until([&] { return selectionPill->isVisible(); });
    auto* group = findItem("selectionGroup");
    auto* ungroup = findItem("selectionUngroup");
    ASSERT_NE(group, nullptr);
    ASSERT_NE(ungroup, nullptr);
    ASSERT_NE(view->getSelection(), nullptr);
    ASSERT_GE(view->getSelection()->getElementsView().size(), 3u);
    EXPECT_TRUE(group->isVisible());
    EXPECT_FALSE(ungroup->isVisible()) << "nothing grouped yet";

    click(group);
    until([&] { return ungroup->isVisible(); });
    EXPECT_FALSE(group->isVisible()) << "one group: Ungroup in its place";
    EXPECT_TRUE(controller->edit().canUngroup());
    EXPECT_NE(strokes[0]->getGroup(), 0u);
    EXPECT_EQ(strokes[0]->getGroup(), strokes[2]->getGroup());

    key(Qt::Key_G, Qt::ControlModifier | Qt::ShiftModifier);
    until([&] { return group->isVisible(); });
    EXPECT_FALSE(ungroup->isVisible());
    EXPECT_EQ(strokes[0]->getGroup(), 0u);

    key(Qt::Key_G, Qt::ControlModifier);
    until([&] { return ungroup->isVisible(); });
    EXPECT_NE(strokes[1]->getGroup(), 0u);
    controller->clearSelection();
    controller->undo();
    EXPECT_EQ(strokes[1]->getGroup(), 0u) << "one undo step each";
    controller->undo();
    EXPECT_NE(strokes[1]->getGroup(), 0u);
}

// The setsquare and the compass share a cycling button (qt/docs/features/adaptive-layout.md, "Cycling buttons"): a tap
// puts the setsquare on the page, the next tap the compass instead; the geometry pill's × takes it away.
TEST_F(MainWindowTest, theGeometryButtonPutsTheSetsquareOnThePage) {
    qobject_cast<xqt::SettingsModel*>(controller->settingsModel())->set("toolVariants", "");  // (the setsquare first)
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    wait(50);
    window->resize(1920, 1200);  // (the button in sight: every fixed tool of the toolbox on its own)
    wait(100);
    auto* item = find<QQuickItem>("geometryButton");
    ASSERT_NE(item, nullptr);
    until([&] { return item->isVisible(); });
    EXPECT_FALSE(item->property("checked").toBool());
    click(item);
    until([&] { return controller->geometryTool() == QStringLiteral("setsquare"); });
    EXPECT_EQ(controller->geometryTool(), QStringLiteral("setsquare"));
    EXPECT_TRUE(item->property("checked").toBool()) << "the button shows that it is out";

    // Its pill: the tool can be put aside and brought back, and turned in steps of 15 degrees
    auto* pill = find<QQuickItem>("geometryPill");
    ASSERT_NE(pill, nullptr);
    until([&] { return pill->isVisible(); });
    EXPECT_TRUE(pill->isVisible()) << "the pill comes with the tool";
    auto* steps = find<QQuickItem>("geometrySteps");
    ASSERT_NE(steps, nullptr);
    click(steps);
    EXPECT_TRUE(controller->geometryAngleSteps());
    EXPECT_TRUE(steps->property("checked").toBool());
    // The button shows the setting also when it changes elsewhere (another tab has its own setsquare)
    controller->setGeometryAngleSteps(false);
    EXPECT_FALSE(steps->property("checked").toBool()) << "it follows the setting after it was tapped";
    click(steps);
    EXPECT_TRUE(controller->geometryAngleSteps());
    EXPECT_TRUE(steps->property("checked").toBool());
    const double wide = pill->width();
    click(find<QQuickItem>("geometryToggle"));
    EXPECT_TRUE(controller->geometryMinimized()) << "put aside";
    EXPECT_EQ(controller->geometryTool(), QStringLiteral("setsquare")) << "but still switched on";
    EXPECT_TRUE(pill->isVisible()) << "the pill stays";
    until([&] { return pill->width() < wide; });
    EXPECT_LT(pill->width(), wide) << "small, only the icon";
    EXPECT_FALSE(steps->isVisible());
    click(find<QQuickItem>("geometryToggle"));
    EXPECT_FALSE(controller->geometryMinimized()) << "back again";
    EXPECT_TRUE(controller->geometryAngleSteps()) << "with its steps";
    click(find<QQuickItem>("geometryHold"));
    EXPECT_FALSE(controller->geometryHeldToStroke()) << "a page without ink: nothing to hold on to";

    // Its marks, every centimetre or every half
    auto elements = [&] {
        return controller->tabManager().currentSession()->getDocument()->getPage(0)->getSelectedLayer()
                ->getElements().size();
    };
    const size_t before = elements();
    click(find<QQuickItem>("geometryMarks"));
    EXPECT_EQ(elements(), before + 17) << "a mark every centimetre along the edge";
    click(find<QQuickItem>("geometryMarkSpacing"));
    EXPECT_DOUBLE_EQ(controller->geometryMarkSpacing(), 0.5);
    click(find<QQuickItem>("geometryMarks"));
    EXPECT_EQ(elements(), before + 17 + 33) << "and every half centimetre";
    if (qEnvironmentVariableIsSet("XQT_TEST_SHOT")) {
        auto* v = qobject_cast<xqt::CanvasView*>(find<QQuickItem>("canvas")->property("view").value<QObject*>());
        v->getViewController().panBy(QPointF(0, -420));
        wait(1500);  // (the software renderer is slow)
        window->grabWindow().save(qEnvironmentVariable("XQT_TEST_SHOT"));
    }

    // The compass instead (the next tap), then away again (the pill's ×)
    click(item);
    EXPECT_EQ(controller->geometryTool(), QStringLiteral("compass")) << "the next tap: the compass";
    EXPECT_EQ(item->property("iconName").toString(), QStringLiteral("xopp-compass"));
    auto* close = find<QQuickItem>("geometryClose");
    ASSERT_NE(close, nullptr);
    click(close);
    EXPECT_TRUE(controller->geometryTool().isEmpty());
    until([&] { return !pill->isVisible(); });
    EXPECT_FALSE(pill->isVisible()) << "the × takes tool and pill away";
    EXPECT_FALSE(item->property("checked").toBool());
    click(item);
    EXPECT_EQ(controller->geometryTool(), QStringLiteral("compass")) << "back with the one used last";
    controller->toggleGeometryTool("");
}

// The curtain (qt/docs/features/curtain.md): B puts it out and takes it away; the setsquare button's list and ⋮ → View
// have it too; Esc hides its handles (before it leaves full screen); its pill switches to the spotlight (Shift+B too)
// and its × takes it away. Each tab has its own.
TEST_F(MainWindowTest, theCurtainComesWithBAndTheSetsquaresList) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    wait(50);
    window->resize(1920, 1200);  // (the setsquare button in sight: a fixed tool of the toolbox)
    wait(100);
    EXPECT_TRUE(controller->curtain().isEmpty());
    key(Qt::Key_B);
    until([&] { return controller->curtain() == QStringLiteral("curtain"); });
    ASSERT_EQ(controller->curtain(), QStringLiteral("curtain"));
    EXPECT_TRUE(controller->curtainHandles()) << "put out with its handles";
    EXPECT_TRUE(controller->geometryTool().isEmpty()) << "not the setsquare";
    auto* pill = find<QQuickItem>("curtainPill");
    ASSERT_NE(pill, nullptr);
    until([&] { return pill->isVisible(); });
    EXPECT_TRUE(pill->isVisible());

    // Esc: the handles go, the curtain stays (and the window stays in full screen)
    window->setProperty("fullScreenMode", true);
    wait(100);
    key(Qt::Key_Escape);
    EXPECT_FALSE(controller->curtainHandles());
    EXPECT_EQ(controller->curtain(), QStringLiteral("curtain"));
    EXPECT_TRUE(window->property("fullScreenMode").toBool()) << "the first Esc is the curtain's";
    window->setProperty("fullScreenMode", false);
    wait(100);
    click(find<QQuickItem>("curtainHandles"));
    EXPECT_TRUE(controller->curtainHandles()) << "the pill shows them again";

    key(Qt::Key_B);
    until([&] { return controller->curtain().isEmpty(); });
    EXPECT_TRUE(controller->curtain().isEmpty()) << "B again: away";
    until([&] { return !pill->isVisible(); });
    EXPECT_FALSE(pill->isVisible());

    // The setsquare button's list: the curtain, beside the setsquare and the compass
    auto* button = find<QQuickItem>("geometryButton");
    ASSERT_NE(button, nullptr);
    auto* variants = find<QObject>("geometryButtonVariants");
    ASSERT_NE(variants, nullptr);
    QMetaObject::invokeMethod(button, "pressAndHold");
    until([&] { return variants->property("visible").toBool(); });
    QObject* entry = entryOf(variants, "variant_curtain");
    ASSERT_NE(entry, nullptr);
    QMetaObject::invokeMethod(entry, "triggered");
    until([&] { return controller->curtain() == QStringLiteral("curtain"); });
    EXPECT_EQ(controller->curtain(), QStringLiteral("curtain"));
    EXPECT_TRUE(controller->geometryTool().isEmpty()) << "the setsquare stays where it is";
    EXPECT_FALSE(button->property("checked").toBool()) << "the button is the setsquare's";
    until([&] { return !variants->property("visible").toBool(); });

    // A tab of its own: no curtain there; back, it is still out
    const int first = controller->currentTab();
    controller->newDocument();
    wait(100);
    ASSERT_NE(controller->currentTab(), first);
    EXPECT_TRUE(controller->curtain().isEmpty()) << "another tab, its own curtain";
    controller->setCurrentTab(first);
    wait(100);
    EXPECT_EQ(controller->curtain(), QStringLiteral("curtain")) << "back: still out";

    // The spotlight instead: the pill's second button, Shift+B, and back
    click(find<QQuickItem>("curtainShape"));
    EXPECT_EQ(controller->curtain(), QStringLiteral("spotlight")) << "the pill: the spotlight instead";
    click(find<QQuickItem>("curtainShape"));
    EXPECT_EQ(controller->curtain(), QStringLiteral("curtain")) << "and the curtain again";
    key(Qt::Key_B, Qt::ShiftModifier);
    EXPECT_EQ(controller->curtain(), QStringLiteral("spotlight")) << "Shift+B";
    auto* spotlightItem = find<QObject>("spotlightItem");
    ASSERT_NE(spotlightItem, nullptr);
    EXPECT_TRUE(spotlightItem->property("checked").toBool()) << "⋮ → View shows it";

    // The pill's × takes it away
    click(find<QQuickItem>("curtainClose"));
    EXPECT_TRUE(controller->curtain().isEmpty());
}

// Selected PDF text used to freeze the canvas: its knobs lie over the whole canvas, and after copying nothing
// told the UI that nothing is selected any more, so the (still visible) overlay swallowed every press.
TEST_F(MainWindowTest, theCanvasKeepsItsInputWhilePdfTextIsSelected) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"packaged_xopp/pdfBackground/old.xopp")));
    wait(100);
    auto* canvasItem = find<QQuickItem>("canvas");
    ASSERT_NE(canvasItem, nullptr);
    auto* view = qobject_cast<xqt::CanvasView*>(canvasItem->property("view").value<QObject*>());
    ASSERT_NE(view, nullptr);
    auto* handles = find<QQuickItem>("pdfTextHandles");
    ASSERT_NE(handles, nullptr);
    EXPECT_TRUE(handles->property("inputTransparent").toBool()) << "only its knobs take presses";

    // Where a word of the PDF is (the search knows it)
    auto* session = controller->tabManager().currentSession();
    QSignalSpy searched(&session->search(), &xqt::DocumentSearch::finished);
    session->search().setQuery("Test", false);
    ASSERT_TRUE(searched.wait(3000));
    const auto placed = xqt::test::placedHits(session->search());
    ASSERT_FALSE(placed.empty());
    const QRectF hit = placed.front().rect;
    session->search().clear();
    const QPointF onWord =
            view->pageViewRect(0).topLeft() + hit.center() * view->getViewController().zoom();
    const QPoint onWordInWindow = canvasItem->mapToScene(onWord).toPoint();

    QSignalSpy changed(&controller->edit(), &xqt::CanvasActions::pdfTextSelectionChanged);
    ASSERT_TRUE(controller->edit().selectPdfTextAt(onWord.x(), onWord.y())) << "the word under the finger";
    until([&] { return handles->isVisible(); });
    ASSERT_TRUE(controller->edit().pdfTextIsSelected());
    EXPECT_TRUE(handles->isVisible()) << "the knobs are shown";
    EXPECT_GE(changed.count(), 1) << "the UI is told that something is selected";

    // A press far from the text unselects it - the overlay of the knobs must not swallow that press
    const auto elements = [&] {
        return session->getDocument()->getPage(0)->getSelectedLayer()->getElements().size();
    };
    const size_t before = elements();
    controller->selectTool("pen");
    const QPoint far = onWordInWindow + QPoint(0, 260);
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, far);
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, far);
    wait(50);
    EXPECT_FALSE(controller->edit().pdfTextIsSelected()) << "a press beside the text unselects it";
    until([&] { return !handles->isVisible(); });
    EXPECT_FALSE(handles->isVisible());
    EXPECT_EQ(elements(), before) << "that press only unselects, it does not draw";

    // Copying ends the selection as well, and the canvas draws again afterwards (it used to be frozen)
    ASSERT_TRUE(controller->edit().selectPdfTextAt(onWord.x(), onWord.y()));
    until([&] { return handles->isVisible(); });
    EXPECT_TRUE(controller->edit().copyPdfText());
    EXPECT_FALSE(controller->edit().pdfTextIsSelected());
    until([&] { return !handles->isVisible(); });
    EXPECT_FALSE(handles->isVisible()) << "nothing is selected: the knobs are gone";
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, far);
    QTest::mouseMove(window, far + QPoint(40, 20));
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, far + QPoint(40, 20));
    wait(50);
    EXPECT_EQ(elements(), before + 1) << "the pen works again after copying the text";
}

// Reading with a mouse (qt/docs/features/zen.md, "Selecting text with the mouse"): the left button selects PDF text as
// in any reader (a drag from a word, two clicks the word); the right one opens the menu only; the pen in hand draws
// nothing, and none that writes is taken; the mode switcher is the way back to ink.
TEST_F(MainWindowTest, readingTheLeftButtonSelectsTextAndTheRightOpensTheMenu) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"packaged_xopp/pdfBackground/old.xopp")));
    wait(100);
    auto* canvasItem = find<QQuickItem>("canvas");
    auto* view = qobject_cast<xqt::CanvasView*>(canvasItem->property("view").value<QObject*>());
    ASSERT_NE(view, nullptr);
    auto* session = controller->tabManager().currentSession();
    QSignalSpy searched(&session->search(), &xqt::DocumentSearch::finished);
    session->search().setQuery("Test", false);
    ASSERT_TRUE(searched.wait(3000));
    const auto placed = xqt::test::placedHits(session->search());
    ASSERT_FALSE(placed.empty());
    const QRectF hit = placed.front().rect;
    session->search().clear();
    const double zoom = view->getViewController().zoom();
    const QPoint onWord = canvasItem->mapToScene(view->pageViewRect(0).topLeft() + hit.center() * zoom).toPoint();
    const QPoint wordStart =
            canvasItem->mapToScene(view->pageViewRect(0).topLeft() + QPointF(hit.left() + 1, hit.center().y()) * zoom)
                    .toPoint();
    const auto elements = [&] { return session->getDocument()->getPage(0)->getSelectedLayer()->getElements().size(); };
    const size_t before = elements();
    controller->selectTool("pen");
    window->setProperty("readOnly", true);
    until([&] { return window->property("readOnlyOn").toBool(); });

    // A drag from the word: the text from there
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, wordStart);
    for (int k = 1; k <= 6; ++k) {
        QTest::mouseMove(window, wordStart + QPoint(25 * k, 0));
        wait(10);
    }
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, wordStart + QPoint(150, 0));
    until([&] { return controller->edit().pdfTextIsSelected(); });
    ASSERT_TRUE(controller->edit().pdfTextIsSelected()) << "a drag selects";
    const std::string dragged = view->selectedPdfText();
    EXPECT_NE(dragged.find("Test"), std::string::npos) << dragged;
    EXPECT_GT(dragged.size(), 4u) << "more than the word: " << dragged;
    EXPECT_EQ(elements(), before) << "nothing drawn";

    // A click beside it: unselected
    // (the page's left margin, below the word: no text there)
    const QRectF page = view->pageViewRect(0);
    const QPoint beside = canvasItem->mapToScene(QPointF(page.left() + 10 * zoom, page.top() + (hit.bottom() + 30) * zoom)).toPoint();
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, beside);
    until([&] { return !controller->edit().pdfTextIsSelected(); });
    EXPECT_FALSE(controller->edit().pdfTextIsSelected());

    // Two clicks: the word
    QTest::mouseDClick(window, Qt::LeftButton, Qt::NoModifier, onWord);
    until([&] { return controller->edit().pdfTextIsSelected(); });
    ASSERT_TRUE(controller->edit().pdfTextIsSelected()) << "a double click selects the word";
    EXPECT_NE(view->selectedPdfText().find("Test"), std::string::npos) << view->selectedPdfText();
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, beside);
    until([&] { return !controller->edit().pdfTextIsSelected(); });

    // A drag beside the text: no text, no ink
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, beside);
    // (within the page's margin at any zoom: 40 points)
    const QPoint along(static_cast<int>(40 * zoom), 4);
    QTest::mouseMove(window, beside + along / 2);
    QTest::mouseMove(window, beside + along);
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, beside + along);
    wait(50);
    EXPECT_EQ(elements(), before);
    EXPECT_FALSE(controller->edit().pdfTextIsSelected()) << "nor text selected";

    // The right button on the word: the menu, the word not selected
    QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier, onWord);
    QObject* pill = window->findChild<QObject*>("contextPill");
    ASSERT_NE(pill, nullptr);
    until([&] { return pill->property("opened").toBool(); });
    EXPECT_TRUE(pill->property("opened").toBool()) << "the menu";
    EXPECT_FALSE(controller->edit().pdfTextIsSelected()) << "the word is not selected by the right button";
    QMetaObject::invokeMethod(pill, "close");
    wait(100);

    // A tool that writes is not taken; the mode switcher: ink again, and the left button draws
    controller->selectTool("highlighter");
    wait(50);
    EXPECT_EQ(controller->tool(), "pen");
    EXPECT_TRUE(window->property("readOnlyOn").toBool()) << "a tool does not end read only";
    QMetaObject::invokeMethod(find<QObject>("docModeButton"), "clicked");
    until([&] { return !window->property("readOnlyOn").toBool(); });
    EXPECT_FALSE(window->property("readOnlyOn").toBool());
    wait(200);
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, beside);
    for (int k = 1; k <= 4; ++k) {
        QTest::mouseMove(window, beside + QPoint(10 * k, 5 * k));
        wait(10);
    }
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, beside + QPoint(40, 20));
    wait(50);
    EXPECT_EQ(elements(), before + 1) << "ink mode: the mouse draws";
}

// The knobs and the actions belong to the text, so they travel with the page. Once the text is scrolled out of
// sight the pill waits at the top edge and takes the reader back to it.
TEST_F(MainWindowTest, theSelectedPdfTextTakesItsHandlesAndActionsAlong) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"packaged_xopp/pdfBackground/old.xopp")));
    wait(100);
    auto* canvasItem = find<QQuickItem>("canvas");
    auto* view = qobject_cast<xqt::CanvasView*>(canvasItem->property("view").value<QObject*>());
    ASSERT_NE(view, nullptr);
    auto* bar = find<QQuickItem>("pdfTextBar");
    auto* handles = find<QQuickItem>("pdfTextHandles");
    ASSERT_NE(bar, nullptr);
    ASSERT_NE(handles, nullptr);

    // Select a word of the PDF (the search knows where one is)
    auto* session = controller->tabManager().currentSession();
    QSignalSpy searched(&session->search(), &xqt::DocumentSearch::finished);
    session->search().setQuery("Test", false);
    ASSERT_TRUE(searched.wait(3000));
    const auto placed = xqt::test::placedHits(session->search());
    ASSERT_FALSE(placed.empty());
    const QRectF hit = placed.front().rect;
    session->search().clear();
    const QPointF onWord = view->pageViewRect(0).topLeft() + hit.center() * view->getViewController().zoom();
    ASSERT_TRUE(controller->edit().selectPdfTextAt(onWord.x(), onWord.y()));
    until([&] { return bar->isVisible(); });
    ASSERT_TRUE(bar->isVisible());
    EXPECT_FALSE(bar->property("away").toBool()) << "the text is in view";
    const double barY = bar->y();
    const double textY = controller->edit().pdfSelectionBox().y();

    // Scrolling moves the text under the pill, so the pill goes along (a little, the word stays in view)
    const double pan = std::max(10.0, std::min(40.0, textY - 20));
    view->getViewController().panBy(QPointF(0, -pan));
    until([&] { return std::abs(bar->y() - (barY - pan)) <= 3; }, 5000);
    EXPECT_NEAR(controller->edit().pdfSelectionBox().y(), textY - pan, 2);
    EXPECT_NEAR(bar->y(), barY - pan, 3) << "the actions stay at the text";
    EXPECT_FALSE(bar->property("away").toBool()) << "still in view";

    // Far away: the pill waits at the top of the canvas, the knobs are out of the way
    controller->jumpToPage(controller->pageCount() - 1);
    until([&] { return bar->property("away").toBool(); }, 5000);
    EXPECT_TRUE(bar->property("away").toBool()) << "the text is out of sight";
    EXPECT_TRUE(bar->isVisible()) << "but the actions stay, the text is still selected";
    EXPECT_LT(bar->y(), canvasItem->mapToScene(QPointF(0, 0)).y() + 40) << "at the top edge";
    auto* back = find<QQuickItem>("pdfBackToSelection");
    ASSERT_NE(back, nullptr);
    EXPECT_TRUE(back->isVisible()) << "with the way back to the text";
    for (auto* knob: handles->findChildren<QQuickItem*>()) {
        EXPECT_FALSE(knob->isVisible() && knob->property("startEnd").isValid())
                << "no knobs while the text is away";
    }

    // The way back brings it into view again (the pill's row, which the button joined, laid out first: it is
    // clicked where it is shown)
    nextFrame();
    click(back);
    until([&] { return !bar->property("away").toBool(); }, 5000);
    EXPECT_FALSE(bar->property("away").toBool());
    const QRectF box = controller->edit().pdfSelectionBox();
    EXPECT_GE(box.y(), 0);
    EXPECT_LE(box.y(), canvasItem->height());
    EXPECT_TRUE(controller->edit().pdfTextIsSelected()) << "and it is still the same selection";
}

// A long press on the text of a PDF selects its word; the actions for that text then offer paste as well (at the
// place pressed), so paste is always at hand with a long press, with the finger and with the pen.
TEST_F(MainWindowTest, aLongPressOnPdfTextAlsoOffersPaste) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"packaged_xopp/pdfBackground/old.xopp")));
    wait(100);
    auto* canvasItem = find<QQuickItem>("canvas");
    auto* view = qobject_cast<xqt::CanvasView*>(canvasItem->property("view").value<QObject*>());
    ASSERT_NE(view, nullptr);
    auto* bar = find<QQuickItem>("pdfTextBar");
    ASSERT_NE(bar, nullptr);
    auto* session = controller->tabManager().currentSession();
    QSignalSpy searched(&session->search(), &xqt::DocumentSearch::finished);
    session->search().setQuery("Test", false);
    ASSERT_TRUE(searched.wait(3000));
    const auto placed = xqt::test::placedHits(session->search());
    ASSERT_FALSE(placed.empty());
    const QRectF hit = placed.front().rect;
    session->search().clear();
    const QPointF onWord = view->pageViewRect(0).topLeft() + hit.center() * view->getViewController().zoom();
    const QPoint onWordInWindow = canvasItem->mapToScene(onWord).toPoint();
    const auto elements = [&] {
        size_t n = 0;
        for (const Layer* l: session->getDocument()->getPage(0)->getLayersView()) {
            n += l->getElementsView().size();
        }
        return n;
    };
    const size_t before = elements();

    // A finger held on the word
    QGuiApplication::clipboard()->setText("pasted on the text");
    static QPointingDevice* finger = QTest::createTouchDevice();
    QTest::touchEvent(window, finger).press(1, onWordInWindow);
    wait(800);
    QTest::touchEvent(window, finger).release(1, onWordInWindow);
    wait(50);
    until([&] { return bar->isVisible(); });
    ASSERT_TRUE(controller->edit().pdfTextIsSelected()) << "the word is selected";
    ASSERT_TRUE(bar->isVisible()) << "with its actions";
    QQuickItem* paste = findItem("pdfTextPaste");
    ASSERT_NE(paste, nullptr);
    EXPECT_TRUE(paste->isVisible()) << "paste is among them";
    QMetaObject::invokeMethod(paste, "clicked");  // (a click in the overlay is unreliable off screen)
    until([&] { return elements() > before; });
    EXPECT_EQ(elements(), before + 1) << "the text went onto the page";
    const auto* pasted = session->getDocument()->getPage(0)->getSelectedLayer()->getElementsView().back();
    const auto& box = pasted->getBoundingBox();
    EXPECT_TRUE(QRectF(box.x, box.y, box.width, box.height).adjusted(-40, -40, 40, 40).contains(hit.center()))
            << "where the finger was";
    until([&] { return !controller->edit().pdfTextIsSelected(); });
    EXPECT_FALSE(controller->edit().pdfTextIsSelected()) << "pasting ends the text selection";
    controller->clearSelection();
    wait(50);

    // Nothing to paste: not offered
    QGuiApplication::clipboard()->clear();
    ASSERT_FALSE(controller->edit().canPaste());
    QTest::touchEvent(window, finger).press(1, onWordInWindow);
    wait(800);
    QTest::touchEvent(window, finger).release(1, onWordInWindow);
    until([&] { return bar->isVisible(); });
    ASSERT_TRUE(bar->isVisible());
    EXPECT_FALSE(paste->isVisible()) << "an empty clipboard: no paste";
    controller->edit().clearPdfTextSelection();
    until([&] { return !bar->isVisible(); });

    // A text selected by dragging over it with the text tool (not a long press): no paste either, there is no place
    // pressed to paste at
    QGuiApplication::clipboard()->setText("pasted again");
    ASSERT_TRUE(controller->edit().selectPdfTextAt(onWord.x(), onWord.y()));
    until([&] { return bar->isVisible(); });
    EXPECT_FALSE(paste->isVisible());
    controller->edit().clearPdfTextSelection();
    until([&] { return !bar->isVisible(); });

    // The pen held still on the word, with the pen in hand: the same, and the dot it began does not stay
    controller->selectTool("pen");
    static QPointingDevice pen("ui test pen", 3002, QInputDevice::DeviceType::Stylus,
                               QPointingDevice::PointerType::Pen,
                               QInputDevice::Capability::Position | QInputDevice::Capability::Pressure, 1, 3);
    const auto tablet = [&](QEvent::Type type, Qt::MouseButton button, Qt::MouseButtons buttons, double pressure) {
        const QPointF at(onWordInWindow);
        QTabletEvent e(type, &pen, at, window->mapToGlobal(at), pressure, 0.f, 0.f, 0.f, 0.0, 0.f, Qt::NoModifier,
                       button, buttons);
        QCoreApplication::sendEvent(window, &e);
    };
    const size_t withPasted = elements();
    tablet(QEvent::TabletPress, Qt::LeftButton, Qt::LeftButton, 0.4);
    wait(800);
    tablet(QEvent::TabletRelease, Qt::LeftButton, Qt::NoButton, 0.0);
    until([&] { return bar->isVisible(); });
    ASSERT_TRUE(controller->edit().pdfTextIsSelected()) << "the pen held on the word selects it";
    EXPECT_TRUE(paste->isVisible()) << "and paste is offered";
    EXPECT_EQ(elements(), withPasted) << "no dot left by the pen";
    controller->edit().clearPdfTextSelection();
    wait(50);
    xqt::PenHover::instance().reset();
}

// The eraser is a tool of the toolbox: a tap takes it with its kind (standard, whiteout, whole strokes) and its size,
// as its editor (a tap on it in hand) sets them; E takes it as it erased last.
TEST_F(MainWindowTest, theEraserEntryErasesTheWayItsEditorSays) {
    auto* settings = qobject_cast<xqt::SettingsModel*>(controller->settingsModel());
    settings->set("eraserMode", "default");
    window->resize(1920, 1200);  // (every tool of the rail on its own)
    wait(100);
    const QString eraser = toolEntryId("eraser");
    ASSERT_FALSE(eraser.isEmpty());
    controller->takeToolOfType("pen");
    QQuickItem* button = nullptr;
    until([&] { return (button = toolEntry(eraser)) && button->isVisible(); });
    ASSERT_NE(button, nullptr);
    click(button);
    EXPECT_EQ(controller->tool(), "eraser");
    EXPECT_EQ(settings->get("eraserMode").toString(), QStringLiteral("default")) << "the first tap takes the eraser";

    // Its editor: the ways it erases
    auto* editor = find<QObject>("toolEntryEditor");
    ASSERT_NE(editor, nullptr);
    click(button);
    ASSERT_TRUE(waitOpened(editor, true)) << "a tap on the tool in hand: its editor";
    for (const char* kind: {"whiteout", "deleteStroke"}) {
        QQuickItem* k = nullptr;
        until([&] { return (k = findItem((std::string("editorEraser_") + kind).c_str())) && k->isVisible(); });
        ASSERT_NE(k, nullptr) << kind;
        click(k);
        until([&] { return settings->get("eraserMode").toString() == kind; });
        EXPECT_EQ(settings->get("eraserMode").toString(), QString(kind)) << "the tool in hand follows";
        EXPECT_EQ(controller->toolboxModel()->entry(eraser).value("variant").toString(), QString(kind));
        EXPECT_EQ(controller->tool(), "eraser");
    }
    key(Qt::Key_Escape);
    ASSERT_TRUE(waitOpened(editor, false));

    // Another tool, then E: the eraser as it erased last
    controller->takeToolOfType("pen");
    EXPECT_EQ(controller->tool(), "pen");
    key(Qt::Key_E);
    EXPECT_EQ(controller->tool(), "eraser");
    EXPECT_EQ(settings->get("eraserMode").toString(), QStringLiteral("deleteStroke"));
    controller->toolboxModel()->update(eraser, {{"variant", "default"}});
    settings->set("eraserMode", "default");
    controller->takeToolOfType("pen");
}

// The cycling buttons (qt/docs/features/adaptive-layout.md, "Cycling buttons"): select rectangle ↔ lasso, the snips,
// the setsquare and the text tools share a button each (fixed tools of the toolbox). A tap on the button in use takes
// the next variant; from another tool it takes the one used last; a long press lists them (the multi-layer selections
// only there); the keys take a variant directly and the button follows. What was used last is kept over a restart.
// The shapes menu is gone; the pens, highlighters and shapes are the toolbox's entries (ToolboxTest).
TEST_F(MainWindowTest, cyclingToolButtons) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    window->resize(1920, 1200);
    wait(100);
    controller->takeToolOfType("pen");
    auto* select = find<QQuickItem>("selectButton");
    ASSERT_NE(select, nullptr);
    until([&] { return select->isVisible(); });
    click(select);
    EXPECT_EQ(controller->tool(), "selectRect");
    EXPECT_TRUE(select->property("checked").toBool());
    click(select);
    EXPECT_EQ(controller->tool(), "selectRegion") << "rectangle ↔ lasso";
    key(Qt::Key_P);
    EXPECT_EQ(controller->tool(), "pen") << "P: the toolbox's pen";
    EXPECT_EQ(controller->toolboxModel()->active(), toolEntryId("pen"));
    EXPECT_FALSE(select->property("checked").toBool());
    click(select);
    EXPECT_EQ(controller->tool(), "selectRegion") << "from another tool: the one used last";
    key(Qt::Key_S);
    EXPECT_EQ(controller->tool(), "selectRect");
    EXPECT_EQ(select->property("currentKey").toString(), QStringLiteral("selectRect")) << "the key: the button follows";
    key(Qt::Key_L);
    EXPECT_EQ(controller->tool(), "selectRegion");

    // The multi-layer selections: in the list only
    auto* selects = find<QObject>("selectButtonVariants");
    ASSERT_NE(selects, nullptr);
    QMetaObject::invokeMethod(select, "pressAndHold");
    until([&] { return selects->property("visible").toBool(); });
    EXPECT_EQ(selects->property("title").toString(), QStringLiteral("Select"));
    EXPECT_EQ(entryOf(selects, "variant_snipRect"), nullptr) << "the snips have a button of their own";
    ASSERT_NE(entryOf(selects, "variant_selectMultiLayerRect"), nullptr);
    QMetaObject::invokeMethod(entryOf(selects, "variant_selectMultiLayerRect"), "triggered");
    EXPECT_EQ(controller->tool(), "selectMultiLayerRect");
    EXPECT_TRUE(select->property("checked").toBool());
    QMetaObject::invokeMethod(selects, "close");
    until([&] { return !selects->property("visible").toBool(); });
    click(select);
    EXPECT_EQ(controller->tool(), "selectRect") << "a tap from the list-only one: the first of the cycle";
    click(select);
    EXPECT_EQ(controller->tool(), "selectRegion");

    // Kept over a restart: the lasso
    controller->takeToolOfType("pen");
    restart();
    auto* again = find<QQuickItem>("selectButton");
    ASSERT_NE(again, nullptr);
    EXPECT_EQ(again->property("currentKey").toString(), QStringLiteral("selectRegion")) << "the one used last";
    EXPECT_EQ(again->property("iconName").toString(), QStringLiteral("xopp-select-lasso"));
    auto* settings = qobject_cast<xqt::SettingsModel*>(controller->settingsModel());
    settings->set("toolVariants", "");
}

// The pen's options (qt/pen-styles): the editor of a pen of the toolbox offers upstream's line styles and the filling
// (the highlighter has no line styles, as upstream; its filling stays); the entry keeps the style chosen, also over a
// restart.
TEST_F(MainWindowTest, thePensEditorOffersItsLineStyles) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    window->resize(1920, 1200);
    wait(100);
    const QString pen = toolEntryId("pen");
    ASSERT_TRUE(controller->applyToolEntry(pen));
    EXPECT_EQ(controller->lineStyle(), QStringLiteral("plain"));
    QQuickItem* button = nullptr;
    until([&] { return (button = toolEntry(pen)) && button->isVisible(); });
    ASSERT_NE(button, nullptr);
    auto* editor = find<QObject>("toolEntryEditor");
    click(button);
    ASSERT_TRUE(waitOpened(editor, true));
    auto* styles = findItem("toolEditorLineStyles");
    ASSERT_NE(styles, nullptr);
    EXPECT_TRUE(styles->isVisible());
    for (const char* name: {"editorLineStyle_plain", "editorLineStyle_dash", "editorLineStyle_dashdot",
                            "editorLineStyle_dot"}) {
        EXPECT_NE(findItem(name), nullptr) << name;
    }
    click(findItem("editorLineStyle_dash"));
    until([&] { return controller->lineStyle() == "dash"; });
    EXPECT_EQ(controller->lineStyle(), QStringLiteral("dash")) << "a tap on the sample chooses it";
    EXPECT_EQ(controller->toolboxModel()->entry(pen).value("lineStyle").toString(), QStringLiteral("dash"));

    // The filling: on, its color the line's (or another), then off
    auto* fill = findItem("toolEditorFillSwitch");
    ASSERT_NE(fill, nullptr);
    click(fill);
    until([&] { return controller->fillEnabled(); });
    EXPECT_TRUE(controller->fillEnabled()) << "the switch fills";
    auto* same = findItem("toolEditorFillSame");
    ASSERT_NE(same, nullptr);
    until([&] { return same->isVisible(); });
    EXPECT_TRUE(same->isVisible()) << "the colors of the filling show once it is on";
    EXPECT_EQ(controller->fillColor().alpha(), 0) << "the line's color";
    click(fill);
    until([&] { return !controller->fillEnabled(); });
    key(Qt::Key_Escape);
    ASSERT_TRUE(waitOpened(editor, false));

    // The highlighter has no line styles (its filling stays)
    const QString highlighter = toolEntryId("highlighter");
    ASSERT_TRUE(controller->applyToolEntry(highlighter));
    EXPECT_FALSE(controller->hasLineStyle());
    click(toolEntry(highlighter));
    ASSERT_TRUE(waitOpened(editor, true));
    EXPECT_FALSE(findItem("toolEditorLineStyles")->isVisible());
    EXPECT_TRUE(findItem("toolEditorFill")->isVisible()) << "the options of its filling";
    key(Qt::Key_Escape);
    ASSERT_TRUE(waitOpened(editor, false));
    controller->takeToolOfType("pen");
    EXPECT_EQ(controller->lineStyle(), QStringLiteral("dash")) << "the pen kept its style";

    // Kept over a restart (the toolbox's entry, taken again at the start)
    restart();
    EXPECT_EQ(controller->lineStyle(), QStringLiteral("dash"));
    controller->toolboxModel()->update(pen, {{"lineStyle", "plain"}});
    controller->applyToolEntry(pen);
}

// The laser pointer (qt/pen-styles): upstream's laser pen and highlighter are a tool of the toolbox (the laser entry,
// drawn with the pen or the highlighter), one tap away on the rail that floats while presenting.
TEST_F(MainWindowTest, theLaserPointerIsAtHandWhilePresenting) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    window->resize(1920, 1200);
    wait(100);
    auto* tools = controller->toolboxModel();
    const QString pen = toolEntryId("pen");
    const QString laser = toolEntryId("laser");
    ASSERT_FALSE(laser.isEmpty()) << "a laser pointer among the first tools";
    tools->move(laser, 0);  // (first on the rail, a section of its own: in sight on a short screen too)
    tools->setDividerAfter(laser, true);
    controller->applyToolEntry(pen);

    QMetaObject::invokeMethod(window, "startPresenting", Q_ARG(QVariant, false));  // (F5)
    ASSERT_TRUE(controller->presenting());
    auto* box = find<QQuickItem>("toolbox");
    until([&] { return box->isVisible() && box->property("floating").toBool(); });
    ASSERT_TRUE(box->isVisible()) << "presenting: the toolbox floats";
    // (the window takes the screen's size: the rail floats at its new edge)
    const auto inWindow = [&](QQuickItem* item) {
        return item && item->isVisible() &&
               QRectF(0, 0, window->width(), window->height())
                       .contains(item->mapRectToScene(QRectF(0, 0, item->width(), item->height())));
    };
    QQuickItem* button = nullptr;
    until([&] { return inWindow(button = onRail(laser)); });
    ASSERT_TRUE(inWindow(button));
    click(button);
    EXPECT_EQ(controller->tool(), QStringLiteral("laserPointerPen")) << "one tap on the rail";
    // Drawn with the highlighter: the laser highlighter
    tools->update(laser, {{"base", "highlighter"}});
    controller->applyToolEntry(laser);
    EXPECT_EQ(controller->tool(), QStringLiteral("laserPointerHighlighter"));
    key(Qt::Key_P);
    EXPECT_EQ(controller->tool(), QStringLiteral("pen")) << "back to the pen (P: the toolbox's pen used last)";
    window->setProperty("fullScreenMode", false);  // (stops presenting)
    until([&] { return !controller->presenting(); });
    tools->reset();
}

// On a touch screen a finger held on a plain button shows its name above the finger, and letting go does not press it
// (no hover on a touch screen); a button with a long press of its own keeps it (the zoom percentage: the whole page).
TEST_F(MainWindowTest, aFingerHeldOnAButtonShowsItsName) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    window->resize(1920, 1200);
    wait(100);
    controller->selectTool("pen");
    // (a button of the command bar: on the toolbox's rail a held finger lifts the tool to carry it, qt/rail-scroll)
    auto* hand = find<QQuickItem>("touchDrawingButton");
    ASSERT_NE(hand, nullptr);
    // (the rail plans anew for the new size: until the button stands still)
    QPointF was(-1, -1);
    until([&] {
        const QPointF now = hand->mapToScene(QPointF(0, 0));
        const bool still = hand->isVisible() && now == was;
        was = now;
        wait(100);
        return still;
    });
    ASSERT_TRUE(hand->isVisible());
    static QPointingDevice* finger = QTest::createTouchDevice(QInputDevice::DeviceType::TouchScreen);
    const QPoint at = hand->mapToScene(QPointF(hand->width() / 2, hand->height() / 2)).toPoint();
    QTest::touchEvent(window, finger).press(0, at);
    wait(QGuiApplication::styleHints()->mousePressAndHoldInterval() + 250);
    EXPECT_TRUE(hand->property("labelShown").toBool()) << "held: its name shows (held by a pointer: "
                                                       << hand->property("heldPointer").toBool() << ")";
    auto tipShown = [&] {
        for (QObject* o: hand->findChildren<QObject*>()) {
            if (o->inherits("QQuickToolTip") && o->property("visible").toBool() && o->property("text").toString() == "The finger draws") {
                return true;
            }
        }
        return false;
    };
    until(tipShown, 1500);
    EXPECT_TRUE(tipShown()) << "the name \"The finger draws\" above the finger";
    QTest::touchEvent(window, finger).release(0, at);
    wait(100);
    EXPECT_FALSE(hand->property("labelShown").toBool()) << "gone when let go";
    auto* settings = controller->settingsModel();
    auto touchDrawing = [&] {
        QVariant v;
        QMetaObject::invokeMethod(settings, "get", Q_RETURN_ARG(QVariant, v), Q_ARG(QString, "touchDrawing"));
        return v.toBool();
    };
    EXPECT_FALSE(touchDrawing()) << "and the button was not pressed";
    // A quick tap still presses it (where it is now: the rail may plan anew once the finger is let go)
    const QPoint now = hand->mapToScene(QPointF(hand->width() / 2, hand->height() / 2)).toPoint();
    QTest::touchEvent(window, finger).press(0, now);
    QTest::touchEvent(window, finger).release(0, now);
    wait(100);
    EXPECT_TRUE(touchDrawing());
    QMetaObject::invokeMethod(settings, "set", Q_ARG(QString, "touchDrawing"), Q_ARG(QVariant, false));

    // The zoom percentage keeps its own long press: the whole page
    auto* zoom = find<QQuickItem>("zoomButton");
    ASSERT_NE(zoom, nullptr);
    controller->fitPage();
    wait(50);
    const int page = controller->zoomPercent();
    controller->setZoomPercent(250);
    wait(50);
    const QPoint z = zoom->mapToScene(QPointF(zoom->width() / 2, zoom->height() / 2)).toPoint();
    QTest::touchEvent(window, finger).press(0, z);
    wait(QGuiApplication::styleHints()->mousePressAndHoldInterval() + 300);
    QTest::touchEvent(window, finger).release(0, z);
    wait(100);
    EXPECT_EQ(controller->zoomPercent(), page) << "held: the whole page";
}

// The tools on single keys, as in Xournal++: P pen, E eraser, H highlighter, T text, S select, L lasso, A hand. Not
// while typing into a field, and not in the overviews (they search what is typed).
TEST_F(MainWindowTest, singleKeysTakeTheTools) {
    const std::vector<std::pair<Qt::Key, QString>> keys{{Qt::Key_E, "eraser"},      {Qt::Key_H, "highlighter"},
                                                        {Qt::Key_T, "text"},        {Qt::Key_S, "selectRect"},
                                                        {Qt::Key_L, "selectRegion"}, {Qt::Key_A, "hand"},
                                                        {Qt::Key_P, "pen"}};
    for (const auto& [k, tool]: keys) {
        key(k);
        EXPECT_EQ(controller->tool(), tool) << "key " << QKeySequence(k).toString().toStdString();
    }

    // Typing into the search bar: the letters are text there
    key(Qt::Key_F, Qt::ControlModifier);
    auto* field = find<QQuickItem>("searchField");
    ASSERT_NE(field, nullptr);
    until([&] { return field->hasActiveFocus(); });
    key(Qt::Key_E);
    EXPECT_EQ(controller->tool(), "pen") << "E typed into the search, not the eraser";
    EXPECT_EQ(field->property("text").toString(), QStringLiteral("e"));
    key(Qt::Key_Escape);

    // In the page grid they do nothing to the tools
    key(Qt::Key_G, Qt::ControlModifier | Qt::AltModifier);
    ASSERT_TRUE(find<QQuickItem>("pageGrid")->isVisible());
    key(Qt::Key_H);
    EXPECT_EQ(controller->tool(), "pen");
}

// Ctrl+Shift+F searches all open documents, Ctrl+Alt+F the library - from anywhere.
// While a search runs, every hit found rebuilds the list of pages with hits. Their pictures must stay (QML keeps
// them by their URL), not blink away and be asked for again.
TEST_F(MainWindowTest, tabOverviewHitPicturesStayWhenMoreHitsCome) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    ASSERT_TRUE(controller->openPath(fixturePath(u8"packaged_xopp/pdfBackground/old.xopp")));
    QObject* overview = find("tabOverview");
    key(Qt::Key_E, Qt::ControlModifier | Qt::ShiftModifier);
    ASSERT_TRUE(waitOpened(overview, true));
    auto* tabs = qobject_cast<QAbstractItemModel*>(controller->tabsModel());
    auto running = [&](int row) { return tabs->index(row, 0).data(xqt::TabManager::SearchRunningRole).toBool(); };
    type("page");
    key(Qt::Key_Return);
    ASSERT_TRUE(waitFor([&] { return !running(0) && !running(1); }));
    if (!overview->property("extendedView").toBool()) {
        click(find<QQuickItem>("overviewExtendedButton"));
    }
    QQuickItem* picture = nullptr;
    until([&] { return (picture = findItem("overviewHitPagePicture")) != nullptr && picture->isVisible(); }, 5000);
    ASSERT_NE(picture, nullptr);
    const QString source = picture->property("source").toUrl().toString();
    EXPECT_TRUE(source.startsWith("image://thumbnail/")) << source.toStdString();
    EXPECT_TRUE(picture->property("cache").toBool()) << "kept by QML: every hit builds the list again";
    EXPECT_EQ(source.mid(QString("image://thumbnail/").size()).count('/'), 2)
            << "the page and its revision only, nothing that changes while the overview is open: " << source.toStdString();
    until([&] { return picture->property("status").toInt() == 1 /* Image.Ready */; });
    ASSERT_EQ(picture->property("status").toInt(), 1);

    // As if another hit came: the list is built again (the search once more; the extended button takes no focus, so
    // Return goes to the search field again)
    find<QQuickItem>("overviewSearchField")->forceActiveFocus();
    key(Qt::Key_Return);
    wait(300);
    picture = findItem("overviewHitPagePicture");
    ASSERT_NE(picture, nullptr);
    EXPECT_EQ(picture->property("source").toUrl().toString(), source) << "the same page: the same URL";
    EXPECT_EQ(picture->property("status").toInt(), 1) << "there at once, not loaded again";
}

// XQT_BENCH_SCROLL=1: what one scroll change costs (the visible pages, the current page, the models, the sidebar
// that follows) - with the page sidebar shown and without it.
TEST_F(MainWindowTest, benchScrollCost) {
    if (!qEnvironmentVariableIsSet("XQT_BENCH_SCROLL")) {
        GTEST_SKIP() << "set XQT_BENCH_SCROLL=1";
    }
    auto& sketches = xqt::PageSketches::instance();
    sketches.setDelays(0, 0);
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    controller->insertPages(11, 0, -1, false, 30);  // 41 pages
    until([&] { return sketches.idle(); }, 30000);
    xqt::CanvasView* view = controller->tabManager().currentView();
    view->setVisibilityDelay(0);  // (measure every change)
    xqt::CanvasMemory::instance().planNow();
    wait(2000);
    for (const bool sidebar: {true, false}) {
        QMetaObject::invokeMethod(window, "showSidebar", Q_ARG(QVariant, sidebar));  // (a binding: shown by its button)
        wait(300);
        const quint64 before = view->visibilityUpdates();
        QElapsedTimer t;
        t.start();
        qint64 worst = 0;
        double y = 0;
        for (int i = 0; i < 40; ++i) {  // (as if the scroll bar were dragged)
            y += 700;
            QElapsedTimer step;
            step.start();
            view->getViewController().setScrollPosition(QPointF(0, y));
            QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
            worst = std::max(worst, step.elapsed());
        }
        const quint64 updates = view->visibilityUpdates() - before;
        std::cout << (sidebar ? "with the sidebar" : "without the sidebar") << ": " << t.elapsed() << " ms for "
                  << updates << " scroll changes (" << (updates ? t.elapsed() / static_cast<qint64>(updates) : 0)
                  << " ms each, worst step " << worst << " ms)\n";
    }
    sketches.setDelays(400, 1500);
}

// The overview of open documents searches them like the library: extended, with the pages that have hits (tap one
// to open the document there), and by name only.
TEST_F(MainWindowTest, tabOverviewHasTheExtendedAndTheNameSearch) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    ASSERT_TRUE(controller->openPath(fixturePath(u8"packaged_xopp/pdfBackground/old.xopp")));
    QObject* overview = find("tabOverview");
    key(Qt::Key_E, Qt::ControlModifier | Qt::ShiftModifier);
    ASSERT_TRUE(waitOpened(overview, true));
    auto* tabs = qobject_cast<QAbstractItemModel*>(controller->tabsModel());
    auto running = [&](int row) { return tabs->index(row, 0).data(xqt::TabManager::SearchRunningRole).toBool(); };

    type("page");
    key(Qt::Key_Return);
    ASSERT_TRUE(waitFor([&] { return !running(0) && !running(1); }));
    const QVariantList pages = tabs->index(1, 0).data(xqt::TabManager::HitPagesRole).toList();
    ASSERT_FALSE(pages.isEmpty()) << "old.xopp has \"Page 2\"";
    EXPECT_EQ(pages.first().toMap().value("page").toInt(), 1);
    EXPECT_FALSE(pages.first().toMap().value("rects").toList().isEmpty()) << "with the places of the hits";

    // Extended: the pages with hits under the document; one of them opens it right there
    click(find<QQuickItem>("overviewExtendedButton"));
    EXPECT_TRUE(overview->property("extendedView").toBool());
    QQuickItem* hitPage = nullptr;
    until([&] { return (hitPage = findItem("overviewHitPage")) != nullptr && hitPage->isVisible(); });
    ASSERT_NE(hitPage, nullptr);
    if (qEnvironmentVariableIsSet("XQT_TEST_SHOT")) {
        wait(1500);  // (the software renderer is slow)
        window->grabWindow().save(qEnvironmentVariable("XQT_TEST_SHOT"));
    }
    click(hitPage);
    ASSERT_TRUE(waitOpened(overview, false));
    EXPECT_EQ(controller->currentTab(), 1);
    EXPECT_EQ(controller->pageNumber(), 2) << "at the page with the hit";

    // Names only: "pages" is in the name of the first document only, its text is not searched
    key(Qt::Key_E, Qt::ControlModifier | Qt::ShiftModifier);
    ASSERT_TRUE(waitOpened(overview, true));
    click(find<QQuickItem>("overviewNamesOnly"));
    EXPECT_TRUE(overview->property("namesOnly").toBool());
    auto* field = find<QQuickItem>("overviewSearchField");
    field->setProperty("text", QStringLiteral("pages"));
    QMetaObject::invokeMethod(overview, "runSearch", Q_ARG(QVariant, QStringLiteral("pages")));
    EXPECT_EQ(tabs->index(1, 0).data(xqt::TabManager::SearchHitsRole).toInt(), 0) << "no text search";
    const auto nameMatches = [&](int row) {
        QVariant matches;
        QMetaObject::invokeMethod(overview, "nameMatches", Q_RETURN_ARG(QVariant, matches),
                                  Q_ARG(QVariant, tabs->index(row, 0).data(xqt::TabManager::TitleRole)));
        return matches.toBool();
    };
    EXPECT_TRUE(nameMatches(0)) << "pages.xopp";
    EXPECT_FALSE(nameMatches(1)) << "old.xopp";
    EXPECT_FALSE(overview->property("extendedView").toBool()) << "no pages to show for names";
}

// The overview's search has the library's "Fuzzy" toggle (the same setting): fzf's syntax over the titles and the text.
TEST_F(MainWindowTest, tabOverviewHasTheFuzzySearch) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));  // page i: "p<i+1>"
    ASSERT_TRUE(controller->openPath(fixturePath(u8"packaged_xopp/pdfBackground/old.xopp")));  // "Xournal", "Page 2"
    auto* library = qobject_cast<xqt::LibraryModel*>(controller->libraryModel());
    library->setFuzzySearch(false);  // (the tests share the config folder)
    QObject* overview = find("tabOverview");
    key(Qt::Key_E, Qt::ControlModifier | Qt::ShiftModifier);
    ASSERT_TRUE(waitOpened(overview, true));
    auto* toggle = find<QQuickItem>("overviewSearchFuzzy");
    ASSERT_NE(toggle, nullptr);
    EXPECT_FALSE(toggle->property("checked").toBool());
    click(toggle);
    EXPECT_TRUE(library->fuzzySearch()) << "the library's setting";

    auto* tabs = qobject_cast<QAbstractItemModel*>(controller->tabsModel());
    auto* field = find<QQuickItem>("overviewSearchField");
    auto search = [&](const char* text) {
        field->setProperty("text", QString::fromUtf8(text));
        QMetaObject::invokeMethod(overview, "runSearch", Q_ARG(QVariant, QString::fromUtf8(text)));
        EXPECT_TRUE(waitFor([&] {
            return !tabs->index(0, 0).data(xqt::TabManager::SearchRunningRole).toBool() &&
                   !tabs->index(1, 0).data(xqt::TabManager::SearchRunningRole).toBool();
        }));
    };
    auto matches = [&](int row) { return tabs->index(row, 0).data(xqt::TabManager::SearchMatchRole).toBool(); };
    search("p1 | xournal");
    EXPECT_TRUE(matches(0));
    EXPECT_TRUE(matches(1));
    EXPECT_EQ(tabs->index(0, 0).data(xqt::TabManager::SearchHitsRole).toInt(), 3) << "p1, p10, p11";
    search("p1 !xournal");
    EXPECT_TRUE(matches(0));
    EXPECT_FALSE(matches(1));
    // A term in the title: every page with the other term; its letters are highlighted
    search("p1 pgs");
    EXPECT_TRUE(matches(0));
    EXPECT_FALSE(matches(1));
    const QVariantList pages = tabs->index(0, 0).data(xqt::TabManager::HitPagesRole).toList();
    ASSERT_EQ(pages.size(), 3);
    const QString title = tabs->index(0, 0).data(xqt::TabManager::TitleRole).toString();
    QVariantMap name;
    QMetaObject::invokeMethod(controller.get(), "fuzzyName", Q_RETURN_ARG(QVariantMap, name),
                              Q_ARG(QString, QStringLiteral("p1 pgs")), Q_ARG(QString, title));
    EXPECT_FALSE(name.value("match").toBool()) << "p1 is not in the title " << title.toStdString();
    EXPECT_FALSE(name.value("marks").toList().isEmpty()) << "pgs is";
    QQuickItem* shown = nullptr;
    until([&] {
        std::function<void(QQuickItem*)> walk = [&](QQuickItem* i) {
            if (i->objectName() == "overviewTitle" && i->property("text").toString().contains("<font")) {
                shown = i;
            }
            for (QQuickItem* c: i->childItems()) {
                walk(c);
            }
        };
        walk(window->contentItem());
        return shown != nullptr;
    });
    EXPECT_NE(shown, nullptr) << "the title with its matched letters";

    // Not valid: a hint, and the plain text
    auto* hint = find<QQuickItem>("overviewSyntaxHint");
    ASSERT_NE(hint, nullptr);
    EXPECT_FALSE(hint->isVisible());
    search("(p1");
    until([&] { return hint->isVisible(); });
    EXPECT_TRUE(hint->isVisible());
    EXPECT_FALSE(matches(0));

    click(toggle);
    EXPECT_FALSE(library->fuzzySearch());
    search("p1 | xournal");
    EXPECT_FALSE(matches(0)) << "plain: that text is nowhere";
    EXPECT_FALSE(hint->isVisible());
}

TEST_F(MainWindowTest, searchShortcutsForAllDocumentsAndTheLibrary) {
    controller->newDocument();
    QObject* overview = find("tabOverview");
    auto* overviewSearch = find<QQuickItem>("overviewSearchField");
    ASSERT_NE(overviewSearch, nullptr);
    key(Qt::Key_F, Qt::ControlModifier | Qt::ShiftModifier);
    ASSERT_TRUE(waitOpened(overview, true)) << "the overview of all documents opens";
    until([&] { return overviewSearch->hasActiveFocus(); });
    EXPECT_TRUE(overviewSearch->hasActiveFocus()) << "with the cursor in its search";

    key(Qt::Key_F, Qt::ControlModifier | Qt::AltModifier);
    EXPECT_TRUE(waitOpened(overview, false)) << "the library search closes the overview";
    auto* librarySearch = find<QQuickItem>("librarySearchField");
    ASSERT_NE(librarySearch, nullptr);
    until([&] { return librarySearch->hasActiveFocus(); });
    EXPECT_TRUE(controller->homeVisible()) << "the library is shown";
    EXPECT_TRUE(librarySearch->hasActiveFocus()) << "with the cursor in its search";

    // and back into a document the other shortcut works as well
    key(Qt::Key_F, Qt::ControlModifier | Qt::ShiftModifier);
    ASSERT_TRUE(waitOpened(overview, true));
    EXPECT_FALSE(controller->homeVisible());
}

// One undo stack, as in upstream: Ctrl+N adds a page, Ctrl+Z on the page (or the undo button of the pill) takes it
// away again, and a notice says what was undone - the page may be out of view.
TEST_F(MainWindowTest, addingAPageIsUndoneLikeEverythingElse) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    wait(50);
    const int pages = controller->pageCount();
    auto* snackbar = find<QQuickItem>("snackbar");
    auto* snackbarText = findItem("snackbarText");
    ASSERT_NE(snackbar, nullptr);
    ASSERT_NE(snackbarText, nullptr);

    // (a set page, so that Ctrl+N does not ask)
    controller->tabManager().currentSession()->getDocument()->setAddPageChoice("same");
    key(Qt::Key_N, Qt::ControlModifier);
    ASSERT_EQ(controller->pageCount(), pages + 1) << "Ctrl+N adds a page";
    EXPECT_TRUE(controller->canUndo()) << "the same undo as for writing";

    key(Qt::Key_Z, Qt::ControlModifier);
    EXPECT_EQ(controller->pageCount(), pages) << "Ctrl+Z takes it away";
    until([&] { return snackbar->isVisible(); });
    EXPECT_TRUE(snackbar->isVisible());
    EXPECT_TRUE(snackbarText->property("text").toString().startsWith(QStringLiteral("Undone:")))
            << snackbarText->property("text").toString().toStdString();

    key(Qt::Key_Y, Qt::ControlModifier);
    EXPECT_EQ(controller->pageCount(), pages + 1) << "and redo brings it back";
    until([&] { return snackbarText->property("text").toString().startsWith(QStringLiteral("Redone:")); });
    EXPECT_TRUE(snackbarText->property("text").toString().startsWith(QStringLiteral("Redone:")));

    // The undo button of the toolbox as well
    click(find<QQuickItem>("toolboxUndoButton"));
    EXPECT_EQ(controller->pageCount(), pages);
}

// The overview of open documents shows the stored preview of a saved document that is on its title page (nothing to
// draw), else the page it is on. The title page is chosen in the menu of a page.
TEST_F(MainWindowTest, theOverviewShowsTheStoredPreviewOnTheTitlePage) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    wait(50);
    auto* tabs = qobject_cast<QAbstractItemModel*>(controller->tabsModel());
    auto picture = [&] { return tabs->index(controller->currentTab(), 0).data(xqt::TabManager::ThumbnailRole).toString(); };
    EXPECT_EQ(controller->titlePage(), 0);
    EXPECT_TRUE(picture().startsWith("image://cover/")) << "on page 1, saved: the stored preview";

    controller->goToPage(2);
    wait(50);
    EXPECT_TRUE(picture().startsWith("image://thumbnail/")) << "on another page: that page";

    // Page 3 becomes the title page through the menu of the page
    auto* menu = find<QObject>("pageMenu");
    ASSERT_NE(menu, nullptr);
    menu->setProperty("page", 2);
    QMetaObject::invokeMethod(menu, "open");
    until([&] { return menu->property("opened").toBool(); });  // (after its opening animation: then it stands still)
    auto* item = find<QQuickItem>("titlePageItem");
    ASSERT_NE(item, nullptr);
    EXPECT_TRUE(item->isVisible());
    click(item);
    EXPECT_EQ(controller->titlePage(), 2);
    EXPECT_TRUE(picture().startsWith("image://cover/")) << "on its title page now";

    controller->setTitlePage(0);  // (kept in the test's own cache, but tidy anyway)
}

// "Open where I left off" (off by default): a document opens at the page it was left at.
TEST_F(MainWindowTest, documentsOpenWhereTheyWereLeftOffIfWanted) {
    auto* settings = qobject_cast<xqt::SettingsModel*>(controller->settingsModel());
    EXPECT_FALSE(settings->get("resumeAtLastPage").toBool()) << "off by default";
    const QString file = fixturePath(u8"load/pages.xopp");
    ASSERT_TRUE(controller->openPath(file));
    controller->goToPage(5);
    wait(50);
    controller->closeTab(controller->currentTab());

    ASSERT_TRUE(controller->openPath(file));
    EXPECT_EQ(controller->pageNumber(), 1) << "off: at the first page";
    controller->goToPage(5);
    controller->closeTab(controller->currentTab());

    // The switch on the library (in a window with room for every button of the header)
    window->resize(1920, 900);
    controller->setHomeVisible(true);
    auto* toggle = find<QQuickItem>("resumeSwitch");
    ASSERT_NE(toggle, nullptr);
    until([&] { return toggle->isVisible(); });
    wait(150);  // (laid out at the new width)
    click(toggle);
    EXPECT_TRUE(settings->get("resumeAtLastPage").toBool());
    ASSERT_TRUE(controller->openPath(file));
    EXPECT_EQ(controller->pageNumber(), 6) << "on: where it was left";
    settings->set("resumeAtLastPage", false);
}

// A PDF opened as it is (no .xopp beside it) gets all of it too: the stored preview in the overview, a title page,
// and it opens again where it was left - also when it was closed without saving.
TEST_F(MainWindowTest, aPdfWithoutXoppHasTitleAndLastPageToo) {
    // (a copy under an ordinary name: "<name>.xopp.bg.pdf" is the attached PDF of a .xopp, not a document)
    QTemporaryDir dir;
    const QString pdf = dir.filePath("lecture.pdf");
    ASSERT_TRUE(QFile::copy(fixturePath(u8"packaged_xopp/pdfBackground/old.xopp.bg.pdf"), pdf));
    ASSERT_TRUE(controller->openPath(pdf));
    wait(80);
    auto* tabs = qobject_cast<QAbstractItemModel*>(controller->tabsModel());
    auto picture = [&] { return tabs->index(controller->currentTab(), 0).data(xqt::TabManager::ThumbnailRole).toString(); };
    EXPECT_TRUE(picture().startsWith("image://cover/")) << "on its first page: the stored preview";
    EXPECT_FALSE(controller->tabManager().currentSession()->hasFilePath()) << "(no .xopp: a PDF as it is)";
    EXPECT_EQ(controller->titlePage(), 0) << "it has a title page";

    ASSERT_TRUE(controller->setTitlePage(1));
    controller->goToPage(1);
    wait(50);
    EXPECT_TRUE(picture().startsWith("image://cover/")) << "on its (new) title page";

    // Left on the second page; closed without saving; opened again with "Last page" on
    auto* settings = qobject_cast<xqt::SettingsModel*>(controller->settingsModel());
    settings->set("resumeAtLastPage", true);
    controller->closeTab(controller->currentTab());
    ASSERT_TRUE(controller->openPath(pdf));
    EXPECT_EQ(controller->pageNumber(), 2) << "where it was left";
    settings->set("resumeAtLastPage", false);
    controller->setTitlePage(0);
}

// All pages: the page number of the view pill (no button of their own: the author, 2026-12-22)
TEST_F(MainWindowTest, pageGridButtonIsInTheZoomPill) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    EXPECT_EQ(find<QQuickItem>("pageGridButton"), nullptr);
    EXPECT_EQ(find<QQuickItem>("contentsButton"), nullptr);
    auto* button = find<QQuickItem>("pageNumberButton");
    ASSERT_NE(button, nullptr);
    auto* canvas = find<QQuickItem>("canvas");
    const QPointF p = button->mapToScene(QPointF(0, 0));
    EXPECT_GT(p.y(), canvas->mapToScene(QPointF(0, canvas->height() / 2)).y()) << "at the bottom, over the canvas";
    click(button);
    EXPECT_TRUE(find<QQuickItem>("pageGrid")->isVisible());
}

TEST_F(HomeScreenTest, movesToAnotherLibraryAndWarnsAboutDownloads) {
    // A Downloads folder of our own (XDG user dirs in the tests' config folder)
    QTemporaryDir dl;
    const fs::path downloads = fs::path(dl.path().toStdString());
    const QString config = qEnvironmentVariable("XDG_CONFIG_HOME");
    fs::create_directories(config.toStdString());
    {
        QFile dirs(config + "/user-dirs.dirs");
        ASSERT_TRUE(dirs.open(QIODevice::WriteOnly));
        dirs.write(("XDG_DOWNLOAD_DIR=\"" + downloads.string() + "\"\n").c_str());
    }
    wait(50);
    // Menu of "notes" → Move to… → the Downloads library → its top folder
    const int row = rowOf("notes.xopp");
    ASSERT_GE(row, 0);
    QQuickItem* menuButton = nullptr;
    for (auto* c: card(row)->findChildren<QQuickItem*>()) {
        if (c->objectName() == "cardMenuButton") {
            menuButton = c;
        }
    }
    click(menuButton);
    QObject* menu = find("homeItemMenu");
    ASSERT_TRUE(waitOpened(menu, true));
    QQuickItem* moveItem = nullptr;
    for (auto* c: menu->findChildren<QQuickItem*>()) {
        if (c->objectName() == "moveToItem") {
            moveItem = c;
        }
    }
    click(moveItem);
    QObject* dialog = find("transferDialog");
    ASSERT_TRUE(waitOpened(dialog, true));
    auto* box = find<QQuickItem>("transferLibraryBox");
    ASSERT_NE(box, nullptr);
    const QVariantList libs = box->property("model").toList();
    int downloadsIndex = -1;
    for (int i = 0; i < libs.size(); ++i) {
        if (libs[i].toMap().value("downloads").toBool()) {
            downloadsIndex = i;
        }
    }
    ASSERT_GE(downloadsIndex, 0) << "the Downloads folder is offered";
    box->setProperty("currentIndex", downloadsIndex);
    QMetaObject::invokeMethod(box, "activated", Q_ARG(int, downloadsIndex));
    wait(50);
    auto* folders = find<QQuickItem>("transferFolders");
    ASSERT_GE(folders->property("count").toInt(), 1);
    click(itemAt(folders, 0));

    // Into Downloads: asked first
    QObject* warning = find("temporaryImportDialog");
    ASSERT_TRUE(waitOpened(warning, true));
    EXPECT_TRUE(fs::exists(root / "notes.xopp")) << "not before the answer";
    QMetaObject::invokeMethod(warning, "accept");
    wait(100);
    EXPECT_TRUE(fs::exists(downloads / "notes.xopp"));
    EXPECT_FALSE(fs::exists(root / "notes.xopp"));
    QFile::remove(config + "/user-dirs.dirs");
}

// Markdown: written beside the page into a box (a text in the layer "Markdown"), opened again with the text tool.
TEST_F(MainWindowTest, theWritingButtonWritesMarkdownOnThePageItsSourceIsInItsMenu) {
    window->resize(1920, 1200);  // (the button on the toolbox's rail, not in its stack of fixed tools)
    wait(100);
    auto* panel = find<QQuickItem>("markdownPanel");
    auto* button = find<QQuickItem>("textModeButton");
    ASSERT_NE(panel, nullptr);
    ASSERT_NE(button, nullptr);
    xqt::CanvasView* view = controller->tabManager().currentView();
    ASSERT_NE(view, nullptr);

    // Markdown chosen in the button's menu: written on the page, formatted while typing (not beside it)
    QMetaObject::invokeMethod(find<QObject>("markdownItem"), "triggered");
    until([&] { return view->getMarkdownEditor() != nullptr; });
    ASSERT_NE(view->getMarkdownEditor(), nullptr);
    EXPECT_FALSE(panel->isVisible());
    EXPECT_TRUE(controller->markdownOnPage());
    EXPECT_TRUE(button->property("checked").toBool());
    type("# Title");
    EXPECT_EQ(view->getMarkdownEditor()->text(), "# Title");

    // The button again: done; once more (it remembers Markdown): on the page again, the cursor after the text
    click(button);
    until([&] { return view->getMarkdownEditor() == nullptr; });
    EXPECT_FALSE(controller->markdownOnPage());
    EXPECT_FALSE(button->property("checked").toBool());
    click(button);
    until([&] { return view->getMarkdownEditor() != nullptr; });
    ASSERT_NE(view->getMarkdownEditor(), nullptr);
    EXPECT_FALSE(panel->isVisible());
    type(" two");
    EXPECT_EQ(view->getMarkdownEditor()->text(), "# Title two") << "the cursor at the end of the page's text";

    // The source beside the page: the menu's other entry takes the text being written along
    QMetaObject::invokeMethod(find<QObject>("markdownSourceItem"), "triggered");
    until([&] { return panel->isVisible(); });
    ASSERT_TRUE(panel->isVisible());
    EXPECT_EQ(view->getMarkdownEditor(), nullptr);
    EXPECT_EQ(find<QQuickItem>("markdownArea")->property("text").toString(), QStringLiteral("# Title two"));
}

TEST_F(MainWindowTest, markdownBoxIsWrittenAndOpenedAgainWithTheTextTool) {
    controller->setMarkdownInPanel(true);  // (the text tool opens it beside the page)
    auto* panel = find<QQuickItem>("markdownPanel");
    ASSERT_NE(panel, nullptr);
    auto* markdownItem = find<QObject>("markdownSourceItem");  // in the menu of the writing button: beside the page
    ASSERT_NE(markdownItem, nullptr);
    QMetaObject::invokeMethod(markdownItem, "triggered");
    until([&] { return panel->isVisible(); });
    ASSERT_TRUE(panel->isVisible());
    EXPECT_TRUE(controller->markdownActive());
    auto* area = find<QQuickItem>("markdownArea");
    ASSERT_TRUE(area->hasActiveFocus());

    type("# Notes");
    key(Qt::Key_Return);
    type("- one");
    key(Qt::Key_Return);  // the list goes on
    type("two");
    key(Qt::Key_Return);
    key(Qt::Key_Return);  // an empty item ends the list
    type("Some ");
    key(Qt::Key_B, Qt::ControlModifier);
    type("bold");
    wait(300);

    auto* session = controller->tabManager().currentSession();
    PageRef page = session->getDocument()->getPage(0);
    Layer* layer = xqt::md::markdownLayer(page);
    ASSERT_NE(layer, nullptr);
    const Text* box = xqt::md::boxOf(*layer);
    ASSERT_NE(box, nullptr);
    const std::string source = "# Notes\n- one\n- two\n\nSome **bold**";
    EXPECT_EQ(box->getText(), source);
    EXPECT_TRUE(controller->modified());
    if (qEnvironmentVariableIsSet("XQT_TEST_SHOT")) {
        wait(1500);  // (the software renderer is slow)
        window->grabWindow().save(qEnvironmentVariable("XQT_TEST_SHOT"));
    }
    click(find<QQuickItem>("markdownDone"));
    EXPECT_FALSE(panel->isVisible());
    EXPECT_FALSE(controller->markdownActive());

    // The text tool on the box opens it again (not the text of the source in a text box)
    controller->selectTool("text");
    wait(200);  // (the zoom from before the panel comes back)
    QSignalSpy requested(controller.get(), &AppController::markdownRequested);
    auto* canvasItem = find<QQuickItem>("canvas");
    auto* view = qobject_cast<xqt::CanvasView*>(canvasItem->property("view").value<QObject*>());
    ASSERT_NE(view, nullptr);
    const auto r = xqt::md::boxRect(*xqt::md::boxOf(*layer));
    view->getViewController().scrollToPageRect(0, QRectF(r.x, r.y, r.width, r.height));
    wait(100);
    const QPointF onBox = view->pageViewRect(0).topLeft() +
                          QPointF(r.x + 20, r.y + r.height / 2) * view->getViewController().zoom();
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, canvasItem->mapToScene(onBox).toPoint());
    until([&] { return panel->isVisible(); });
    EXPECT_EQ(requested.count(), 1) << "tool " << controller->tool().toStdString() << " at " << onBox.x() << ","
                                    << onBox.y() << " box " << r.x << "," << r.y << " " << r.width << "x" << r.height;
    ASSERT_TRUE(panel->isVisible());
    EXPECT_EQ(area->property("text").toString().toStdString(), source);
    click(find<QQuickItem>("markdownCancel"));
    EXPECT_EQ(xqt::md::boxOf(*layer)->getText(), source);

    // One undo step for the whole text
    controller->undo();
    EXPECT_EQ(xqt::md::boxOf(*layer), nullptr);
}

// Formulas in the Markdown text ($…$, $$…$$) are drawn; one that cannot be drawn is its source in red, and resting
// the mouse on it says why.
TEST_F(MainWindowTest, markdownFormulasAndTheErrorOfOneOnHover) {
    controller->setMarkdownInPanel(true);
    auto* panel = find<QQuickItem>("markdownPanel");
    ASSERT_NE(panel, nullptr);
    QMetaObject::invokeMethod(find<QObject>("markdownSourceItem"), "triggered");
    until([&] { return panel->isVisible(); });
    ASSERT_TRUE(panel->isVisible());
    find<QQuickItem>("markdownArea")->setProperty(
            "text", QStringLiteral("Energy $E = mc^2$ and $\\frac{a}{b}$.\n\n$$\n\\sum_{k=1}^n k = \\frac{n(n+1)}{2}\n$$"
                                   "\n\nA broken one: $\\hline$ here.\n"));
    wait(300);
    click(find<QQuickItem>("markdownDone"));
    ASSERT_FALSE(panel->isVisible());

    auto* session = controller->tabManager().currentSession();
    Layer* layer = xqt::md::markdownLayer(session->getDocument()->getPage(0));
    ASSERT_NE(layer, nullptr);
    const Text* box = xqt::md::boxOf(*layer);
    ASSERT_NE(box, nullptr);
    // Where the broken formula is drawn (page coordinates)
    std::optional<xqt::md::Rect> broken;
    int drawn = 0;
    for (const auto& it: xqt::md::cachedLayout(box->getText(), xqt::md::styleOf(*box)).items) {
        for (const auto& m: it.maths) {
            if (m.error.empty()) {
                ++drawn;
            } else {
                broken = xqt::md::textRects(it, m.start, m.start + m.length).at(0);
            }
        }
    }
    EXPECT_EQ(drawn, 3);
    ASSERT_TRUE(broken.has_value());
    auto* canvasItem = find<QQuickItem>("canvas");
    auto* view = qobject_cast<xqt::CanvasView*>(canvasItem->property("view").value<QObject*>());
    ASSERT_NE(view, nullptr);
    const auto& shift = box->getTransformation().shift;
    view->getViewController().scrollToPageRect(0, QRectF(shift.x, shift.y, 300, 200));
    wait(200);
    if (qEnvironmentVariableIsSet("XQT_TEST_SHOT")) {
        wait(1500);  // (the software renderer is slow)
        window->grabWindow().save(qEnvironmentVariable("XQT_TEST_SHOT"));
    }
    const QPointF onFormula =
            view->pageViewRect(0).topLeft() +
            QPointF(shift.x + broken->x + broken->width / 2, shift.y + broken->y + broken->height / 2) *
                    view->getViewController().zoom();
    auto* tip = find<QObject>("mathErrorTip");
    ASSERT_NE(tip, nullptr);
    EXPECT_FALSE(tip->property("visible").toBool());
    QTest::mouseMove(window, canvasItem->mapToScene(onFormula).toPoint());
    until([&] { return tip->property("visible").toBool(); });
    EXPECT_TRUE(tip->property("visible").toBool());
    const QString tipText = tip->property("text").toString();
    EXPECT_TRUE(tipText.contains(QStringLiteral("hline"))) << tipText.toStdString();
    if (qEnvironmentVariableIsSet("XQT_TEST_SHOT")) {
        wait(500);
        window->grabWindow().save(
                qEnvironmentVariable("XQT_TEST_SHOT").replace(QStringLiteral(".png"), QStringLiteral("-tip.png")));
    }
    // The mouse goes on: the tip goes
    QTest::mouseMove(window, canvasItem->mapToScene(onFormula + QPointF(0, 200)).toPoint());
    until([&] { return !tip->property("visible").toBool(); });
    EXPECT_FALSE(tip->property("visible").toBool());
}

// Markdown text boxes: the text tool places them anywhere; edited on the page (the source is shown while editing),
// drawn formatted. An ordinary text (Xournal++'s) is edited as it is.
TEST_F(MainWindowTest, markdownTextBoxesAnywhereWithTheTextTool) {
    controller->setMarkdownInPanel(false);  // (written on the page)
    controller->setMarkdownFontSize(10);
    controller->selectTool("text");
    auto* canvasItem = find<QQuickItem>("canvas");
    auto* view = qobject_cast<xqt::CanvasView*>(canvasItem->property("view").value<QObject*>());
    ASSERT_NE(view, nullptr);
    view->getViewController().scrollToPageRect(0, QRectF(200, 300, 200, 300));
    wait(100);
    const auto pagePoint = [&](double x, double y) {
        return canvasItem
                ->mapToScene(view->pageViewRect(0).topLeft() + QPointF(x, y) * view->getViewController().zoom())
                .toPoint();
    };
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, pagePoint(200, 300));
    wait(50);
    ASSERT_NE(view->getMarkdownEditor(), nullptr) << "written on the page";
    type("Some **bold**");
    key(Qt::Key_Escape);
    EXPECT_EQ(view->getMarkdownEditor(), nullptr);
    if (qEnvironmentVariableIsSet("XQT_TEST_SHOT")) {
        wait(1500);  // (the software renderer is slow)
        window->grabWindow().save(qEnvironmentVariable("XQT_TEST_SHOT"));
    }

    auto* session = controller->tabManager().currentSession();
    PageRef page = session->getDocument()->getPage(0);
    Layer* layer = xqt::md::markdownLayer(page);
    ASSERT_NE(layer, nullptr);
    const Text* box = xqt::md::boxAt(*layer, 205, 300);
    ASSERT_NE(box, nullptr);
    EXPECT_EQ(box->getText(), "Some **bold**");
    EXPECT_EQ(box->getFontSize(), 10) << "the size of Markdown text";
    EXPECT_GT(box->getWrap(), 100) << "as wide as there is room";
    EXPECT_NE(page->getSelectedLayer(), layer) << "the pen still writes into its layer";

    // A tap on it edits it on the page again
    QSignalSpy requested(controller.get(), &AppController::markdownRequested);
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, pagePoint(210, 300));
    wait(50);
    ASSERT_NE(view->getMarkdownEditor(), nullptr);
    EXPECT_EQ(view->getMarkdownEditor()->text(), "Some **bold**");
    EXPECT_EQ(requested.count(), 0);
    key(Qt::Key_Escape);

    // An ordinary text of Xournal++: a tap edits it as it is (not as Markdown), and it stays one
    addXournalText(*controller, 0, 200, 500, "plain");
    wait(50);
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, pagePoint(204, 505));
    wait(50);
    ASSERT_NE(view->getTextEditor(), nullptr) << "an ordinary text box";
    EXPECT_FALSE(view->getTextEditor()->isMarkdown());
    key(Qt::Key_End);
    type(" text");
    key(Qt::Key_Escape);
    EXPECT_EQ(layer->getElements().size(), 1u) << "nothing went into the Markdown layer";
    bool plain = false;
    for (const auto& e: page->getSelectedLayer()->getElements()) {
        plain = plain || (e->getType() == ELEMENT_TEXT && static_cast<const Text*>(e.get())->getText() == "plain text" &&
                          !static_cast<const Text*>(e.get())->isMarkdown());
    }
    EXPECT_TRUE(plain);
    // Elsewhere: a Markdown text box again
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, pagePoint(200, 650));
    wait(50);
    EXPECT_NE(view->getMarkdownEditor(), nullptr);
    EXPECT_EQ(view->getTextEditor(), nullptr);
    key(Qt::Key_Escape);
}

// A Markdown text box written on a page: the undo and redo buttons go through the text being written as Ctrl+Z and
// Ctrl+Shift+Z do (they ended the edit and undid all of it at once); once it is done, the whole edit is one step.
TEST_F(MainWindowTest, theUndoAndRedoButtonsFollowAMarkdownBoxBeingWritten) {
    controller->setMarkdownInPanel(false);  // (written on the page)
    controller->selectTool("text");
    auto* canvasItem = find<QQuickItem>("canvas");
    auto* view = qobject_cast<xqt::CanvasView*>(canvasItem->property("view").value<QObject*>());
    ASSERT_NE(view, nullptr);
    view->getViewController().scrollToPageRect(0, QRectF(200, 300, 200, 300));
    wait(100);
    const auto pagePoint = [&](double x, double y) {
        return canvasItem
                ->mapToScene(view->pageViewRect(0).topLeft() + QPointF(x, y) * view->getViewController().zoom())
                .toPoint();
    };
    auto* undoButton = find<QQuickItem>("toolboxUndoButton");
    auto* redoButton = find<QQuickItem>("toolboxRedoButton");
    ASSERT_NE(undoButton, nullptr);
    ASSERT_NE(redoButton, nullptr);
    ASSERT_TRUE(undoButton->isVisible());
    ASSERT_TRUE(redoButton->isVisible());
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, pagePoint(200, 300));
    wait(50);
    xqt::MarkdownEditor* editor = view->getMarkdownEditor();
    ASSERT_NE(editor, nullptr);
    type("Some");
    key(Qt::Key_Space);
    type("words");
    EXPECT_TRUE(undoButton->isEnabled());
    EXPECT_FALSE(redoButton->isEnabled());
    click(undoButton);
    ASSERT_EQ(view->getMarkdownEditor(), editor) << "still writing";
    EXPECT_EQ(editor->text(), "Some ") << "one step back, as Ctrl+Z";
    EXPECT_TRUE(redoButton->isEnabled());
    click(redoButton);
    EXPECT_EQ(editor->text(), "Some words");
    EXPECT_FALSE(redoButton->isEnabled());

    // Done: the whole edit is one step of the document
    key(Qt::Key_Escape);
    ASSERT_EQ(view->getMarkdownEditor(), nullptr);
    const PageRef page = controller->tabManager().currentSession()->getDocument()->getPage(0);
    const auto box = [&]() -> const Text* {
        Layer* layer = xqt::md::markdownLayer(page);
        return layer ? xqt::md::boxAt(*layer, 205, 300) : nullptr;
    };
    ASSERT_NE(box(), nullptr);
    EXPECT_TRUE(undoButton->isEnabled());
    click(undoButton);
    EXPECT_EQ(box(), nullptr) << "the box is gone";
    EXPECT_TRUE(redoButton->isEnabled());
    click(redoButton);
    ASSERT_NE(box(), nullptr);
    EXPECT_EQ(box()->getText(), "Some words");
}

// Markdown text boxes are selected (rectangle, lasso, tap) and moved like other elements: in their layer
// "Markdown", which is the selected layer only while they are selected.
TEST_F(MainWindowTest, markdownTextBoxesAreSelectedAndMoved) {
    controller->setMarkdownInPanel(false);  // (written on the page)
    controller->setMarkdownFontSize(10);
    controller->selectTool("text");
    auto* canvasItem = find<QQuickItem>("canvas");
    auto* view = qobject_cast<xqt::CanvasView*>(canvasItem->property("view").value<QObject*>());
    ASSERT_NE(view, nullptr);
    view->getViewController().scrollToPageRect(0, QRectF(100, 150, 350, 300));
    wait(100);
    const auto pagePoint = [&](double x, double y) {
        return canvasItem
                ->mapToScene(view->pageViewRect(0).topLeft() + QPointF(x, y) * view->getViewController().zoom())
                .toPoint();
    };
    const auto drag = [&](QPoint from, QPoint to) {
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, from);
        for (int i = 1; i <= 10; ++i) {
            QTest::mouseMove(window, from + (to - from) * i / 10);
            wait(10);
        }
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, to);
        wait(50);
    };
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, pagePoint(150, 200));
    wait(50);
    type("# Moved box");
    key(Qt::Key_Escape);

    auto* session = controller->tabManager().currentSession();
    PageRef page = session->getDocument()->getPage(0);
    Layer* layer = xqt::md::markdownLayer(page);
    ASSERT_NE(layer, nullptr);
    Text* box = xqt::md::boxAt(*layer, 155, 200);
    ASSERT_NE(box, nullptr);
    ASSERT_TRUE(box->isMarkdown());
    const auto before = box->getBoundingBox();
    const Layer* penLayer = page->getSelectedLayer();
    ASSERT_NE(penLayer, layer);

    // A rectangle around it selects it
    controller->selectTool("selectRect");
    drag(pagePoint(before.x - 10, before.y - 10), pagePoint(before.x + before.width + 10, before.y + before.height + 10));
    ASSERT_TRUE(controller->edit().hasSelection());
    EXPECT_EQ(page->getSelectedLayer(), layer) << "while it is selected";
    if (qEnvironmentVariableIsSet("XQT_TEST_SHOT")) {
        wait(1500);  // (the software renderer is slow)
        window->grabWindow().save(qEnvironmentVariable("XQT_TEST_SHOT"));
    }

    // Dragged by (40, 60) points
    const QPoint inside = pagePoint(before.x + before.width / 2, before.y + before.height / 2);
    drag(inside, pagePoint(before.x + before.width / 2 + 40, before.y + before.height / 2 + 60));
    // A tap elsewhere ends the selection (with any tool: it only deselects)
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, pagePoint(420, 430));
    wait(50);
    EXPECT_FALSE(controller->edit().hasSelection());
    EXPECT_EQ(page->getSelectedLayer(), penLayer) << "the pen writes into its layer again";
    ASSERT_EQ(layer->getElements().size(), 1u);
    const auto* moved = static_cast<const Text*>(layer->getElements().front().get());
    EXPECT_TRUE(moved->isMarkdown()) << "still a Markdown text, in its layer";
    EXPECT_NEAR(moved->getBoundingBox().x, before.x + 40, 3);
    EXPECT_NEAR(moved->getBoundingBox().y, before.y + 60, 3);
    EXPECT_NEAR(moved->getBoundingBox().width, before.width, 0.5) << "the drawn box moved as a whole";

    // A lasso around it, then Delete; undo brings it back
    controller->selectTool("selectRegion");
    const auto b = moved->getBoundingBox();
    const QPoint a = pagePoint(b.x - 15, b.y - 15);
    const QPoint c = pagePoint(b.x + b.width + 15, b.y + b.height + 15);
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, a);
    for (const QPoint& p: {QPoint(c.x(), a.y()), c, QPoint(a.x(), c.y()), a}) {
        for (int i = 1; i <= 5; ++i) {
            QTest::mouseMove(window, p);
            wait(5);
        }
    }
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, a);
    wait(50);
    ASSERT_TRUE(controller->edit().hasSelection());
    controller->keyTarget().deleteSelection();
    EXPECT_TRUE(layer->getElements().empty());
    EXPECT_EQ(page->getSelectedLayer(), penLayer);
    controller->undo();
    EXPECT_EQ(layer->getElements().size(), 1u);
}

// Markdown text boxes written beside the page: the page shows them formatted while typing.
TEST_F(MainWindowTest, markdownTextBoxesAreWrittenBesideThePage) {
    controller->setMarkdownInPanel(true);
    controller->setMarkdownFontSize(10);
    controller->selectTool("text");
    auto* panel = find<QQuickItem>("markdownPanel");
    auto* area = find<QQuickItem>("markdownArea");
    auto* canvasItem = find<QQuickItem>("canvas");
    auto* view = qobject_cast<xqt::CanvasView*>(canvasItem->property("view").value<QObject*>());
    ASSERT_NE(view, nullptr);
    view->getViewController().scrollToPageRect(0, QRectF(100, 250, 350, 200));
    wait(100);
    const auto pagePoint = [&](double x, double y) {
        return canvasItem
                ->mapToScene(view->pageViewRect(0).topLeft() + QPointF(x, y) * view->getViewController().zoom())
                .toPoint();
    };
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, pagePoint(150, 300));
    until([&] { return panel->isVisible(); });
    ASSERT_TRUE(panel->isVisible());
    EXPECT_FALSE(controller->markdownIsPageText()) << "a text box, not the page's text";
    EXPECT_EQ(view->getTextEditor(), nullptr) << "not edited on the page";
    ASSERT_TRUE(area->hasActiveFocus());
    type("## Box");
    key(Qt::Key_Return);
    type("- one");
    wait(300);

    // Live on the page, where it was tapped
    auto* session = controller->tabManager().currentSession();
    PageRef page = session->getDocument()->getPage(0);
    Layer* layer = xqt::md::markdownLayer(page);
    ASSERT_NE(layer, nullptr);
    const Text* box = xqt::md::boxAt(*layer, 155, 300);
    ASSERT_NE(box, nullptr);
    EXPECT_EQ(box->getText(), "## Box\n- one");
    EXPECT_TRUE(box->isMarkdown());
    EXPECT_NEAR(box->getTransformation().shift.x, 150, 1);  // (where it was tapped, to the pixel)
    EXPECT_EQ(box->getFontSize(), 10);
    if (qEnvironmentVariableIsSet("XQT_TEST_SHOT")) {
        wait(1500);  // (the software renderer is slow)
        window->grabWindow().save(qEnvironmentVariable("XQT_TEST_SHOT"));
    }
    click(find<QQuickItem>("markdownDone"));
    EXPECT_FALSE(panel->isVisible());

    // A tap on it opens it again; the page's own text is another one
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, pagePoint(160, 300));
    until([&] { return panel->isVisible(); });
    ASSERT_TRUE(panel->isVisible());
    EXPECT_EQ(area->property("text").toString().toStdString(), "## Box\n- one");
    click(find<QQuickItem>("markdownCancel"));
    QMetaObject::invokeMethod(panel, "open", Q_ARG(QVariant, QVariant(0)));
    EXPECT_TRUE(controller->markdownIsPageText());
    EXPECT_EQ(area->property("text").toString(), QString()) << "the page has no text of its own yet";
    click(find<QQuickItem>("markdownCancel"));

    controller->undo();
    EXPECT_EQ(xqt::md::boxAt(*layer, 155, 300), nullptr) << "one undo step for the box";
}

// Pasted into the Markdown beside the page: formulas as chat apps write them, \( \) and \[ \], become $ $ and $$ $$
// (the same as on the page), in one undo step of the text; other text is pasted by the TextArea as always.
TEST_F(MainWindowTest, markdownPanelPastesTexDelimitersAsDollars) {
    auto* panel = find<QQuickItem>("markdownPanel");
    auto* area = find<QQuickItem>("markdownArea");
    QMetaObject::invokeMethod(panel, "open", Q_ARG(QVariant, QVariant(0)));
    ASSERT_TRUE(panel->isVisible());
    area->forceActiveFocus();
    ASSERT_TRUE(area->hasActiveFocus());
    type("Say REPLACE here");
    // In place of a selection ("REPLACE")
    QMetaObject::invokeMethod(area, "select", Q_ARG(int, 4), Q_ARG(int, 11));
    QGuiApplication::clipboard()->setText("\\(E = mc^2\\) and \\(n\\)th");
    key(Qt::Key_V, Qt::ControlModifier);
    EXPECT_EQ(area->property("text").toString().toStdString(), "Say $E = mc^2$ and \\(n\\)th here");
    EXPECT_EQ(area->property("cursorPosition").toInt(), 26) << "after the pasted text";
    key(Qt::Key_Z, Qt::ControlModifier);
    EXPECT_EQ(area->property("text").toString().toStdString(), "Say REPLACE here") << "one undo step";
    // Nothing to convert: pasted as always
    area->setProperty("cursorPosition", 0);
    QGuiApplication::clipboard()->setText("plain ");
    key(Qt::Key_V, Qt::ControlModifier);
    EXPECT_EQ(area->property("text").toString().toStdString(), "plain Say REPLACE here");
    click(find<QQuickItem>("markdownCancel"));
}

// The page's Markdown text flows onto new pages while it is written.
TEST_F(MainWindowTest, markdownFlowsOntoNewPages) {
    auto* panel = find<QQuickItem>("markdownPanel");
    auto* area = find<QQuickItem>("markdownArea");
    QMetaObject::invokeMethod(panel, "open", Q_ARG(QVariant, QVariant(0)));
    ASSERT_TRUE(panel->isVisible());
    std::string text = "# A long text\n\n";
    for (int i = 0; i < 30; ++i) {
        text += "## Part " + std::to_string(i + 1) + "\n\n";
        for (int j = 0; j < 4; ++j) {
            text += "Some sentences of part " + std::to_string(i + 1) +
                    ", long enough to take a few lines on the page, so that the parts need several pages.\n\n";
        }
    }
    area->setProperty("text", QString::fromStdString(text));
    until([&] { return controller->pageCount() > 1; }, 3000);
    const int pages = controller->pageCount();
    EXPECT_GE(pages, 3);
    EXPECT_EQ(controller->markdownPage(), 0);
    EXPECT_EQ(controller->markdownLastPage(), pages - 1);
    if (qEnvironmentVariableIsSet("XQT_TEST_SHOT")) {
        controller->setZoomPercent(30);
        wait(2500);  // (the software renderer is slow)
        window->grabWindow().save(qEnvironmentVariable("XQT_TEST_SHOT"));
    }
    click(find<QQuickItem>("markdownDone"));
    controller->undo();
    EXPECT_EQ(controller->pageCount(), 1) << "one undo step: text and pages";
}

// Markdown written on the page, as in Typora: formatted while typing, the block with the cursor shows its Markdown.
TEST_F(MainWindowTest, markdownIsWrittenOnThePage) {
    controller->setMarkdownInPanel(false);
    controller->setMarkdownFontSize(10);
    controller->selectTool("text");
    auto* canvasItem = find<QQuickItem>("canvas");
    auto* view = qobject_cast<xqt::CanvasView*>(canvasItem->property("view").value<QObject*>());
    ASSERT_NE(view, nullptr);
    view->getViewController().scrollToPageRect(0, QRectF(100, 250, 350, 250));
    wait(100);
    const auto pagePoint = [&](double x, double y) {
        return canvasItem
                ->mapToScene(view->pageViewRect(0).topLeft() + QPointF(x, y) * view->getViewController().zoom())
                .toPoint();
    };
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, pagePoint(150, 300));
    wait(50);
    xqt::MarkdownEditor* editor = view->getMarkdownEditor();
    ASSERT_NE(editor, nullptr);
    EXPECT_FALSE(find<QQuickItem>("markdownPanel")->isVisible()) << "not beside the page";
    type("# Title");
    key(Qt::Key_Return);  // a new paragraph
    type("Some **bold** text");
    EXPECT_EQ(editor->text(), "# Title\n\nSome **bold** text");

    auto* session = controller->tabManager().currentSession();
    PageRef page = session->getDocument()->getPage(0);
    Layer* layer = xqt::md::markdownLayer(page);
    ASSERT_NE(layer, nullptr);
    Text* box = xqt::md::boxOf(*layer);
    ASSERT_NE(box, nullptr);
    EXPECT_EQ(box->getText(), editor->text()) << "the page has it while typing";
    EXPECT_TRUE(box->isInEditing()) << "drawn by the editor while it is written";
    if (qEnvironmentVariableIsSet("XQT_TEST_SHOT")) {
        wait(1500);  // (the software renderer is slow)
        window->grabWindow().save(qEnvironmentVariable("XQT_TEST_SHOT"));
    }

    // Keys: the line's start, words, undo in the text being written
    key(Qt::Key_Home);
    EXPECT_EQ(editor->cursorPosition(), 9u) << "the start of the line";
    key(Qt::Key_Right, Qt::ControlModifier);
    EXPECT_EQ(editor->cursorPosition(), 13u) << "after \"Some\"";
    key(Qt::Key_End);
    key(Qt::Key_Z, Qt::ControlModifier);
    EXPECT_EQ(editor->text(), "# Title\n\nSome **bold** ") << "the last word";
    key(Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
    EXPECT_EQ(editor->text(), "# Title\n\nSome **bold** text");

    // A tap on the heading puts the cursor there
    const auto r = xqt::md::boxRect(*box);
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, pagePoint(r.x + 1, r.y + 4));
    wait(50);
    EXPECT_EQ(view->getMarkdownEditor(), editor) << "still writing";
    EXPECT_LE(editor->cursorPosition(), 7u) << "in the heading";

    // Bold with Ctrl+B around a selection
    key(Qt::Key_End);
    key(Qt::Key_Left, Qt::ShiftModifier | Qt::ControlModifier);
    key(Qt::Key_B, Qt::ControlModifier);
    EXPECT_EQ(editor->text(), "# **Title**\n\nSome **bold** text");

    // Ctrl+Alt+M: the same text, its source beside the page
    key(Qt::Key_M, Qt::ControlModifier | Qt::AltModifier);
    auto* panel = find<QQuickItem>("markdownPanel");
    until([&] { return panel->isVisible(); });
    ASSERT_TRUE(panel->isVisible());
    EXPECT_EQ(view->getMarkdownEditor(), nullptr) << "not on the page any more";
    EXPECT_EQ(find<QQuickItem>("markdownArea")->property("text").toString().toStdString(),
              "# **Title**\n\nSome **bold** text");
    click(find<QQuickItem>("markdownDone"));
    box = xqt::md::boxOf(*layer);
    ASSERT_NE(box, nullptr);
    EXPECT_FALSE(box->isInEditing());
    controller->undo();
    EXPECT_EQ(xqt::md::boxOf(*layer), nullptr) << "one undo step for all of it";
}

// The page's text written on the page flows onto the next pages; the cursor goes with it.
TEST_F(MainWindowTest, markdownWrittenOnThePageFlowsOntoPages) {
    controller->setMarkdownInPanel(false);
    controller->selectTool("text");
    auto* canvasItem = find<QQuickItem>("canvas");
    auto* view = qobject_cast<xqt::CanvasView*>(canvasItem->property("view").value<QObject*>());
    ASSERT_NE(view, nullptr);
    view->startMarkdown(0, true, 100, 100);  // (the writing button's page text, on the page)
    xqt::MarkdownEditor* editor = view->getMarkdownEditor();
    ASSERT_NE(editor, nullptr);
    std::string text;
    for (int i = 0; i < 60; ++i) {
        text += "Paragraph " + std::to_string(i) + " with enough words to take a line or two of the page.\n\n";
    }
    QGuiApplication::clipboard()->setText(QString::fromStdString(text));
    key(Qt::Key_V, Qt::ControlModifier);
    EXPECT_EQ(editor->text(), text);
    ASSERT_GE(controller->pageCount(), 2);
    EXPECT_EQ(view->indexOf(&editor->getPage()), std::optional<size_t>(controller->pageCount() - 1))
            << "the cursor (at the end) is on the last page";
    key(Qt::Key_Home, Qt::ControlModifier);
    EXPECT_EQ(view->indexOf(&editor->getPage()), std::optional<size_t>(0)) << "back on the first page";
    key(Qt::Key_Escape);
    controller->undo();
    EXPECT_EQ(controller->pageCount(), 1);
}

// A tap on a task's check box switches it: with the hand tool (or a finger), and while writing on the page.
TEST_F(MainWindowTest, markdownCheckBoxesAreTapped) {
    controller->setMarkdownInPanel(false);
    controller->setMarkdownFontSize(10);
    controller->selectTool("text");
    auto* canvasItem = find<QQuickItem>("canvas");
    auto* view = qobject_cast<xqt::CanvasView*>(canvasItem->property("view").value<QObject*>());
    ASSERT_NE(view, nullptr);
    view->getViewController().scrollToPageRect(0, QRectF(100, 250, 350, 250));
    wait(100);
    const auto pagePoint = [&](double x, double y) {
        return canvasItem
                ->mapToScene(view->pageViewRect(0).topLeft() + QPointF(x, y) * view->getViewController().zoom())
                .toPoint();
    };
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, pagePoint(150, 300));
    wait(50);
    ASSERT_NE(view->getMarkdownEditor(), nullptr);
    type("- [ ] milk");
    key(Qt::Key_Return);
    key(Qt::Key_Return);  // (the list ends)
    type("Shopping");
    key(Qt::Key_Escape);

    auto* session = controller->tabManager().currentSession();
    Layer* layer = xqt::md::markdownLayer(session->getDocument()->getPage(0));
    ASSERT_NE(layer, nullptr);
    const auto box = [&] { return xqt::md::boxOf(*layer); };
    ASSERT_NE(box(), nullptr);
    const std::string before = box()->getText();
    ASSERT_EQ(before, "- [ ] milk\n\nShopping") << "Enter on an empty item: the list ends, a paragraph follows";
    const auto checkBox = [&](size_t active) {
        const auto& l = xqt::md::cachedLayout(box()->getText(), xqt::md::styleOf(*box()), active);
        EXPECT_EQ(l.checkBoxes.size(), 1u) << box()->getText();
        if (l.checkBoxes.empty()) {
            return QPoint();
        }
        const auto& at = box()->getTransformation().shift;
        const auto& b = l.checkBoxes.front();
        return pagePoint(at.x + b.x + b.size / 2, at.y + b.y + b.size / 2);
    };

    // The hand tool: switched, one undo step
    controller->selectTool("hand");
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, checkBox(xqt::md::NO_SOURCE));
    wait(50);
    EXPECT_NE(box()->getText().find("- [x] milk"), std::string::npos) << box()->getText();
    controller->undo();
    EXPECT_EQ(box()->getText(), before);

    // While writing on the page (the cursor in the paragraph after the list)
    controller->selectTool("text");
    const auto r = xqt::md::boxRect(*box());
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, pagePoint(r.x + r.width - 5, r.y + r.height - 3));
    wait(50);
    xqt::MarkdownEditor* editor = view->getMarkdownEditor();
    ASSERT_NE(editor, nullptr);
    const size_t cursor = editor->cursorPosition();
    ASSERT_GT(cursor, before.find("Shopping")) << "in the paragraph";
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, checkBox(cursor));
    wait(50);
    EXPECT_EQ(view->getMarkdownEditor(), editor) << "still writing";
    EXPECT_NE(editor->text().find("- [x] milk"), std::string::npos) << editor->text();
    EXPECT_EQ(editor->cursorPosition(), cursor) << "the cursor stays";
    key(Qt::Key_Z, Qt::ControlModifier);
    EXPECT_EQ(editor->text(), before) << "undone in the text being written";
    key(Qt::Key_Escape);
}

// --- Hybrid PDF (qt/docs/features/hybrid-pdf.md) ---------------------------------------------------------------------

namespace {
void makeLecturePdf(const QString& file, int pages) {
    cairo_surface_t* s = cairo_pdf_surface_create(file.toUtf8().constData(), 595, 842);
    cairo_t* cr = cairo_create(s);
    cairo_set_font_size(cr, 24);
    for (int i = 0; i < pages; ++i) {
        cairo_move_to(cr, 72, 100);
        cairo_show_text(cr, ("lecturepage" + std::to_string(i + 1)).c_str());
        cairo_show_page(cr);
    }
    cairo_destroy(cr);
    cairo_surface_destroy(s);
}

/// A stroke on a page of the current document, through the undo stack (the document is changed).
void drawStroke(xqt::DocumentSession& s, size_t pageNo) {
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

size_t strokesOn(Document& doc, size_t pageNo) {
    size_t n = 0;
    for (const Layer* l: doc.getPage(pageNo)->getLayers()) {
        for (const auto& e: l->getElementsView()) {
            n += e->getType() == ELEMENT_STROKE;
        }
    }
    return n;
}
}  // namespace

// Save as → PDF with notes: an annotated PDF gets "name.notes.pdf"; then Ctrl+S writes the hybrid PDF again, and
// More offers the .xopp for Xournal++ (also on every save, a setting). In the library the two are one document.
TEST_F(MainWindowTest, savedAsHybridPdfCtrlSKeepsItHybrid) {
    QTemporaryDir dir;
    const QString pdf = dir.filePath("lecture.pdf");
    makeLecturePdf(pdf, 3);
    ASSERT_TRUE(controller->openPath(pdf));
    xqt::DocumentSession* s = controller->tabManager().currentSession();
    drawStroke(*s, 1);
    ASSERT_NE(find("shareItem"), nullptr);  // (in the More menu: Share… for Xournal++ replaced "Export as .xopp")
    EXPECT_FALSE(controller->isHybrid());
    EXPECT_FALSE(controller->savesWithoutDialog()) << "Ctrl+S asks where (as before)";

    const QUrl suggestion = controller->suggestedHybridFile();
    EXPECT_EQ(suggestion.toLocalFile(), dir.filePath("lecture.notes.pdf"));
    ASSERT_TRUE(controller->saveAsHybrid(suggestion));
    EXPECT_TRUE(controller->isHybrid());
    EXPECT_FALSE(controller->modified());
    EXPECT_EQ(controller->title(), "lecture.notes.pdf");
    EXPECT_TRUE(xqt::HybridPdf::isHybrid(fs::path(dir.filePath("lecture.notes.pdf").toStdString())));
    const QByteArray original = [&] {
        QFile f(pdf);
        f.open(QIODevice::ReadOnly);
        return f.readAll();
    }();
    EXPECT_FALSE(original.contains("XournalQt")) << "the lecture itself is left alone";

    // Ctrl+S: the hybrid PDF again, with the new stroke
    drawStroke(*s, 2);
    key(Qt::Key_S, Qt::ControlModifier);
    until([&] { return !controller->anySaving(); }, 20000);  // (saved in the background)
    EXPECT_FALSE(controller->modified());
    auto reopened = xqt::DocumentSession::loadFile(fs::path(dir.filePath("lecture.notes.pdf").toStdString()));
    ASSERT_TRUE(reopened.document);
    EXPECT_TRUE(reopened.hybrid);
    EXPECT_EQ(strokesOn(*reopened.document, 2), 1u);

    // A .xopp for Xournal++ on every save
    auto* settings = qobject_cast<xqt::SettingsModel*>(controller->settingsModel());
    EXPECT_FALSE(settings->get("hybridExportXopp").toBool()) << "off by default";
    settings->set("hybridExportXopp", true);
    drawStroke(*s, 0);
    key(Qt::Key_S, Qt::ControlModifier);
    until([&] { return !controller->anySaving(); }, 20000);
    settings->set("hybridExportXopp", false);
    const fs::path xopp = dir.filePath("lecture.notes.xopp").toStdString();
    ASSERT_TRUE(fs::exists(xopp));
    EXPECT_TRUE(fs::exists(dir.filePath(".lecture.notes.pages.pdf").toStdString())) << "its PDF, hidden";
    auto exported = xqt::DocumentSession::loadFile(xopp);
    ASSERT_TRUE(exported.document) << exported.error;
    EXPECT_EQ(strokesOn(*exported.document, 0), 1u);
    const auto item = xqt::DocumentFiles::itemOf(xopp);
    EXPECT_TRUE(item.hybrid);
    EXPECT_EQ(item.main(), fs::path(dir.filePath("lecture.notes.pdf").toStdString())) << "one card: the hybrid PDF";
    EXPECT_TRUE(controller->suggestedExportFile().toLocalFile().endsWith("lecture.notes_export.pdf"))
            << "Export as PDF never overwrites the hybrid PDF";
}

// "Save notes into the PDF itself" (off by default) explains itself once; then Ctrl+S on an annotated PDF writes the
// notes into it without asking, keeping "name.original.pdf".
TEST_F(MainWindowTest, notesGoIntoThePdfItselfIfWanted) {
    auto* settings = qobject_cast<xqt::SettingsModel*>(controller->settingsModel());
    EXPECT_FALSE(settings->get("hybridIntoPdf").toBool()) << "off by default";
    QObject* sheet = find("settingsPage");
    key(Qt::Key_Comma, Qt::ControlModifier);
    ASSERT_TRUE(waitOpened(sheet, true));
    click(findItem("documentsTab"));
    auto* toggle = findItem("hybridIntoPdfSwitch");
    ASSERT_NE(toggle, nullptr);
    until([&] { return toggle->isVisible(); });
    scrollIntoView(toggle);
    click(toggle);
    EXPECT_TRUE(settings->get("hybridIntoPdf").toBool());
    QObject* explanation = find("intoPdfExplanation");
    ASSERT_NE(explanation, nullptr);
    EXPECT_TRUE(waitOpened(explanation, true)) << "explained the first time";
    QMetaObject::invokeMethod(explanation, "close");
    ASSERT_TRUE(waitOpened(explanation, false));
    click(toggle);
    click(toggle);
    wait(100);
    EXPECT_FALSE(explanation->property("visible").toBool()) << "only once";
    key(Qt::Key_Escape);
    ASSERT_TRUE(waitOpened(sheet, false));

    QTemporaryDir dir;
    const QString pdf = dir.filePath("lecture.pdf");
    makeLecturePdf(pdf, 2);
    ASSERT_TRUE(controller->openPath(pdf));
    drawStroke(*controller->tabManager().currentSession(), 0);
    EXPECT_TRUE(controller->savesWithoutDialog());
    EXPECT_EQ(controller->suggestedHybridFile().toLocalFile(), pdf);
    key(Qt::Key_S, Qt::ControlModifier);
    until([&] { return !controller->anySaving(); }, 20000);  // (saved in the background)
    settings->set("hybridIntoPdf", false);
    EXPECT_FALSE(controller->modified());
    EXPECT_TRUE(controller->isHybrid());
    EXPECT_TRUE(xqt::HybridPdf::isHybrid(fs::path(pdf.toStdString())));
    EXPECT_TRUE(QFile::exists(dir.filePath("lecture.original.pdf")));
}

// The Save button held (or right-clicked): Save and Save as… (testers looked for Save as there,
// xournalpp/xournalpp#7770); a tap still saves
TEST_F(MainWindowTest, theSaveButtonHeldOffersSaveAs) {
    QObject* button = find("saveButton");
    ASSERT_NE(button, nullptr);
    EXPECT_TRUE(button->property("ownHold").toBool()) << "a hold of its own: no label above the finger";
    QObject* menu = find("saveMenu");
    ASSERT_NE(menu, nullptr);
    QMetaObject::invokeMethod(button, "pressAndHold");
    until([&] { return menu->property("visible").toBool(); });
    ASSERT_TRUE(menu->property("visible").toBool());
    QObject* saveAs = find("saveMenuSaveAsItem");
    ASSERT_NE(saveAs, nullptr);
    EXPECT_TRUE(saveAs->property("text").toString().startsWith(QString::fromUtf8("Save as…")));
    QMetaObject::invokeMethod(saveAs, "triggered");
    QObject* dialog = find("saveDialog");
    until([&] { return dialog->property("visible").toBool(); });
    EXPECT_TRUE(dialog->property("visible").toBool()) << "Save as… opens the dialog";
    QMetaObject::invokeMethod(dialog, "reject");
    until([&] { return !dialog->property("visible").toBool(); });
    EXPECT_FALSE(controller->anySaving());
}

// Save as offers both formats in one dialog: "Xournal notes (.xopp)", the default for new documents, and "PDF with
// notes, editable (.pdf)", the default for a document that is a hybrid PDF already. The extension typed wins over the
// chosen type; the file name follows the type. There is no separate "Save as hybrid PDF…" any more, and "Export as
// plain PDF…" says that it flattens.
TEST_F(MainWindowTest, saveAsOffersXoppAndPdfWithNotes) {
    auto* exportItem = find("exportPdfItem");
    ASSERT_NE(exportItem, nullptr);
    EXPECT_EQ(exportItem->property("text").toString(), QString::fromUtf8("Export as plain PDF…"));
    QObject* dialog = find("saveDialog");
    ASSERT_NE(dialog, nullptr);
    EXPECT_EQ(dialog->property("nameFilters").toStringList().size(), 2);
    auto filterIndex = [&] {
        auto* filter = dialog->property("selectedNameFilter").value<QObject*>();
        return filter ? filter->property("index").toInt() : -1;
    };
    auto setUp = [&](const char* format) {
        QMetaObject::invokeMethod(window, "setUpSaveDialog", Q_ARG(QVariant, QVariant(QString(format))));
    };

    // A new document: .xopp
    setUp("");
    EXPECT_EQ(filterIndex(), 0);
    EXPECT_TRUE(dialog->property("selectedFile").toUrl().toLocalFile().endsWith(".xopp"));
    EXPECT_EQ(dialog->property("defaultSuffix").toString(), "xopp");
    // Choosing the PDF type: the name follows
    auto* filter = dialog->property("selectedNameFilter").value<QObject*>();
    ASSERT_NE(filter, nullptr);
    filter->setProperty("index", 1);
    EXPECT_EQ(dialog->property("defaultSuffix").toString(), "pdf");
    EXPECT_TRUE(dialog->property("selectedFile").toUrl().toLocalFile().endsWith(".pdf"));
    filter->setProperty("index", 0);
    EXPECT_TRUE(dialog->property("selectedFile").toUrl().toLocalFile().endsWith(".xopp"));
    // It opens (the window's own dialog off-screen), and closes without saving
    QMetaObject::invokeMethod(window, "openSaveDialog", Q_ARG(QVariant, QVariant()), Q_ARG(QVariant, QVariant("pdf")));
    until([&] { return dialog->property("visible").toBool(); });
    EXPECT_TRUE(dialog->property("visible").toBool());
    EXPECT_EQ(filterIndex(), 1);
    QMetaObject::invokeMethod(dialog, "reject");
    until([&] { return !dialog->property("visible").toBool(); });
    EXPECT_FALSE(controller->anySaving());

    // The typed extension wins; without one, the chosen type
    QTemporaryDir dir;
    const auto url = [&](const char* name) { return QUrl::fromLocalFile(dir.filePath(name)); };
    EXPECT_TRUE(controller->savesAsPdf(url("a.pdf"), false));
    EXPECT_FALSE(controller->savesAsPdf(url("a.xopp"), true));
    EXPECT_TRUE(controller->savesAsPdf(url("a"), true));
    EXPECT_FALSE(controller->savesAsPdf(url("a"), false));
    EXPECT_EQ(controller->fileForFormat(url("a.xopp"), true), url("a.pdf"));
    EXPECT_EQ(controller->fileForFormat(url("a.pdf"), false), url("a.xopp"));
    makeLecturePdf(dir.filePath("lecture.pdf"), 1);
    EXPECT_EQ(controller->fileForFormat(url("lecture.xopp"), true), url("lecture.notes.pdf"))
            << "never over another PDF by default";

    // Saving with the PDF type chosen: a hybrid PDF; the next Save as offers the PDF first, with its own name
    drawStroke(*controller->tabManager().currentSession(), 0);
    QMetaObject::invokeMethod(window, "saveChosen", Q_ARG(QVariant, QVariant(url("notes"))),
                              Q_ARG(QVariant, QVariant(true)), Q_ARG(QVariant, QVariant()));
    until([&] { return !controller->anySaving(); }, 20000);
    EXPECT_TRUE(controller->isHybrid());
    EXPECT_TRUE(xqt::HybridPdf::isHybrid(fs::path(dir.filePath("notes.pdf").toStdString())));
    setUp("");
    EXPECT_EQ(filterIndex(), 1);
    EXPECT_EQ(dialog->property("selectedFile").toUrl().toLocalFile().toStdString(),
              url("notes.pdf").toLocalFile().toStdString());
    setUp("xopp");
    EXPECT_EQ(filterIndex(), 0);
    EXPECT_EQ(dialog->property("selectedFile").toUrl().toLocalFile().toStdString(),
              url("notes.xopp").toLocalFile().toStdString());

    // And back to .xopp with the Xournal type
    QMetaObject::invokeMethod(window, "saveChosen", Q_ARG(QVariant, QVariant(url("notes.xopp"))),
                              Q_ARG(QVariant, QVariant(false)), Q_ARG(QVariant, QVariant()));
    until([&] { return !controller->anySaving(); }, 20000);
    EXPECT_FALSE(controller->isHybrid());
    EXPECT_TRUE(QFile::exists(dir.filePath("notes.xopp")));
}

namespace {
/// Uses a fake for the system while it lives.
struct UseSystemApps {
    explicit UseSystemApps(xqt::SystemApps& apps) { xqt::SystemApps::setInstance(&apps); }
    ~UseSystemApps() { xqt::SystemApps::setInstance(nullptr); }
};
}  // namespace

// A document saved as "name.xopp" and then as a PDF with notes asks once what happens to the .xopp: to the trash (the
// default), kept up to date for Xournal++, or kept as it is. "Don't ask again" stores the choice, which Settings →
// Documents shows and changes. The .xopp open in another tab without changes: that tab is closed.
TEST_F(MainWindowTest, savingAXoppAsPdfAsksWhatHappensToIt) {
    FakeSystemApps fake;
    UseSystemApps use(fake);
    auto* settings = qobject_cast<xqt::SettingsModel*>(controller->settingsModel());
    settings->set("hybridOldXopp", "ask");  // (the tests share the config folder)
    QTemporaryDir dir;
    const auto url = [&](const char* name) { return QUrl::fromLocalFile(dir.filePath(name)); };
    xqt::DocumentSession* s = controller->tabManager().currentSession();
    drawStroke(*s, 0);
    ASSERT_TRUE(controller->saveAs(url("notes.xopp")));
    EXPECT_EQ(controller->oldXoppToAsk(), "notes.xopp");
    // The same .xopp in another tab, unchanged
    {
        auto other = xqt::DocumentSession::loadFile(dir.filePath("notes.xopp").toStdString());
        ASSERT_TRUE(other.document);
        controller->tabManager().addTab(
                std::make_unique<xqt::DocumentSession>(controller->context(), std::move(other.document)));
        controller->tabManager().setCurrentIndex(controller->tabManager().indexOf(s));
    }
    ASSERT_EQ(controller->tabCount(), 2);

    QObject* dialog = find("oldXoppDialog");
    ASSERT_NE(dialog, nullptr);
    QMetaObject::invokeMethod(window, "saveChosen", Q_ARG(QVariant, QVariant(url("notes.pdf"))),
                              Q_ARG(QVariant, QVariant(true)), Q_ARG(QVariant, QVariant()));
    ASSERT_TRUE(waitOpened(dialog, true)) << "asked before anything is written";
    EXPECT_FALSE(QFile::exists(dir.filePath("notes.pdf")));
    EXPECT_TRUE(find("oldXoppTrash")->property("checked").toBool()) << "the trash is the default";
    click(find<QQuickItem>("oldXoppSave"));
    ASSERT_TRUE(waitOpened(dialog, false));
    until([&] { return !controller->anySaving() && !QFile::exists(dir.filePath("notes.xopp")); }, 20000);
    EXPECT_TRUE(controller->isHybrid());
    EXPECT_TRUE(xqt::HybridPdf::isHybrid(fs::path(dir.filePath("notes.pdf").toStdString())));
    EXPECT_FALSE(QFile::exists(dir.filePath("notes.xopp")));
    EXPECT_TRUE(fake.trashed.contains(dir.filePath("notes.xopp")));
    EXPECT_EQ(controller->tabCount(), 1) << "the other tab of it is closed";
    EXPECT_EQ(controller->tabManager().currentSession(), s);
    auto* snackbarText = findItem("snackbarText");
    ASSERT_NE(snackbarText, nullptr);
    EXPECT_TRUE(snackbarText->property("text").toString().contains("moved to the trash"));
    EXPECT_EQ(settings->get("hybridOldXopp").toString(), "ask") << "asked again next time";

    // Keep it as it is, and don't ask again
    controller->newDocument();
    drawStroke(*controller->tabManager().currentSession(), 0);
    ASSERT_TRUE(controller->saveAs(url("other.xopp")));
    QMetaObject::invokeMethod(window, "saveChosen", Q_ARG(QVariant, QVariant(url("other.pdf"))),
                              Q_ARG(QVariant, QVariant(true)), Q_ARG(QVariant, QVariant()));
    ASSERT_TRUE(waitOpened(dialog, true));
    click(find<QQuickItem>("oldXoppKeep"));
    click(find<QQuickItem>("oldXoppDontAsk"));
    click(find<QQuickItem>("oldXoppSave"));
    ASSERT_TRUE(waitOpened(dialog, false));
    until([&] { return !controller->anySaving(); }, 20000);
    EXPECT_TRUE(controller->isHybrid());
    EXPECT_TRUE(QFile::exists(dir.filePath("other.xopp"))) << "kept";
    EXPECT_EQ(settings->get("hybridOldXopp").toString(), "keep") << "stored";

    // Not asked now
    controller->newDocument();
    drawStroke(*controller->tabManager().currentSession(), 0);
    ASSERT_TRUE(controller->saveAs(url("third.xopp")));
    EXPECT_EQ(controller->oldXoppToAsk(), "");
    QMetaObject::invokeMethod(window, "saveChosen", Q_ARG(QVariant, QVariant(url("third.pdf"))),
                              Q_ARG(QVariant, QVariant(true)), Q_ARG(QVariant, QVariant()));
    wait(100);
    EXPECT_FALSE(dialog->property("visible").toBool());
    until([&] { return !controller->anySaving(); }, 20000);
    EXPECT_TRUE(controller->isHybrid());
    EXPECT_TRUE(QFile::exists(dir.filePath("third.xopp")));

    // Settings → Documents shows the choice and goes back to asking
    QObject* sheet = find("settingsPage");
    key(Qt::Key_Comma, Qt::ControlModifier);
    ASSERT_TRUE(waitOpened(sheet, true));
    click(findItem("documentsTab"));
    auto* row = findItem("hybridOldXoppRow");
    ASSERT_NE(row, nullptr);
    until([&] { return row->isVisible(); });
    QQuickItem* combo = nullptr;
    for (QQuickItem* c: row->childItems()) {
        if (c->inherits("QQuickComboBox")) {
            combo = c;
        }
    }
    ASSERT_NE(combo, nullptr);
    EXPECT_EQ(combo->property("currentValue").toString(), "keep");
    settings->set("hybridOldXopp", "ask");
    wait(50);
    EXPECT_EQ(combo->property("currentValue").toString(), "ask");
    key(Qt::Key_Escape);
    ASSERT_TRUE(waitOpened(sheet, false));
}

// "Keep it updated for Xournal++": the .xopp the document was is written again from the PDF's notes, now and on
// every save (its PDF: the pages, hidden beside it); the annotated PDF itself is left alone. Removed by the user, it
// is not written again.
TEST_F(MainWindowTest, theOldXoppIsKeptUpdatedForXournalpp) {
    QTemporaryDir dir;
    const QString pdf = dir.filePath("lecture.pdf");
    makeLecturePdf(pdf, 3);
    ASSERT_TRUE(controller->openPath(pdf));
    xqt::DocumentSession* s = controller->tabManager().currentSession();
    drawStroke(*s, 0);
    const QUrl xoppUrl = QUrl::fromLocalFile(dir.filePath("lecture.xopp"));
    ASSERT_TRUE(controller->saveAs(xoppUrl));
    const fs::path xopp = xoppUrl.toLocalFile().toStdString();
    const fs::path notes = dir.filePath("lecture.notes.pdf").toStdString();
    EXPECT_EQ(controller->suggestedHybridFile().toLocalFile().toStdString(), notes.string());

    ASSERT_TRUE(controller->saveAsHybrid(QUrl::fromLocalFile(QString::fromStdString(notes.string())), "update"));
    until([&] { return !controller->anySaving(); }, 20000);
    EXPECT_TRUE(controller->isHybrid());
    EXPECT_EQ(xqt::HybridPdf::xoppExportOf(notes), xopp) << "recorded in the PDF";
    auto exported = xqt::DocumentSession::loadFile(xopp);
    ASSERT_TRUE(exported.document) << exported.error;
    EXPECT_EQ(strokesOn(*exported.document, 0), 1u);
    EXPECT_EQ(exported.document->getPdfFilepath(), fs::path(dir.filePath(".lecture.pages.pdf").toStdString()));
    {
        QFile f(pdf);
        ASSERT_TRUE(f.open(QIODevice::ReadOnly));
        EXPECT_FALSE(f.readAll().contains("XournalQt")) << "the lecture itself is left alone";
    }

    // On every save
    drawStroke(*s, 2);
    key(Qt::Key_S, Qt::ControlModifier);
    until([&] { return !controller->anySaving(); }, 20000);
    exported = xqt::DocumentSession::loadFile(xopp);
    ASSERT_TRUE(exported.document);
    EXPECT_EQ(strokesOn(*exported.document, 2), 1u);
    EXPECT_EQ(xqt::HybridPdf::xoppExportOf(notes), xopp);

    // Removed: no more
    fs::remove(xopp);
    drawStroke(*s, 1);
    key(Qt::Key_S, Qt::ControlModifier);
    until([&] { return !controller->anySaving(); }, 20000);
    EXPECT_FALSE(fs::exists(xopp));
    EXPECT_EQ(xqt::HybridPdf::xoppExportOf(notes), fs::path());
}

// Share… → "PDF with notes": a PDF as it is, a hybrid PDF saved first when changed, handed to the system (the file
// manager); or onto the clipboard as a file URL, the PDF's bytes and its path. A .xopp is never turned into a PDF
// unasked: the window asks, or a PDF copy is written and the document stays as it is.
TEST_F(MainWindowTest, sharingThePdfWithNotes) {
    FakeSystemApps fake;
    UseSystemApps use(fake);
    EXPECT_EQ(controller->shareStep(), "saveAs") << "a new document: Save as first";
    QTemporaryDir dir;
    const QString pdf = dir.filePath("lecture.pdf");
    makeLecturePdf(pdf, 2);
    ASSERT_TRUE(controller->openPath(pdf));
    EXPECT_EQ(controller->shareStep(), "share") << "a PDF without notes: itself";
    ASSERT_TRUE(controller->sharePdf(false));
    ASSERT_EQ(fake.shared, QStringList{pdf});

    // Through the window: ⋮ → Share… → PDF with notes
    xqt::DocumentSession* s = controller->tabManager().currentSession();
    const QString notes = dir.filePath("lecture.notes.pdf");
    drawStroke(*s, 0);
    ASSERT_TRUE(controller->saveAsHybrid(QUrl::fromLocalFile(notes)));
    drawStroke(*s, 1);
    EXPECT_EQ(controller->shareStep(), "save");
    QObject* dialog = find("shareDialog");
    ASSERT_NE(dialog, nullptr);
    QMetaObject::invokeMethod(dialog, "openFor", Q_ARG(QVariant, QVariant(QString())));
    ASSERT_TRUE(waitOpened(dialog, true));
    click(find<QQuickItem>("sharePdfChoice"));
    until([&] { return fake.shared.size() == 2; }, 20000);
    EXPECT_EQ(fake.shared.value(1), notes) << "saved first, then shown";
    EXPECT_FALSE(controller->modified());
    ASSERT_TRUE(waitOpened(dialog, false));

    // Saved incrementally since (Ctrl+S appends): written anew in one piece before it is shared, so that no earlier
    // revision with deleted ink goes along
    xqt::HybridPdf::compactAbove = 1000;  // (a small file: appended to, not compacted)
    drawStroke(*s, 0);
    key(Qt::Key_S, Qt::ControlModifier);
    until([&] { return !controller->anySaving(); }, 20000);
    xqt::HybridPdf::compactAbove = 0.25;
    const fs::path notesFile(notes.toStdString());
    EXPECT_TRUE(xqt::HybridPdf::hasEarlierRevisions(notesFile)) << "Ctrl+S appended";
    EXPECT_FALSE(controller->modified());
    EXPECT_EQ(controller->shareStep(), "save") << "earlier revisions: written anew first";
    ASSERT_TRUE(controller->sharePdf(false));
    until([&] { return fake.shared.size() == 3; }, 20000);
    EXPECT_EQ(fake.shared.value(2), notes);
    EXPECT_FALSE(xqt::HybridPdf::hasEarlierRevisions(notesFile));
    EXPECT_EQ(controller->shareStep(), "share");

    // The clipboard
    ASSERT_TRUE(controller->sharePdf(true));
    const QMimeData* data = QGuiApplication::clipboard()->mimeData();
    ASSERT_NE(data, nullptr);
    ASSERT_TRUE(data->hasUrls());
    EXPECT_EQ(data->urls().value(0).toLocalFile(), notes);
    EXPECT_TRUE(data->hasFormat("text/uri-list"));
    EXPECT_TRUE(data->data("application/pdf").startsWith("%PDF"));
    EXPECT_TRUE(data->text().contains(notes));
    auto* snackbarText = findItem("snackbarText");
    ASSERT_NE(snackbarText, nullptr);
    EXPECT_TRUE(snackbarText->property("text").toString().startsWith("PDF copied"));

    // A .xopp: asked; a PDF copy leaves the document as it is
    ASSERT_TRUE(controller->saveAs(QUrl::fromLocalFile(dir.filePath("lecture.xopp"))));
    EXPECT_EQ(controller->shareStep(), "ask");
    QMetaObject::invokeMethod(window, "sharePdfOf", Q_ARG(QVariant, QVariant(QString())), Q_ARG(QVariant, QVariant(false)),
                              Q_ARG(QVariant, QVariant(false)));
    QObject* ask = find("shareXoppDialog");
    ASSERT_NE(ask, nullptr);
    ASSERT_TRUE(waitOpened(ask, true));
    QMetaObject::invokeMethod(ask, "close");
    ASSERT_TRUE(waitOpened(ask, false));
    ASSERT_TRUE(controller->sharePdfCopy(QUrl::fromLocalFile(dir.filePath("copy.pdf")), false));
    until([&] { return fake.shared.size() == 4; }, 20000);
    EXPECT_EQ(fake.shared.value(3), dir.filePath("copy.pdf"));
    EXPECT_TRUE(xqt::HybridPdf::isHybrid(fs::path(dir.filePath("copy.pdf").toStdString())));
    EXPECT_FALSE(controller->isHybrid());
    EXPECT_EQ(controller->title(), "lecture.xopp");
    // Copied: a PDF copy in the cache
    ASSERT_TRUE(controller->sharePdfCopy(QUrl(), true));
    until([&] { return !controller->anySaving(); }, 20000);
    data = QGuiApplication::clipboard()->mimeData();
    ASSERT_TRUE(data && data->hasUrls());
    const QString cached = data->urls().value(0).toLocalFile();
    EXPECT_TRUE(cached.endsWith("lecture.pdf")) << cached.toStdString();
    EXPECT_FALSE(cached.startsWith(dir.path())) << "not next to the document";
    EXPECT_TRUE(xqt::HybridPdf::isHybrid(fs::path(cached.toStdString())));
    EXPECT_EQ(controller->title(), "lecture.xopp");
}

// Share… → "For Xournal++": a one-time export into a folder the user chooses, never the document's own, as
// "name.xopp" + "name.xopp.bg.pdf", then shown; the note offers to copy both. Also from the tab and library card menus.
TEST_F(MainWindowTest, sharingForXournalpp) {
    FakeSystemApps fake;
    UseSystemApps use(fake);
    EXPECT_NE(find("shareCardItem"), nullptr);  // (the tab menu has "Share…" too: shareTabItem, in each tab)
    QTemporaryDir dir, out;
    const QString pdf = dir.filePath("lecture.pdf");
    makeLecturePdf(pdf, 3);
    ASSERT_TRUE(controller->openPath(pdf));
    drawStroke(*controller->tabManager().currentSession(), 1);
    const QString notes = dir.filePath("lecture.notes.pdf");
    ASSERT_TRUE(controller->saveAsHybrid(QUrl::fromLocalFile(notes)));

    EXPECT_FALSE(controller->shareForXournal(QUrl::fromLocalFile(dir.path()))) << "never next to the document";
    EXPECT_FALSE(QFile::exists(dir.filePath("lecture.xopp")));
    QObject* messageDialog = find("messageDialog");
    ASSERT_NE(messageDialog, nullptr);
    ASSERT_TRUE(waitOpened(messageDialog, true)) << "says why";
    EXPECT_TRUE(messageDialog->property("title").toString().contains("another folder"));
    QMetaObject::invokeMethod(messageDialog, "close");
    ASSERT_TRUE(waitOpened(messageDialog, false));

    ASSERT_TRUE(controller->shareForXournal(QUrl::fromLocalFile(out.path())));
    until([&] { return fake.shared.size() == 2; }, 20000);
    const QString xopp = out.filePath("lecture.xopp"), bg = out.filePath("lecture.xopp.bg.pdf");
    EXPECT_EQ(fake.shared, (QStringList{xopp, bg}));
    auto exported = xqt::DocumentSession::loadFile(xopp.toStdString());
    ASSERT_TRUE(exported.document) << exported.error;
    EXPECT_TRUE(exported.document->isAttachPdf());
    EXPECT_EQ(exported.document->getPdfFilepath(), fs::path(bg.toStdString()));
    EXPECT_EQ(exported.document->getPageCount(), 3u);
    EXPECT_EQ(strokesOn(*exported.document, 1), 1u);
    EXPECT_EQ(controller->title(), "lecture.notes.pdf") << "the document stays as it is";
    // The note's "Copy": both files onto the clipboard
    auto* action = findItem("snackbarAction");
    ASSERT_NE(action, nullptr);
    until([&] { return action->isVisible() && action->width() > 0; });
    nextFrame();  // (the note is laid out: the button is where the click goes, also under load)
    EXPECT_EQ(action->property("text").toString(), "Copy");
    click(action);  // (the message about the document's folder was closed above)
    const QMimeData* data = nullptr;
    until([&] {
        data = QGuiApplication::clipboard()->mimeData();
        return data && data->hasUrls();
    });
    ASSERT_TRUE(data && data->hasUrls());
    EXPECT_EQ(data->urls().size(), 2);
    EXPECT_EQ(data->urls().value(0).toLocalFile().toStdString(), xopp.toStdString());

    // Again: a free name
    ASSERT_TRUE(controller->shareForXournal(QUrl::fromLocalFile(out.path())));
    until([&] { return fake.shared.size() == 4; }, 20000);
    EXPECT_TRUE(QFile::exists(out.filePath("lecture (2).xopp")));

    // A library card's PDF, not open: loaded and exported in the background
    QTemporaryDir cardOut;
    ASSERT_TRUE(controller->shareForXournal(QUrl::fromLocalFile(cardOut.path()), notes));
    until([&] { return fake.shared.size() == 6; }, 20000);
    auto fromCard = xqt::DocumentSession::loadFile(cardOut.filePath("lecture.xopp").toStdString());
    ASSERT_TRUE(fromCard.document) << fromCard.error;
    EXPECT_EQ(strokesOn(*fromCard.document, 1), 1u);
}

// ⋮ → "Export for the archive…" (and Share → "For the archive"): the dialog says what it means, the PDF/A-3b file goes
// next to the document (or into a chosen folder), in the background, and the report says whether it is PDF/A. The
// document keeps its file and its unsaved changes.
TEST_F(MainWindowTest, exportForTheArchive) {
    FakeSystemApps fake;
    UseSystemApps use(fake);
    QTemporaryDir dir, out;
    const QString pdf = dir.filePath("lecture.pdf");
    makeLecturePdf(pdf, 2);
    ASSERT_TRUE(controller->openPath(pdf));
    drawStroke(*controller->tabManager().currentSession(), 1);
    ASSERT_TRUE(controller->modified());
    ASSERT_NE(find("exportArchiveItem"), nullptr);

    QObject* dialog = find("archiveDialog");
    ASSERT_NE(dialog, nullptr);
    QMetaObject::invokeMethod(dialog, "openFor", Q_ARG(QVariant, QVariant(QString())));
    ASSERT_TRUE(waitOpened(dialog, true));
    const QString explanation = findItem("archiveExplanation")->property("text").toString();
    EXPECT_TRUE(explanation.contains("PDF/A-3") && explanation.contains("decades") &&
                explanation.contains("merged into the pages") && explanation.contains("open it for editing"))
            << explanation.toStdString();
    auto* nextTo = findItem("archiveNextTo");
    EXPECT_TRUE(nextTo->property("checked").toBool());
    EXPECT_TRUE(nextTo->property("text").toString().contains("lecture.archive.pdf"));
    QObject* report = find("archiveReportDialog");
    ASSERT_NE(report, nullptr);
    click(findItem("archiveExportButton"));
    ASSERT_TRUE(waitOpened(report, true, 30000));
    const QString archive = dir.filePath("lecture.archive.pdf");
    EXPECT_EQ(report->property("path").toString(), archive);
    EXPECT_TRUE(report->property("pdfa").toBool());
    EXPECT_TRUE(findItem("archiveReportText")->property("text").toString().contains("PDF/A-3b"));
    EXPECT_TRUE(xqt::HybridPdf::isArchive(fs::path(archive.toStdString())));
    auto written = xqt::DocumentSession::loadFile(archive.toStdString());
    ASSERT_TRUE(written.document) << written.error;
    EXPECT_EQ(strokesOn(*written.document, 1), 1u) << "with the unsaved stroke";
    EXPECT_TRUE(controller->modified()) << "the document keeps its changes";
    EXPECT_EQ(controller->title(), "lecture.pdf");
    click(findItem("archiveShowButton"));
    until([&] { return fake.shared.size() == 1; });
    EXPECT_EQ(fake.shared.value(0), archive);
    ASSERT_TRUE(waitOpened(report, false));

    // Share → "For the archive" opens the same dialog; into a folder: the same name there
    QObject* share = find("shareDialog");
    QMetaObject::invokeMethod(share, "openFor", Q_ARG(QVariant, QVariant(QString())));
    ASSERT_TRUE(waitOpened(share, true));
    click(findItem("shareArchiveChoice"));
    ASSERT_TRUE(waitOpened(dialog, true));
    QMetaObject::invokeMethod(dialog, "close");
    ASSERT_TRUE(waitOpened(dialog, false));
    const QUrl inFolder = controller->archiveFileIn(QUrl::fromLocalFile(out.path()));
    EXPECT_EQ(inFolder.toLocalFile(), out.filePath("lecture.archive.pdf"));

    // A library card's document, not open: written in the background
    ASSERT_TRUE(controller->exportArchive(inFolder, archive));
    ASSERT_TRUE(waitOpened(report, true, 30000));
    EXPECT_EQ(report->property("path").toString(), out.filePath("lecture.archive.pdf"));
    EXPECT_TRUE(report->property("pdfa").toBool());
    QMetaObject::invokeMethod(report, "close");
    ASSERT_TRUE(waitOpened(report, false));
    EXPECT_EQ(controller->suggestedArchiveFile(archive).toLocalFile(), dir.filePath("lecture.archive (2).pdf"))
            << "never the archive itself";
}

// Settings → Search: the fuzzy search's toggle (the same setting as the search fields' button, both ways) and its typo
// tolerance, which the next query takes.
TEST_F(MainWindowTest, settingsSearchTabSetsTheFuzzySearch) {
    auto* settings = qobject_cast<xqt::SettingsModel*>(controller->settingsModel());
    auto* library = qobject_cast<xqt::LibraryModel*>(controller->libraryModel());
    library->setFuzzySearch(false);  // (the tests share the config folder)
    settings->set("fuzzyTypos", 1);
    QObject* sheet = find("settingsPage");
    key(Qt::Key_Comma, Qt::ControlModifier);
    ASSERT_TRUE(waitOpened(sheet, true));
    click(findItem("searchTab"));
    auto* toggle = findItem("fuzzySearchSwitch");
    ASSERT_NE(toggle, nullptr);
    until([&] { return toggle->isVisible(); });
    EXPECT_FALSE(toggle->property("checked").toBool());
    click(toggle);
    EXPECT_TRUE(library->fuzzySearch()) << "the search fields' setting";
    library->setFuzzySearch(false);  // (as the button in a search field does)
    until([&] { return !toggle->property("checked").toBool(); });
    EXPECT_FALSE(toggle->property("checked").toBool()) << "and back";

    auto* combo = findItem("fuzzyTyposCombo");
    ASSERT_NE(combo, nullptr);
    EXPECT_EQ(combo->property("currentIndex").toInt(), 1) << "one typo by default";
    combo->forceActiveFocus();
    key(Qt::Key_Down);
    until([&] { return settings->get("fuzzyTypos").toInt() == 2; });
    EXPECT_EQ(settings->get("fuzzyTypos").toInt(), 2);
    EXPECT_EQ(xqt::FuzzyQuery::typoTolerance(), 2);
    const auto terms = xqt::FuzzyQuery::textTerms("trasnfromation", true);
    EXPECT_EQ(xqt::textmatch::count(u"the transformation", terms), 1) << "two typos in a long word";
    settings->set("fuzzyTypos", 0);
    until([&] { return combo->property("currentIndex").toInt() == 0; });
    EXPECT_EQ(combo->property("currentIndex").toInt(), 0);
    EXPECT_EQ(xqt::FuzzyQuery::typoTolerance(), 0);
    settings->set("fuzzyTypos", 1);
    key(Qt::Key_Escape);
    ASSERT_TRUE(waitOpened(sheet, false));
}

// Settings → Search: the handwriting search's switch (on by default in the app; switched off here first), its status,
// and the model's download offered with its address and size shown (nothing is downloaded until the button is pressed).
TEST_F(MainWindowTest, settingsSearchTabSwitchesTheHandwritingSearch) {
    QObject* hw = controller->property("handwriting").value<QObject*>();
    ASSERT_NE(hw, nullptr);
    hw->setProperty("enabled", false);  // (the tests share the config folder; and the UI tests' default is off)
    QObject* sheet = find("settingsPage");
    key(Qt::Key_Comma, Qt::ControlModifier);
    ASSERT_TRUE(waitOpened(sheet, true));
    click(findItem("searchTab"));
    auto* toggle = findItem("handwritingSearchSwitch");
    ASSERT_NE(toggle, nullptr);
    until([&] { return toggle->isVisible(); });
    EXPECT_FALSE(toggle->property("checked").toBool()) << "switched off";
    EXPECT_FALSE(findItem("handwritingStatus")->isVisible());
    click(toggle);
    until([&] { return hw->property("enabled").toBool(); });
    EXPECT_TRUE(hw->property("enabled").toBool());
    auto* status = findItem("handwritingStatus");
    until([&] { return status->isVisible(); });
    EXPECT_FALSE(status->property("text").toString().isEmpty());
    // The languages (English and German by default), and per language its model
    auto* languages = findItem("handwritingLanguagesCombo");
    ASSERT_NE(languages, nullptr);
    until([&] { return languages->isVisible(); });
    const QString before = hw->property("languages").toString();
    hw->setProperty("languages", "en+de");
    EXPECT_EQ(languages->property("currentValue").toString(), QStringLiteral("en+de"));
    for (const QVariant& v: hw->property("models").toList()) {
        const QVariantMap m = v.toMap();
        const QString lang = m.value("language").toString();
        auto* row = findItem(QString(QStringLiteral("handwritingModel_") + lang).toUtf8().constData());
        ASSERT_NE(row, nullptr) << lang.toStdString();
        until([&] { return row->isVisible(); });
        if (m.value("builtIn").toBool()) {
            // The model that comes with the app reads it: no download, its licence note one click away
            auto* builtIn = findItem(QString(QStringLiteral("handwritingBuiltIn_") + lang).toUtf8().constData());
            until([&] { return builtIn->isVisible(); });
            EXPECT_TRUE(builtIn->isVisible());
            EXPECT_FALSE(findItem(QString(QStringLiteral("handwritingDownload_") + lang).toUtf8().constData())->isVisible());
            EXPECT_TRUE(m.value("state").toString().startsWith("Built in")) << m.value("state").toString().toStdString();
            QObject* licence = find("modelLicenceDialog");
            QMetaObject::invokeMethod(findItem(QString(QStringLiteral("handwritingLicence_") + lang).toUtf8().constData()), "clicked");
            ASSERT_TRUE(waitOpened(licence, true));
            until([&] { return findItem("modelLicenceDialogText")->property("text").toString().contains("non-commercial"); });
            EXPECT_TRUE(findItem("modelLicenceDialogText")->property("text").toString().contains("non-commercial"));
            QMetaObject::invokeMethod(licence, "close");
            ASSERT_TRUE(waitOpened(licence, false));
        } else if (m.value("own").toBool() && !m.value("installed").toBool()) {
            auto* offer = findItem(QString(QStringLiteral("handwritingDownload_") + lang).toUtf8().constData());
            until([&] { return offer->isVisible(); });
            EXPECT_TRUE(offer->isVisible());
            EXPECT_TRUE(findItem(QString(QStringLiteral("handwritingModelSource_") + lang).toUtf8().constData())->property("text").toString().startsWith("https://huggingface.co/"));
            EXPECT_FALSE(m.value("downloading").toBool()) << "nothing before the button";
        }
        if (lang == QLatin1String("de") && !m.value("downloadAvailable").toBool() && !m.value("builtIn").toBool()) {
            EXPECT_FALSE(findItem("handwritingDownloadButton_de")->property("enabled").toBool()) << "not published yet";
        }
    }
    hw->setProperty("languages", before);
    click(toggle);
    until([&] { return !hw->property("enabled").toBool(); });
    EXPECT_FALSE(hw->property("enabled").toBool());
    key(Qt::Key_Escape);
    ASSERT_TRUE(waitOpened(sheet, false));
}

// Settings → Help → About: the version and the licence, and a line per handwriting model that comes with the app (for
// non-commercial use) with its licence note one click away
TEST_F(MainWindowTest, aboutSaysTheHandwritingModelIsForNonCommercialUse) {
    QObject* sheet = find("settingsPage");
    key(Qt::Key_Comma, Qt::ControlModifier);
    ASSERT_TRUE(waitOpened(sheet, true));
    click(findItem("helpTab"));
    auto* version = findItem("aboutVersion");
    ASSERT_NE(version, nullptr);
    until([&] { return version->isVisible(); });
    EXPECT_TRUE(version->property("text").toString().contains("GNU General Public License"));
    auto* model = findItem("aboutHandwritingModel0");
    ASSERT_NE(model, nullptr) << "the build puts a model into the resource dir";
    until([&] { return model->isVisible(); });
    QObject* licence = find("aboutLicenceDialog");
    QMetaObject::invokeMethod(findItem("aboutModelLicence0"), "clicked");
    ASSERT_TRUE(waitOpened(licence, true));
    auto* text = findItem("aboutLicenceDialogText");
    ASSERT_NE(text, nullptr);
    EXPECT_TRUE(text->property("text").toString().contains("non-commercial")) << text->property("text").toString().toStdString();
    QMetaObject::invokeMethod(licence, "close");
    ASSERT_TRUE(waitOpened(licence, false));
    key(Qt::Key_Escape);
    ASSERT_TRUE(waitOpened(sheet, false));
}

// ⋮ → Document → Handwriting language: offered while the handwriting search is on; the choice is the document's (kept
// in the library's cache, not in the file)
TEST_F(MainWindowTest, theHandwritingLanguageIsChosenPerDocument) {
    QObject* hw = controller->property("handwriting").value<QObject*>();
    ASSERT_NE(hw, nullptr);
    hw->setProperty("enabled", false);
    auto* menu = find<QObject>("handwritingLanguageMenu");
    ASSERT_NE(menu, nullptr);
    EXPECT_FALSE(menu->property("offered").toBool()) << "only while the handwriting search is on";
    hw->setProperty("enabled", true);
    until([&] { return menu->property("offered").toBool(); });
    EXPECT_TRUE(menu->property("offered").toBool());
    EXPECT_EQ(controller->property("handwritingLanguage").toString(), QStringLiteral("auto"));
    EXPECT_TRUE(find<QObject>("handwritingLanguageAuto")->property("checked").toBool());
    QMetaObject::invokeMethod(find<QObject>("handwritingLanguageDe"), "triggered");
    EXPECT_EQ(controller->property("handwritingLanguage").toString(), QStringLiteral("de"));
    until([&] { return find<QObject>("handwritingLanguageDe")->property("checked").toBool(); });
    EXPECT_TRUE(find<QObject>("handwritingLanguageDe")->property("checked").toBool());
    EXPECT_FALSE(find<QObject>("handwritingLanguageAuto")->property("checked").toBool());
    QMetaObject::invokeMethod(find<QObject>("handwritingLanguageAuto"), "triggered");
    EXPECT_EQ(controller->property("handwritingLanguage").toString(), QStringLiteral("auto"));
    hw->setProperty("enabled", false);
}

// A hybrid PDF whose ink another app moved: the window says so and offers to keep ours or import theirs.
TEST_F(MainWindowTest, inkChangedInAnotherAppIsAskedAbout) {
    QTemporaryDir dir;
    const QString pdf = dir.filePath("lecture.pdf");
    makeLecturePdf(pdf, 2);
    const QString hybrid = dir.filePath("lecture.notes.pdf");
    {
        auto loaded = xqt::DocumentSession::loadFile(pdf.toStdString());
        ASSERT_TRUE(loaded.document);
        auto stroke = std::make_unique<Stroke>();
        stroke->setWidth(2);
        stroke->addPoint(Point(100, 100, 1.0));
        stroke->addPoint(Point(200, 180, 3.0));
        loaded.document->getPage(0)->getSelectedLayer()->addElement(std::move(stroke));
        ASSERT_TRUE(xqt::HybridPdf::write(*loaded.document, hybrid.toStdString()).ok);
    }
    {  // another app moves our ink
        QPDF q;
        q.processFile(hybrid.toUtf8().constData());
        auto annots = QPDFPageDocumentHelper(q).getAllPages().at(0).getAnnotations();
        ASSERT_EQ(annots.size(), 1u);
        annots[0].getObjectHandle().replaceKey("/Rect", QPDFObjectHandle::parse("[300 300 400 400]"));
        const QByteArray wFile = (hybrid + ".tmp").toUtf8();  // (QPDFWriter keeps the pointer)
        QPDFWriter w(q, wFile.constData());
        w.write();
        QFile::remove(hybrid);
        QFile::rename(hybrid + ".tmp", hybrid);
    }
    QObject* dialog = find("hybridEditedDialog");
    ASSERT_NE(dialog, nullptr);
    ASSERT_TRUE(controller->openPath(hybrid));
    ASSERT_TRUE(waitOpened(dialog, true));
    xqt::DocumentSession* s = controller->tabManager().currentSession();
    EXPECT_EQ(strokesOn(*s->getDocument(), 0), 1u) << "the Xournal data until the choice";
    click(findItem("hybridImportButton"));
    ASSERT_TRUE(waitOpened(dialog, false));
    EXPECT_EQ(strokesOn(*s->getDocument(), 0), 0u) << "the other app's version, as a plain annotation";
    EXPECT_TRUE(controller->modified());
    controller->undo();
    EXPECT_EQ(strokesOn(*s->getDocument(), 0), 1u);
}

// A PDF marked up in another app (qt/docs/features/adopt-annotations.md): the window asks once whether to make the
// marks editable; "Not now" is remembered for the file, ⋮ → Document offers it again, and Undo brings the originals
// back.
TEST_F(MainWindowTest, annotationsOfAnotherAppAreOfferedOnceAndMadeEditable) {
    QTemporaryDir dir;
    const QString pdf = dir.filePath("marked.pdf");
    makeLecturePdf(pdf, 2);
    {  // GoodNotes (as its Editable export is assumed to write ink) marked it up
        QPDF q;
        q.processFile(pdf.toUtf8().constData());
        QPDFObjectHandle info = q.makeIndirectObject(QPDFObjectHandle::parse("<< /Producer (GoodNotes 6) >>"));
        q.getTrailer().replaceKey("/Info", info);
        QPDFObjectHandle page = QPDFPageDocumentHelper(q).getAllPages().at(0).getObjectHandle();
        QPDFObjectHandle ink = q.makeIndirectObject(QPDFObjectHandle::parse(
                "<< /Type /Annot /Subtype /Ink /Rect [90 590 210 710] /C [0 0 1] /BS << /W 2 >> "
                "/InkList [[100 600 150 650 200 700]] >>"));
        page.replaceKey("/Annots", QPDFObjectHandle::newArray(std::vector<QPDFObjectHandle>{ink}));
        const QByteArray wFile = (pdf + ".tmp").toUtf8();  // (QPDFWriter keeps the pointer)
        QPDFWriter w(q, wFile.constData());
        w.write();
        QFile::remove(pdf);
        QFile::rename(pdf + ".tmp", pdf);
    }
    QObject* dialog = find("adoptDialog");
    ASSERT_NE(dialog, nullptr);
    ASSERT_TRUE(controller->openPath(pdf));
    ASSERT_TRUE(waitOpened(dialog, true));
    EXPECT_EQ(controller->property("adoptableCount").toInt(), 1);
    EXPECT_EQ(controller->property("adoptableApp").toString(), QStringLiteral("GoodNotes"));
    click(findItem("adoptNotNowButton"));
    ASSERT_TRUE(waitOpened(dialog, false));
    controller->closeTab(controller->currentTab());

    // Opened again: not asked again (it knows them), but ⋮ → Document offers it
    ASSERT_TRUE(controller->openPath(pdf));
    until([&] { return controller->property("adoptableCount").toInt() == 1; });
    QTest::qWait(200);
    EXPECT_FALSE(dialog->property("visible").toBool()) << "asked once per file";
    QMetaObject::invokeMethod(find<QObject>("adoptAnnotationsItem"), "triggered");
    ASSERT_TRUE(waitOpened(dialog, true));
    click(findItem("adoptMakeEditableButton"));
    ASSERT_TRUE(waitOpened(dialog, false));
    xqt::DocumentSession* s = controller->tabManager().currentSession();
    until([&] { return strokesOn(*s->getDocument(), 0) == 1; });
    EXPECT_EQ(strokesOn(*s->getDocument(), 0), 1u) << "the other app's ink, editable";
    until([&] { return controller->property("adoptableCount").toInt() == 0; });
    EXPECT_EQ(controller->property("adoptableCount").toInt(), 0);
    EXPECT_TRUE(controller->modified());
    controller->undo();
    EXPECT_EQ(strokesOn(*s->getDocument(), 0), 0u);
    until([&] { return controller->property("adoptableCount").toInt() == 1; });
    EXPECT_EQ(controller->property("adoptableCount").toInt(), 1) << "the originals are back";
}

namespace {
/// Holds a save on its worker just before it writes the .xopp (PdfPageKeeper::stopSaveAt, step 1) until released.
struct HeldSave {
    HeldSave() {
        xqt::PdfPageKeeper::stopSaveAt = [this](int step) {
            if (step == 1) {
                ++entered;
                released.wait_for(std::chrono::seconds(10));
            }
            return false;
        };
    }
    ~HeldSave() {
        release();
        xqt::PdfPageKeeper::stopSaveAt = nullptr;
    }
    void release() {
        if (!done.exchange(true)) {
            promise.set_value();
        }
    }
    std::atomic<int> entered{0};
    std::atomic<bool> done{false};
    std::promise<void> promise;
    std::shared_future<void> released = promise.get_future().share();
};

size_t strokesIn(const QString& file) {
    auto loaded = xqt::DocumentSession::loadFile(file.toStdString());
    return loaded.document ? strokesOn(*loaded.document, 0) : 0;
}
}  // namespace

// Ctrl+S saves in the background: the window says "saving…" and keeps the modified dot until the file is written,
// and it stays usable meanwhile (a page added then is not in the file, and the document stays modified).
TEST_F(MainWindowTest, ctrlSSavesInTheBackground) {
    QTemporaryDir dir;
    const QString file = dir.filePath("notes.xopp");
    ASSERT_TRUE(controller->saveAs(QUrl::fromLocalFile(file)));
    drawStroke(*controller->tabManager().currentSession(), 0);
    // (a set page, so that Ctrl+N does not ask)
    controller->tabManager().currentSession()->getDocument()->setAddPageChoice("same");
    auto* tabs = qobject_cast<QAbstractItemModel*>(controller->tabsModel());
    HeldSave held;
    key(Qt::Key_S, Qt::ControlModifier);
    until([&] { return held.entered == 1; }, 5000);
    ASSERT_EQ(held.entered, 1);
    EXPECT_TRUE(controller->saving());
    EXPECT_TRUE(controller->modified()) << "the dot stays until the file is written";
    EXPECT_TRUE(window->title().contains(QString::fromUtf8("saving…"))) << window->title().toStdString();
    EXPECT_TRUE(tabs->index(0, 0).data(xqt::TabManager::SavingRole).toBool());
    const int pages = controller->pageCount();
    key(Qt::Key_N, Qt::ControlModifier);  // the window goes on
    EXPECT_EQ(controller->pageCount(), pages + 1);
    held.release();
    until([&] { return !controller->saving(); }, 10000);
    EXPECT_FALSE(controller->saving());
    EXPECT_FALSE(window->title().contains(QString::fromUtf8("saving…")));
    EXPECT_TRUE(controller->modified()) << "the page added meanwhile is not saved";
    EXPECT_EQ(strokesIn(file), 1u);
    EXPECT_EQ(xqt::DocumentSession::loadFile(file.toStdString()).document->getPageCount(), static_cast<size_t>(pages));
}

// Closing a tab or the window while a document is saved: they wait for the save (the window stays usable), then
// close; the file is complete.
TEST_F(MainWindowTest, closingWaitsForARunningSave) {
    QTemporaryDir dir;
    const QString first = dir.filePath("first.xopp"), second = dir.filePath("second.xopp");
    ASSERT_TRUE(controller->saveAs(QUrl::fromLocalFile(first)));
    controller->newDocument();
    ASSERT_TRUE(controller->saveAs(QUrl::fromLocalFile(second)));
    ASSERT_EQ(controller->tabCount(), 2);
    drawStroke(*controller->tabManager().currentSession(), 0);
    {
        HeldSave held;
        key(Qt::Key_S, Qt::ControlModifier);
        until([&] { return held.entered == 1; }, 5000);
        ASSERT_EQ(held.entered, 1);
        QMetaObject::invokeMethod(window, "requestCloseTab", Q_ARG(QVariant, 1));
        wait(200);
        EXPECT_EQ(controller->tabCount(), 2) << "the tab waits for its save";
        EXPECT_FALSE(find("unsavedDialog")->property("visible").toBool()) << "nothing to ask: it is being saved";
        held.release();
        until([&] { return controller->tabCount() == 1; }, 10000);
        EXPECT_EQ(controller->tabCount(), 1);
        EXPECT_EQ(strokesIn(second), 1u);
    }
    drawStroke(*controller->tabManager().currentSession(), 0);
    HeldSave held;
    key(Qt::Key_S, Qt::ControlModifier);
    until([&] { return held.entered == 1; }, 5000);
    ASSERT_EQ(held.entered, 1);
    QMetaObject::invokeMethod(window, "closeWindow");
    wait(200);
    EXPECT_TRUE(window->isVisible()) << "the window waits for the save";
    EXPECT_FALSE(find("unsavedDialog")->property("visible").toBool());
    held.release();
    until([&] { return !window->isVisible(); }, 10000);
    EXPECT_FALSE(window->isVisible()) << "closed once it was written";
    EXPECT_EQ(strokesIn(first), 1u);
}

// --- qt/present: page number jump, 16:9 pages, horizontal scrolling, presentation --------------------------------

// Digits typed while the page is at hand: "Go to page: 12", Enter goes there (the last page at most), Escape cancels.
// Digits typed into a text on the page, the search field or a dialog stay there.
TEST_F(MainWindowTest, typingAPageNumberJumpsToThePage) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    wait(50);
    const int pages = controller->pageCount();
    ASSERT_GE(pages, 10);
    auto* jump = find<QQuickItem>("pageJump");
    auto* digits = find<QQuickItem>("pageJumpDigits");
    ASSERT_NE(jump, nullptr);
    ASSERT_NE(digits, nullptr);
    EXPECT_FALSE(jump->isVisible());
    key(Qt::Key_1);
    ASSERT_TRUE(jump->isVisible()) << "the first digit opens it";
    key(Qt::Key_0);
    EXPECT_EQ(digits->property("text").toString(), "10");
    key(Qt::Key_Return);
    EXPECT_FALSE(jump->isVisible());
    EXPECT_EQ(controller->pageNumber(), 10);
    EXPECT_TRUE(controller->canGoBack()) << "a jump: Alt+Left goes back";

    key(Qt::Key_9);
    key(Qt::Key_9);
    key(Qt::Key_9);
    key(Qt::Key_Enter);
    EXPECT_EQ(controller->pageNumber(), pages) << "past the end: the last page";

    key(Qt::Key_2);
    key(Qt::Key_Escape);
    EXPECT_FALSE(jump->isVisible()) << "Escape cancels";
    EXPECT_EQ(controller->pageNumber(), pages);

    key(Qt::Key_2);
    key(Qt::Key_3);
    key(Qt::Key_Backspace);
    key(Qt::Key_Return);
    EXPECT_EQ(controller->pageNumber(), 2) << "Backspace takes the last digit back";

    key(Qt::Key_5, Qt::KeypadModifier);
    key(Qt::Key_Enter, Qt::KeypadModifier);
    EXPECT_EQ(controller->pageNumber(), 5) << "the number pad";

    // Another key: no page number after all
    key(Qt::Key_3);
    ASSERT_TRUE(jump->isVisible());
    key(Qt::Key_P);
    EXPECT_FALSE(jump->isVisible());
    EXPECT_EQ(controller->pageNumber(), 5);

    // The search field keeps its digits
    key(Qt::Key_F, Qt::ControlModifier);
    type("12");
    EXPECT_FALSE(jump->isVisible());
    EXPECT_EQ(find<QQuickItem>("searchField")->property("text").toString(), "12");
    key(Qt::Key_Escape);

    // So does a text on the page (an ordinary one, of Xournal++)
    addXournalText(*controller, static_cast<size_t>(controller->pageNumber() - 1), 60, 60, "x");
    controller->selectTool("text");
    auto* canvasItem = find<QQuickItem>("canvas");
    auto* view = qobject_cast<xqt::CanvasView*>(canvasItem->property("view").value<QObject*>());
    ASSERT_NE(view, nullptr);
    wait(50);
    const QRectF page = view->pageViewRect(controller->pageNumber() - 1);
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                      canvasItem->mapToScene(page.topLeft() + QPointF(62, 65) * view->getViewController().zoom())
                              .toPoint());
    wait(50);
    ASSERT_NE(view->getTextEditor(), nullptr);
    key(Qt::Key_End);
    type("42");
    EXPECT_FALSE(jump->isVisible());
    EXPECT_EQ(view->getTextEditor()->text(), "x42");
    key(Qt::Key_Escape);
    controller->selectTool("pen");

    // And a dialog
    QObject* dialog = find("insertPagesDialog");
    ASSERT_NE(dialog, nullptr);
    QMetaObject::invokeMethod(dialog, "open");
    ASSERT_TRUE(waitOpened(dialog, true));
    key(Qt::Key_7);
    EXPECT_FALSE(jump->isVisible()) << "not under a dialog";
    QMetaObject::invokeMethod(dialog, "close");
    ASSERT_TRUE(waitOpened(dialog, false));
}

// A 16:9 slide in the New document and the Insert pages dialogs: choosing it turns the page to landscape, and the
// pages are 960 x 540 points (PowerPoint's 13.33 x 7.5 in), a plain page size in the .xopp.
TEST_F(MainWindowTest, sixteenByNinePagesForPresenting) {
    const int slide = controller->settingsModel()->property("paperFormats").toStringList().indexOf("16:9 (presentation)");
    ASSERT_GE(slide, 0);
    auto sizeOf = [&](int page) {
        auto* s = controller->tabManager().currentSession();
        const PageRef p = s->getDocument()->getPage(static_cast<size_t>(page));
        return QSizeF(p->getWidth(), p->getHeight());
    };
    QObject* newDialog = find("newDocumentDialog");
    ASSERT_NE(newDialog, nullptr);
    QMetaObject::invokeMethod(newDialog, "open");
    ASSERT_TRUE(waitOpened(newDialog, true));
    auto* paperBox = findItem("paperBox");
    if (!paperBox) {
        paperBox = find<QQuickItem>("paperBox");
    }
    ASSERT_NE(paperBox, nullptr);
    newDialog->setProperty("landscape", false);
    paperBox->setProperty("currentIndex", slide);
    QMetaObject::invokeMethod(paperBox, "activated", Q_ARG(int, slide));
    EXPECT_TRUE(newDialog->property("landscape").toBool()) << "a slide is landscape";
    const int tabs = controller->tabCount();
    QMetaObject::invokeMethod(newDialog, "create");
    ASSERT_TRUE(waitOpened(newDialog, false));
    ASSERT_EQ(controller->tabCount(), tabs + 1);
    EXPECT_EQ(sizeOf(0), QSizeF(960, 540));

    // Inserted after an A4 page
    auto* settings = qobject_cast<xqt::SettingsModel*>(controller->settingsModel());
    ASSERT_NE(settings, nullptr);
    settings->set("paperFormat", settings->paperFormats().indexOf("A4"));
    settings->set("landscape", false);
    controller->newDocument();
    ASSERT_NEAR(sizeOf(0).width(), 595.3, 0.1);
    QObject* insert = find("insertPagesDialog");
    ASSERT_NE(insert, nullptr);
    QMetaObject::invokeMethod(insert, "openAt", Q_ARG(QVariant, QVariant::fromValue(1)));
    ASSERT_TRUE(waitOpened(insert, true));
    auto* insertBox = findItem("insertPaperBox");
    if (!insertBox) {
        insertBox = find<QQuickItem>("insertPaperBox");
    }
    ASSERT_NE(insertBox, nullptr);
    EXPECT_FALSE(insert->property("landscape").toBool());
    insertBox->setProperty("currentIndex", slide + 1);
    QMetaObject::invokeMethod(insertBox, "activated", Q_ARG(int, slide + 1));
    EXPECT_TRUE(insert->property("landscape").toBool());
    QMetaObject::invokeMethod(insert, "insert");
    ASSERT_TRUE(waitOpened(insert, false));
    ASSERT_EQ(controller->pageCount(), 2);
    EXPECT_EQ(sizeOf(1), QSizeF(960, 540));
}

// Posters and flashcards (qt/page-sizes): A0 in the New document dialog, A7 cards inserted after it (landscape), and a
// size of new pages that is none of the formats (Xournal++'s custom size) stays when a document is made with it.
TEST_F(MainWindowTest, postersAndFlashcardsFromTheDialogs) {
    auto* settings = qobject_cast<xqt::SettingsModel*>(controller->settingsModel());
    ASSERT_NE(settings, nullptr);
    const QStringList formats = settings->paperFormats();
    const int a0 = formats.indexOf("A0"), a7 = formats.indexOf("A7");
    ASSERT_EQ(a0, 0);
    ASSERT_EQ(a7, 7);
    auto sizeOf = [&](int page) {
        auto* s = controller->tabManager().currentSession();
        const PageRef p = s->getDocument()->getPage(static_cast<size_t>(page));
        return QSizeF(p->getWidth(), p->getHeight());
    };
    auto near = [](QSizeF a, QSizeF b) { return std::abs(a.width() - b.width()) < 0.01 && std::abs(a.height() - b.height()) < 0.01; };
    QObject* newDialog = find("newDocumentDialog");
    ASSERT_NE(newDialog, nullptr);
    auto openNew = [&]() -> QQuickItem* {
        QMetaObject::invokeMethod(newDialog, "open");
        EXPECT_TRUE(waitOpened(newDialog, true));
        auto* box = findItem("paperBox");
        return box ? box : find<QQuickItem>("paperBox");
    };
    QQuickItem* paperBox = openNew();
    ASSERT_NE(paperBox, nullptr);
    EXPECT_EQ(paperBox->property("count").toInt(), formats.size()) << "all formats, nothing else";
    newDialog->setProperty("landscape", false);
    paperBox->setProperty("currentIndex", a0);
    QMetaObject::invokeMethod(paperBox, "activated", Q_ARG(int, a0));
    const int tabs = controller->tabCount();
    QMetaObject::invokeMethod(newDialog, "create");
    ASSERT_TRUE(waitOpened(newDialog, false));
    ASSERT_EQ(controller->tabCount(), tabs + 1);
    EXPECT_TRUE(near(sizeOf(0), xqt::SettingsModel::paperSize(a0))) << "A0: 841 x 1189 mm";

    // A7 flashcards after it, landscape
    QObject* insert = find("insertPagesDialog");
    ASSERT_NE(insert, nullptr);
    QMetaObject::invokeMethod(insert, "openAt", Q_ARG(QVariant, QVariant::fromValue(1)));
    ASSERT_TRUE(waitOpened(insert, true));
    auto* insertBox = findItem("insertPaperBox");
    if (!insertBox) {
        insertBox = find<QQuickItem>("insertPaperBox");
    }
    ASSERT_NE(insertBox, nullptr);
    insertBox->setProperty("currentIndex", a7 + 1);
    QMetaObject::invokeMethod(insertBox, "activated", Q_ARG(int, a7 + 1));
    insert->setProperty("landscape", true);
    QMetaObject::invokeMethod(insert, "insert");
    ASSERT_TRUE(waitOpened(insert, false));
    ASSERT_EQ(controller->pageCount(), 2);
    EXPECT_TRUE(near(sizeOf(1), xqt::SettingsModel::paperSize(a7).transposed())) << "A7 landscape: 105 x 74 mm";

    // Another size (set in Xournal++): offered as it is, and kept
    auto* s = controller->tabManager().currentSession();
    PageTemplateSettings tpl = s->getSettings()->getPageTemplateSettings();
    tpl.setPageWidth(300);
    tpl.setPageHeight(500);
    s->getSettings()->setPageTemplateSettings(tpl);
    paperBox = openNew();
    ASSERT_NE(paperBox, nullptr);
    EXPECT_EQ(paperBox->property("count").toInt(), formats.size() + 1);
    EXPECT_EQ(paperBox->property("currentIndex").toInt(), formats.size()) << "the other size, not A0";
    EXPECT_EQ(newDialog->property("otherPaper").toString(), QString("106 × 176 mm"));
    newDialog->setProperty("landscape", false);
    QMetaObject::invokeMethod(newDialog, "create");
    ASSERT_TRUE(waitOpened(newDialog, false));
    EXPECT_EQ(sizeOf(0), QSizeF(300, 500));
}

// Scrolling sideways from the layout menu: the pages in a row, ‹ › in the pill and the arrow keys go from page to
// page; kept in upstream's settings (viewFixedRows, viewRows) and ours (snapPages).
TEST_F(MainWindowTest, pagesSideBySideScrollSideways) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    wait(50);
    auto* canvasItem = find<QQuickItem>("canvas");
    auto* view = qobject_cast<xqt::CanvasView*>(canvasItem->property("view").value<QObject*>());
    ASSERT_NE(view, nullptr);
    auto& vc = view->getViewController();
    auto settle = [&] { until([&] { return !vc.isAnimating(); }, 2000); };
    auto* previous = find<QQuickItem>("previousPageButton");
    auto* next = find<QQuickItem>("nextPageButton");
    ASSERT_NE(previous, nullptr);
    ASSERT_NE(next, nullptr);
    EXPECT_FALSE(next->isVisible()) << "not while the pages go down";

    // From the layout menu (press and hold on the layout button)
    auto* layoutMenu = find<QObject>("layoutMenu");
    auto* layoutButton = find<QQuickItem>("layoutButton");
    QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier,
                      layoutButton->mapToScene(QPointF(layoutButton->width() / 2, layoutButton->height() / 2)).toPoint());
    ASSERT_TRUE(waitOpened(layoutMenu, true));
    QQuickItem* sideways = findItem("sidewaysItem");
    if (!sideways) {
        sideways = find<QQuickItem>("sidewaysItem");
    }
    ASSERT_NE(sideways, nullptr);
    QMetaObject::invokeMethod(sideways, "triggered");
    QMetaObject::invokeMethod(layoutMenu, "close");
    ASSERT_TRUE(waitOpened(layoutMenu, false));
    wait(50);
    EXPECT_TRUE(controller->horizontalScrolling());
    xqt::DocumentSession* s = controller->tabManager().currentSession();
    EXPECT_TRUE(s->getSettings()->isViewFixedRows()) << "upstream's setting";
    ASSERT_TRUE(view->documentLayout().horizontal());
    EXPECT_EQ(view->documentLayout().rows(), 1u);
    EXPECT_NEAR(vc.zoom(), view->documentLayout().fitHeightZoom(vc.viewSize().height()), 1e-6) << "fit to the height";
    EXPECT_TRUE(next->isVisible()) << "the pill has ‹ ›";
    EXPECT_TRUE(previous->isVisible());
    ASSERT_EQ(controller->pageNumber(), 1);

    click(next);
    settle();
    wait(30);
    EXPECT_EQ(controller->pageNumber(), 2);
    key(Qt::Key_Right);
    settle();
    wait(30);
    EXPECT_EQ(controller->pageNumber(), 3);
    key(Qt::Key_PageDown);
    settle();
    wait(30);
    EXPECT_EQ(controller->pageNumber(), 4);
    key(Qt::Key_PageUp);
    settle();
    wait(30);
    EXPECT_EQ(controller->pageNumber(), 3);
    click(previous);
    settle();
    wait(30);
    EXPECT_EQ(controller->pageNumber(), 2);
    key(Qt::Key_End);
    wait(30);
    EXPECT_EQ(controller->pageNumber(), controller->pageCount());
    key(Qt::Key_Home);
    wait(30);
    EXPECT_EQ(controller->pageNumber(), 1);
    // The number jump too
    key(Qt::Key_5);
    key(Qt::Key_Return);
    wait(30);
    EXPECT_EQ(controller->pageNumber(), 5);
    EXPECT_NEAR(vc.scrollPosition().x(), vc.restRange(view->documentLayout().groupOf(4)).first, 1)
            << "the page where it rests";

    // Two rows; snapping off
    controller->setViewRows(2);
    wait(30);
    EXPECT_EQ(view->documentLayout().rows(), 2u);
    EXPECT_EQ(find<QQuickItem>("columnsLabel")->property("text").toString(), "2") << "the menu counts rows now";
    controller->setSnapPages(false);
    EXPECT_FALSE(vc.snapping());
    EXPECT_FALSE(controller->snapPages());

    // Back to pages going down
    controller->setViewRows(1);
    controller->setSnapPages(true);
    controller->setHorizontalScrolling(false);
    wait(30);
    EXPECT_FALSE(view->documentLayout().horizontal());
    EXPECT_FALSE(s->getSettings()->isViewFixedRows());
    EXPECT_FALSE(next->isVisible());
    key(Qt::Key_Right);
    until([&] { return controller->pageNumber() == 6; });
    EXPECT_EQ(controller->pageNumber(), 6) << "going down too, → is the next page (as a PDF reader)";
}

// Presenting: F5 or the tool bar's button goes full screen with a page filling it; Space and the arrow keys go page
// by page like PowerPoint, a finger swipes one page on, the pen writes; Escape goes back to editing in full screen
// (the zoom from before), a second Escape leaves full screen.
TEST_F(MainWindowTest, presentingGoesPageByPageAndBackToEditing) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    wait(50);
    auto* canvasItem = find<QQuickItem>("canvas");
    auto* view = qobject_cast<xqt::CanvasView*>(canvasItem->property("view").value<QObject*>());
    ASSERT_NE(view, nullptr);
    auto& vc = view->getViewController();
    auto settle = [&] {
        until([&] { return !vc.isAnimating(); }, 2000);
        wait(30);
    };
    const double editZoom = vc.zoom();
    auto* pill = find<QQuickItem>("viewPill");
    auto* square = find<QQuickItem>("toolbox");  // (floating while presenting)
    auto* indicator = find<QQuickItem>("presentPageIndicator");
    ASSERT_NE(indicator, nullptr);

    key(Qt::Key_F5);
    until([&] { return window->property("fullScreenMode").toBool(); });
    EXPECT_TRUE(window->property("fullScreenMode").toBool()) << "presenting is full screen";
    ASSERT_TRUE(controller->presenting());
    EXPECT_TRUE(view->isPresenting());
    wait(100);
    EXPECT_EQ(controller->pageNumber(), 1);
    EXPECT_TRUE(pill->isVisible()) << "the view pill with the mode switcher, presenting with the tools";
    until([&] { return pill->opacity() < 0.3; }, 1000);
    EXPECT_LT(pill->opacity(), 0.3) << "but faint over the slide";
    EXPECT_TRUE(square->isVisible()) << "the tools stay at hand";
    EXPECT_TRUE(indicator->isVisible()) << "the page number, for a moment";
    EXPECT_EQ(find<QQuickItem>("presentPageIndicatorText")->property("text").toString(),
              QString("1 / %1").arg(controller->pageCount()));
    const QRectF first = view->pageViewRect(0);
    const QSizeF size = vc.viewSize();
    EXPECT_TRUE(std::abs(first.height() - size.height()) < 1 || std::abs(first.width() - size.width()) < 1)
            << "the page fills the screen";
    EXPECT_NEAR(first.center().x(), size.width() / 2, 1);

    const std::vector<std::pair<Qt::Key, int>> steps{{Qt::Key_Space, 2},    {Qt::Key_Right, 3}, {Qt::Key_Down, 4},
                                                     {Qt::Key_PageDown, 5}, {Qt::Key_Left, 4},  {Qt::Key_Up, 3},
                                                     {Qt::Key_PageUp, 2},   {Qt::Key_Backspace, 1}};
    for (const auto& [k, page]: steps) {
        key(k);
        settle();
        EXPECT_EQ(controller->pageNumber(), page) << "after key " << k;
    }
    key(Qt::Key_End);
    settle();
    EXPECT_EQ(controller->pageNumber(), controller->pageCount());
    key(Qt::Key_Home);
    settle();
    EXPECT_EQ(controller->pageNumber(), 1);
    key(Qt::Key_4);
    key(Qt::Key_Return);
    settle();
    EXPECT_EQ(controller->pageNumber(), 4) << "a page number and Enter";

    // A finger swipes one page on
    static QPointingDevice* finger = QTest::createTouchDevice(QInputDevice::DeviceType::TouchScreen);
    const QPoint from = canvasItem->mapToScene(QPointF(size.width() * 0.7, size.height() / 2)).toPoint();
    QTest::touchEvent(window, finger).press(0, from);
    for (int i = 1; i <= 6; ++i) {
        QTest::qWait(10);
        QTest::touchEvent(window, finger).move(0, from - QPoint(40 * i, 0));
    }
    QTest::touchEvent(window, finger).release(0, from - QPoint(240, 0));
    settle();
    EXPECT_EQ(controller->pageNumber(), 5) << "swiped on";

    // The pen writes on the page, it does not page
    xqt::DocumentSession* s = controller->tabManager().currentSession();
    auto strokes = [&] { return s->getDocument()->getPage(4)->getSelectedLayer()->getElementsView().size(); };
    const size_t before = strokes();
    const QRectF page = view->pageViewRect(4);
    const QPoint a = canvasItem->mapToScene(page.center()).toPoint();
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, a);
    for (int i = 1; i <= 8; ++i) {
        QTest::mouseMove(window, a + QPoint(-20 * i, 10 * i));
    }
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, a + QPoint(-160, 80));
    settle();
    EXPECT_EQ(strokes(), before + 1) << "written";
    EXPECT_EQ(controller->pageNumber(), 5) << "still on the page";
    EXPECT_EQ(view->pageViewRect(4), page);

    // Escape: editing in full screen again, with the zoom from before
    key(Qt::Key_Escape);
    EXPECT_FALSE(controller->presenting());
    EXPECT_TRUE(window->property("fullScreenMode").toBool()) << "still full screen";
    EXPECT_FALSE(view->documentLayout().horizontal());
    EXPECT_NEAR(vc.zoom(), editZoom, 1e-6);
    EXPECT_EQ(controller->pageNumber(), 5);
    EXPECT_TRUE(pill->isVisible());

    // From ⋯ of the floating toolbox: present, and back
    auto* more = find<QQuickItem>("toolboxMoreButton");
    ASSERT_NE(more, nullptr);
    until([&] { return more->isVisible(); });
    click(more);
    QObject* menu = find("toolboxMoreMenu");
    ASSERT_TRUE(waitOpened(menu, true));
    QObject* presentItem = entryOf(menu, "toolboxPresentItem");
    ASSERT_NE(presentItem, nullptr);
    QMetaObject::invokeMethod(presentItem, "triggered");
    QMetaObject::invokeMethod(menu, "close");
    EXPECT_TRUE(controller->presenting());
    EXPECT_EQ(controller->pageNumber(), 5) << "from the current page";
    EXPECT_TRUE(waitOpened(menu, false));
    // Leaving full screen ends presenting too
    key(Qt::Key_F11);
    EXPECT_FALSE(window->property("fullScreenMode").toBool());
    EXPECT_FALSE(controller->presenting());

    // The tool bar's button: full screen and presenting at once
    window->setWidth(2000);  // (room for the whole tool bar)
    wait(100);
    until([&] { return !window->property("leavingFullScreen").toBool(); }, 2000);
    auto* present = findItem("presentButton");
    ASSERT_NE(present, nullptr);
    ASSERT_TRUE(present->isVisible());
    click(present);
    until([&] { return window->property("fullScreenMode").toBool(); });
    EXPECT_TRUE(controller->presenting());
    key(Qt::Key_Escape);
    key(Qt::Key_Escape);
    EXPECT_FALSE(controller->presenting());
    EXPECT_FALSE(window->property("fullScreenMode").toBool()) << "the second Escape leaves full screen";
}

// qt/present-clean, qt/zen: Ctrl+F5 presents without controls - presenting in Zen: no floating toolbox, no page
// number, only the Zen dot in the lower left corner, a finger wide. A tap on it (finger or mouse) opens its pill, whose
// "Show controls" brings the controls back; Ctrl+F5 hides and shows them while presenting. The keys and the pen work as
// ever. Escape ends it; F5 presents with the controls, and no dot.
TEST_F(MainWindowTest, presentingWithoutControls) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    wait(50);
    controller->selectTool("pen");
    auto* canvasItem = find<QQuickItem>("canvas");
    auto* view = qobject_cast<xqt::CanvasView*>(canvasItem->property("view").value<QObject*>());
    ASSERT_NE(view, nullptr);
    auto& vc = view->getViewController();
    auto settle = [&] {
        until([&] { return !vc.isAnimating(); }, 2000);
        wait(30);
    };
    auto* square = find<QQuickItem>("toolbox");  // (floating while presenting with the controls)
    auto* dot = find<QQuickItem>("zenDot");
    auto* pill = find<QQuickItem>("zenPill");
    auto* number = find<QQuickItem>("presentPageIndicator");
    ASSERT_NE(square, nullptr);
    ASSERT_NE(dot, nullptr);
    ASSERT_NE(pill, nullptr);
    ASSERT_NE(number, nullptr);
    EXPECT_FALSE(dot->isVisible()) << "no dot while editing";
    auto clean = [&] { return window->property("presentClean").toBool(); };

    key(Qt::Key_F5, Qt::ControlModifier);
    until([&] { return window->property("fullScreenMode").toBool(); });
    ASSERT_TRUE(controller->presenting());
    wait(100);
    EXPECT_TRUE(clean());
    EXPECT_TRUE(window->property("zen").toBool()) << "presenting in Zen";
    EXPECT_TRUE(view->isPresenting());
    EXPECT_FALSE(square->isVisible()) << "no toolbox";
    EXPECT_FALSE(number->isVisible()) << "not even the page number";
    EXPECT_FALSE(find<QQuickItem>("viewPill")->isVisible());
    EXPECT_FALSE(find<QQuickItem>("fullScreenTabs")->isVisible());
    ASSERT_TRUE(dot->isVisible()) << "the dot in the corner";

    // In the lower right corner, a finger wide; what shows of it is a small dot, faint after 2 s
    const QRectF target = dot->mapRectToScene(QRectF(0, 0, dot->width(), dot->height()));
    EXPECT_GE(target.width(), 40);
    EXPECT_GE(target.height(), 40);
    EXPECT_NEAR(target.right(), window->contentItem()->width(), 1);
    EXPECT_NEAR(target.bottom(), window->contentItem()->height(), 1);
    auto* mark = findItem("zenDotMark");
    ASSERT_NE(mark, nullptr);
    EXPECT_LE(mark->width(), 12);
    until([&] { return mark->opacity() <= 0.21; }, 4000);
    EXPECT_LE(mark->opacity(), 0.21) << "barely there";
    // The pointer over it: clearer
    const QPoint markCenter = target.center().toPoint();
    QTest::mouseMove(window, markCenter);
    until([&] { return mark->opacity() > 0.4; }, 2000);
    EXPECT_GT(mark->opacity(), 0.4);
    QTest::mouseMove(window, canvasItem->mapToScene(QPointF(canvasItem->width() / 2, 40)).toPoint());

    // The keys page, the pen writes
    key(Qt::Key_Space);
    settle();
    EXPECT_EQ(controller->pageNumber(), 2);
    xqt::DocumentSession* s = controller->tabManager().currentSession();
    auto strokes = [&] { return s->getDocument()->getPage(1)->getSelectedLayer()->getElementsView().size(); };
    const size_t before = strokes();
    const QPoint a = canvasItem->mapToScene(view->pageViewRect(1).center()).toPoint();
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, a);
    for (int i = 1; i <= 8; ++i) {
        QTest::mouseMove(window, a + QPoint(-20 * i, 10 * i));
    }
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, a + QPoint(-160, 80));
    settle();
    EXPECT_EQ(strokes(), before + 1) << "written";

    // A finger taps the dot: the view pill there, awake; its Zen switch: the controls are back, still presenting
    static QPointingDevice* finger = QTest::createTouchDevice(QInputDevice::DeviceType::TouchScreen);
    QTest::touchEvent(window, finger).press(0, markCenter);
    QTest::touchEvent(window, finger).release(0, markCenter);
    until([&] { return pill->isVisible(); });
    ASSERT_TRUE(pill->isVisible()) << "the dot's pill";
    auto* show = findItem("pillZenButton");
    ASSERT_NE(show, nullptr);
    ASSERT_TRUE(show->isVisible());
    const QPoint showAt = show->mapToScene(QPointF(show->width() / 2, show->height() / 2)).toPoint();
    QTest::touchEvent(window, finger).press(0, showAt);
    QTest::touchEvent(window, finger).release(0, showAt);
    wait(50);
    EXPECT_FALSE(clean());
    EXPECT_TRUE(controller->presenting());
    EXPECT_TRUE(square->isVisible()) << "the toolbox is back";
    EXPECT_FALSE(dot->isVisible()) << "with the controls: no dot";
    EXPECT_EQ(strokes(), before + 1) << "the taps did not write";
    key(Qt::Key_Space);
    settle();
    EXPECT_EQ(controller->pageNumber(), 3) << "the keys stay with the page";
    // Ctrl+F5 while presenting hides and shows them
    key(Qt::Key_F5, Qt::ControlModifier);
    EXPECT_TRUE(clean());
    EXPECT_FALSE(square->isVisible());
    EXPECT_TRUE(dot->isVisible());
    key(Qt::Key_F5, Qt::ControlModifier);
    EXPECT_FALSE(clean());
    EXPECT_TRUE(square->isVisible());
    EXPECT_TRUE(controller->presenting());
    key(Qt::Key_F5, Qt::ControlModifier);
    EXPECT_TRUE(clean());
    EXPECT_FALSE(square->isVisible());

    // Escape ends presenting: full-screen editing with its tools, no dot
    key(Qt::Key_Escape);
    EXPECT_FALSE(controller->presenting());
    EXPECT_FALSE(clean());
    EXPECT_FALSE(window->property("zen").toBool()) << "presenting's Zen ends with it";
    EXPECT_TRUE(window->property("fullScreenMode").toBool());
    EXPECT_TRUE(square->isVisible());
    EXPECT_FALSE(dot->isVisible());

    // F5: with the controls (a clean presentation is not remembered), no dot
    key(Qt::Key_F5);
    ASSERT_TRUE(controller->presenting());
    wait(50);
    EXPECT_FALSE(clean());
    EXPECT_TRUE(square->isVisible());
    EXPECT_FALSE(dot->isVisible());
    key(Qt::Key_Escape);
    key(Qt::Key_Escape);
    EXPECT_FALSE(controller->presenting());
    EXPECT_FALSE(window->property("fullScreenMode").toBool());
    EXPECT_FALSE(dot->isVisible());
}

// qt/present-clean: the presentation button's menu (held or right-clicked on the top bar: its first entry), ⋮ → "Present
// without controls" and Ctrl+F5 present without controls; a click presents with them. The shortcut is in Settings → Shortcuts.
TEST_F(MainWindowTest, presentButtonHeldPresentsWithoutControls) {
    ASSERT_TRUE(controller->openPath(fixturePath(u8"load/pages.xopp")));
    window->setWidth(2000);  // (room for the whole tool bar)
    wait(100);
    auto* present = findItem("presentButton");
    ASSERT_NE(present, nullptr);
    ASSERT_TRUE(present->isVisible());
    auto clean = [&] { return window->property("presentClean").toBool(); };
    auto back = [&] {
        key(Qt::Key_Escape);
        key(Qt::Key_Escape);
        ASSERT_FALSE(controller->presenting());
        until([&] { return !window->property("leavingFullScreen").toBool(); }, 2000);
        window->setWidth(2000);
        // (the tool bar lays itself out again after full screen: wait until the button stands still)
        QPointF was(-1, -1);
        until([&] {
            const QPointF now = present->mapToScene(QPointF(0, 0));
            const bool still = present->isVisible() && now == was;
            was = now;
            wait(50);
            return still;
        });
        ASSERT_TRUE(present->isVisible());
    };
    auto at = [&] { return present->mapToScene(QPointF(present->width() / 2, present->height() / 2)).toPoint(); };

    // Held (or right-clicked): on the top bar the hold lifts it (qt/top-bar); let go, its menu, which only arranges.
    // What its own hold did (present without controls) is the ◢ in its corner (qt/docs/features/toolbox.md, "Options")
    auto* menu = find("toolEntryMenu");
    for (const bool rightClick: {false, true}) {
        if (rightClick) {
            QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier, at());
        } else {
            QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, at());
            wait(QGuiApplication::styleHints()->mousePressAndHoldInterval() + 300);
            QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, at());
        }
        ASSERT_TRUE(waitOpened(menu, true)) << (rightClick ? "right click" : "held");
        EXPECT_EQ(find("toolOptionsItem"), nullptr) << "no options in the arranging menu";
        QMetaObject::invokeMethod(menu, "close");
        until([&] { return !menu->property("visible").toBool(); });
    }
    QQuickItem* cell = present->parentItem();
    ASSERT_NE(cell, nullptr);
    QQuickItem* mark = nullptr;
    for (auto* c: cell->findChildren<QQuickItem*>()) {
        if (c->objectName() == "optionsMark") {
            mark = c;
        }
    }
    ASSERT_NE(mark, nullptr);
    EXPECT_TRUE(mark->isVisible()) << "the ◢: it has options";
    // (the corner never runs it: a menu names it first, 2026-12-17: "its not possible to click the corner triangle
    // since it directly triggers the presenter view")
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                      cell->mapToScene(QPointF(cell->width() - 4, cell->height() - 4)).toPoint());
    QObject* options = window->findChild<QObject*>("appOptionsMenu");
    ASSERT_NE(options, nullptr);
    ASSERT_TRUE(waitOpened(options, true)) << "the corner: a menu";
    EXPECT_FALSE(controller->presenting()) << "nothing runs by itself";
    QObject* optionsItem = window->findChild<QObject*>("appOptionsItem");
    ASSERT_NE(optionsItem, nullptr);
    EXPECT_TRUE(optionsItem->property("text").toString().startsWith("Present without controls"));
    QMetaObject::invokeMethod(optionsItem, "triggered");
    QMetaObject::invokeMethod(options, "close");
    until([&] { return !options->property("visible").toBool(); });
    until([&] { return controller->presenting(); });
    ASSERT_TRUE(controller->presenting());
    EXPECT_TRUE(clean()) << "only the page";
    EXPECT_FALSE(find<QQuickItem>("toolbox")->isVisible());
    EXPECT_TRUE(find<QQuickItem>("zenDot")->isVisible());
    back();

    // A click: with the controls
    click(present);
    until([&] { return controller->presenting(); });
    ASSERT_TRUE(controller->presenting());
    EXPECT_FALSE(clean());
    EXPECT_TRUE(find<QQuickItem>("toolbox")->isVisible());
    back();

    // The ⋮ menu has it too
    auto* item = find<QObject>("presentCleanItem");
    ASSERT_NE(item, nullptr);
    QMetaObject::invokeMethod(item, "triggered");
    until([&] { return controller->presenting(); });
    EXPECT_TRUE(controller->presenting());
    EXPECT_TRUE(clean());
    back();

    // Settings → Shortcuts lists it, on Ctrl+F5, and it can have other keys
    auto* shortcuts = qobject_cast<QAbstractItemModel*>(controller->shortcutsModel());
    ASSERT_NE(shortcuts, nullptr);
    const auto roles = shortcuts->roleNames();
    const int idRole = roles.key("actionId"), nameRole = roles.key("name"), keysRole = roles.key("keys");
    int row = -1;
    for (int r = 0; r < shortcuts->rowCount(); ++r) {
        if (shortcuts->data(shortcuts->index(r, 0), idRole).toString() == "presentClean") {
            row = r;
        }
    }
    ASSERT_GE(row, 0) << "listed";
    EXPECT_EQ(shortcuts->data(shortcuts->index(row, 0), nameRole).toString(), "Present without controls");
    EXPECT_EQ(shortcuts->data(shortcuts->index(row, 0), keysRole).toString(), "Ctrl+F5");
    bool changed = false;
    QMetaObject::invokeMethod(shortcuts, "setKeys", Q_RETURN_ARG(bool, changed), Q_ARG(QString, "presentClean"),
                              Q_ARG(QString, "Ctrl+Alt+F5"));
    ASSERT_TRUE(changed);
    wait(50);
    key(Qt::Key_F5, Qt::ControlModifier);
    EXPECT_FALSE(controller->presenting()) << "not the old keys";
    key(Qt::Key_F5, Qt::ControlModifier | Qt::AltModifier);
    until([&] { return controller->presenting(); });
    EXPECT_TRUE(controller->presenting());
    EXPECT_TRUE(clean()) << "the new keys";
    QMetaObject::invokeMethod(shortcuts, "resetAll");
}

// Full screen (editing): a slim bar at the top shows the tabs as dots; a tap opens the overview of the documents, a
// swipe along it goes to the next or previous document (its title shows for a moment). Not with one tab, not while
// presenting; with many tabs "3 / 17" instead of dots.
TEST_F(MainWindowTest, fullScreenTabDotsSwitchDocuments) {
    auto* bar = find<QQuickItem>("fullScreenTabs");
    ASSERT_NE(bar, nullptr);
    key(Qt::Key_F11);
    ASSERT_TRUE(window->property("fullScreenMode").toBool());
    wait(50);
    EXPECT_FALSE(bar->isVisible()) << "one tab: nothing to switch";

    controller->newDocument();
    controller->newDocument();
    wait(50);
    ASSERT_EQ(controller->tabCount(), 3);
    ASSERT_EQ(controller->currentTab(), 2);
    ASSERT_TRUE(bar->isVisible());
    auto* dots = find<QQuickItem>("fullScreenTabDots");
    ASSERT_NE(dots, nullptr);
    EXPECT_TRUE(dots->isVisible());
    EXPECT_EQ(dots->property("count").toInt(), 3);
    EXPECT_EQ(dots->property("currentIndex").toInt(), 2);
    EXPECT_GE(bar->height(), 24) << "big enough for a finger";
    EXPECT_LT(bar->mapToScene(QPointF(0, bar->height())).y(), 40) << "at the top";
    auto* box = find<QQuickItem>("toolbox");  // (floating at the right edge)
    ASSERT_TRUE(box->isVisible());
    const QRectF barRect(bar->mapToScene(QPointF(0, 0)), bar->size());
    const QRectF boxRect(box->mapToScene(QPointF(0, 0)), box->size());
    EXPECT_FALSE(barRect.intersects(boxRect)) << "not over the toolbox";

    // A swipe along the bar: the next / previous document, and its title for a moment
    static QPointingDevice* finger = QTest::createTouchDevice(QInputDevice::DeviceType::TouchScreen);
    auto swipe = [&](int dx) {
        const QPoint from = bar->mapToScene(QPointF(bar->width() / 2, bar->height() / 2)).toPoint();
        QTest::touchEvent(window, finger).press(0, from);
        for (int i = 1; i <= 8; ++i) {
            QTest::touchEvent(window, finger).move(0, from + QPoint(dx * i / 8, 0));
            wait(10);
        }
        QTest::touchEvent(window, finger).release(0, from + QPoint(dx, 0));
        wait(80);
    };
    swipe(90);  // to the right: back
    EXPECT_EQ(controller->currentTab(), 1);
    auto* toast = find<QQuickItem>("fullScreenTabToast");
    ASSERT_NE(toast, nullptr);
    EXPECT_TRUE(toast->isVisible()) << "the title shows";
    EXPECT_EQ(find<QQuickItem>("fullScreenTabToastText")->property("text").toString(), controller->title());
    swipe(-90);  // to the left: on
    EXPECT_EQ(controller->currentTab(), 2);
    EXPECT_TRUE(window->property("fullScreenMode").toBool()) << "still full screen";

    // The small arrows at the ends of the bar: previous / next (the last one: "next" does nothing)
    auto* previous = find<QQuickItem>("fullScreenTabPrevious");
    auto* next = find<QQuickItem>("fullScreenTabNext");
    ASSERT_NE(previous, nullptr);
    ASSERT_NE(next, nullptr);
    click(previous);
    EXPECT_EQ(controller->currentTab(), 1);
    click(previous);
    EXPECT_EQ(controller->currentTab(), 0);
    click(previous);
    EXPECT_EQ(controller->currentTab(), 0) << "the first: nothing before it";
    click(next);
    click(next);
    EXPECT_EQ(controller->currentTab(), 2);
    EXPECT_FALSE(find<QObject>("tabOverview")->property("visible").toBool()) << "an arrow does not open the overview";

    // A tap: the overview of the open documents
    QObject* overview = find("tabOverview");
    click(bar);
    ASSERT_TRUE(waitOpened(overview, true));
    QMetaObject::invokeMethod(overview, "close");
    ASSERT_TRUE(waitOpened(overview, false));

    // Not while presenting
    controller->setPresenting(true);
    wait(30);
    EXPECT_FALSE(bar->isVisible());
    controller->setPresenting(false);
    wait(30);
    EXPECT_TRUE(bar->isVisible());

    // Many tabs: a count instead of dots
    for (int i = 0; i < 14; ++i) {
        controller->newDocument();
    }
    wait(50);
    ASSERT_EQ(controller->tabCount(), 17);
    EXPECT_FALSE(dots->isVisible());
    auto* count = find<QQuickItem>("fullScreenTabCount");
    ASSERT_NE(count, nullptr);
    EXPECT_TRUE(count->isVisible());
    EXPECT_EQ(count->property("text").toString(), "17 / 17");
    key(Qt::Key_F11);
}

// Share… on a library card: a PDF is shared as it is (without opening it); a card of notes opens, then the Share
// choices are for that document.
TEST_F(HomeScreenFilterTest, shareFromALibraryCard) {
    QObject* home = find("homeView");
    ASSERT_NE(home, nullptr);
    QObject* dialog = find("shareDialog");
    ASSERT_NE(dialog, nullptr);
    const QString pdf = QString::fromStdString((root / "lecture.pdf").string());
    QMetaObject::invokeMethod(home, "shareRequested", Q_ARG(QString, pdf));
    ASSERT_TRUE(waitOpened(dialog, true));
    EXPECT_EQ(dialog->property("file").toString(), pdf);
    click(find<QQuickItem>("sharePdfChoice"));
    ASSERT_TRUE(waitOpened(dialog, false));
    EXPECT_EQ(fake.shared, QStringList{pdf});
    EXPECT_EQ(controller->tabCount(), 0) << "not opened";

    const QString notes = QString::fromStdString((root / "notes.xopp").string());
    QMetaObject::invokeMethod(home, "shareRequested", Q_ARG(QString, notes));
    ASSERT_TRUE(waitOpened(dialog, true));
    EXPECT_EQ(dialog->property("file").toString(), QString());
    EXPECT_EQ(controller->title(), "notes.xopp") << "opened, shared as the open document";
    EXPECT_EQ(controller->shareStep(), "ask");
    QMetaObject::invokeMethod(dialog, "close");
    ASSERT_TRUE(waitOpened(dialog, false));

    // A PDF with notes that holds earlier revisions (incremental updates): written anew in one piece, then shared
    const fs::path hybrid = root / "withnotes.pdf";
    {
        auto loaded = xqt::DocumentSession::loadFile(root / "lecture.pdf");
        ASSERT_TRUE(loaded.document);
        ASSERT_TRUE(xqt::HybridPdf::write(*loaded.document, hybrid).ok);
        xqt::IncrementalPdf::Tail tail;
        std::string error;
        ASSERT_TRUE(xqt::IncrementalPdf::readTail(hybrid, tail, error));
        QPDF q;
        q.processFile(hybrid.string().c_str());
        xqt::IncrementalPdf::Update u(q);
        QPDFObjectHandle info = q.getTrailer().getKey("/Info");
        u.touch(info);
        info.replaceKey("/Subject", QPDFObjectHandle::newString("a later revision"));
        ASSERT_TRUE(xqt::IncrementalPdf::append(hybrid, tail, u.serialize(tail)).ok);
    }
    ASSERT_TRUE(xqt::HybridPdf::hasEarlierRevisions(hybrid));
    const QString withNotes = QString::fromStdString(hybrid.string());
    fake.shared.clear();
    QMetaObject::invokeMethod(home, "shareRequested", Q_ARG(QString, withNotes));
    ASSERT_TRUE(waitOpened(dialog, true));
    click(find<QQuickItem>("sharePdfChoice"));
    until([&] { return fake.shared.size() == 1; }, 20000);
    EXPECT_EQ(fake.shared, QStringList{withNotes});
    EXPECT_FALSE(xqt::HybridPdf::hasEarlierRevisions(hybrid));
    EXPECT_TRUE(xqt::HybridPdf::isHybrid(hybrid));
}

// --- the document mode (PDF files or Xournal++ files; session/DocumentMode.h) ---------------------------------------

// Every UI test runs with XQT_DOCUMENT_MODE=xopp (tests/ui/main.cpp): the first-start question never comes up in
// front of what a test clicks, and nothing is stored by it.
TEST_F(MainWindowTest, theFirstStartQuestionStaysAwayInTests) {
    Settings& settings = *controller->context().getSettings();
    EXPECT_EQ(xqt::DocumentMode::stored(settings), xqt::DocumentMode::Mode::Unset);
    EXPECT_FALSE(controller->askDocumentMode());
    EXPECT_EQ(controller->documentMode(), "xopp");
    EXPECT_FALSE(controller->pdfOnly());
    QObject* dialog = find("documentModeDialog");
    ASSERT_NE(dialog, nullptr);
    EXPECT_FALSE(dialog->property("visible").toBool());
}

namespace {
/// A first start: no document mode stored, XQT_DOCUMENT_MODE not set.
class FirstStartTest: public MainWindowTest {
protected:
    void SetUp() override {
        before = qgetenv("XQT_DOCUMENT_MODE");
        qunsetenv("XQT_DOCUMENT_MODE");
        MainWindowTest::SetUp();
    }
    void TearDown() override {
        if (!restarting) {
            forget();  // (a restart keeps what was stored)
        }
        MainWindowTest::TearDown();
        qputenv("XQT_DOCUMENT_MODE", before);
    }
    void prepareController() override {
        if (!restarting) {
            forget();  // (also an install that had the app before the question: nothing stored)
        }
        controller->newDocument();
    }
    void forget() {
        xqt::DocumentMode::store(*controller->context().getSettings(), xqt::DocumentMode::Mode::Unset);
        controller->setIntroSeen(false);
    }
    xqt::DocumentMode::Mode stored() const { return xqt::DocumentMode::stored(*controller->context().getSettings()); }
    /// The item named `name` inside `root` (an instance of a component that is also used elsewhere in the window)
    static QQuickItem* inside(QQuickItem* root, const char* name) {
        if (!root) {
            return nullptr;
        }
        for (QQuickItem* c: root->childItems()) {
            if (c->objectName() == name) {
                return c;
            }
            if (QQuickItem* f = inside(c, name)) {
                return f;
            }
        }
        return nullptr;
    }
    QByteArray before;
};
/// The introduction was shown already (or skipped by an older build), but no way to keep documents was chosen: the
/// question comes alone.
class ModeQuestionTest: public FirstStartTest {
protected:
    void prepareController() override {
        FirstStartTest::prepareController();
        controller->setIntroSeen(true);
    }
};
}  // namespace

// The first start shows the introduction (qt/docs/features/onboarding.md): pages stepped through with Next (or swiped),
// Skip on every page but the last, and the last page is the question how to keep documents, with the recommendation
// chosen. Nothing but Continue closes it; then the choice is stored, and the next start shows neither the
// introduction nor the question.
TEST_F(FirstStartTest, theIntroductionComesFirstAndEndsInTheChoice) {
    QObject* intro = find("introDialog");
    ASSERT_NE(intro, nullptr);
    ASSERT_TRUE(waitOpened(intro, true)) << "shown at the first start";
    EXPECT_TRUE(controller->askIntro());
    EXPECT_FALSE(find("documentModeDialog")->property("visible").toBool()) << "the question is its last page";
    auto* pages = findItem("introPages");
    auto* skip = findItem("introSkip");
    auto* back = findItem("introBack");
    auto* next = findItem("introNext");
    ASSERT_NE(pages, nullptr);
    ASSERT_NE(skip, nullptr);
    ASSERT_NE(next, nullptr);
    const int last = pages->property("count").toInt() - 1;
    EXPECT_GE(last, 3) << "a few pages before the choice";
    EXPECT_LE(last, 5) << "a short introduction";
    EXPECT_EQ(pages->property("currentIndex").toInt(), 0);
    EXPECT_EQ(intro->property("title").toString(), "Write on notes and PDFs");
    EXPECT_TRUE(skip->isVisible());
    EXPECT_FALSE(back->isVisible()) << "nothing before the first page";
    EXPECT_EQ(next->property("text").toString(), "Next");

    key(Qt::Key_Escape);
    wait(100);
    EXPECT_TRUE(intro->property("visible").toBool()) << "the way to keep documents has to be chosen";
    click(next);
    until([&] { return pages->property("currentIndex").toInt() == 1; });
    EXPECT_EQ(pages->property("currentIndex").toInt(), 1);
    EXPECT_EQ(intro->property("title").toString(), "Markdown: text that stays text");
    EXPECT_TRUE(skip->isVisible()) << "Skip on every page";
    EXPECT_TRUE(back->isVisible());
    click(back);
    until([&] { return pages->property("currentIndex").toInt() == 0; });
    EXPECT_EQ(pages->property("currentIndex").toInt(), 0);
    click(skip);
    until([&] { return pages->property("currentIndex").toInt() == last; });
    ASSERT_EQ(pages->property("currentIndex").toInt(), last) << "Skip goes to the choice at the first start";
    EXPECT_TRUE(intro->property("visible").toBool());
    EXPECT_EQ(intro->property("title").toString(), "How do you want to keep your documents?");
    EXPECT_FALSE(skip->isVisible());
    EXPECT_EQ(next->property("text").toString(), "Continue");

    // The cards of the first-start question, the recommendation chosen
    auto* cards = findItem("introModeCards");
    QQuickItem* pdf = inside(cards, "documentModePdfCard");
    QQuickItem* xopp = inside(cards, "documentModeXoppCard");
    ASSERT_NE(pdf, nullptr);
    ASSERT_NE(xopp, nullptr);
    EXPECT_EQ(pdf->property("badge").toString(), "Recommended for most people");
    EXPECT_TRUE(pdf->property("chosen").toBool()) << "the recommendation, to start with";
    until([&] { return QRectF(0, 0, window->width(), window->height()).contains(xopp->mapToScene(QPointF(1, 1))); });
    wait(300);  // (the swipe settled)
    click(xopp);
    EXPECT_TRUE(xopp->property("chosen").toBool());
    EXPECT_FALSE(pdf->property("chosen").toBool());
    EXPECT_EQ(stored(), xqt::DocumentMode::Mode::Unset) << "stored on Continue";
    EXPECT_FALSE(controller->introSeen());
    click(next);
    ASSERT_TRUE(waitOpened(intro, false));
    EXPECT_EQ(stored(), xqt::DocumentMode::Mode::Xopp);
    EXPECT_EQ(controller->documentMode(), "xopp");
    EXPECT_TRUE(controller->introSeen());
    EXPECT_FALSE(controller->askIntro());
    EXPECT_FALSE(controller->askDocumentMode()) << "the question was answered by the introduction";
    EXPECT_FALSE(find("documentModeDialog")->property("visible").toBool());

    // The second start: neither the introduction nor the question
    restart();
    wait(300);
    EXPECT_FALSE(find("introDialog")->property("visible").toBool()) << "shown once";
    EXPECT_FALSE(find("documentModeDialog")->property("visible").toBool());
    EXPECT_EQ(stored(), xqt::DocumentMode::Mode::Xopp);
}

// Continue on the last page without a card tapped takes the recommendation (PDF files), as the question did.
TEST_F(FirstStartTest, theIntroductionTakesTheRecommendation) {
    QObject* intro = find("introDialog");
    ASSERT_TRUE(waitOpened(intro, true));
    auto* pages = findItem("introPages");
    const int last = pages->property("count").toInt() - 1;
    for (int i = 0; i < last; ++i) {
        click(findItem("introNext"));
        until([&] { return pages->property("currentIndex").toInt() == i + 1; });
    }
    ASSERT_EQ(pages->property("currentIndex").toInt(), last);
    click(findItem("introNext"));
    ASSERT_TRUE(waitOpened(intro, false));
    EXPECT_EQ(stored(), xqt::DocumentMode::Mode::Pdf);
    EXPECT_TRUE(controller->pdfOnly());
    EXPECT_TRUE(controller->introSeen());
}

// The first start asks how to keep documents: two cards (PDF files, Xournal++ files) with what each means, the
// recommendation chosen to start with and marked, and a line that it can be changed later. Only "Continue" closes it;
// then the choice is stored and not asked again. (Alone when the introduction was shown already.)
TEST_F(ModeQuestionTest, asksOnceHowToKeepDocuments) {
    QObject* dialog = find("documentModeDialog");
    ASSERT_NE(dialog, nullptr);
    ASSERT_TRUE(waitOpened(dialog, true)) << "asked at the first start";
    EXPECT_TRUE(controller->askDocumentMode());
    auto* pdf = findItem("documentModePdfCard");
    auto* xopp = findItem("documentModeXoppCard");
    ASSERT_NE(pdf, nullptr);
    ASSERT_NE(xopp, nullptr);
    EXPECT_EQ(pdf->property("text").toString(), "PDF files");
    EXPECT_TRUE(pdf->property("subtitle").toString().contains("Drawboard PDF"));
    EXPECT_EQ(pdf->property("badge").toString(), "Recommended for most people");
    EXPECT_EQ(xopp->property("text").toString(), "Xournal++ files");
    EXPECT_EQ(xopp->property("badge").toString(), "Recommended if you also use Xournal++");
    EXPECT_TRUE(pdf->property("chosen").toBool()) << "the recommendation, to start with";
    EXPECT_FALSE(xopp->property("chosen").toBool());
    EXPECT_LT(pdf->mapToScene(QPointF(0, 0)).y(), xopp->mapToScene(QPointF(0, 0)).y()) << "the recommendation first";

    key(Qt::Key_Escape);
    wait(100);
    EXPECT_TRUE(dialog->property("visible").toBool()) << "only Continue closes it";
    click(xopp);
    EXPECT_TRUE(xopp->property("chosen").toBool());
    EXPECT_FALSE(pdf->property("chosen").toBool());
    EXPECT_EQ(stored(), xqt::DocumentMode::Mode::Unset) << "stored on Continue";
    click(findItem("documentModeContinue"));
    ASSERT_TRUE(waitOpened(dialog, false));
    EXPECT_EQ(stored(), xqt::DocumentMode::Mode::Xopp);
    EXPECT_FALSE(controller->askDocumentMode()) << "asked once";
    EXPECT_FALSE(controller->pdfOnly());
    EXPECT_EQ(controller->documentMode(), "xopp");
}

TEST_F(ModeQuestionTest, continuingTakesTheRecommendation) {
    QObject* dialog = find("documentModeDialog");
    ASSERT_TRUE(waitOpened(dialog, true));
    click(findItem("documentModeContinue"));
    ASSERT_TRUE(waitOpened(dialog, false));
    EXPECT_EQ(stored(), xqt::DocumentMode::Mode::Pdf);
    EXPECT_TRUE(controller->pdfOnly());
    EXPECT_EQ(controller->saveFormat(), "pdf") << "a new document is saved as a PDF with notes";
}

// Settings → Documents shows the two cards; a tap changes the mode at once. In PDF files mode "Save notes into the PDF
// itself" is not offered (it is always so).
TEST_F(MainWindowTest, settingsChangeTheDocumentMode) {
    Settings& s = *controller->context().getSettings();
    QObject* sheet = find("settingsPage");
    key(Qt::Key_Comma, Qt::ControlModifier);
    ASSERT_TRUE(waitOpened(sheet, true));
    click(findItem("documentsTab"));
    auto* cards = findItem("documentModeCards");
    ASSERT_NE(cards, nullptr);
    until([&] { return cards->isVisible(); });
    auto* pdf = findItem("documentModePdfCard");
    auto* xopp = findItem("documentModeXoppCard");
    auto* intoPdf = findItem("hybridIntoPdfSwitch");
    ASSERT_NE(pdf, nullptr);
    ASSERT_NE(intoPdf, nullptr);
    EXPECT_TRUE(xopp->property("chosen").toBool()) << "the mode in effect (the tests': Xournal++ files)";
    EXPECT_TRUE(intoPdf->isVisible());
    // New text documents follow the mode while they are not chosen (qt/docs/features/md-pdf.md)
    auto* textRow = findItem("newTextDocumentsRow");
    ASSERT_NE(textRow, nullptr);
    QQuickItem* textCombo = textRow->childItems().last();
    EXPECT_EQ(textCombo->property("currentValue").toString(), "md");
    click(pdf);
    until([&] { return textCombo->property("currentValue").toString() == "pdf"; });
    EXPECT_EQ(textCombo->property("currentValue").toString(), "pdf");
    EXPECT_EQ(xqt::DocumentMode::stored(s), xqt::DocumentMode::Mode::Pdf);
    EXPECT_TRUE(controller->pdfOnly());
    EXPECT_TRUE(pdf->property("chosen").toBool());
    EXPECT_FALSE(xopp->property("chosen").toBool());
    until([&] { return !intoPdf->isVisible(); });
    EXPECT_FALSE(intoPdf->isVisible()) << "always so in PDF files mode";
    click(xopp);
    until([&] { return textCombo->property("currentValue").toString() == "md"; });
    EXPECT_EQ(textCombo->property("currentValue").toString(), "md");
    EXPECT_EQ(xqt::DocumentMode::stored(s), xqt::DocumentMode::Mode::Xopp);
    EXPECT_FALSE(controller->pdfOnly());
    EXPECT_TRUE(xopp->property("chosen").toBool());
    key(Qt::Key_Escape);
    ASSERT_TRUE(waitOpened(sheet, false));
    xqt::DocumentMode::store(s, xqt::DocumentMode::Mode::Unset);  // (the tests share the config folder)
}

// The introduction again, from Help (qt/docs/features/onboarding.md): ⋮ → Help → Introduction and Settings → Help. Not
// the first start: Skip and Esc close it, and its last page shows the way documents are kept now; Done stores another
// one.
TEST_F(MainWindowTest, theIntroductionIsInHelp) {
    Settings& s = *controller->context().getSettings();
    struct Restore {  // (the tests share the config folder)
        Settings& s;
        AppController& c;
        ~Restore() {
            xqt::DocumentMode::store(s, xqt::DocumentMode::Mode::Unset);
            c.setIntroSeen(false);
        }
    } restore{s, *controller};
    QObject* intro = find("introDialog");
    ASSERT_NE(intro, nullptr);
    EXPECT_FALSE(intro->property("visible").toBool()) << "not at the start when the way is chosen (the tests')";
    EXPECT_FALSE(controller->askIntro());

    // ⋮ → Help → Introduction
    QQuickItem* entry = openMoreMenuAt("helpIntroItem");
    ASSERT_NE(entry, nullptr);
    EXPECT_NE(find<QQuickItem>("helpShortcutsItem"), nullptr) << "the keyboard shortcuts beside it";
    click(entry);
    ASSERT_TRUE(waitOpened(intro, true));
    EXPECT_FALSE(intro->property("firstStart").toBool());
    auto* pages = findItem("introPages");
    EXPECT_EQ(pages->property("currentIndex").toInt(), 0);
    // Version history is off by default: the first page says it is there and where (qt/pdf-history)
    auto* versions = findItem("introVersions");
    ASSERT_NE(versions, nullptr);
    EXPECT_TRUE(versions->property("text").toString().contains("History"));
    EXPECT_TRUE(versions->property("text").toString().contains("Ctrl+Alt+S"));
    click(findItem("introSkip"));
    ASSERT_TRUE(waitOpened(intro, false)) << "Skip closes it";
    EXPECT_TRUE(controller->introSeen());
    EXPECT_EQ(xqt::DocumentMode::stored(s), xqt::DocumentMode::Mode::Unset) << "nothing chosen by skipping";

    // Settings → Help → Show the introduction: the sheet closes, the introduction opens
    QObject* sheet = find("settingsPage");
    key(Qt::Key_Comma, Qt::ControlModifier);
    ASSERT_TRUE(waitOpened(sheet, true));
    click(findItem("helpTab"));
    auto* show = findItem("showIntroButton");
    ASSERT_NE(show, nullptr);
    until([&] { return show->isVisible(); });
    click(show);
    ASSERT_TRUE(waitOpened(sheet, false));
    ASSERT_TRUE(waitOpened(intro, true));
    EXPECT_EQ(pages->property("currentIndex").toInt(), 0);
    key(Qt::Key_Escape);
    ASSERT_TRUE(waitOpened(intro, false)) << "Esc closes it";

    // Its last page: the way documents are kept now (the tests': Xournal++ files); Done stores another one
    QMetaObject::invokeMethod(intro, "show");
    ASSERT_TRUE(waitOpened(intro, true));
    const int last = pages->property("count").toInt() - 1;
    for (int i = 0; i < last; ++i) {
        click(findItem("introNext"));
        until([&] { return pages->property("currentIndex").toInt() == i + 1; });
    }
    ASSERT_EQ(pages->property("currentIndex").toInt(), last);
    EXPECT_EQ(findItem("introNext")->property("text").toString(), "Done");
    auto* cards = findItem("introModeCards");
    ASSERT_NE(cards, nullptr);
    EXPECT_EQ(cards->property("mode").toString(), "xopp");
    cards->setProperty("mode", "pdf");  // (a tapped card; tapping is tested at the first start)
    click(findItem("introNext"));
    ASSERT_TRUE(waitOpened(intro, false));
    EXPECT_EQ(xqt::DocumentMode::stored(s), xqt::DocumentMode::Mode::Pdf);
}

// The tutorial (qt/docs/features/onboarding.md): Markdown in the resources, with sections that ask the user to do
// something and marked placeholders for the author's ink and screenshots. Help → Tutorial opens a copy to write on: a
// PDF text document in the app's data folder (not in the library), the same file the next time, a fresh one on "start
// again".
TEST_F(MainWindowTest, theTutorialOpensAsACopy) {
    QFile resource(AppController::tutorialResource());
    ASSERT_TRUE(resource.open(QIODevice::ReadOnly)) << "compiled into the program";
    const QString text = QString::fromUtf8(resource.readAll());
    EXPECT_TRUE(text.startsWith("# Tutorial"));
    EXPECT_GE(text.count(QRegularExpression("^## ", QRegularExpression::MultilineOption)), 10) << "short sections";
    EXPECT_TRUE(text.contains("> **PLACEHOLDER · INK:**"));
    // (version history, qt/pdf-history: a section of its own that tries it on the tutorial itself)
    EXPECT_TRUE(text.contains("## 15. Versions"));
    EXPECT_TRUE(text.contains("Keep versions of this document"));
    EXPECT_TRUE(text.contains("Ctrl+Alt+S"));
    EXPECT_TRUE(text.contains("> **PLACEHOLDER · SCREENSHOT:**"));

    const QString file = controller->tutorialFile();
    const QString data = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    ASSERT_FALSE(data.isEmpty());
    EXPECT_TRUE(file.startsWith(data)) << "in the app's data folder: " << file.toStdString();
    if (const QString library = controller->libraryModel()->property("rootPath").toString(); !library.isEmpty()) {
        EXPECT_FALSE(file.startsWith(library)) << "not in the library";
    }
    QFile::remove(file);
    struct Remove {  // (the tests share the data folder)
        QString f;
        ~Remove() { QFile::remove(f); }
    } remove{file};
    EXPECT_FALSE(controller->tutorialExists());

    // Help → Tutorial: the copy is made, saved and opened, a text document to write on
    const int tabs = controller->tabManager().count();
    QQuickItem* entry = openMoreMenuAt("helpTutorialItem");
    ASSERT_NE(entry, nullptr);
    EXPECT_EQ(find<QQuickItem>("helpRestartTutorialItem")->property("offered").toBool(), false) << "no copy yet";
    click(entry);
    until([&] { return controller->tabManager().count() == tabs + 1 && !controller->anySaving(); }, 20000);
    ASSERT_EQ(controller->tabManager().count(), tabs + 1);
    EXPECT_TRUE(controller->tutorialExists());
    EXPECT_TRUE(QFileInfo(file).isWritable());
    EXPECT_TRUE(xqt::HybridPdf::isHybrid(fs::path(file.toStdString()))) << "a PDF with notes";
    xqt::DocumentSession* s = controller->tabManager().currentSession();
    ASSERT_NE(s, nullptr);
    EXPECT_EQ(QString::fromStdString(s->getFilePath().string()), file);
    {
        std::shared_lock lock(*s->getDocument());
        EXPECT_TRUE(xqt::TextDocument::isTextDocument(*s->getDocument())) << "its text stays editable";
        EXPECT_GE(s->getDocument()->getPageCount(), 10u) << "a page per section";
    }
    EXPECT_TRUE(controller->textNotes());
    EXPECT_FALSE(controller->modified());

    // Written on and saved: Help → Tutorial switches to it; closed, it opens the same file with what was written
    drawStroke(*s, 1);
    EXPECT_TRUE(controller->modified());
    ASSERT_TRUE(controller->save());
    until([&] { return !controller->anySaving(); }, 20000);
    EXPECT_FALSE(controller->modified());
    const QDateTime saved = QFileInfo(file).lastModified();
    EXPECT_TRUE(controller->openTutorial());
    EXPECT_EQ(controller->tabManager().count(), tabs + 1) << "its tab";
    controller->closeTab(controller->tabManager().currentIndex());
    ASSERT_EQ(controller->tabManager().count(), tabs);
    EXPECT_TRUE(controller->openTutorial());  // (in place of the untouched new document: as any document opened)
    s = controller->tabManager().currentSession();
    ASSERT_NE(s, nullptr);
    EXPECT_EQ(QString::fromStdString(s->getFilePath().string()), file);
    EXPECT_EQ(QFileInfo(file).lastModified(), saved) << "not made again";
    auto strokes = [](xqt::DocumentSession& d) {
        std::shared_lock lock(*d.getDocument());
        return strokesOn(*d.getDocument(), 1);
    };
    EXPECT_EQ(strokes(*s), 1u) << "with what was written on it";

    // Start again: asked first; a fresh copy, without the ink
    const int open = controller->tabManager().count();
    QSignalSpy changed(controller.get(), &AppController::tutorialChanged);
    QSignalSpy messages(controller.get(), &AppController::message);
    QObject* ask = find("restartTutorialDialog");
    wait(300);  // (the tool bar laid out for the document opened in place of the other)
    entry = openMoreMenuAt("helpRestartTutorialItem");
    ASSERT_NE(entry, nullptr);
    click(entry);
    ASSERT_TRUE(waitOpened(ask, true));
    click(findItem("restartTutorialConfirm"));
    ASSERT_TRUE(waitOpened(ask, false));
    until([&] { return changed.count() == 2 && !controller->anySaving(); }, 20000);
    EXPECT_EQ(controller->tabManager().count(), open) << "the old tab closed, the new one open";
    EXPECT_EQ(changed.count(), 2) << "removed, made again";
    EXPECT_TRUE(messages.isEmpty());
    s = controller->tabManager().currentSession();
    ASSERT_NE(s, nullptr);
    EXPECT_EQ(QString::fromStdString(s->getFilePath().string()), file);
    EXPECT_EQ(strokes(*s), 0u);
}

// PDF files mode in the window: Save as starts on "PDF with notes" for a new document; Ctrl+S on an annotated PDF
// writes the notes into it without a dialog, and the first time a note says so.
TEST_F(MainWindowTest, pdfFilesModeSavesIntoThePdf) {
    Settings& s = *controller->context().getSettings();
    xqt::DocumentMode::store(s, xqt::DocumentMode::Mode::Pdf);
    QObject* dialog = find("saveDialog");
    ASSERT_NE(dialog, nullptr);
    QMetaObject::invokeMethod(window, "setUpSaveDialog", Q_ARG(QVariant, QVariant(QString())));
    auto* filter = dialog->property("selectedNameFilter").value<QObject*>();
    ASSERT_NE(filter, nullptr);
    EXPECT_EQ(filter->property("index").toInt(), 1) << "PDF with notes";
    EXPECT_TRUE(dialog->property("selectedFile").toUrl().toLocalFile().endsWith(".pdf"));

    QTemporaryDir dir;
    const QString pdf = dir.filePath("lecture.pdf");
    makeLecturePdf(pdf, 2);
    ASSERT_TRUE(controller->openPath(pdf));
    drawStroke(*controller->tabManager().currentSession(), 0);
    key(Qt::Key_S, Qt::ControlModifier);
    until([&] { return !controller->anySaving() && !controller->modified(); }, 20000);
    EXPECT_FALSE(dialog->property("visible").toBool()) << "no dialog";
    EXPECT_FALSE(controller->modified());
    EXPECT_TRUE(xqt::HybridPdf::isHybrid(fs::path(pdf.toStdString())));
    EXPECT_EQ(QDir(dir.path()).entryList(QDir::Files | QDir::Hidden), QStringList{"lecture.pdf"});
    auto* snackbarText = findItem("snackbarText");
    ASSERT_NE(snackbarText, nullptr);
    until([&] { return snackbarText->property("text").toString().startsWith("Your notes are saved in lecture.pdf"); });
    EXPECT_TRUE(snackbarText->property("text").toString().startsWith("Your notes are saved in lecture.pdf"))
            << snackbarText->property("text").toString().toStdString();
    xqt::DocumentMode::store(s, xqt::DocumentMode::Mode::Unset);  // (the tests share the config folder)
}

// --- Android: the libraries' home (qt/android-storage) -----------------------------------------------------------------

namespace {
/// Android without a phone: one window, "All files access" as the test says.
struct FakeAndroidApps: xqt::SystemApps {
    bool access = true;
    bool librariesInOwnWindows() override { return false; }
    bool hasAllFilesAccess() override { return access; }
    bool requestAllFilesAccess() override { return true; }
    bool openWithSystemApp(const QString&) override { return true; }
    bool showInFileManager(const QString&) override { return true; }
    bool startLibraryWindow(const QString&) override { return true; }
};

/// The libraries are in the app's own folder (the platform's folders are the test's).
class LibrariesHomeWindowTest: public MainWindowTest {
protected:
    void prepareController() override {
        ASSERT_TRUE(tmp.isValid());
        const fs::path root(tmp.path().toStdString());
        phone.appDocuments = root / "storage/Android/data/org.xournalqt.app/files/Documents";
        phone.appDownloads = root / "storage/Android/data/org.xournalqt.app/files/Download";
        phone.sharedDocuments = root / "storage/Documents";
        phone.sharedDownloads = root / "storage/Download";
        phone.sharedStorage = root / "storage";
        inApp = phone.appDocuments / "Xournal_Libraries";
        shared = phone.sharedDocuments / "Xournal_Libraries";
        fs::create_directories(inApp / "Default/Lectures");
        std::ofstream(inApp / "Default/notes.xopp") << "not a real document";
        std::ofstream(inApp / "Default/Lectures/week 1.pdf") << "%PDF-1.4";
        xqt::Library::setPlatformFolders(&phone);
        xqt::SystemApps::setInstance(&fake);
        controller->chooseLibrariesHome();
        controller->setLibraryRoot(inApp / "Default");
    }
    void TearDown() override {
        MainWindowTest::TearDown();
        xqt::Library::setPlatformFolders(nullptr);
        xqt::SystemApps::setInstance(nullptr);
        std::error_code ec;
        fs::remove(Util::getConfigFile("settings.xml"), ec);  // (the home and the offer are settings)
    }
    QTemporaryDir tmp;
    xqt::PlatformFolders phone;
    fs::path inApp, shared;
    FakeAndroidApps fake;
};
}  // namespace

TEST_F(LibrariesHomeWindowTest, theOfferAtTheStartMovesTheLibraries) {
    QObject* dialog = find("librariesHomeDialog");
    ASSERT_NE(dialog, nullptr);
    ASSERT_TRUE(waitOpened(dialog, true)) << "offered at the start";
    QQuickItem* note = findItem("librariesInAppNote");
    ASSERT_NE(note, nullptr);
    EXPECT_TRUE(note->isVisible());
    click(findItem("librariesHomeContinue"));
    QObject* messageDialog = find("messageDialog");
    ASSERT_TRUE(waitOpened(messageDialog, true, 20000)) << "the result is said";
    EXPECT_TRUE(messageDialog->property("text").toString().contains("Documents/Xournal_Libraries"));
    EXPECT_TRUE(fs::exists(shared / "Default/Lectures/week 1.pdf"));
    EXPECT_FALSE(fs::exists(inApp)) << messageDialog->property("text").toString().toStdString();
    EXPECT_FALSE(note->isVisible()) << "no note any more";
    EXPECT_EQ(controller->libraryModel()->property("rootPath").toString(),
              QString::fromStdString(xqt::Library(shared / "Default").root().string()));
    QMetaObject::invokeMethod(messageDialog, "close");
}

TEST_F(LibrariesHomeWindowTest, notNowLeavesANoteThatAsksAgain) {
    QObject* dialog = find("librariesHomeDialog");
    ASSERT_TRUE(waitOpened(dialog, true));
    click(findItem("librariesHomeNotNow"));
    ASSERT_TRUE(waitOpened(dialog, false));
    EXPECT_FALSE(controller->offerLibrariesHome()) << "not at the next start";
    QQuickItem* note = findItem("librariesInAppNote");
    ASSERT_NE(note, nullptr);
    EXPECT_TRUE(note->isVisible());
    EXPECT_TRUE(fs::exists(inApp / "Default/notes.xopp"));
    click(note);
    EXPECT_TRUE(waitOpened(dialog, true)) << "tapping the note asks again";
    QMetaObject::invokeMethod(dialog, "close");
}

namespace {
/// The libraries are in the phone's Documents already; the phone's storage has a Download folder with a paper.
class FolderChooserWindowTest: public LibrariesHomeWindowTest {
protected:
    void prepareController() override {
        ASSERT_TRUE(tmp.isValid());
        const fs::path root(tmp.path().toStdString());
        phone.appDocuments = root / "storage/Android/data/org.xournalqt.app/files/Documents";
        phone.sharedDocuments = root / "storage/Documents";
        phone.sharedDownloads = root / "storage/Download";
        phone.sharedStorage = root / "storage";
        shared = phone.sharedDocuments / "Xournal_Libraries";
        fs::create_directories(shared / "Default");
        fs::create_directories(phone.sharedDownloads / "Papers");
        std::ofstream(phone.sharedDownloads / "paper.pdf") << "%PDF-1.4";
        xqt::Library::setPlatformFolders(&phone);
        xqt::SystemApps::setInstance(&fake);
        controller->chooseLibrariesHome();  // (nothing to move: the phone's folder at once)
        controller->setLibraryRoot(xqt::Library::defaultRoot());
    }
};
}  // namespace

// Android's folder picker refuses the Download folder: with "All files access" the app lists the folders itself.
TEST_F(FolderChooserWindowTest, theDownloadFolderCanBeOpenedAsLibrary) {
    auto* home = find<QObject>("homeView");
    ASSERT_NE(home, nullptr);
    QMetaObject::invokeMethod(home, "pickLibraryFolder");
    QObject* chooser = find("folderChooser");
    ASSERT_NE(chooser, nullptr);
    ASSERT_TRUE(waitOpened(chooser, true)) << "the app's own list, not the system's picker";
    EXPECT_FALSE(findItem("folderChooserUse")->isEnabled()) << "not the whole storage";
    QStringList names;
    for (const QVariant& f: chooser->property("folders").toList()) {
        names << f.toMap().value("name").toString();
    }
    EXPECT_EQ(names, (QStringList{"Documents", "Download"}));
    // (the delegates are made by the list: found in the item tree)
    QQuickItem* download = nullptr;
    until([&] {
        std::function<QQuickItem*(QQuickItem*)> walk = [&](QQuickItem* i) -> QQuickItem* {
            if (i->objectName() == "folderChooserEntry" && i->property("text").toString() == "Download") {
                return i;
            }
            for (QQuickItem* c: i->childItems()) {
                if (QQuickItem* f = walk(c)) {
                    return f;
                }
            }
            return nullptr;
        };
        download = walk(window->contentItem());
        return download != nullptr;
    });
    click(download);
    EXPECT_EQ(chooser->property("folder").toString(), QString::fromStdString(phone.sharedDownloads.string()));
    EXPECT_EQ(chooser->property("folders").toList().size(), 1) << "Papers";
    click(findItem("folderChooserUse"));
    ASSERT_TRUE(waitOpened(chooser, false));
    EXPECT_EQ(controller->libraryModel()->property("rootPath").toString(),
              QString::fromStdString(xqt::Library(phone.sharedDownloads).root().string()));
}

// The formatting (qt/docs/features/md-editor.md, "Formatting bar"): on the toolbox while Markdown is written on the
// page; its buttons change the text at the cursor; the table editor edits cells in a grid and writes a pipe table.
TEST_F(MainWindowTest, theFormattingBarAndTheTableEditor) {
    controller->setMarkdownInPanel(false);
    // (a tool of the rail: scrolled into sight, tapped)
    auto tap = [&](const char* name) {
        QQuickItem* cell = findItem(QString("railApp_") + name);
        ASSERT_NE(cell, nullptr) << name;
        QMetaObject::invokeMethod(findItem("toolbox"), "reveal", Q_ARG(QVariant, QVariant::fromValue(cell)));
        wait(20);
        click(cell);
    };
    auto checked = [&](const char* button) { return find<QQuickItem>(button)->property("checked").toBool(); };
    auto* bar = find<QQuickItem>("markdownFormatBar");
    ASSERT_NE(bar, nullptr);
    EXPECT_FALSE(bar->isVisible()) << "not while nothing is written";
    ASSERT_TRUE(controller->writeMarkdownOnPage());
    wait(50);
    EXPECT_FALSE(bar->isVisible()) << "one place: the toolbox";
    until([&] { return findItem("railApp_mdBold") != nullptr; });
    ASSERT_NE(findItem("railApp_mdBold"), nullptr) << "while Markdown is written on the page";
    auto* canvasItem = find<QQuickItem>("canvas");
    auto* view = qobject_cast<xqt::CanvasView*>(canvasItem->property("view").value<QObject*>());
    ASSERT_NE(view, nullptr);
    xqt::MarkdownEditor* editor = view->getMarkdownEditor();
    ASSERT_NE(editor, nullptr);
    type("Title");

    // The heading buttons: Heading 1; its button is the one checked at the cursor
    EXPECT_TRUE(checked("toolMdParagraph"));
    tap("mdHeading1");
    EXPECT_EQ(editor->text(), "# Title");
    EXPECT_TRUE(checked("toolMdHeading1")) << "the level at the cursor";
    EXPECT_FALSE(checked("toolMdParagraph"));
    EXPECT_TRUE(canvasItem->hasActiveFocus()) << "the text keeps the keys";

    // Bold around the selected word, the button checked
    key(Qt::Key_Return);
    type("word");
    key(Qt::Key_Left, Qt::ControlModifier | Qt::ShiftModifier);
    EXPECT_FALSE(checked("toolMdBold"));
    tap("mdBold");
    EXPECT_EQ(editor->text(), "# Title\n\n**word**");
    EXPECT_TRUE(checked("toolMdBold")) << "bold at the cursor";

    // A new table: typed in its cells, a column removed, the pipe in a cell escaped
    tap("mdTable");
    auto* table = find<QObject>("tableEditor");
    ASSERT_NE(table, nullptr);
    ASSERT_TRUE(waitOpened(table, true));
    until([&] { auto* c = findItem("tableCell0_0"); return c && c->hasActiveFocus(); });
    type("Name");
    key(Qt::Key_Tab);
    type("Value");
    key(Qt::Key_Tab);
    EXPECT_TRUE(findItem("tableCell0_2")->hasActiveFocus()) << "Tab: the next cell";
    click(findItem("tableRemoveColumn"));
    EXPECT_EQ(table->property("columnCount").toInt(), 2);
    click(findItem("tableCell1_0"));
    type("a|b");
    key(Qt::Key_Tab);
    type("1");
    EXPECT_EQ(findItem("tablePlace")->property("text").toString(), "Row 1, Column 2");
    if (qEnvironmentVariableIsSet("XQT_TEST_SHOT")) {  // (the bar and the table editor, to look at)
        wait(1500);
        window->grabWindow().save(qEnvironmentVariable("XQT_TEST_SHOT"));
    }
    click(findItem("tableOk"));
    ASSERT_TRUE(waitOpened(table, false));
    const std::string written = "| Name | Value |\n"
                                "| ---- | ----- |\n"
                                "| a\\|b | 1     |\n"
                                "|      |       |";
    EXPECT_EQ(editor->text(), "# Title\n\n**word**\n\n" + written + "\n\n");
    editor->undo();
    EXPECT_EQ(editor->text(), "# Title\n\n**word**") << "one undo step";
    editor->redo();

    // Edited again: the table at the cursor is read into the grid; its first column centered
    editor->setCursorPosition(editor->text().find("a\\|b") + 1);
    wait(20);
    EXPECT_TRUE(checked("toolMdTable")) << "in a table";
    tap("mdTable");
    ASSERT_TRUE(waitOpened(table, true));
    auto* cell = findItem("tableCell1_0");
    ASSERT_NE(cell, nullptr);
    EXPECT_EQ(cell->property("text").toString(), "a|b") << "the escaped pipe as a pipe";
    until([&] { return cell->hasActiveFocus(); });
    EXPECT_TRUE(cell->hasActiveFocus()) << "the cell of the cursor";
    click(findItem("tableAlignCenter"));
    click(findItem("tableOk"));
    ASSERT_TRUE(waitOpened(table, false));
    EXPECT_EQ(editor->text(), "# Title\n\n**word**\n\n| Name | Value |\n"
                              "| :--: | ----- |\n"
                              "| a\\|b | 1     |\n"
                              "|      |       |\n\n");

    // Cancel changes nothing
    tap("mdTable");
    ASSERT_TRUE(waitOpened(table, true));
    click(findItem("tableCancel"));
    ASSERT_TRUE(waitOpened(table, false));
    EXPECT_EQ(editor->text().find("| :--: |") != std::string::npos, true);

    // Beside the page: its own bar, on the source (one undo step of the source)
    key(Qt::Key_M, Qt::ControlModifier | Qt::AltModifier);
    auto* panel = find<QQuickItem>("markdownPanel");
    until([&] { return panel->isVisible(); });
    ASSERT_TRUE(panel->isVisible());
    EXPECT_FALSE(bar->isVisible()) << "the panel has its own";
    auto* area = find<QQuickItem>("markdownArea");
    const std::string before = area->property("text").toString().toStdString();
    click(findItem("panelMdBold"));
    EXPECT_EQ(area->property("text").toString().toStdString(), before + "****") << "empty marks at the cursor";
    EXPECT_EQ(area->property("cursorPosition").toInt(), static_cast<int>(before.size()) + 2) << "between them";
    QMetaObject::invokeMethod(area, "undo");
    EXPECT_EQ(area->property("text").toString().toStdString(), before);
    click(find<QQuickItem>("markdownCancel"));
}

// Beside the page (qt/docs/features/md-images.md): a picture pasted into the Markdown of saved notes is kept with the
// notes and linked; in notes not saved yet the text is pasted as before.
TEST_F(MainWindowTest, aPicturePastedBesideThePageIsKeptWithTheNotes) {
    QTemporaryDir dir;
    const fs::path xopp = fs::path(dir.path().toStdString()) / "board.xopp";
    ASSERT_TRUE(controller->tabManager().currentSession()->saveAs(xopp).ok);
    auto* panel = find<QQuickItem>("markdownPanel");
    ASSERT_NE(panel, nullptr);
    QMetaObject::invokeMethod(panel, "openBox", Q_ARG(QVariant, 0), Q_ARG(QVariant, 60.0), Q_ARG(QVariant, 300.0));
    until([&] { return panel->isVisible(); });
    auto* area = find<QQuickItem>("markdownArea");
    ASSERT_NE(area, nullptr);
    auto* document = area->property("textDocument").value<QQuickTextDocument*>();
    ASSERT_NE(document, nullptr);
    auto* mime = new QMimeData;
    QImage red(12, 12, QImage::Format_RGB32);
    red.fill(Qt::red);
    mime->setImageData(red);
    QGuiApplication::clipboard()->setMimeData(mime);
    ASSERT_TRUE(controller->pasteMarkdown(document, 0, 0));
    const QString text = area->property("text").toString();
    EXPECT_TRUE(text.startsWith("![](board.assets/image-")) << text.toStdString();
    const QString name = text.mid(QString("![](").size()).section(')', 0, 0);
    EXPECT_FALSE(xqt::md::images::resolve(name.toStdString()).empty());
    QMetaObject::invokeMethod(panel, "close", Q_ARG(QVariant, false));
}

// The size and the colour of a text (qt/docs/features/md-editor.md): one button of the rail, where the pens were; its
// popup opens beside the rail and stays open for both, the text keeps the keys; what is at the cursor is marked; "Normal" gives the text's own again. Each is one undo step.
TEST_F(MainWindowTest, theSizeAndColourOfAText) {
    controller->setMarkdownInPanel(false);
    ASSERT_TRUE(controller->writeMarkdownOnPage());
    wait(50);
    auto* canvasItem = find<QQuickItem>("canvas");
    auto* view = qobject_cast<xqt::CanvasView*>(canvasItem->property("view").value<QObject*>());
    xqt::MarkdownEditor* editor = view->getMarkdownEditor();
    ASSERT_NE(editor, nullptr);
    const double normal = editor->fontSize();
    type("a word");
    key(Qt::Key_Left, Qt::ControlModifier | Qt::ShiftModifier);
    until([&] { return findItem("railApp_mdTextStyle") != nullptr; });
    auto* cell = findItem("railApp_mdTextStyle");
    ASSERT_NE(cell, nullptr) << "on the toolbox while Markdown is written on the page";
    QMetaObject::invokeMethod(findItem("toolbox"), "reveal", Q_ARG(QVariant, QVariant::fromValue(cell)));
    wait(20);
    auto* button = find<QQuickItem>("toolMdTextStyle");
    ASSERT_TRUE(button->isVisible());
    EXPECT_FALSE(button->property("checked").toBool());
    click(cell);
    auto* popup = find<QObject>("mdTextStylePopup");
    ASSERT_TRUE(waitOpened(popup, true));
    auto* content = popup->property("contentItem").value<QQuickItem*>();
    const QRectF choice = content->mapRectToScene(QRectF(0, 0, content->width(), content->height()));
    const QRectF tool = cell->mapRectToScene(QRectF(0, 0, cell->width(), cell->height()));
    EXPECT_LT(choice.right(), tool.left()) << "beside the rail, towards the page";
    EXPECT_TRUE(canvasItem->hasActiveFocus()) << "the text keeps the keys";
    click(findItem("mdSize_18"));
    EXPECT_EQ(editor->text(), "a word") << "the text's own size, no HTML";
    EXPECT_EQ(editor->fontSize(), 18);
    EXPECT_TRUE(popup->property("opened").toBool()) << "open for the colour too";
    const QString red = controller->paletteColor(controller->colorPalette(), "warnings", false).name();
    click(findItem("mdColor_warnings"));
    EXPECT_EQ(editor->text(), "a <span style=\"color:" + red.toStdString() + "\">word</span>");
    EXPECT_TRUE(button->property("checked").toBool());
    EXPECT_TRUE(findItem("mdSize_18")->property("current").toBool());
    EXPECT_TRUE(findItem("mdColor_warnings")->property("current").toBool());
    if (qEnvironmentVariableIsSet("XQT_TEST_SHOT")) {
        wait(1000);
        window->grabWindow().save(qEnvironmentVariable("XQT_TEST_SHOT"));
    }
    click(findItem("mdSizeNormal"));
    EXPECT_EQ(editor->text(), "a <span style=\"color:" + red.toStdString() + "\">word</span>");
    EXPECT_EQ(editor->fontSize(), normal);
    editor->undo();
    EXPECT_EQ(editor->fontSize(), 18) << "one undo step each";
    editor->undo();
    EXPECT_EQ(editor->text(), "a word");
    EXPECT_EQ(editor->fontSize(), 18);
    editor->undo();
    EXPECT_EQ(editor->fontSize(), normal);
    editor->redo();
    EXPECT_EQ(editor->fontSize(), 18);
    EXPECT_EQ(editor->text(), "a word");
    // A size written as HTML gives way to the text's own, in one step
    editor->undo();
    editor->applyEdit({0, 6, "a <span style=\"font-size:30pt\">word</span>", 33, 33});
    ASSERT_TRUE(controller->formatMarkdown("textSize", "12"));
    EXPECT_EQ(editor->text(), "a word");
    EXPECT_EQ(editor->fontSize(), 12);
    editor->undo();
    EXPECT_EQ(editor->text(), "a <span style=\"font-size:30pt\">word</span>");
    EXPECT_EQ(editor->fontSize(), normal);
    click(cell);
    EXPECT_TRUE(waitOpened(popup, false));
}

// Every tool of the format bar is one of the rail's while text is written on the page: there is no format bar there, so
// a tool missing in the lists could not be reached
TEST_F(MainWindowTest, theRailHasEveryToolOfTheFormatBar) {
    auto* bold = find<QQuickItem>("mdBold");
    ASSERT_NE(bold, nullptr);
    QStringList tools;
    for (QQuickItem* tool: bold->parentItem()->childItems()) {
        const QString name = tool->objectName();
        if (name.startsWith("md") && name != "mdBlockButton" && name != "mdInsertButton") {  // (menus of the others)
            tools << name;
        }
    }
    EXPECT_GT(tools.size(), 20);
    const QStringList items = xqt::ToolboxModel::formatItemNames();
    const QStringList first = xqt::ToolboxModel::defaultRailApps("text");
    for (const QString& name: tools) {
        EXPECT_TRUE(items.contains(name)) << name.toStdString();
        EXPECT_TRUE(first.contains(name)) << name.toStdString() << ": at a first start";
        EXPECT_NE(find<QQuickItem>("tool" + name.left(1).toUpper() + name.mid(1)), nullptr) << name.toStdString();
    }
    EXPECT_EQ(items.size(), tools.size());
}

// A .md: the bar is there all the time (its text is written with the keyboard); a tool starts writing if needed.
TEST_F(HomeScreenMarkdownTest, aMarkdownFileHasTheFormattingBar) {
    ASSERT_TRUE(controller->openPath(QString::fromStdString((root / "kalman.md").string())));
    wait(100);
    auto* bar = find<QQuickItem>("markdownFormatBar");
    ASSERT_NE(bar, nullptr);
    EXPECT_TRUE(bar->isVisible());
    click(find<QQuickItem>("canvas"));
    type("Hello");
    click(find<QQuickItem>("mdTaskList"));
    const std::string text = controller->tabManager().currentSession()->currentText();
    const size_t hello = text.find("Hello");
    ASSERT_NE(hello, std::string::npos);
    const size_t line = text.rfind('\n', hello);
    EXPECT_EQ(text.substr(line + 1, 6), "- [ ] ") << text.substr(line + 1, 40);
    EXPECT_TRUE(find<QQuickItem>("mdTaskList")->property("checked").toBool());
    // The size and the colour open below their button, a second tap closes them
    auto* style = find<QQuickItem>("mdTextStyle");
    auto* popup = find<QObject>("mdTextStylePopup");
    click(style);
    ASSERT_TRUE(waitOpened(popup, true));
    auto* content = popup->property("contentItem").value<QQuickItem*>();
    EXPECT_GE(content->mapToScene(QPointF()).y(), style->mapToScene(QPointF(0, style->height())).y());
    click(style);
    EXPECT_TRUE(waitOpened(popup, false));
}

// A .md has two modes, written and read only (qt/docs/features/zen.md, "Read only"; qt/mode-toolsets): the switcher goes
// from one to the other; read only has reading's tools instead of the formatting, nothing typed or tapped changes the
// text, and Zen and full screen work with it as in any document
TEST_F(HomeScreenMarkdownTest, aMarkdownFileIsReadOnlyByTheModeSwitcher) {
    ASSERT_TRUE(controller->openPath(QString::fromStdString((root / "kalman.md").string())));
    wait(100);
    auto* canvas = find<QQuickItem>("canvas");
    auto* bar = find<QQuickItem>("markdownFormatBar");
    auto* box = find<QQuickItem>("toolbox");
    auto* mode = find<QQuickItem>("docModeButton");
    auto text = [&] { return controller->tabManager().currentSession()->currentText(); };
    auto reads = [&] { return window->property("readOnlyOn").toBool(); };
    ASSERT_TRUE(mode->isVisible()) << "a text file can be read only too";
    EXPECT_EQ(mode->property("mode").toString(), "text") << "no ink in a text file";
    click(canvas);
    type("Hello");
    const std::string before = text();
    ASSERT_NE(before.find("Hello"), std::string::npos);

    click(mode);
    wait(300);
    ASSERT_TRUE(reads());
    EXPECT_EQ(mode->property("mode").toString(), "read");
    EXPECT_FALSE(bar->isVisible()) << "no formatting";
    EXPECT_TRUE(box->isVisible()) << "reading's tools";
    EXPECT_TRUE(find<QQuickItem>("handButton")->isVisible());
    EXPECT_FALSE(find<QQuickItem>("toolboxUndoButton")->isVisible());
    EXPECT_FALSE(controller->canUndo());
    // Clicked and typed: nothing (the click is a reader's)
    click(canvas);
    type("World");
    key(Qt::Key_Return);
    key(Qt::Key_Backspace);
    controller->formatMarkdown("bold", "");
    EXPECT_FALSE(controller->writeMarkdownTable({QVariant(QStringList{"a", "b"})}, {}));
    EXPECT_FALSE(controller->insertMarkdownImages({QUrl::fromLocalFile("/nowhere.png")}));
    controller->undo();
    EXPECT_EQ(text(), before);
    // The page's text is no element to select: lifted out, it would be missing from the file
    controller->selectTool("selectRect");
    ASSERT_EQ(controller->tool(), "selectRect");
    click(canvas);
    EXPECT_EQ(text(), before);
    controller->selectAllOnPage();
    EXPECT_EQ(text(), before);
    // The edges: a screen on, on one continuous page; the next page, on pages
    controller->firstPage();
    wait(100);
    auto* next = find<QQuickItem>("readingNextField");
    ASSERT_TRUE(next->isVisible());
    const bool continuous = controller->textContinuous();
    controller->setTextContinuous(true);
    wait(300);
    const double top = canvas->property("contentY").toDouble();
    click(next);
    wait(300);
    EXPECT_GT(canvas->property("contentY").toDouble(), top + canvas->height() * 0.5);
    controller->setTextContinuous(false);
    wait(300);
    ASSERT_GT(controller->pageCount(), 1);
    controller->firstPage();
    wait(100);
    click(next);
    wait(300);
    EXPECT_EQ(controller->pageNumber(), 2);
    EXPECT_EQ(text(), before) << "(pages or one page: the same text)";
    controller->setTextContinuous(continuous);
    // Zen and full screen
    QMetaObject::invokeMethod(window, "setZen", Q_ARG(QVariant, true));
    wait(100);
    EXPECT_FALSE(box->isVisible());
    EXPECT_TRUE(find<QQuickItem>("zenDot")->isVisible());
    EXPECT_TRUE(reads());
    QMetaObject::invokeMethod(window, "setZen", Q_ARG(QVariant, false));
    window->setProperty("fullScreenMode", true);
    wait(300);
    EXPECT_TRUE(box->isVisible());
    EXPECT_TRUE(box->property("floating").toBool());
    EXPECT_FALSE(bar->isVisible());
    EXPECT_TRUE(reads());
    window->setProperty("fullScreenMode", false);
    wait(300);
    // Read: the three together; Esc ends them
    EXPECT_TRUE(find<QObject>("readItem")->property("offered").toBool());

    click(mode);
    wait(300);
    EXPECT_FALSE(reads()) << "the one other mode";
    EXPECT_EQ(mode->property("mode").toString(), "text");
    EXPECT_TRUE(bar->isVisible());
    EXPECT_FALSE(box->isVisible());
    controller->firstPage();
    wait(100);
    click(canvas);
    type("Again");
    EXPECT_NE(text().find("Again"), std::string::npos) << "written again";
}

// The text of a .md is selected with the mouse while read only, as a PDF's is, and copied: from its pill, with the
// keys, from the menu of the right button (qt/docs/features/zen.md, "Selecting text with the mouse")
TEST_F(HomeScreenMarkdownTest, theTextOfAMarkdownFileIsSelectedAndCopiedWhileReadOnly) {
    ASSERT_TRUE(controller->openPath(QString::fromStdString((root / "kalman.md").string())));
    wait(100);
    auto* canvas = find<QQuickItem>("canvas");
    auto* view = qobject_cast<xqt::CanvasView*>(canvas->property("view").value<QObject*>());
    ASSERT_NE(view, nullptr);
    const std::string before = controller->tabManager().currentSession()->currentText();
    const auto shown = [&](const std::string& what) {
        const auto found = xqt::md::findText(*xqt::md::boxesOf(*view->getPage(0)->getPage()).front(), what);
        EXPECT_FALSE(found.empty()) << what;
        const xqt::md::Rect r = found.empty() ? xqt::md::Rect{} : found.front();
        const double zoom = view->getViewController().zoom();
        return QRectF(view->pageViewRect(0).topLeft() + QPointF(r.x, r.y) * zoom, QSizeF(r.width, r.height) * zoom);
    };
    const auto at = [&](QPointF p) { return canvas->mapToScene(p).toPoint(); };
    const auto copied = [] { return QGuiApplication::clipboard()->text().toStdString(); };
    const auto selected = [&] { return controller->edit().pdfTextIsSelected(); };
    window->setProperty("readOnly", true);
    until([&] { return window->property("readOnlyOn").toBool(); });
    wait(300);  // (the bars of the mode)

    // Two clicks: the word, with its pill (nothing that marks) and its knobs
    QTest::mouseDClick(window, Qt::LeftButton, Qt::NoModifier, at(shown("prediction").center()));
    until(selected);
    ASSERT_TRUE(selected());
    EXPECT_EQ(view->selectedPdfText(), "prediction");
    auto* pill = find<QQuickItem>("pdfTextBar");
    EXPECT_TRUE(pill->isVisible());
    EXPECT_FALSE(find<QQuickItem>("pdfHighlightButton")->isVisible());
    EXPECT_TRUE(find<QQuickItem>("pdfTextHandles")->isVisible());
    click(find<QQuickItem>("pdfCopyTextButton"));
    EXPECT_EQ(copied(), "prediction");
    EXPECT_FALSE(selected()) << "copied: unselected, as on a PDF";

    // A drag from the word to the end of its line, copied with the keys: with the tool in hand when read only began;
    // the hand taken for it scrolls, and the text tool beside it selects again
    for (const char* button: {"", "handButton", "pdfTextButton"}) {
        SCOPED_TRACE(button);
        if (*button) {
            auto* tool = findItem(button);
            ASSERT_NE(tool, nullptr);
            ASSERT_TRUE(tool->isVisible()) << "on the rail";
            click(tool);
            click(tool);  // (again: it stays, there is no ink to copy as text)
            EXPECT_TRUE(tool->property("checked").toBool());
        }
        const bool scrolls = controller->tool() == "hand";
        const double top = canvas->property("contentY").toDouble();
        const QRectF word = shown("prediction");  // (each time: the hand moved the page)
        const QRectF filter = shown("step of the filter");
        const QPoint from = at(QPointF(word.left() + 1, word.center().y()));
        const QPoint to = at(QPointF(filter.right() - 1, filter.center().y()));
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, from);
        for (int k = 1; k <= 5; ++k) {
            QTest::mouseMove(window, from + (to - from) * k / 5);
            wait(10);
        }
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, to);
        wait(50);
        if (scrolls) {
            EXPECT_FALSE(selected()) << "the hand scrolls";
            controller->firstPage();
            wait(100);
            continue;
        }
        ASSERT_TRUE(selected());
        EXPECT_DOUBLE_EQ(canvas->property("contentY").toDouble(), top) << "not scrolled";
        const std::string text = view->selectedPdfText();
        EXPECT_EQ(text.rfind("prediction", 0), 0u) << text;
        EXPECT_EQ(text.substr(text.size() - 6), "filter") << text;
        key(Qt::Key_C, Qt::ControlModifier);
        EXPECT_EQ(copied(), text);
    }

    // The menu of the right button: all of the text; Esc unselects it
    QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier, at(shown("prediction").center()));
    QObject* menu = window->findChild<QObject*>("contextPill");
    ASSERT_NE(menu, nullptr);
    until([&] { return menu->property("opened").toBool(); });
    EXPECT_FALSE(selected());
    click(find<QQuickItem>("contextSelectAll"));
    ASSERT_TRUE(selected());
    EXPECT_NE(view->selectedPdfText().find("Another needle at the end."), std::string::npos) << "the last page's too";
    until([&] { return !menu->property("visible").toBool(); });
    key(Qt::Key_Escape);
    EXPECT_FALSE(selected());
    EXPECT_TRUE(window->property("readOnlyOn").toBool());
    key(Qt::Key_A, Qt::ControlModifier);
    EXPECT_TRUE(selected());

    // Written again: nothing selected, nothing changed
    window->setProperty("readOnly", false);
    until([&] { return !selected(); });
    EXPECT_FALSE(selected());
    EXPECT_EQ(controller->tabManager().currentSession()->currentText(), before);
}

// On a phone a .md has its switch in the dock beside the page number, held sideways too
// A .md as its source (qt/docs/features/md-editor.md, "The source"): the button beside the mode and Ctrl+Shift+M switch,
// the formatting bar works in it, and read only copies the Markdown as it is in the file
TEST_F(HomeScreenMarkdownTest, aMarkdownFileIsWrittenAndCopiedAsItsSource) {
    ASSERT_TRUE(controller->openPath(QString::fromStdString((root / "kalman.md").string())));
    wait(100);
    auto* canvas = find<QQuickItem>("canvas");
    auto* bar = find<QQuickItem>("markdownFormatBar");
    auto* button = find<QQuickItem>("markdownSourceButton");
    const auto text = [&] { return controller->tabManager().currentSession()->currentText(); };
    const auto lines = [&] {
        auto* view = qobject_cast<xqt::CanvasView*>(canvas->property("view").value<QObject*>());
        return xqt::md::shownTexts(*xqt::md::boxesOf(*view->getPage(0)->getPage()).front());
    };
    const std::string before = text();
    const std::string first = before.substr(0, before.find('\n'));
    ASSERT_EQ(first.substr(0, 2), "# ");
    ASSERT_TRUE(button->isVisible());
    EXPECT_FALSE(button->property("checked").toBool());
    EXPECT_EQ(lines().front(), first.substr(2));

    click(button);
    wait(100);
    EXPECT_TRUE(controller->textSource());
    EXPECT_TRUE(button->property("checked").toBool());
    // (in the source editor, beside the pages, which stay formatted: TextPanel.qml)
    auto* source = findItem("textArea", true);
    ASSERT_NE(source, nullptr);
    EXPECT_EQ(source->property("text").toString().toStdString(), before);
    EXPECT_EQ(lines().front(), first.substr(2));
    EXPECT_EQ(text(), before);
    EXPECT_FALSE(controller->modified());
    ASSERT_TRUE(bar->isVisible()) << "the formatting works in the source";
    source->forceActiveFocus();
    key(Qt::Key_Home, Qt::ControlModifier);
    QMetaObject::invokeMethod(bar, "formatRequested", Q_ARG(QString, "bulletList"), Q_ARG(QString, ""));
    EXPECT_EQ(text().substr(0, 4), "- " + first.substr(2, 2)) << "the list button, in place of the heading's mark";
    EXPECT_EQ(bar->property("format").toMap().value("list").toString(), "bullet");
    key(Qt::Key_Z, Qt::ControlModifier);
    EXPECT_EQ(text(), before);

    // Read only: the source stays, all of it is copied as it is; the keys switch there as well
    window->setProperty("readOnly", true);
    until([&] { return window->property("readOnlyOn").toBool(); });
    wait(300);
    EXPECT_TRUE(controller->textSource());
    ASSERT_TRUE(button->isVisible());
    source->forceActiveFocus();
    type("x");
    EXPECT_EQ(text(), before) << "read only";
    key(Qt::Key_A, Qt::ControlModifier);
    key(Qt::Key_C, Qt::ControlModifier);
    std::string all = before;
    while (!all.empty() && all.back() == '\n') {
        all.pop_back();
    }
    std::string copied = QGuiApplication::clipboard()->text().toStdString();
    while (!copied.empty() && copied.back() == '\n') {
        copied.pop_back();
    }
    EXPECT_EQ(copied, all);
    key(Qt::Key_M, Qt::ControlModifier | Qt::ShiftModifier);
    wait(100);
    EXPECT_FALSE(controller->textSource());
    EXPECT_FALSE(button->property("checked").toBool());
    EXPECT_EQ(lines().front(), first.substr(2));
    EXPECT_EQ(text(), before);
    window->setProperty("readOnly", false);
    wait(300);

    // A phone: ⋮ → Document has it, while writing and in read only
    window->resize(412, 915);
    wait(400);
    auto* item = find<QObject>("showMarkdownSourceItem");
    for (const bool reads: {false, true}) {
        window->setProperty("readOnly", reads);
        wait(300);
        ASSERT_TRUE(item->property("offered").toBool());
        QMetaObject::invokeMethod(item, "triggered");
        EXPECT_TRUE(controller->textSource());
        EXPECT_TRUE(item->property("checked").toBool());
        QMetaObject::invokeMethod(item, "triggered");
        EXPECT_FALSE(controller->textSource());
        EXPECT_FALSE(item->property("checked").toBool());
    }
    window->setProperty("readOnly", false);
    window->resize(1280, 900);
    wait(400);

    // A plain text file is its source already
    std::ofstream(root / "plain.txt", std::ios::binary) << "# text\n";
    ASSERT_TRUE(controller->openPath(QString::fromStdString((root / "plain.txt").string())));
    wait(100);
    EXPECT_FALSE(button->isVisible());
    EXPECT_FALSE(item->property("offered").toBool());
}

TEST_F(HomeScreenMarkdownTest, aPhoneSwitchesAMarkdownFileToReadOnly) {
    ASSERT_TRUE(controller->openPath(QString::fromStdString((root / "kalman.md").string())));
    for (const QSize& size: {QSize(412, 915), QSize(915, 412)}) {
        SCOPED_TRACE(size.width());
        window->resize(size);
        wait(400);
        auto* written = find<QQuickItem>("dockModeButton");
        ASSERT_TRUE(written->isVisible());
        click(written);
        wait(300);
        EXPECT_TRUE(window->property("readOnlyOn").toBool());
        EXPECT_FALSE(find<QQuickItem>("dockUndoButton")->isVisible());
        auto* back = find<QQuickItem>(size.width() < size.height() ? "dockPillMode" : "phoneModeButton");
        ASSERT_TRUE(back->isVisible());
        click(back);
        wait(300);
        EXPECT_FALSE(window->property("readOnlyOn").toBool());
    }
}

// Pictures in a .md (qt/docs/features/md-images.md): the formatting bar's image opens a file picker, a picked file is
// copied into "kalman.assets/" and linked at the cursor; a pasted picture is saved there as image-….png; picture files
// dropped on the page are copied and linked. Each is one undo step of the text; undo leaves the files.
TEST_F(HomeScreenMarkdownTest, picturesArePickedPastedAndDroppedIntoAMarkdownFile) {
    window->setWidth(1920);  // (room in the format bar for its inserts beside undo, redo and the commands)
    wait(100);
    const fs::path md = root / "kalman.md";
    ASSERT_TRUE(controller->openPath(QString::fromStdString(md.string())));
    wait(100);
    auto* canvasItem = find<QQuickItem>("canvas");
    auto* view = qobject_cast<xqt::CanvasView*>(canvasItem->property("view").value<QObject*>());
    ASSERT_NE(view, nullptr);
    click(canvasItem);
    xqt::MarkdownEditor* editor = view->getMarkdownEditor();
    ASSERT_NE(editor, nullptr);
    editor->setCursorPosition(0);
    type("X");
    const std::string start = editor->text();

    // A picture file somewhere else
    const fs::path outside = root / "elsewhere";
    fs::create_directories(outside);
    QImage red(40, 20, QImage::Format_RGB32);
    red.fill(Qt::red);
    ASSERT_TRUE(red.save(QString::fromStdString((outside / "my plot.png").string())));

    // The image of the insert menu: a file picker
    EXPECT_FALSE(find<QQuickItem>("mdInsertButton")->isVisible()) << "room: no tool hidden behind a menu";
    click(find<QQuickItem>("mdImage"));
    auto* dialog = find<QObject>("mdImageDialog");
    ASSERT_NE(dialog, nullptr);
    until([&] { return dialog->property("visible").toBool(); });
    EXPECT_TRUE(dialog->property("visible").toBool()) << "the picker is open";
    QMetaObject::invokeMethod(dialog, "close");
    // From Qt 6.8 on the picker (Qt Quick's own file dialog, off-screen) is a window of its own, and it keeps the
    // keyboard focus. A window manager gives the focus back to the main window when it closes; off-screen nothing
    // does, and the Ctrl+V below would go nowhere. As the window manager does:
    window->requestActivate();
    until([&] { return QGuiApplication::focusWindow() == window; });
    ASSERT_EQ(QGuiApplication::focusWindow(), window);
    // What it gives when a file is picked (the bar's action with the file's URL)
    auto* bar = find<QQuickItem>("markdownFormatBar");
    QMetaObject::invokeMethod(bar, "act", Q_ARG(QVariant, QString("image")),
                              Q_ARG(QVariant, QUrl::fromLocalFile(QString::fromStdString((outside / "my plot.png").string()))
                                                      .toString()));
    wait(50);
    const fs::path assets = root / "kalman.assets";
    EXPECT_TRUE(fs::exists(assets / "my plot.png")) << "copied next to the .md";
    const std::string link = "X![my plot](kalman.assets/my%20plot.png)";  // (a file's name is its alt text)
    EXPECT_EQ(editor->text().substr(0, link.size()), link);
    EXPECT_EQ(editor->text().substr(link.size()), start.substr(1));
    EXPECT_EQ(xqt::md::images::resolve("kalman.assets/my%20plot.png"), (assets / "my plot.png").string());
    EXPECT_TRUE(canvasItem->hasActiveFocus()) << "the text keeps the keys";

    // Ctrl+V with a picture on the clipboard: saved as image-YYYY-MM-DD-HHMMSS.png, linked at the cursor
    key(Qt::Key_Return);
    auto* mime = new QMimeData;
    QImage blue(30, 30, QImage::Format_RGB32);
    blue.fill(Qt::blue);
    mime->setImageData(blue);
    QGuiApplication::clipboard()->setMimeData(mime);
    const std::string beforePaste = editor->text();
    key(Qt::Key_V, Qt::ControlModifier);
    std::vector<fs::path> pasted;
    for (const auto& e: fs::directory_iterator(assets)) {
        if (e.path().filename().string().rfind("image-", 0) == 0) {
            pasted.push_back(e.path());
        }
    }
    ASSERT_EQ(pasted.size(), 1u);
    const std::string name = pasted[0].filename().string();
    EXPECT_EQ(name.size(), std::string("image-2026-09-26-101112.png").size()) << name;
    EXPECT_NE(editor->text().find("![](kalman.assets/" + name + ")"), std::string::npos) << editor->text().substr(0, 120);
    // One undo step; the file stays
    editor->undo();
    EXPECT_TRUE(editor->text() == beforePaste);
    EXPECT_TRUE(fs::exists(pasted[0]));
    editor->redo();

    // A copied text that also carries a picture (a spreadsheet's cells): the text
    auto* both = new QMimeData;
    both->setText("a\tb");
    both->setImageData(blue);
    QGuiApplication::clipboard()->setMimeData(both);
    key(Qt::Key_V, Qt::ControlModifier);
    EXPECT_NE(editor->text().find("a\tb"), std::string::npos);

    // Two picture files dropped on the page: both copied, linked at the cursor as one change
    QImage green(10, 10, QImage::Format_RGB32);
    green.fill(Qt::green);
    ASSERT_TRUE(green.save(QString::fromStdString((outside / "g.png").string())));
    ASSERT_TRUE(green.save(QString::fromStdString((outside / "h.jpg").string())));
    const std::string beforeDrop = editor->text();
    QMimeData drop;
    drop.setUrls({QUrl::fromLocalFile(QString::fromStdString((outside / "g.png").string())),
                  QUrl::fromLocalFile(QString::fromStdString((outside / "h.jpg").string()))});
    const QPoint at = canvasItem->mapToScene(QPointF(canvasItem->width() / 2, canvasItem->height() / 2)).toPoint();
    QDragEnterEvent enter(at, Qt::CopyAction, &drop, Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(window, &enter);
    QDragMoveEvent move(at, Qt::CopyAction, &drop, Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(window, &move);
    QDropEvent dropped(at, Qt::CopyAction, &drop, Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(window, &dropped);
    wait(50);
    EXPECT_TRUE(fs::exists(assets / "g.png"));
    EXPECT_TRUE(fs::exists(assets / "h.jpg"));
    EXPECT_NE(editor->text().find("![g](kalman.assets/g.png)\n\n![h](kalman.assets/h.jpg)"), std::string::npos);
    if (qEnvironmentVariableIsSet("XQT_TEST_SHOT")) {  // (the pictures on the page, to look at)
        editor->setCursorPosition(editor->text().find("The needle"));
        view->getViewController().scrollToPageRect(0, QRectF(0, 0, 600, 500));
        wait(1500);
        window->grabWindow().save(qEnvironmentVariable("XQT_TEST_SHOT"));
    }
    editor->undo();
    EXPECT_TRUE(editor->text() == beforeDrop) << "one undo step";
}

// A .md open in a tab, renamed in the library (qt/docs/features/md-images.md): its pictures' folder goes along, the
// links in the file and in the tab are rewritten, the tab is not modified by it, and its pictures are still found.
TEST_F(HomeScreenMarkdownTest, aRenamedMarkdownFileTakesItsPicturesAlongAlsoWhenOpen) {
    std::ofstream(root / "photo.md") << "# Photo\n\n![](photo.assets/a.png)\n";
    fs::create_directories(root / "photo.assets");
    QImage img(20, 10, QImage::Format_RGB32);
    img.fill(Qt::red);
    ASSERT_TRUE(img.save(QString::fromStdString((root / "photo.assets" / "a.png").string())));
    controller->libraryModel()->setProperty("rootPath", QString::fromStdString(root.string()));
    QMetaObject::invokeMethod(controller->libraryModel(), "refresh");
    ASSERT_TRUE(controller->openPath(QString::fromStdString((root / "photo.md").string())));
    wait(100);
    xqt::DocumentSession* s = controller->tabManager().currentSession();
    ASSERT_NE(s, nullptr);
    EXPECT_FALSE(xqt::md::images::resolve("photo.assets/a.png").empty());
    int row = -1;
    QMetaObject::invokeMethod(controller->libraryModel(), "rowOf", Q_RETURN_ARG(int, row),
                              Q_ARG(QString, QString::fromStdString((root / "photo.md").string())));
    ASSERT_GE(row, 0);
    bool ok = false;
    QMetaObject::invokeMethod(controller->libraryModel(), "rename", Q_RETURN_ARG(bool, ok), Q_ARG(int, row),
                              Q_ARG(QString, QString("Holiday")));
    ASSERT_TRUE(ok);
    wait(100);
    EXPECT_TRUE(fs::exists(root / "Holiday.assets" / "a.png"));
    EXPECT_EQ(s->textFile()->path(), root / "Holiday.md") << "the tab follows";
    EXPECT_EQ(s->currentText(), "# Photo\n\n![](Holiday.assets/a.png)\n");
    EXPECT_FALSE(s->isModified()) << "the file has the same text";
    EXPECT_EQ(xqt::md::images::resolve("Holiday.assets/a.png"), (root / "Holiday.assets" / "a.png").string());
    std::string bytes;
    EXPECT_FALSE(s->textChangedOnDisk(bytes)) << "no question about a change on disk";
}

// ⋮ → Remove unused images… of a .md (qt/docs/features/md-images.md): lists the files of its folder the text does not
// link to (a link to a PDF there counts as used), and moves them to the trash only when asked.
TEST_F(HomeScreenMarkdownTest, removeUnusedImagesListsThemFirst) {
    FakeSystemApps apps;
    xqt::SystemApps::setInstance(&apps);
    std::ofstream(root / "pics.md") << "# Pictures\n\n![](pics.assets/used.png)\n\n[the paper](pics.assets/paper.pdf)\n";
    QImage img(8, 8, QImage::Format_RGB32);
    img.fill(Qt::blue);
    fs::create_directories(root / "pics.assets" / "old");
    for (const char* name: {"used.png", "unused.png", "old/older.png"}) {
        ASSERT_TRUE(img.save(QString::fromStdString((root / "pics.assets" / name).string())));
    }
    std::ofstream(root / "pics.assets" / "paper.pdf") << "%PDF-1.4";
    ASSERT_TRUE(controller->openPath(QString::fromStdString((root / "pics.md").string())));
    wait(100);
    EXPECT_EQ(controller->unusedMarkdownImages(), (QStringList{"old/older.png", "unused.png"}));

    auto* item = openMoreMenuAt("unusedImagesItem");  // (⋮ → Document)
    ASSERT_NE(item, nullptr);
    click(item);
    auto* dialog = find<QObject>("unusedImagesDialog");
    ASSERT_TRUE(waitOpened(dialog, true));
    EXPECT_EQ(dialog->property("files").toStringList(), (QStringList{"old/older.png", "unused.png"}));
    EXPECT_TRUE(apps.trashed.isEmpty()) << "nothing before it is asked";
    click(findItem("unusedImagesTrash"));
    ASSERT_TRUE(waitOpened(dialog, false));
    EXPECT_EQ(apps.trashed.size(), 2);
    EXPECT_FALSE(fs::exists(root / "pics.assets" / "unused.png"));
    EXPECT_TRUE(fs::exists(root / "pics.assets" / "used.png"));
    EXPECT_TRUE(fs::exists(root / "pics.assets" / "paper.pdf"));
    // (a picture whose link was just deleted counts as unused: the text as it is now)
    EXPECT_TRUE(controller->unusedMarkdownImages().isEmpty());
    xqt::SystemApps::setInstance(nullptr);
}

// The menu of a picture (qt/docs/features/md-images.md): a right click on it offers its file and a changed copy; the
// dialog turns, crops and resizes it into a new file, which the text then shows (one undo step). A reference beside the
// notes is for reading: only its path and its place.
TEST_F(HomeScreenMarkdownTest, thePictureMenuGivesItsFileAndAChangedCopy) {
    FakeSystemApps apps;
    UseSystemApps use(apps);
    const std::string before = "# Pictures\n\n![A gear](pics.assets/gear.png)\n\nText below.\n";
    std::ofstream(root / "pics.md") << before;
    QImage img(200, 100, QImage::Format_RGB32);
    img.fill(Qt::blue);
    fs::create_directories(root / "pics.assets");
    const QString gear = QString::fromStdString((root / "pics.assets" / "gear.png").string());
    ASSERT_TRUE(img.save(gear));
    ASSERT_TRUE(controller->openPath(QString::fromStdString((root / "pics.md").string())));
    wait(200);
    const auto middleOfPicture = [&](QQuickItem* canvasItem) {
        auto* view = qobject_cast<xqt::CanvasView*>(canvasItem->property("view").value<QObject*>());
        const Text* box = xqt::md::boxesOf(*view->getSession().getDocument()->getPage(0)).at(0);
        const auto column = xqt::md::boxRect(*box);
        const double across = column.x + column.width / 2;  // (a picture with a caption is centered)
        for (double y = 0; y < 400; y += 4) {
            if (const auto hit = xqt::md::imageAt(*box, across, y)) {
                const QPointF at = view->pageViewRect(0).topLeft() +
                                   QPointF(hit->rect.x + hit->rect.width / 2, hit->rect.y + hit->rect.height / 2) *
                                           view->getViewController().zoom();
                return canvasItem->mapToScene(at).toPoint();
            }
        }
        ADD_FAILURE() << "no picture";
        return QPoint();
    };
    auto* canvasItem = find<QQuickItem>("canvas");
    auto* menu = find<QObject>("pictureMenu");
    const auto choose = [&](const char* entry) {
        QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier, middleOfPicture(canvasItem));
        ASSERT_TRUE(waitOpened(menu, true));
        EXPECT_FALSE(find<QObject>("contextPill")->property("opened").toBool()) << "one menu";
        auto* item = findItem(entry);
        ASSERT_NE(item, nullptr) << entry;
        ASSERT_TRUE(item->isVisible()) << entry;
        click(item);
        ASSERT_TRUE(waitOpened(menu, false));
    };
    choose("pictureCopyPath");
    EXPECT_EQ(QGuiApplication::clipboard()->text(), gear);
    choose("pictureShowInFileManager");
    EXPECT_EQ(apps.shown, QStringList{gear});
    choose("pictureOpenWith");
    EXPECT_EQ(apps.opened, QStringList{gear});
    EXPECT_FALSE(find<QObject>("pictureShowInLibrary")->property("offered").toBool()) << "the library shows no name.assets folder";

    // That app saves it anew: the page shows it, the .md is not changed by it
    QImage taller(100, 200, QImage::Format_RGB32);
    taller.fill(Qt::red);
    ASSERT_TRUE(taller.save(gear));
    until([&] {
        const std::string text = controller->tabManager().currentSession()->currentText();
        const auto rects = xqt::md::imageRects(xqt::md::layout(xqt::md::parse(text), {}));
        return !rects.empty() && rects[0].rect.height > rects[0].rect.width;
    });
    EXPECT_FALSE(controller->tabManager().currentSession()->isModified());

    // Turned right, the lower half dragged away, half as wide
    choose("pictureEdit");
    auto* dialog = find<QObject>("pictureEditDialog");
    ASSERT_TRUE(waitOpened(dialog, true));
    wait(400);  // (it has come up: its buttons stay where they are)
    EXPECT_FALSE(findItem("pictureEditSave")->isEnabled()) << "nothing changed yet";
    click(findItem("pictureEditTurnRight"));  // (100 x 200 -> 200 x 100)
    ASSERT_EQ(dialog->property("turns").toInt(), 1);
    wait(50);
    auto* stage = findItem("pictureEditStage");
    auto* bottom = findItem("pictureEditBottom");
    ASSERT_NE(stage, nullptr);
    ASSERT_NE(bottom, nullptr);
    const QPoint grip = bottom->mapToScene(QPointF(bottom->width() / 2, bottom->height() / 2)).toPoint();
    const QPoint half = grip - QPoint(0, static_cast<int>(stage->height() / 2));
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, grip);
    QTest::mouseMove(window, (grip + half) / 2);
    QTest::mouseMove(window, half);
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, half);
    wait(50);
    if (qEnvironmentVariableIsSet("XQT_TEST_SHOT")) {
        window->grabWindow().save(qEnvironmentVariable("XQT_TEST_SHOT"));
    }
    EXPECT_NEAR(dialog->property("newHeight").toInt(), 50, 2);
    dialog->setProperty("wantedWidth", 100);
    click(findItem("pictureEditSave"));
    ASSERT_TRUE(waitOpened(dialog, false));
    const QImage made(QString::fromStdString((root / "pics.assets" / "gear (2).png").string()));
    ASSERT_FALSE(made.isNull());
    EXPECT_EQ(made.width(), 100);
    EXPECT_NEAR(made.height(), 25, 1);
    EXPECT_EQ(QImage(gear).size(), QSize(100, 200)) << "the old one stays";
    const std::string after = "# Pictures\n\n![A gear](pics.assets/gear%20%282%29.png)\n\nText below.\n";
    EXPECT_EQ(controller->tabManager().currentSession()->currentText(), after);
    controller->undo();
    EXPECT_EQ(controller->tabManager().currentSession()->currentText(), before);

    // Beside another document, for reading: its path and where it is, nothing that changes it
    ASSERT_TRUE(controller->openPath(QString::fromStdString((root / "kalman.md").string())));
    ASSERT_TRUE(controller->openAsReference(QString::fromStdString((root / "pics.md").string())));
    wait(300);
    auto* referenceCanvas = findItem("referenceCanvas");
    ASSERT_NE(referenceCanvas, nullptr);
    QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier, middleOfPicture(referenceCanvas));
    ASSERT_TRUE(waitOpened(find<QObject>("referencePictureMenu"), true));
    EXPECT_TRUE(findItem("referencePictureCopyPath")->isVisible());
    EXPECT_FALSE(find<QObject>("referencePictureEdit")->property("offered").toBool());
    EXPECT_FALSE(find<QObject>("referencePictureOpenWith")->property("offered").toBool());
}

// Emoji on the page: ":smi" typed in a text box (an ordinary one, of Xournal++) shows the suggestions below the cursor,
// a tap takes one; the emoji button (shown while writing) opens the picker, whose search finds by name and puts the
// emoji at the cursor.
TEST_F(MainWindowTest, emojiSuggestionsAndPickerWhileWritingOnThePage) {
    const QString smiley = QString::fromUtf8("\xf0\x9f\x98\x83");
    const QString party = QString::fromUtf8("\xf0\x9f\x8e\x89");
    window->resize(1280, 1200);  // (room below the cursor for the list, beside the toolbox's rail)
    wait(100);
    controller->setMarkdownInPanel(false);
    controller->selectTool("text");
    addXournalText(*controller, 0, 150, 293, "Hi");
    auto* canvasItem = find<QQuickItem>("canvas");
    auto* view = qobject_cast<xqt::CanvasView*>(canvasItem->property("view").value<QObject*>());
    ASSERT_NE(view, nullptr);
    view->getViewController().scrollToPageRect(0, QRectF(100, 250, 350, 200));
    wait(100);
    auto* button = findItem("emojiButton");
    ASSERT_NE(button, nullptr);
    EXPECT_FALSE(button->isVisible()) << "only while writing";
    const QPointF at = view->pageViewRect(0).topLeft() + QPointF(152, 300) * view->getViewController().zoom();
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, canvasItem->mapToScene(at).toPoint());
    wait(50);
    ASSERT_NE(view->getTextEditor(), nullptr);
    EXPECT_TRUE(button->isVisible());

    auto* list = findItem("emojiSuggestions");
    ASSERT_NE(list, nullptr);
    key(Qt::Key_End);
    type(" :s");
    EXPECT_FALSE(list->isVisible());
    type("mi");
    until([&] { return list->isVisible(); });
    ASSERT_TRUE(list->isVisible());
    const QRectF cursor = canvasItem->property("emojiCompletionRect").toRectF();
    const QPointF cursorInScene = canvasItem->mapToScene(cursor.bottomLeft());
    const QPointF listInScene = list->mapToScene(QPointF(0, 0));
    EXPECT_GT(listInScene.y(), cursorInScene.y()) << "below the cursor";
    EXPECT_NEAR(listInScene.x(), cursorInScene.x(), 2);
    if (qEnvironmentVariableIsSet("XQT_TEST_SHOT")) {
        wait(1500);  // (the software renderer is slow)
        window->grabWindow().save(qEnvironmentVariable("XQT_TEST_SHOT"));
    }
    QQuickItem* second = nullptr;
    until([&] { return (second = findItem("emojiSuggestion1")) != nullptr; });
    click(second);
    EXPECT_EQ(view->getTextEditor()->text(), "Hi " + smiley);
    EXPECT_FALSE(list->isVisible());

    click(button);
    auto* picker = find<QObject>("emojiPicker");
    ASSERT_NE(picker, nullptr);
    ASSERT_TRUE(waitOpened(picker, true));
    if (qEnvironmentVariableIsSet("XQT_TEST_SHOT_PICKER")) {
        wait(1500);
        window->grabWindow().save(qEnvironmentVariable("XQT_TEST_SHOT_PICKER"));
    }
    find<QObject>("emojiSearch")->setProperty("text", "tada");
    wait(50);
    key(Qt::Key_Return);  // (the first found)
    EXPECT_TRUE(waitOpened(picker, false));
    ASSERT_NE(view->getTextEditor(), nullptr) << "still writing";
    EXPECT_EQ(view->getTextEditor()->text(), "Hi " + smiley + party);
    type("!");
    EXPECT_EQ(view->getTextEditor()->text(), "Hi " + smiley + party + "!") << "the keys went back to the text";
    key(Qt::Key_Escape);
    EXPECT_EQ(view->getTextEditor(), nullptr);
    EXPECT_FALSE(button->isVisible());
}

// The Markdown editor beside the page offers the labels of its text after "@" (qt/docs/features/md-references.md).
TEST_F(MainWindowTest, labelsInTheMarkdownEditorBesideThePage) {
    controller->setMarkdownInPanel(true);
    controller->selectTool("text");
    auto* panel = find<QQuickItem>("markdownPanel");
    auto* area = find<QQuickItem>("markdownArea");
    auto* canvasItem = find<QQuickItem>("canvas");
    auto* view = qobject_cast<xqt::CanvasView*>(canvasItem->property("view").value<QObject*>());
    ASSERT_NE(view, nullptr);
    const QPointF at = view->pageViewRect(0).topLeft() + QPointF(150, 300) * view->getViewController().zoom();
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, canvasItem->mapToScene(at).toPoint());
    until([&] { return panel->isVisible(); });
    ASSERT_TRUE(area->hasActiveFocus());
    const QString labels = "# Method {#sec:method}\n\n![A gear](gear.png){#fig:gear}\n\n![Its shaft](shaft.png){#fig:shaft}\n\n";
    area->setProperty("text", labels);
    area->setProperty("cursorPosition", labels.size());
    const auto offered = [&] { return findInScene("markdownSuggestions", true) != nullptr; };
    type("See @fig");
    ASSERT_TRUE(until(offered));
    wait(50);
    if (qEnvironmentVariableIsSet("XQT_TEST_SHOT")) {
        window->grabWindow().save(qEnvironmentVariable("XQT_TEST_SHOT"));
    }
    key(Qt::Key_Down);
    key(Qt::Key_Return);
    EXPECT_EQ(area->property("text").toString(), labels + "See @fig:shaft");
    EXPECT_FALSE(offered());
    key(Qt::Key_Return);
    EXPECT_EQ(area->property("text").toString(), labels + "See @fig:shaft\n") << "typed whole: Enter is a new line";
}

// The Markdown editor beside the page: the same suggestions (Down, Enter), the picker, and the arrows and Backspace
// over a whole flag.
TEST_F(MainWindowTest, emojiInTheMarkdownEditorBesideThePage) {
    const QString smiley = QString::fromUtf8("\xf0\x9f\x98\x83");
    const QString flag = QString::fromUtf8("\xf0\x9f\x87\xa9\xf0\x9f\x87\xaa");
    const QString party = QString::fromUtf8("\xf0\x9f\x8e\x89");
    controller->setMarkdownInPanel(true);
    controller->selectTool("text");
    auto* panel = find<QQuickItem>("markdownPanel");
    auto* area = find<QQuickItem>("markdownArea");
    auto* canvasItem = find<QQuickItem>("canvas");
    auto* view = qobject_cast<xqt::CanvasView*>(canvasItem->property("view").value<QObject*>());
    ASSERT_NE(view, nullptr);
    const QPointF at = view->pageViewRect(0).topLeft() + QPointF(150, 300) * view->getViewController().zoom();
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, canvasItem->mapToScene(at).toPoint());
    until([&] { return panel->isVisible(); });
    ASSERT_TRUE(area->hasActiveFocus());

    const auto offered = [&] { return findInScene("markdownSuggestions", true) != nullptr; };
    type("Hi :smi");
    ASSERT_TRUE(until(offered));
    key(Qt::Key_Down);
    key(Qt::Key_Return);
    EXPECT_EQ(area->property("text").toString(), "Hi " + smiley) << "no new line: Enter took the emoji";
    EXPECT_FALSE(offered());

    area->setProperty("text", "a" + flag + "b");
    area->setProperty("cursorPosition", 5);  // (after the flag: 2 UTF-16 units per regional indicator)
    key(Qt::Key_Left);
    EXPECT_EQ(area->property("cursorPosition").toInt(), 1) << "over the whole flag";
    key(Qt::Key_Right);
    EXPECT_EQ(area->property("cursorPosition").toInt(), 5);
    key(Qt::Key_Backspace);
    EXPECT_EQ(area->property("text").toString(), "ab") << "the whole flag";

    click(findItem("markdownEmoji"));
    auto* picker = find<QObject>("emojiPicker");
    QObject* panelPicker = nullptr;
    for (QObject* p: window->findChildren<QObject*>("emojiPicker")) {
        if (p->property("opened").toBool() || p->property("visible").toBool()) {
            panelPicker = p;
        }
    }
    ASSERT_NE(picker, nullptr);
    until([&] {
        for (QObject* p: window->findChildren<QObject*>("emojiPicker")) {
            if (p->property("opened").toBool()) {
                panelPicker = p;
                return true;
            }
        }
        return false;
    });
    ASSERT_NE(panelPicker, nullptr);
    for (QObject* s: window->findChildren<QObject*>("emojiSearch")) {
        s->setProperty("text", "tada");
    }
    wait(50);
    key(Qt::Key_Return);
    EXPECT_TRUE(waitOpened(panelPicker, false));
    EXPECT_EQ(area->property("text").toString(), "a" + party + "b");
    EXPECT_TRUE(area->hasActiveFocus());
}

// The PDF with notes (the export, print and sharing use it): emoji of a Markdown box (a shortcode among them) and of
// a text box are in it in colour, as poppler shows it to other viewers. (XQT_KEEP=<file>: keeps the PDF.)
TEST_F(MainWindowTest, emojiAreInTheExportedPdfInColour) {
    const QString flag = QString::fromUtf8("\xf0\x9f\x87\xa9\xf0\x9f\x87\xaa");
    const QString coder = QString::fromUtf8("\xf0\x9f\x91\xa9\xe2\x80\x8d\xf0\x9f\x92\xbb");
    controller->setMarkdownInPanel(false);
    controller->selectTool("text");
    auto* canvasItem = find<QQuickItem>("canvas");
    auto* view = qobject_cast<xqt::CanvasView*>(canvasItem->property("view").value<QObject*>());
    ASSERT_NE(view, nullptr);
    view->getViewController().scrollToPageRect(0, QRectF(100, 100, 400, 300));
    wait(100);
    const auto pagePoint = [&](double x, double y) {
        return canvasItem
                ->mapToScene(view->pageViewRect(0).topLeft() + QPointF(x, y) * view->getViewController().zoom())
                .toPoint();
    };
    // A Markdown box: "Hi :smile: 🇩🇪" (the shortcode shown as 😄)
    controller->setMarkdownFontSize(14);
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, pagePoint(120, 150));
    wait(50);
    ASSERT_NE(view->getMarkdownEditor(), nullptr);
    type("Hi :smile: ");
    QGuiApplication::clipboard()->setText(flag);
    key(Qt::Key_V, Qt::ControlModifier);
    key(Qt::Key_Escape);
    // A text box (an ordinary one, of Xournal++): "Hey 👩‍💻"
    addXournalText(*controller, 0, 120, 293, "Hey");
    wait(50);
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, pagePoint(123, 300));
    wait(50);
    ASSERT_NE(view->getTextEditor(), nullptr);
    key(Qt::Key_End);
    type(" ");
    QGuiApplication::clipboard()->setText(coder);
    key(Qt::Key_V, Qt::ControlModifier);
    key(Qt::Key_Escape);

    QTemporaryDir dir;
    const QString pdf = qEnvironmentVariableIsSet("XQT_KEEP") ? qEnvironmentVariable("XQT_KEEP") : dir.filePath("emoji.pdf");
    ASSERT_TRUE(controller->saveAsHybrid(QUrl::fromLocalFile(pdf)));
    until([&] { return !controller->anySaving(); }, 20000);

    // Poppler draws the page (150 dpi); the colour pixels: in the Markdown box's line and in the text box's line
    gchar* uri = g_filename_to_uri(pdf.toUtf8().constData(), nullptr, nullptr);
    PopplerDocument* doc = poppler_document_new_from_file(uri, nullptr, nullptr);
    g_free(uri);
    ASSERT_NE(doc, nullptr);
    PopplerPage* page = poppler_document_get_page(doc, 0);
    double w = 0, h = 0;
    poppler_page_get_size(page, &w, &h);
    const double scale = 150.0 / 72;
    QImage image(static_cast<int>(w * scale), static_cast<int>(h * scale), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    cairo_surface_t* surface = cairo_image_surface_create_for_data(image.bits(), CAIRO_FORMAT_ARGB32, image.width(),
                                                                   image.height(), static_cast<int>(image.bytesPerLine()));
    cairo_t* cr = cairo_create(surface);
    cairo_scale(cr, scale, scale);
    poppler_page_render_for_printing(page, cr);
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
    g_object_unref(page);
    g_object_unref(doc);
    // Warm colours (the yellow faces, the flag's red and gold, the skin and hair): not the page's blue ruling or its
    // magenta margin line
    const auto warmIn = [&](double top, double bottom) {  // (page points)
        int n = 0;
        for (int y = static_cast<int>(top * scale); y < static_cast<int>(bottom * scale); ++y) {
            for (int x = 0; x < image.width(); ++x) {
                const QColor c = image.pixelColor(x, y);
                n += c.red() > 150 && c.blue() < 120 && c.red() - c.blue() > 80;
            }
        }
        return n;
    };
    EXPECT_GT(warmIn(135, 180), 300) << "😄 (:smile:) and 🇩🇪 of the Markdown box";
    EXPECT_GT(warmIn(285, 330), 50) << "👩‍💻 of the text box, at its place";
    EXPECT_EQ(warmIn(500, 545), 0) << "no emoji there";
}

// --- renaming a document from its tab, the ⋮ menu, the library's and the overview's cards (qt/rename) ---
namespace {
class RenameTest: public HomeScreenTest {
protected:
    static QQuickItem* inside(QQuickItem* root, const char* name) {
        if (!root) {
            return nullptr;
        }
        if (root->objectName() == name) {
            return root;
        }
        for (QQuickItem* c: root->childItems()) {
            if (QQuickItem* f = inside(c, name)) {
                return f;
            }
        }
        return nullptr;
    }
    QQuickItem* tab(int i) const { return itemAt(find<QQuickItem>("tabList"), i); }
    static bool editing(QQuickItem* inlineRename) {
        return inlineRename && inlineRename->property("active").toBool();
    }
    static QString fieldText(QQuickItem* inlineRename) {
        return inlineRename->property("field").value<QObject*>()->property("text").toString();
    }
    void doubleClick(QQuickItem* item) {
        ASSERT_NE(item, nullptr);
        QTest::mouseDClick(window, Qt::LeftButton, Qt::NoModifier, centerOf(item));
        wait(50);
    }
    void holdMouse(QQuickItem* item) {
        ASSERT_NE(item, nullptr);
        const QPoint at = centerOf(item);
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, at);
        wait(800);  // (press and hold)
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, at);
        wait(50);
    }
    void holdFinger(QQuickItem* item) {
        ASSERT_NE(item, nullptr);
        static QPointingDevice* finger = QTest::createTouchDevice();
        const QPoint at = centerOf(item);
        QTest::touchEvent(window, finger).press(1, at);
        wait(800);
        QTest::touchEvent(window, finger).release(1, at);
        wait(50);
    }
    void open(const char* name) {
        ASSERT_TRUE(controller->openPath(QString::fromStdString((root / name).string())));
        controller->setHomeVisible(false);
        wait(100);
    }
};
}  // namespace

// A double click on the shown tab's title edits its name in place: the name selected, the extension beside it.
// Escape cancels, a taken name says so and stays, Enter renames the file, and the tab follows.
TEST_F(RenameTest, aDoubleClickOnTheShownTabRenamesItsDocument) {
    open("notes.xopp");
    ASSERT_EQ(controller->tabCount(), 1);
    xqt::DocumentPlaces::setLastPage(root / "notes.xopp", 3);
    QQuickItem* field = inside(tab(0), "tabRename");
    ASSERT_NE(field, nullptr);
    EXPECT_FALSE(editing(field));

    doubleClick(inside(tab(0), "tabTitle"));
    ASSERT_TRUE(editing(field)) << "a double click on the shown tab's title";
    EXPECT_EQ(fieldText(field), "notes") << "the name without its extension";
    EXPECT_EQ(inside(field, "inlineRenameExtension")->property("text").toString(), ".xopp") << "which stays";
    type("x");
    key(Qt::Key_Escape);
    EXPECT_FALSE(editing(field)) << "Escape cancels";
    EXPECT_TRUE(fs::exists(root / "notes.xopp"));
    EXPECT_EQ(controller->title(), "notes.xopp");

    doubleClick(inside(tab(0), "tabTitle"));
    ASSERT_TRUE(editing(field));
    type("lecture");  // (the PDF's name)
    EXPECT_FALSE(field->property("problem").toString().isEmpty()) << "a taken name says so";
    key(Qt::Key_Return);
    EXPECT_TRUE(editing(field)) << "and is not taken";
    EXPECT_TRUE(fs::exists(root / "notes.xopp"));

    key(Qt::Key_A, Qt::ControlModifier);
    type("Week");
    EXPECT_TRUE(field->property("problem").toString().isEmpty());
    key(Qt::Key_Return);
    EXPECT_FALSE(editing(field));
    EXPECT_TRUE(fs::exists(root / "Week.xopp"));
    EXPECT_FALSE(fs::exists(root / "notes.xopp"));
    EXPECT_EQ(controller->title(), "Week.xopp") << "the tab follows";
    EXPECT_EQ(inside(tab(0), "tabTitle")->property("text").toString(), "Week.xopp");
    EXPECT_EQ(xqt::DocumentPlaces::lastPage(root / "Week.xopp"), 3) << "its reading place goes along";
    EXPECT_GE(rowOf("Week.xopp"), 0) << "the library shows it under its new name";
}

// A tab's menu shows its file in the library (its folder opened, its card current and in view) and in the file
// manager (the author, 2026-12-16: "When right or long clicking on a tab I want the option to show its file in system
// file browser or in xournal-qt library view if it's within a library"). A file outside the library: no "Show in
// library".
// A right click with a laptop's touch pad (a device of its own kind, not a mouse) opens a tab's menu too (2026-12-17:
// "the context menu on tabs only opens on long press/long click. it should also open on right click"): the menus that
// open on a right click took it from a mouse only.
TEST_F(RenameTest, aTouchPadsRightClickOpensATabsMenu) {
    open("lecture.pdf");
    ASSERT_EQ(controller->tabCount(), 1);
    static QPointingDevice pad("test touch pad", 4711, QInputDevice::DeviceType::TouchPad,
                               QPointingDevice::PointerType::Finger,
                               QInputDevice::Capability::Position | QInputDevice::Capability::MouseEmulation, 1, 3);
    const QPointF at = centerOf(tab(0));
    const QPointF global = window->mapToGlobal(at);
    QMouseEvent press(QEvent::MouseButtonPress, at, at, global, Qt::RightButton, Qt::RightButton, Qt::NoModifier, &pad);
    QCoreApplication::sendEvent(window, &press);
    QMouseEvent release(QEvent::MouseButtonRelease, at, at, global, Qt::RightButton, Qt::NoButton, Qt::NoModifier, &pad);
    QCoreApplication::sendEvent(window, &release);
    QCoreApplication::processEvents();
    QObject* menu = tab(0)->findChild<QObject*>("tabMenu");
    ASSERT_NE(menu, nullptr);
    EXPECT_TRUE(waitOpened(menu, true)) << "the touch pad's right click";
}

TEST_F(RenameTest, aTabsMenuShowsItsFileInTheLibrary) {
    open("Physics/sheet.pdf");
    ASSERT_EQ(controller->tabCount(), 1);
    QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier, centerOf(tab(0)));
    wait(50);
    QObject* menu = tab(0)->findChild<QObject*>("tabMenu");
    ASSERT_NE(menu, nullptr);
    ASSERT_TRUE(waitOpened(menu, true));
    // (where the system has a file manager the app can show a file in: not off-screen, not on Android)
    const bool fileManager = controller->property("canShowInFileManager").toBool();
    EXPECT_EQ(findItem("showInFileManagerTabItem", true) != nullptr, fileManager) << "Show in file manager";
    click(findItem("showInLibraryTabItem", true));
    ASSERT_TRUE(waitOpened(menu, false));
    until([&] { return controller->homeVisible() && grid()->property("currentIndex").toInt() >= 0; });
    EXPECT_TRUE(controller->homeVisible()) << "the library is shown";
    auto* lib = qobject_cast<xqt::LibraryModel*>(controller->libraryModel());
    EXPECT_EQ(lib->property("folder").toString(), "Physics") << "in the file's folder";
    EXPECT_EQ(grid()->property("currentIndex").toInt(), rowOf("Physics/sheet.pdf")) << "its card current";

    // A file outside the library
    QTemporaryDir elsewhere;
    const fs::path outside = fs::path(elsewhere.path().toStdString()) / "away.pdf";
    fs::copy_file(root / "lecture.pdf", outside);
    ASSERT_TRUE(controller->openPath(QString::fromStdString(outside.string())));
    controller->setHomeVisible(false);
    until([&] { return controller->tabCount() == 2; });
    QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier, centerOf(tab(1)));
    wait(50);
    QObject* menu2 = tab(1)->findChild<QObject*>("tabMenu");
    ASSERT_TRUE(waitOpened(menu2, true));
    EXPECT_EQ(findItem("showInLibraryTabItem", true), nullptr) << "not in the library: not offered";
    EXPECT_EQ(findItem("showInFileManagerTabItem", true) != nullptr, fileManager);
    key(Qt::Key_Escape);
}

// On a tab that is not shown, the first click of a double click shows it; the double click does not rename.
TEST_F(RenameTest, aDoubleClickOnAnotherTabOnlyShowsIt) {
    open("notes.xopp");
    open("lecture.pdf");
    ASSERT_EQ(controller->tabCount(), 2);
    ASSERT_EQ(controller->currentTab(), 1);
    doubleClick(inside(tab(0), "tabTitle"));
    EXPECT_EQ(controller->currentTab(), 0);
    EXPECT_FALSE(editing(inside(tab(0), "tabRename"))) << "not renamed on the way";
    // The tab's menu (right click; press and hold with a finger) has "Rename…" too
    QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier, centerOf(tab(1)));
    wait(50);
    QObject* menu = tab(1)->findChild<QObject*>("tabMenu");
    ASSERT_NE(menu, nullptr);
    ASSERT_TRUE(waitOpened(menu, true));
    click(findItem("renameTabItem"));
    ASSERT_TRUE(waitOpened(menu, false));
    until([&] { return editing(inside(tab(1), "tabRename")); });
    EXPECT_EQ(controller->currentTab(), 1) << "that tab is shown";
    ASSERT_TRUE(editing(inside(tab(1), "tabRename"))) << "and its name edited in place";
    EXPECT_EQ(fieldText(inside(tab(1), "tabRename")), "lecture");
    key(Qt::Key_Escape);
    EXPECT_TRUE(fs::exists(root / "lecture.pdf"));
}

// "Rename…" of the ⋮ menu: a dialog with the name and the extension as fixed text; a name that cannot be used says
// why and OK waits.
TEST_F(RenameTest, theMoreMenuRenamesInADialog) {
    open("lecture.pdf");
    click(openMoreMenuAt("renameDocumentItem"));  // (⋮ → Document)
    QObject* dialog = find("renameDocumentDialog");
    ASSERT_NE(dialog, nullptr);
    ASSERT_TRUE(waitOpened(dialog, true));
    auto* field = find<QQuickItem>("renameDocumentField");
    auto* problem = find<QQuickItem>("renameDocumentProblem");
    EXPECT_EQ(field->property("text").toString(), "lecture");
    EXPECT_EQ(find<QQuickItem>("renameDocumentExtension")->property("text").toString(), ".pdf");

    type("notes");  // a .xopp of that name is there
    EXPECT_TRUE(problem->isVisible());
    key(Qt::Key_Return);
    EXPECT_TRUE(dialog->property("visible").toBool()) << "a taken name is not accepted";
    key(Qt::Key_A, Qt::ControlModifier);
    type("a/b");
    EXPECT_TRUE(problem->isVisible()) << "no slash";
    key(Qt::Key_A, Qt::ControlModifier);
    type("Slides");
    EXPECT_FALSE(problem->isVisible());
    key(Qt::Key_Return);
    EXPECT_TRUE(waitOpened(dialog, false));
    EXPECT_TRUE(fs::exists(root / "Slides.pdf")) << "the extension is kept";
    EXPECT_FALSE(fs::exists(root / "lecture.pdf"));
    EXPECT_EQ(controller->title(), "Slides.pdf");

    // A new document that was never saved: the name it gets when it is saved
    controller->newDocument();
    wait(50);
    click(openMoreMenuAt("renameDocumentItem"));
    ASSERT_TRUE(waitOpened(dialog, true));
    EXPECT_EQ(find<QQuickItem>("renameDocumentExtension")->property("text").toString(), ".xopp");
    type("Ideas");
    key(Qt::Key_Return);
    EXPECT_TRUE(waitOpened(dialog, false));
    EXPECT_EQ(controller->title(), "Ideas");
    EXPECT_EQ(QFileInfo(controller->suggestedSaveFile().toLocalFile()).fileName(), "Ideas.xopp");
}

// A read-only file is not renamed (it says why).
TEST_F(RenameTest, aReadOnlyFileIsNotRenamed) {
    open("notes.xopp");
    fs::permissions(root / "notes.xopp", fs::perms::owner_read, fs::perm_options::replace);
    if (QFileInfo(QString::fromStdString((root / "notes.xopp").string())).isWritable()) {
        fs::permissions(root / "notes.xopp", fs::perms::owner_all, fs::perm_options::replace);
        GTEST_SKIP() << "files are writable anyway (root)";
    }
    EXPECT_FALSE(controller->tabRenameInfo(0).value("problem").toString().isEmpty());
    EXPECT_FALSE(controller->tabRenameProblem(0, "Diary").isEmpty());
    QSignalSpy messages(controller.get(), &AppController::message);
    EXPECT_FALSE(controller->renameTab(0, "Diary"));
    EXPECT_EQ(messages.count(), 1) << "it says why";
    EXPECT_TRUE(fs::exists(root / "notes.xopp"));
    fs::permissions(root / "notes.xopp", fs::perms::owner_read | fs::perms::owner_write, fs::perm_options::replace);
}

// A .md with its pictures ("name.assets/"), renamed from its tab: both, and its links to the pictures follow (the
// library's rename).
TEST_F(RenameTest, aMarkdownFileAndItsPicturesAreRenamedFromTheTab) {
    fs::create_directories(root / "Trip.assets");
    QImage picture(8, 8, QImage::Format_RGB32);
    picture.fill(Qt::red);
    ASSERT_TRUE(picture.save(QString::fromStdString((root / "Trip.assets" / "a.png").string())));
    std::ofstream(root / "Trip.md") << "# Trip\n\n![a](Trip.assets/a.png)\n";
    open("Trip.md");
    ASSERT_EQ(controller->title(), "Trip.md");
    QQuickItem* field = inside(tab(0), "tabRename");
    doubleClick(inside(tab(0), "tabTitle"));
    ASSERT_TRUE(editing(field));
    EXPECT_EQ(fieldText(field), "Trip");
    type("Journey");
    key(Qt::Key_Return);
    EXPECT_TRUE(fs::exists(root / "Journey.md"));
    EXPECT_TRUE(fs::exists(root / "Journey.assets" / "a.png"));
    EXPECT_FALSE(fs::exists(root / "Trip.md"));
    EXPECT_FALSE(fs::exists(root / "Trip.assets"));
    std::ifstream in(root / "Journey.md");
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    EXPECT_NE(text.find("](Journey.assets/a.png)"), std::string::npos) << text;
    EXPECT_EQ(controller->title(), "Journey.md");
    EXPECT_FALSE(controller->property("modified").toBool()) << "the file and the text agree";
}

// The library: a finger held on a card (not on its title) selects it and starts selecting, as in a phone's file
// manager; a second card held joins the selection; the card's menu does not open (the author, 2026-12-16: "Long touch
// on library item should select it and launch selection mode"). The menu is ⋮ and the right click.
TEST_F(RenameTest, aCardHeldIsSelected) {
    QQuickItem* lecture = card(rowOf("lecture.pdf"));
    holdFinger(lecture);
    EXPECT_FALSE(editing(inside(lecture, "cardRename"))) << "the card, not its title";
    until([&] { return lecture->property("selected").toBool(); });
    EXPECT_TRUE(lecture->property("selected").toBool()) << "held: selected";
    auto* menu = find<QObject>("homeItemMenu");
    EXPECT_FALSE(menu && menu->property("opened").toBool()) << "no menu";
    EXPECT_EQ(controller->tabCount(), 0) << "not opened";

    QQuickItem* notes = card(rowOf("notes.xopp"));
    holdFinger(notes);
    until([&] { return notes->property("selected").toBool(); });
    EXPECT_TRUE(notes->property("selected").toBool()) << "a second one joins";
    EXPECT_TRUE(lecture->property("selected").toBool());

    // Selected while the finger is still down, once the hold is long enough (2026-12-17: "long touch on the library
    // items for selection needs a long time i feel like"): it was selected only when the finger let go
    QQuickItem* physics = card(rowOf("Physics"));
    static QPointingDevice* finger = QTest::createTouchDevice();
    const QPoint at = physics->mapToScene(QPointF(physics->width() / 2, physics->height() * 0.4)).toPoint();
    QTest::touchEvent(window, finger).press(0, at);
    QElapsedTimer held;
    held.start();
    until([&] { return physics->property("selected").toBool(); }, 1500);
    const qint64 after = held.elapsed();
    EXPECT_TRUE(physics->property("selected").toBool()) << "selected while held";
    EXPECT_LE(after, 800) << "within 0.8 s";
    QTest::touchEvent(window, finger).release(0, at);
    wait(100);
    EXPECT_TRUE(physics->property("selected").toBool()) << "and stays when let go";
}

// The library: a press and hold (mouse or finger) or a double click on a card's title edits its name in place; a
// click on the title still opens it.
TEST_F(RenameTest, aCardTitleIsRenamedInPlace) {
    // Press and hold with the mouse
    QQuickItem* lecture = card(rowOf("lecture.pdf"));
    holdMouse(inside(lecture, "cardTitleArea"));
    QQuickItem* field = inside(lecture, "cardRename");
    ASSERT_TRUE(editing(field)) << "a press and hold on the title";
    EXPECT_EQ(fieldText(field), "lecture");
    EXPECT_EQ(controller->tabCount(), 0) << "not opened";
    type("Talk");
    key(Qt::Key_Return);
    EXPECT_TRUE(fs::exists(root / "Talk.pdf"));
    EXPECT_FALSE(fs::exists(root / "lecture.pdf"));

    // A double click with the mouse
    QQuickItem* notes = card(rowOf("notes.xopp"));
    doubleClick(inside(notes, "cardTitleArea"));
    field = inside(notes, "cardRename");
    ASSERT_TRUE(editing(field)) << "a double click on the title";
    type("Talk");
    EXPECT_FALSE(field->property("problem").toString().isEmpty()) << "taken";
    key(Qt::Key_Escape);
    EXPECT_FALSE(editing(field));
    wait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 100);
    EXPECT_EQ(controller->tabCount(), 0) << "a double click does not open it";

    // A press and hold with a finger: a folder too
    QQuickItem* physics = card(rowOf("Physics"));
    holdFinger(inside(physics, "cardTitleArea"));
    field = inside(physics, "cardRename");
    ASSERT_TRUE(editing(field)) << "a finger's press and hold on the title";
    type("Maths");
    key(Qt::Key_Return);
    EXPECT_TRUE(fs::is_directory(root / "Maths"));

    // A click on the title opens it (a moment later)
    click(inside(card(rowOf("notes.xopp")), "cardTitleArea"));
    until([&] { return controller->tabCount() == 1; });
    EXPECT_EQ(controller->tabCount(), 1);
    EXPECT_EQ(controller->title(), "notes.xopp");
}

// The overview of open documents: a double click (mouse) or a press and hold on a card's title edits the name in
// place; Escape cancels it and leaves the overview open.
TEST_F(RenameTest, anOverviewCardTitleIsRenamedInPlace) {
    open("notes.xopp");
    QObject* overview = find("tabOverview");
    key(Qt::Key_E, Qt::ControlModifier | Qt::ShiftModifier);
    ASSERT_TRUE(waitOpened(overview, true));
    auto* grid = find<QQuickItem>("tabGrid");
    QQuickItem* cell = itemAt(grid, 0);
    ASSERT_NE(cell, nullptr);
    QQuickItem* field = inside(cell, "overviewRename");
    doubleClick(inside(cell, "overviewTitleArea"));
    ASSERT_TRUE(editing(field)) << "a double click on the title";
    EXPECT_EQ(fieldText(field), "notes");
    key(Qt::Key_Escape);
    EXPECT_FALSE(editing(field));
    wait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 100);
    EXPECT_TRUE(overview->property("visible").toBool()) << "Escape cancels the name, not the overview";

    holdMouse(inside(cell, "overviewTitleArea"));
    ASSERT_TRUE(editing(field)) << "a press and hold on the title";
    type("Plan");
    key(Qt::Key_Return);
    EXPECT_TRUE(fs::exists(root / "Plan.xopp"));
    EXPECT_FALSE(fs::exists(root / "notes.xopp"));
    EXPECT_EQ(controller->title(), "Plan.xopp");
    EXPECT_EQ(inside(cell, "overviewTitle")->property("text").toString(), "Plan.xopp");
}

// --- favourites and bookmarks (qt/docs/features/bookmarks.md) ---

namespace {
/// The items of this name below `root` (through the item tree: also those a Repeater made).
std::vector<QQuickItem*> itemsNamed(QQuickItem* root, const char* name) {
    std::vector<QQuickItem*> found;
    std::function<void(QQuickItem*)> walk = [&](QQuickItem* i) {
        if (i->objectName() == name) {
            found.push_back(i);
        }
        for (QQuickItem* c: i->childItems()) {
            walk(c);
        }
    };
    walk(root);
    return found;
}
QQuickItem* visibleNamed(QQuickItem* root, const char* name) {
    for (QQuickItem* i: itemsNamed(root, name)) {
        if (i->isVisible()) {
            return i;
        }
    }
    return nullptr;
}

}  // namespace


// The star of a card (under the mouse, or in its menu) and the Favourites chip beside the "Show" filter: only the
// starred documents of the whole library, no folders; tapping the chip again shows everything
TEST_F(HomeScreenTest, theFavouritesChipShowsOnlyStarredDocuments) {
    auto* library = qobject_cast<xqt::LibraryModel*>(controller->libraryModel());
    ASSERT_EQ(gridCount(), 3);
    QQuickItem* notes = card(rowOf("notes.xopp"));
    ASSERT_NE(notes, nullptr);
    QTest::mouseMove(window, notes->mapToScene(QPointF(notes->width() / 2, notes->height() / 2)).toPoint());
    wait(50);
    QQuickItem* star = nullptr;
    for (auto* i: notes->findChildren<QQuickItem*>()) {
        if (i->objectName() == "cardStar") {
            star = i;
        }
    }
    ASSERT_NE(star, nullptr);
    until([&] { return star->isVisible(); });
    ASSERT_TRUE(star->isVisible()) << "under the mouse: the empty star";
    click(star);
    EXPECT_TRUE(library->isFavourite(QString::fromStdString((root / "notes.xopp").string())));
    EXPECT_EQ(controller->tabCount(), 0) << "the star does not open the card";
    QTest::mouseMove(window, QPoint(-20, -20));
    wait(50);
    EXPECT_TRUE(star->isVisible()) << "a starred card shows its star";

    // The card's menu stars another one (the sheet in the folder Physics)
    library->setFlat(true);
    until([&] { return gridCount() == 3; });
    QObject* menu = find("homeItemMenu");
    ASSERT_NE(menu, nullptr);
    QQuickItem* sheet = card(rowOf("Physics/sheet.pdf"));
    ASSERT_NE(sheet, nullptr);
    QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier,
                      sheet->mapToScene(QPointF(sheet->width() / 2, sheet->height() / 3)).toPoint());
    ASSERT_TRUE(waitOpened(menu, true));
    auto* item = findItem("favouriteItem");
    ASSERT_NE(item, nullptr);
    EXPECT_EQ(item->property("text").toString(), "Add to favourites");
    click(item);
    EXPECT_TRUE(controller->isFavouriteFile(QString::fromStdString((root / "Physics" / "sheet.pdf").string())));
    library->setFlat(false);

    auto* chip = findItem("favouritesChip");  // (the star of the switch, at every size)
    ASSERT_NE(chip, nullptr);
    EXPECT_TRUE(chip->isVisible()) << "directly in the header, not in a menu";
    click(chip);
    EXPECT_TRUE(library->favouritesOnly());
    until([&] { return gridCount() == 2; });
    EXPECT_EQ(gridCount(), 2) << "notes and the sheet of Physics, no folders";
    EXPECT_GE(rowOf("Physics/sheet.pdf"), 0);
    EXPECT_LT(rowOf("lecture.pdf"), 0);
    click(chip);
    EXPECT_FALSE(library->favouritesOnly());
    until([&] { return gridCount() == 3; });
    EXPECT_EQ(gridCount(), 3);
}

namespace {
/// A .xopp of `pages` blank pages with these bookmarks (page -> label).
void writeBookmarked(const fs::path& xopp, size_t pages, const std::map<size_t, std::string>& marks) {
    static DocumentHandler handler;
    Document doc(&handler);
    for (size_t i = 0; i < pages; ++i) {
        auto p = std::make_shared<XojPage>(595, 842);
        if (auto it = marks.find(i); it != marks.end()) {
            p->setBookmark(it->second);
        }
        doc.addPage(p);
    }
    ASSERT_TRUE(xqt::DocumentSession::writeDocument(doc, xopp).ok);
}
}  // namespace

// The Bookmarks tab of the home screen: the bookmarked pages grouped by document, with their labels; a tap opens the
// document at that page
TEST_F(HomeScreenTest, theBookmarksTabOpensADocumentAtItsBookmark) {
    writeBookmarked(root / "Physics" / "course.xopp", 5, {{3, "Exercises"}, {1, ""}});
    auto* library = qobject_cast<xqt::LibraryModel*>(controller->libraryModel());
    library->refresh();
    until([&] { return !library->indexing() && library->searchIndex()->bookmarks().size() == 2; });
    click(findItem("bookmarksPageButton"));
    auto* view = find<QQuickItem>("bookmarksView");
    ASSERT_NE(view, nullptr);
    until([&] { return view->isVisible(); });
    EXPECT_TRUE(view->isVisible());
    EXPECT_FALSE(grid()->isVisible());
    auto* list = find<QQuickItem>("bookmarksList");
    until([&] { return list->property("count").toInt() == 1; });
    ASSERT_EQ(list->property("count").toInt(), 1) << "one document";
    std::vector<QQuickItem*> cards;
    until([&] {
        cards.clear();
        for (auto* i: itemsNamed(list, "bookmarkCard")) {
            if (i->isVisible()) {
                cards.push_back(i);
            }
        }
        return cards.size() == 2;
    });
    ASSERT_EQ(cards.size(), 2u);
    std::sort(cards.begin(), cards.end(), [](QQuickItem* a, QQuickItem* b) { return a->x() < b->x(); });
    EXPECT_EQ(cards[0]->property("modelData").toMap().value("label").toString(), "Page 2");
    EXPECT_EQ(cards[1]->property("modelData").toMap().value("label").toString(), "Exercises");
    click(cards[1]);
    until([&] { return controller->tabCount() == 1; });
    ASSERT_EQ(controller->tabCount(), 1);
    EXPECT_FALSE(controller->homeVisible());
    until([&] { return controller->pageNumber() == 4; });
    EXPECT_EQ(controller->pageNumber(), 4) << "at the bookmarked page";
    EXPECT_EQ(controller->bookmarks().size(), 2);
}

// A bookmark from the page menu (the sidebar's ⋮ and press and hold) and from the ⋮ menu: the ribbon on the page's
// preview, the Bookmarks section of the contents sidebar, renamed in its dialog; each change one undo step
TEST_F(MainWindowTest, togglingABookmarkOnAPage) {
    controller->addPageAfterCurrent();
    controller->addPageAfterCurrent();
    wait(50);
    ASSERT_EQ(controller->pageCount(), 3);
    auto* menu = find<QObject>("pageMenu");
    ASSERT_NE(menu, nullptr);
    menu->setProperty("page", 1);
    QMetaObject::invokeMethod(menu, "open");
    until([&] { return menu->property("opened").toBool(); });
    auto* item = find<QQuickItem>("pageMenuBookmark");
    ASSERT_NE(item, nullptr);
    EXPECT_EQ(item->property("tip").toString(), "Bookmark this page");
    click(item);
    EXPECT_EQ(controller->bookmarkOf(1), "Page 2");
    ASSERT_EQ(controller->bookmarks().size(), 1);
    EXPECT_TRUE(controller->modified());
    until([&] { return visibleNamed(window->contentItem(), "sidebarRibbon") != nullptr; });
    EXPECT_NE(visibleNamed(window->contentItem(), "sidebarRibbon"), nullptr) << "the ribbon on the page's preview";

    // Renamed in its dialog (the page menu's bookmark on a bookmarked page)
    menu->setProperty("page", 1);
    QMetaObject::invokeMethod(menu, "open");
    until([&] { return menu->property("opened").toBool(); });
    EXPECT_EQ(item->property("tip").toString(), "Bookmark: Page 2 (rename or remove)");
    click(item);
    QObject* dialog = nullptr;
    until([&] {
        for (QObject* d: window->findChildren<QObject*>("bookmarkDialog")) {
            if (d->property("opened").toBool()) {
                dialog = d;
            }
        }
        return dialog != nullptr;
    });
    ASSERT_NE(dialog, nullptr);
    key(Qt::Key_A, Qt::ControlModifier);
    type("Proof");
    key(Qt::Key_Return);
    until([&] { return controller->bookmarkOf(1) == "Proof"; });
    EXPECT_EQ(controller->bookmarkOf(1), "Proof");
    EXPECT_TRUE(waitOpened(dialog, false));

    // The contents sidebar lists it (the document has no table of contents)
    click(visibleNamed(window->contentItem(), "sidebarContentsButton"));
    until([&] { return visibleNamed(window->contentItem(), "bookmarkEntry") != nullptr; });
    auto* entry = visibleNamed(window->contentItem(), "bookmarkEntry");
    ASSERT_NE(entry, nullptr);
    controller->jumpToPage(0);
    click(entry);
    until([&] { return controller->pageNumber() == 2; });
    EXPECT_EQ(controller->pageNumber(), 2);

    // The command bar's bookmark (an entry of ⋮ shown as a button where there is room): this page's bookmark,
    // removed; undo brings it back, a second undo takes the name back
    window->setWidth(1920);
    auto* barButton = find<QQuickItem>("bookmarkButton");
    ASSERT_NE(barButton, nullptr);
    until([&] { return barButton->isVisible(); });
    ASSERT_TRUE(barButton->isVisible());
    EXPECT_TRUE(barButton->property("checked").toBool());
    EXPECT_EQ(barButton->property("tip").toString(), "Remove the bookmark of this page");
    QObject* more = find("moreMenu");
    QMetaObject::invokeMethod(more, "open");
    ASSERT_TRUE(waitOpened(more, true));
    EXPECT_FALSE(findItem("bookmarkPageItem") && findItem("bookmarkPageItem")->isVisible()) << "one place each";
    QMetaObject::invokeMethod(more, "close");
    EXPECT_TRUE(waitOpened(more, false));
    click(barButton);
    EXPECT_TRUE(controller->bookmarks().isEmpty());
    key(Qt::Key_Z, Qt::ControlModifier);
    EXPECT_EQ(controller->bookmarkOf(1), "Proof");
    key(Qt::Key_Z, Qt::ControlModifier);
    EXPECT_EQ(controller->bookmarkOf(1), "Page 2");
}

// qt/md-bookmarks: a page of a .md bookmarked from the page menu is a comment in its text (saved with it): the ribbon
// on the page's preview, the Bookmarks section of the contents sidebar, and the library's Bookmarks tab
TEST_F(HomeScreenMarkdownTest, bookmarkingAPageOfAMarkdownFile) {
    const fs::path file = root / "kalman.md";
    ASSERT_TRUE(controller->openPath(QString::fromStdString(file.string())));
    wait(100);
    ASSERT_GT(controller->pageCount(), 2);
    EXPECT_TRUE(controller->canBookmark());
    auto* menu = find<QObject>("pageMenu");
    ASSERT_NE(menu, nullptr);
    menu->setProperty("page", 1);
    QMetaObject::invokeMethod(menu, "open");
    until([&] { return menu->property("opened").toBool(); });
    auto* item = find<QQuickItem>("pageMenuBookmark");
    ASSERT_NE(item, nullptr);
    EXPECT_TRUE(item->isVisible());
    EXPECT_EQ(item->property("tip").toString(), "Bookmark this page");
    click(item);
    EXPECT_EQ(controller->bookmarkOf(1), "Page 2");
    ASSERT_EQ(controller->bookmarks().size(), 1);
    EXPECT_TRUE(controller->modified());
    const std::string text = controller->tabManager().currentSession()->currentText();
    EXPECT_NE(text.find("<!-- xqt:bookmark -->\nParagraph"), std::string::npos);
    until([&] { return visibleNamed(window->contentItem(), "sidebarRibbon") != nullptr; });
    EXPECT_NE(visibleNamed(window->contentItem(), "sidebarRibbon"), nullptr) << "the ribbon on the page's preview";
    // The contents sidebar lists it, after the headings' table of contents
    until([&] { return !menu->property("visible").toBool(); });  // (the page menu gone: it would take the click)
    auto* contentsButton = visibleNamed(window->contentItem(), "sidebarContentsButton");
    ASSERT_NE(contentsButton, nullptr);
    click(contentsButton);
    until([&] { return visibleNamed(window->contentItem(), "bookmarkEntry") != nullptr; });
    auto* entry = visibleNamed(window->contentItem(), "bookmarkEntry");
    ASSERT_NE(entry, nullptr);
    controller->jumpToPage(0);
    click(entry);
    until([&] { return controller->pageNumber() == 2; });
    EXPECT_EQ(controller->pageNumber(), 2);
    // Saved: the line is in the file
    ASSERT_TRUE(controller->save());
    {
        std::ifstream in(file, std::ios::binary);
        const std::string saved{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        EXPECT_EQ(saved, text);
    }
    // The library's Bookmarks tab
    controller->setHomeVisible(true);
    auto* library = qobject_cast<xqt::LibraryModel*>(controller->libraryModel());
    library->refresh();
    until([&] { return !library->indexing() && library->searchIndex()->bookmarks().size() == 1; });
    ASSERT_EQ(library->searchIndex()->bookmarks().size(), 1u);
    click(findItem("bookmarksPageButton"));
    auto* list = find<QQuickItem>("bookmarksList");
    ASSERT_NE(list, nullptr);
    until([&] { return list->property("count").toInt() == 1; });
    ASSERT_EQ(list->property("count").toInt(), 1);
    QQuickItem* card = nullptr;
    until([&] {
        for (auto* i: itemsNamed(list, "bookmarkCard")) {
            if (i->isVisible()) {
                card = i;
            }
        }
        return card != nullptr;
    });
    ASSERT_NE(card, nullptr);
    EXPECT_EQ(card->property("modelData").toMap().value("label").toString(), "Page 2");
    EXPECT_EQ(card->property("modelData").toMap().value("page").toInt(), 1);
}

// The canvas turned in steps of 90° (qt/docs/features/canvas-rotation.md): Ctrl+] and Ctrl+[, the chip in the layout
// pill that says how far and turns it back, the fits and two taps on the page turn it upright; presenting shows it
// upright
TEST_F(MainWindowTest, theCanvasTurnsInQuarterStepsAndComesBackUpright) {
    xqt::CanvasView* view = controller->tabManager().currentView();
    ASSERT_NE(view, nullptr);
    auto& vc = view->getViewController();
    auto* chip = find<QQuickItem>("rotationChip");
    ASSERT_NE(chip, nullptr);
    EXPECT_FALSE(chip->isVisible());
    ASSERT_TRUE(controller->canRotateCanvas());
    auto* canvas = find<QQuickItem>("canvas");
    canvas->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_BracketRight, Qt::ControlModifier);
    wait(30);
    EXPECT_EQ(vc.rotation(), 90);
    EXPECT_EQ(controller->canvasRotation(), 90);
    nextFrame();
    EXPECT_TRUE(chip->isVisible());
    EXPECT_EQ(chip->property("text").toString(), QString::fromUtf8("↺ 90°"));
    QTest::keyClick(window, Qt::Key_BracketLeft, Qt::ControlModifier);
    QTest::keyClick(window, Qt::Key_BracketLeft, Qt::ControlModifier);
    wait(30);
    EXPECT_EQ(vc.rotation(), 270);
    EXPECT_EQ(chip->property("text").toString(), QString::fromUtf8("↺ -90°"));
    click(chip);
    EXPECT_EQ(vc.rotation(), 0) << "the chip turns it upright";
    nextFrame();
    EXPECT_FALSE(chip->isVisible());

    // The fits turn it upright as well
    controller->rotateCanvas(90);
    controller->keyTarget().fitWidth();
    EXPECT_EQ(vc.rotation(), 0);
    controller->rotateCanvas(-90);
    controller->fitPage();
    EXPECT_EQ(vc.rotation(), 0);
    // ... and two taps on the page (the middle button too), before they zoom
    controller->rotateCanvas(90);
    const double zoom = vc.zoom();
    view->doubleTapAt(QPointF(vc.viewSize().width() / 2, vc.viewSize().height() / 2));
    EXPECT_EQ(vc.rotation(), 0);
    EXPECT_EQ(vc.zoom(), zoom) << "turning it upright is all two taps do then";

    // Presenting shows the pages upright, and the keys do not turn it meanwhile
    controller->rotateCanvas(90);
    controller->setPresenting(true);
    wait(50);
    EXPECT_EQ(vc.rotation(), 0);
    EXPECT_FALSE(controller->canRotateCanvas());
    controller->rotateCanvas(90);
    EXPECT_EQ(vc.rotation(), 0);
    controller->setPresenting(false);
    wait(50);
    EXPECT_TRUE(controller->canRotateCanvas());

    // Where the canvas item says no (the reference beside the notes): upright, and it stays so
    controller->rotateCanvas(90);
    view->setRotatable(false);
    EXPECT_EQ(vc.rotation(), 0);
    EXPECT_FALSE(controller->canRotateCanvas());
    controller->rotateCanvas(90);
    EXPECT_EQ(vc.rotation(), 0);
    view->setRotatable(true);
}
