#include "CollectControl.h"

#include <algorithm>
#include <mutex>
#include <shared_mutex>
#include <utility>

#include <QCoreApplication>
#include <QDir>

#include "canvas/StickyNotes.h"
#include "control/settings/Settings.h"
#include "model/Document.h"
#include "model/Layer.h"
#include "model/XojPage.h"
#include "session/AppContext.h"
#include "session/DocumentLink.h"
#include "session/DocumentSession.h"
#include "session/PdfEncryption.h"
#include "session/PdfTitle.h"
#include "session/SequenceUndoAction.h"
#include "shell/Annotations.h"
#include "shell/CanvasActions.h"
#include "shell/DocumentFiles.h"
#include "shell/DocumentLinks.h"
#include "shell/LibraryModel.h"
#include "shell/LocalUrl.h"
#include "shell/RecentFiles.h"
#include "shell/ReferenceMode.h"
#include "shell/TabManager.h"
#include "undo/UndoRedoHandler.h"

#include "ActiveCollection.h"
#include "AppController.h"
#include "AppServices.h"
#include "PagePictures.h"

namespace xqt {

namespace {
/// Collections are kept in this folder of the library (a fixed name, like Inbox/ and Stickers/)
constexpr const char* FOLDER = "Collections";
constexpr int QUOTE_SIZE = 9;  ///< points (the footer below it has 7)
constexpr int PICTURE_DPI = 200;
constexpr double MAX_PICTURE_PIXELS = 12e6;

QString qstr(const fs::path& p) { return QString::fromStdString(p.string()); }
bool isPdf(const fs::path& p) { return qstr(p).endsWith(QLatin1String(".pdf"), Qt::CaseInsensitive); }
QString stemOf(const fs::path& p) { return QString::fromStdString(p.stem().string()); }

/// What a document is called in a heading and the footers: its PDF's title where it has a good one, else its file name
QString titleOf(DocumentSession& s) {
    const fs::path file = s.documentFile();
    if (file.empty()) {
        return QString::fromStdString(s.getDisplayName());
    }
    if (s.textFile()) {
        return stemOf(file);
    }
    fs::path pdf = file;
    if (!isPdf(file)) {
        std::shared_lock lock(*s.getDocument());
        pdf = s.getDocument()->getPdfFilepath();
    }
    static std::map<fs::path, QString> known;  // (UI thread; read once per file)
    const auto it = known.find(pdf);
    const QString meta = it != known.end() ? it->second
                                           : known.emplace(pdf, pdf.empty() ? QString() : pdftitle::read(pdf).meta).first->second;
    return meta.isEmpty() ? stemOf(file) : meta;
}
}  // namespace

CollectControl::CollectControl(const WindowContext& window, AppController& controller):
        QObject(nullptr), window(window), controller(controller) {
    connect(&window.services.collection(), &ActiveCollection::changed, this, [this] {
        follow();
        Q_EMIT changed();
        Q_EMIT tabChanged();
    });
    const auto tabs = [this] {
        follow();
        Q_EMIT tabChanged();
    };
    connect(&window.tabs, &TabManager::countChanged, this, tabs);
    connect(&window.tabs, &QAbstractItemModel::rowsMoved, this, tabs);
    connect(&window.tabs, &TabManager::currentTabChanged, this, tabs);
}

CollectControl::~CollectControl() = default;

bool CollectControl::active() const { return !window.services.collection().file().empty(); }
QString CollectControl::name() const { return stemOf(window.services.collection().file()); }
QString CollectControl::file() const { return qstr(window.services.collection().file()); }

int CollectControl::tab() const {
    if (!active()) {
        return -1;
    }
    for (int i = 0; i < window.tabs.count(); ++i) {
        // (also a PDF that has no notes of ours yet)
        if (window.tabs.session(i)->documentFile() == window.services.collection().file()) {
            return i;
        }
    }
    return -1;
}

void CollectControl::follow() {
    // (saved under another name in its tab: that one is the collection now)
    DocumentSession* now = window.tabs.session(tab());
    if (now == followed) {
        return;
    }
    if (followed) {
        disconnect(followed, &DocumentSession::filePathChanged, this, nullptr);
    }
    followed = now;
    if (now) {
        connect(now, &DocumentSession::filePathChanged, this, [this, now] {
            if (now->hasFilePath() && isPdf(now->getFilePath())) {
                window.services.collection().set(now->getFilePath());
            }
        });
    }
}

void CollectControl::tabClosing(int index) {
    if (index >= 0 && index == tab()) {
        stop();
    }
}

void CollectControl::stop() { window.services.collection().set({}); }

bool CollectControl::canCollectIn(int index) const {
    const DocumentSession* s = window.tabs.session(index);
    return s && !s->textFile() && !s->isReadOnly() &&
           isPdf(s->documentFile());
}

bool CollectControl::collectIn(int index) {
    if (!canCollectIn(index)) {
        return false;
    }
    window.services.collection().set(window.tabs.session(index)->documentFile());
    return true;
}

QUrl CollectControl::folder() const {
    const Library* lib = window.services.library().library();
    if (!lib) {
        return controller.openFolder();
    }
    std::error_code ec;
    const fs::path folder = lib->root() / FOLDER;
    return QUrl::fromLocalFile(qstr(fs::is_directory(folder, ec) ? folder : lib->root()));
}

fs::path CollectControl::newFile(QString& why) const {
    const Library* lib = window.services.library().library();
    if (!lib) {
        why = tr("There is no library to keep a collection in: choose a place for it");
        return {};
    }
    const fs::path folder = lib->root() / FOLDER;
    std::error_code ec;
    fs::create_directories(folder, ec);
    if (!fs::is_directory(folder, ec)) {
        why = tr("The folder \"%1\" cannot be made.").arg(qstr(folder));
        return {};
    }
    for (int n = 1;; ++n) {
        const fs::path file = folder / ("Collection " + std::to_string(n) + ".pdf");
        if (!fs::exists(file, ec)) {
            return file;
        }
    }
}

std::optional<CollectControl::Sink> CollectControl::findOpen(const fs::path& file) const {
    const auto found = window.services.openDocuments().find(file, {.plainPdf = true});
    if (found.empty()) {
        return std::nullopt;
    }
    return Sink{found.front().first, found.front().second};
}

std::optional<CollectControl::Sink> CollectControl::openSink(const fs::path& file, QString& why) {
    const QString shown = stemOf(file);
    const auto writable = [&](const Sink& sink) -> std::optional<Sink> {
        if (sink.session->isReadOnly() || sink.session->textFile() || sink.session->isReplaying()) {
            why = tr("“%1” cannot be written").arg(shown);
            return std::nullopt;
        }
        return sink;
    };
    if (const auto open = findOpen(file)) {
        return writable(*open);
    }
    std::error_code ec;
    std::unique_ptr<DocumentSession> session;
    if (!fs::exists(file, ec)) {
        session = std::make_unique<DocumentSession>(*window.services.context(), collected::newCollection());
        if (const auto r = session->saveAsHybrid(file); !r.ok) {
            why = QString::fromStdString(r.error);
            return std::nullopt;
        }
        window.services.library().refresh();
    } else {
        auto result = DocumentSession::loadFile(file, false, PdfEncryption::passwordOf(file));
        if (result.needsPassword) {
            why = tr("“%1” is protected: open it first").arg(shown);
            return std::nullopt;
        }
        if (!result.document) {
            why = QString::fromStdString(result.error);
            return std::nullopt;
        }
        session = std::make_unique<DocumentSession>(*window.services.context(), std::move(result.document));
        session->setPermissions(result.allowPrint, result.allowCopy);
    }
    Sink sink{&controller, session.get()};
    window.tabs.addTabBehind(std::move(session));
    window.services.recent().add(file);
    return writable(sink);
}

bool CollectControl::open() {
    if (!active()) {
        return false;
    }
    const fs::path file = window.services.collection().file();
    std::error_code ec;
    if (!fs::exists(file, ec)) {
        Q_EMIT controller.message(tr("Cannot open file"), tr("“%1” is not there any more.").arg(stemOf(file)), true);
        stop();
        return false;
    }
    if (const auto found = findOpen(file); found && found->window != &controller) {
        found->window->tabManager().setCurrentIndex(found->window->tabManager().indexOf(found->session));
        found->window->setHomeVisible(false);
        Q_EMIT found->window->raiseRequested();
        return true;
    }
    return controller.openPath(qstr(file));
}

void CollectControl::offerPicture(DocumentSession& from, const QByteArray& png, int page, const QRectF& area,
                                  const QString& text) {
    offered = {&from, png, page, area};
    Q_EMIT pictureOffered(text);
}

bool CollectControl::send(const QString& what, const QString& where, const QUrl& url, bool reference, bool withoutLink) {
    const bool clipboard = where == QLatin1String("clipboard");
    CanvasView* view = reference ? controller.reference().canvas() : window.view();
    const bool picture = what == QLatin1String("picture");
    DocumentSession* source = picture ? offered.session.data() : view ? &view->getSession() : nullptr;
    if (!source || (!picture && !view)) {
        return false;
    }
    if (source->documentFile().empty() && !withoutLink) {
        Q_EMIT sourceWithoutFile(what, where, url, reference);
        return false;
    }
    // Where it goes
    QString why;
    fs::path target;
    if (where == QLatin1String("new")) {
        target = newFile(why);
    } else if (where == QLatin1String("file")) {
        target = fs::path(localPathOf(url).toStdString());
        if (!isPdf(target)) {
            target += ".pdf";
        }
    } else if (!clipboard) {
        target = window.services.collection().file();
        std::error_code ec;
        if (!target.empty() && !fs::exists(target, ec) && !findOpen(target)) {
            why = tr("“%1” is not there any more").arg(stemOf(target));
            stop();
            target.clear();
        }
    }
    std::optional<Sink> sink;
    if (!clipboard) {
        sink = target.empty() ? std::nullopt : openSink(target, why);
        if (sink && sink->session == source) {
            Q_EMIT controller.pageActionDone(tr("This is the collection itself"), false);
            return false;
        }
        if (!sink) {
            Q_EMIT choicesWanted(why, what, reference);
            return false;
        }
        window.services.collection().set(target);
    }

    // What is sent
    collected::Item item;
    item.quote.family = controller.textFontFamily().toStdString();
    item.quote.size = QUOTE_SIZE;
    const QPointer<DocumentSession> from(source);
    if (picture) {
        item.bar = window.view() ? window.view()->highlightColor() : item.bar;
        const QSizeF size = offered.area.size();
        item.picture = collected::Picture{offered.png.toStdString(), size.width(), size.height()};
        return finish(std::move(item), nullptr, from, static_cast<size_t>(offered.page), offered.area, where, target, what,
                      reference);
    }
    std::optional<CanvasView::Taken> taken;
    UndoActionPtr step;
    if (what == QLatin1String("text")) {
        UndoGathering gathering(*source, tr("Collect").toStdString());
        taken = view->takeSelectedText();
        step = gathering.take();
    } else if (what == QLatin1String("mark") || what == QLatin1String("comment")) {
        taken = view->takeMark(what == QLatin1String("comment"));
    } else if (what == QLatin1String("selection")) {
        taken = view->takeSelection();
    } else if (what.startsWith(QLatin1String("page:"))) {
        taken = CanvasView::Taken{};
        taken->what = CanvasView::Taken::What::Picture;
        taken->page = what.mid(5).toULongLong();
        taken->bar = view->highlightColor();
        std::shared_lock lock(*source->getDocument());
        if (taken->page >= source->getDocument()->getPageCount()) {
            return false;
        }
        const PageRef page = source->getDocument()->getPage(taken->page);
        taken->area = QRectF(0, 0, page->getWidth(), page->getHeight());
    }
    if (!taken) {
        if (step) {
            source->getUndoRedoHandler()->addUndoAction(std::move(step));
        }
        return false;
    }
    item.bar = taken->bar;
    if (taken->what == CanvasView::Taken::What::Text) {
        item.quote.markdown = collected::plainAsMarkdown(taken->text);
        return finish(std::move(item), std::move(step), from, taken->page, taken->area, where, target, what, reference);
    }
    // A mark's text and the pictures: off the UI thread
    const std::function<annotations::MarkText()> read =
            taken->what == CanvasView::Taken::What::Mark
                    ? annotations::markText(*source->getDocument(), taken->page, taken->area, taken->comment)
                    : std::function<annotations::MarkText()>();
    pagepictures::Pages pages = pagepictures::of(*source, {taken->page});
    QPointer<CollectControl> self(this);
    window.services.jobs().start(
            [self, read, pages, item, from, taken = *taken, where, target, what, reference]() mutable {
                annotations::MarkText text;
                if (read) {
                    text = read();
                }
                item.quote.markdown = collected::plainAsMarkdown(text.text);
                if (text.text.trimmed().isEmpty()) {
                    const QImage image = pagepictures::draw(pages, 0, PICTURE_DPI, true, false, MAX_PICTURE_PIXELS, nullptr,
                                                            taken.area);
                    if (!image.isNull()) {
                        item.picture = collected::Picture{pagepictures::png(image).toStdString(), taken.area.width(),
                                                          taken.area.height()};
                    }
                }
                if (const std::string comment = text.comment.trimmed().toStdString(); !comment.empty()) {
                    item.quote.markdown += (item.quote.markdown.empty() ? "" : "\n\n") + comment;
                }
                QMetaObject::invokeMethod(QCoreApplication::instance(), [self, item = std::move(item), from, taken, where,
                                                                         target, what, reference]() mutable {
                    if (self) {
                        self->finish(std::move(item), nullptr, from, taken.page, taken.area, where, target, what, reference);
                    }
                });
            },
            BackgroundJobs::Priority::Normal);
    return true;
}

bool CollectControl::finish(collected::Item item, UndoActionPtr sourceStep, QPointer<DocumentSession> source, size_t page,
                            const QRectF& area, const QString& where, const fs::path& target, const QString& what,
                            bool reference) {
    if (!source) {
        return false;  // (closed meanwhile)
    }
    const fs::path file = source->documentFile();
    item.fileName = QString::fromStdString(file.filename().string());
    item.source.title = titleOf(*source);
    item.source.place = source->textFile() ? QString() : tr("p. %1").arg(page + 1);
    const bool clipboard = where == QLatin1String("clipboard");
    if (!file.empty()) {
        // (on the clipboard: from the source's own folder, written anew where it is pasted)
        links::Link link = DocumentLinks::linkToPlace(*source, page, clipboard ? fs::path() : target, area);
        if (clipboard) {
            link.wiki = false;
            link.path = QString::fromStdString(file.filename().string());
        }
        item.source.link = link;
        if (link.line > 0) {
            item.source.place = tr("line %1").arg(link.line);
        }
    }
    if (clipboard) {
        if (sourceStep) {
            source->getUndoRedoHandler()->addUndoAction(std::move(sourceStep));
        }
        const std::unique_ptr<Layer> card(collected::make(0, 0, collected::PAGE_WIDTH - 2 * collected::PAGE_MARGIN,
                                                          item.quote, item.source, item.bar, item.picture,
                                                          collected::PAGE_HEIGHT - 2 * collected::PAGE_MARGIN));
        StickyNotes::setClipboard(*card, file);
        Q_EMIT controller.pageActionDone(tr("Copied with its source: paste it where you want it"), false);
        return true;
    }
    QString why;
    const auto sink = openSink(target, why);
    if (!sink) {
        if (sourceStep) {
            source->getUndoRedoHandler()->addUndoAction(std::move(sourceStep));
        }
        Q_EMIT choicesWanted(why, what, reference);
        return false;
    }
    DocumentSession& collection = *sink->session;
    const bool clean = !collection.isModified() || saving.count(&collection) > 0;
    collection.clearSelectionEndText();
    UndoActionPtr step;
    std::optional<collected::Put> put;
    {
        UndoGathering gathering(collection, tr("Collect").toStdString());
        put = collected::append(collection, item);
        step = gathering.take();
    }
    if (!put) {
        if (sourceStep) {
            source->getUndoRedoHandler()->addUndoAction(std::move(sourceStep));
        }
        return false;
    }
    QPointer<CollectControl> self(this);
    const QPointer<DocumentSession> collectionNow(&collection);
    auto wasClean = std::make_shared<bool>(false);
    last = tiedundo::push(*source, std::move(sourceStep), collection, std::move(step),
                          [self, collectionNow, wasClean](DocumentSession& s, bool before) {
                              if (!self || &s != collectionNow) {
                                  return;  // (the source is saved by the user)
                              }
                              if (before) {
                                  *wasClean = !s.isModified() || self->saving.count(&s) > 0;
                              } else if (*wasClean) {
                                  self->save(s);
                              }
                          });
    lastCollection = &collection;
    lastPut = *put;
    if (clean) {
        save(collection);
    }
    Q_EMIT sent(tr("Sent to %1").arg(stemOf(target)));
    return true;
}

void CollectControl::save(DocumentSession& collection) {
    if (const auto it = saving.find(&collection); it != saving.end()) {
        it->second = true;  // (once more after the one that runs)
        return;
    }
    const auto found = window.services.openDocuments().find(collection.documentFile(), {.plainPdf = true});
    const auto it = std::find_if(found.begin(), found.end(), [&](const auto& f) { return f.second == &collection; });
    if (it == found.end()) {
        return;
    }
    // (a PDF chosen as the collection: the cards go into it, as the user asked)
    const bool plain = !collection.hasFilePath();
    saving[&collection] = false;
    QPointer<CollectControl> self(this);
    QPointer<DocumentSession> s(&collection);
    const DocumentSession* key = &collection;
    const bool started = it->first->startSave(
            plain ? AppController::SaveWay::Hybrid : AppController::SaveWay::Save, plain ? collection.annotatedPdf() : fs::path(),
            [self, s, key](bool ok) {
                if (!self) {
                    return;
                }
                const auto entry = self->saving.find(key);
                const bool again = entry != self->saving.end() && entry->second;
                self->saving.erase(key);
                if (ok && again && s && s->isModified()) {
                    self->save(*s);
                }
            },
            &collection);
    if (!started) {
        saving.erase(&collection);
    }
}

bool CollectControl::undoLast() {
    const QPointer<DocumentSession> collection = lastCollection;
    const bool clean = collection && (!collection->isModified() || saving.count(collection) > 0);
    if (!last || !last->undo()) {
        Q_EMIT controller.pageActionDone(tr("Something was changed since: undo it in the documents"), false);
        return false;
    }
    if (collection && clean) {
        save(*collection);
    }
    last.reset();
    return true;
}

void CollectControl::showLast() {
    if (!lastCollection) {
        return;
    }
    for (const auto& [w, s]: window.services.openDocuments().find(lastCollection->documentFile(), {.plainPdf = true})) {
        if (s != lastCollection) {
            continue;
        }
        w->tabManager().setCurrentIndex(w->tabManager().indexOf(s));
        w->setHomeVisible(false);
        w->jumpToPlace(static_cast<int>(lastPut.page), lastPut.rect);
        if (w != &controller) {
            Q_EMIT w->raiseRequested();
        }
        return;
    }
}

bool CollectControl::hasCards(int index) const {
    const DocumentSession* s = window.tabs.session(index);
    if (!s || s->textFile() || s->isReadOnly()) {
        return false;
    }
    std::shared_lock lock(*s->getDocument());
    return collected::hasCards(*s->getDocument());
}

bool CollectControl::tidyUp(int index) {
    DocumentSession* s = window.tabs.session(index);
    if (!hasCards(index) || s->isReplaying()) {
        return false;
    }
    s->clearSelectionEndText();
    const bool clean = s->documentFile() == window.services.collection().file() &&
                       (!s->isModified() || saving.count(s) > 0);
    const bool done = collected::tidyUp(*s);
    if (done && clean) {
        save(*s);
    }
    Q_EMIT tidied(done);
    return done;
}

}  // namespace xqt
