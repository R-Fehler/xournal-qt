/*
 * xournal-qt: what the QML engine of the app's windows has before Main.qml is loaded.
 *
 * @license GNU GPLv2 or later
 */
#include "EngineSetup.h"

#include <QQmlContext>
#include <QQmlEngine>
#include <qqml.h>

#include "shell/AnnotationsModel.h"
#include "shell/HitPages.h"
#include "shell/LibraryCounts.h"
#include "ChangeRows.h"
#include "ChangeTicks.h"
#include "LineGutter.h"
#include "SourceBackdrop.h"
#include "shell/LibraryTree.h"
#include "shell/MdSnippets.h"
#include "shell/PageSketches.h"
#include "shell/DocumentCovers.h"
#include "shell/Thumbnails.h"

namespace xqt {

void setUpEngine(QQmlEngine& engine, QObject* app) {
    // The library's sidebar, once per place that shows it (the library tab, the sidebar of a document)
    qmlRegisterType<LibraryTreeModel>("XournalQt.Shell", 1, 0, "LibraryTreeModel");
    qmlRegisterType<LibraryCounts>("XournalQt.Shell", 1, 0, "LibraryCounts");
    qmlRegisterType<SourceBackdrop>("XournalQt.Shell", 1, 0, "SourceBackdrop");
    qmlRegisterType<LineGutter>("XournalQt.Shell", 1, 0, "LineGutter");  // (the numbers beside a source)
    qmlRegisterType<ChangeRows>("XournalQt.Shell", 1, 0, "ChangeRows");      // (what changed in a source)
    qmlRegisterType<ChangeTicks>("XournalQt.Shell", 1, 0, "ChangeTicks");
    engine.addImageProvider("thumbnail", new ThumbnailProvider);  // the engine takes ownership
    engine.addImageProvider("sketch", new SketchProvider);
    engine.addImageProvider("cover", new CoverProvider);
    engine.addImageProvider("hitpage", new HitPageProvider);
    engine.addImageProvider("mdsnippet", new MdSnippetProvider);
    engine.addImageProvider("annotation", new AnnotationImageProvider);
    engine.rootContext()->setContextProperty("app", app);
}

}  // namespace xqt
