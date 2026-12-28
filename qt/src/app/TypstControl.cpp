#include "TypstControl.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLocale>
#include <QTextBlock>
#include <QGuiApplication>
#include <QLocale>
#include <QRegularExpression>
#include <QTextDocument>
#include <algorithm>

#include "model/Document.h"
#include "session/DocumentSession.h"
#include "session/FileIo.h"
#include "session/TextFile.h"
#include "session/TextReplace.h"
#include "shell/DocumentFiles.h"
#include "shell/LibraryModel.h"
#include "shell/LocalUrl.h"
#include "shell/Paths.h"
#include "shell/SystemApps.h"
#include "shell/TabManager.h"
#include "typst/RustTypesetter.h"
#include "typst/SourceEdit.h"
#include "typst/TypstFigures.h"
#include "TypstReviews.h"

#include "AppServices.h"
#include "CanvasView.h"

namespace xqt {

namespace {
/// The most of a source that is read (to find what it includes, or a main that is not open).
constexpr qint64 MAX_SOURCE = 16 << 20;
}  // namespace


namespace {
typst::Factory& factoryInUse() {
    static typst::Factory factory;
    return factory;
}
/// One Unicode text in two countings: bytes of UTF-8 (TextReplace) and positions of a QString.
int positionOf(const std::string& utf8, size_t bytes) {
    return static_cast<int>(QString::fromUtf8(utf8.data(), static_cast<qsizetype>(bytes)).size());
}
}  // namespace

// --- the documents ---------------------------------------------------------------------------------------------------

int TypstDocuments::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(list.size());
}
QVariant TypstDocuments::data(const QModelIndex& index, int role) const {
    if (role != Qt::UserRole || index.row() < 0 || index.row() >= rowCount()) {
        return {};
    }
    return QVariant::fromValue<QObject*>(list[static_cast<size_t>(index.row())].get());
}
QHash<int, QByteArray> TypstDocuments::roleNames() const { return {{Qt::UserRole, "document"}}; }

TypstDocument* TypstDocuments::of(const DocumentSession* session) const {
    const auto it = std::find_if(list.begin(), list.end(), [&](const auto& d) { return d->session() == session; });
    return session && it != list.end() ? it->get() : nullptr;
}
TypstDocument* TypstDocuments::byId(quint64 id) const {
    const auto it = std::find_if(list.begin(), list.end(), [&](const auto& d) { return d->id() == id; });
    return it != list.end() ? it->get() : nullptr;
}
void TypstDocuments::add(std::unique_ptr<TypstDocument> document) {
    beginInsertRows({}, rowCount(), rowCount());
    list.push_back(std::move(document));
    endInsertRows();
}
void TypstDocuments::keepOnly(const std::vector<const DocumentSession*>& sessions) {
    for (int row = rowCount() - 1; row >= 0; --row) {
        const DocumentSession* s = list[static_cast<size_t>(row)]->session();
        if (s && std::find(sessions.begin(), sessions.end(), s) != sessions.end()) {
            continue;
        }
        beginRemoveRows({}, row, row);
        // (deleted once the editor that shows it is gone)
        TypstDocument* gone = list[static_cast<size_t>(row)].release();
        list.erase(list.begin() + row);
        endRemoveRows();
        gone->disconnect();
        gone->stop();
        gone->deleteLater();
    }
}

// --- the window ------------------------------------------------------------------------------------------------------

void TypstControl::setFactory(typst::Factory factory) { factoryInUse() = std::move(factory); }

TypstControl::TypstControl(const WindowContext& window, QObject* parent):
        QObject(parent),
        window(window),
        queue(std::make_unique<typst::TypesetQueue>(factoryInUse() ? factoryInUse() : typst::makeRustTypesetter)),
        documents(std::make_unique<TypstDocuments>()) {
    connect(queue.get(), &typst::TypesetQueue::done, this,
            [this](const std::shared_ptr<const typst::TypesetQueue::Done>& done) {
                if (const auto f = freezing.find(done->document); f != freezing.end()) {
                    // The pages of a review copy's texts: for its places only
                    std::error_code ec;
                    fs::remove(done->pdf, ec);
                    if (const auto it = frozen.find(f->second); it != frozen.end() && done->result.document) {
                        it->second->pages = done->result.document;
                        it->second->files.clear();
                        if (TypstDocument* d = current(); d && d->isFrozen()) {
                            d->setFrozen(nullptr);  // (again: its spot is found now)
                            linkReview();
                        }
                    }
                    freezing.erase(f);
                    return;
                }
                if (TypstDocument* d = documents->byId(done->document)) {
                    d->take(*done);
                    // The other open files of the same document take it too (they don't make it again)
                    for (const auto& other: documents->all()) {
                        if (other.get() != d && leaderOf(*other) == d) {
                            other->adopt(*done);
                        }
                    }
                    if (d->session() && !done->pdf.empty() &&
                        d->session()->getDocument()->getPdfFilepath() == done->pdf) {
                        return;
                    }
                }
                if (!done->pdf.empty()) {
                    std::error_code ec;
                    fs::remove(done->pdf, ec);  // (its document is closed, or it could not be shown)
                }
            });
    connect(&this->window.tabs, &TabManager::countChanged, this, &TypstControl::tabsChanged);
    // (a little longer than the note that offers the undo)
    releaseTimer.setSingleShot(true);
    releaseTimer.setInterval(10000);
    connect(&releaseTimer, &QTimer::timeout, this, &TypstControl::releaseResolved);
}

TypstControl::~TypstControl() {
    releaseResolved();
    documents.reset();  // (each ends its work)
    queue.reset();
}

TypstDocument* TypstControl::current() const {
    if (TypstDocument* d = documents->of(window.session())) {
        return d;
    }
    // A review copy: its document's source, if it is open (its own tab, else one of its files)
    fs::path main;
    if (currentCopy(&main).empty()) {
        return nullptr;
    }
    TypstDocument* part = nullptr;
    for (const auto& d: documents->all()) {
        if (d->compiledFile() == main && !reviewedFile.empty() && d->ownFile() == reviewedFile) {
            return d.get();  // (a tap on the frozen pages led into it)
        }
    }
    for (const auto& d: documents->all()) {
        if (d->compiledFile() == main) {
            if (d->ownFile() == main) {
                return d.get();
            }
            part = part ? part : d.get();
        }
    }
    return part;
}

fs::path TypstControl::currentCopy(fs::path* main) const {
    const DocumentSession* s = window.session();
    if (!s) {
        return {};
    }
    fs::path p = s->getFilePath();
    if (p.empty()) {
        p = s->shownFile();
    }
    std::error_code ec;
    p = fs::absolute(p, ec).lexically_normal();
    return !p.empty() && typst::review::isCopy(p, main) ? p : fs::path();
}

bool TypstControl::reviewing() const { return !currentCopy().empty() && current() != nullptr; }

QString TypstControl::reviewOf() const {
    fs::path main;
    return currentCopy(&main).empty() ? QString() : QString::fromStdString(main.filename().string());
}

QString TypstControl::reviewMade() const {
    fs::path main;
    const fs::path copy = currentCopy(&main);
    for (const typst::review::Copy& c: copy.empty() ? std::vector<typst::review::Copy>() : typst::review::list(main)) {
        if (c.path == copy) {
            return QLocale().toString(c.made, QLocale::ShortFormat);
        }
    }
    return {};
}

std::shared_ptr<TypstDocument::Frozen> TypstControl::frozenOf(const fs::path& copy, const fs::path& main) {
    auto& f = frozen[copy];
    if (f) {
        return f;
    }
    f = std::make_shared<TypstDocument::Frozen>();
    f->sources = typst::review::readSources(copy);
    const auto own = f->sources.find(QString());
    if (own == f->sources.end()) {
        return f;  // (a copy without its texts: no places on it)
    }
    // Its texts made once more, for their places (the PDF is not wanted)
    typst::TypesetQueue::Job job;
    static quint64 next = quint64(1) << 62;
    job.document = ++next;
    job.number = 1;
    job.request.text = own->second;
    job.request.file = main;
    for (const auto& [name, text]: f->sources) {
        if (!name.isEmpty()) {
            job.request.overlays.emplace_back((main.parent_path() / name.toStdString()).lexically_normal(), text);
        }
    }
    job.pdf = fs::path(QDir::tempPath().toStdString()) /
              QStringLiteral("xqt-frozen-%1-%2.pdf").arg(QCoreApplication::applicationPid()).arg(job.document).toStdString();
    freezing[job.document] = copy;
    queue->start(std::move(job));
    return f;
}

namespace {
fs::path fileOf(const DocumentSession* s) {
    if (!s) {
        return {};
    }
    fs::path p = s->getFilePath();
    if (p.empty()) {
        p = s->shownFile();
    }
    std::error_code ec;
    return p.empty() ? p : fs::absolute(p, ec).lexically_normal();
}
QSizeF pageSize(const CanvasView& v, size_t page) {
    const double z = v.getViewController().zoom();
    return z > 0 ? v.pageViewRect(page).size() / z : QSizeF();
}
}  // namespace

void TypstControl::carryPlace(DocumentSession* from, DocumentSession* to) {
    if (!from || !to) {
        return;
    }
    fs::path main;
    TypstDocument* live = nullptr;
    const TypstDocument::Frozen* fromFrozen = nullptr;
    std::shared_ptr<TypstDocument::Frozen> toFrozen;
    TypstDocument* reader = nullptr;  // (whose texts the places are found in)
    if (typst::review::isCopy(fileOf(from), &main)) {
        live = documents->of(to);
        if (!live || live->compiledFile() != main || !shown) {
            return;
        }
        const auto f = frozen.find(fileOf(from));
        fromFrozen = f != frozen.end() ? f->second.get() : nullptr;
        reader = shown;
    } else if (typst::review::isCopy(fileOf(to), &main)) {
        live = documents->of(from);
        if (!live || live->compiledFile() != main) {
            return;
        }
        toFrozen = frozenOf(fileOf(to), main);
        reader = live;
    } else {
        return;
    }
    CanvasView* fromView = window.tabs.view(window.tabs.indexOf(from));
    if (!fromView || fromView->getViewController().viewSize().isEmpty()) {
        return;
    }
    // The text nearest the middle of the view left (else the spot of its page there)
    const ViewController& fv = fromView->getViewController();
    const QSizeF size = fv.viewSize();
    const QPointF middle(size.width() / 2, size.height() / 2);
    const auto fallback = fv.placeAt(middle);
    std::optional<std::pair<QString, qsizetype>> text;
    QPointF at = middle;
    for (double y: {0.5, 0.42, 0.58, 0.34, 0.66, 0.26, 0.74}) {
        for (double x: {0.5, 0.35, 0.65}) {
            const QPointF p(size.width() * x, size.height() * y);
            const auto place = fv.placeAt(p);
            if (!place || place->relative.x() < 0 || place->relative.x() > 1 || place->relative.y() < 0 ||
                place->relative.y() > 1) {
                continue;
            }
            const QSizeF ps = pageSize(*fromView, place->page);
            const QPointF pt(place->relative.x() * ps.width(), place->relative.y() * ps.height());
            text = fromFrozen || toFrozen ? reader->sourcePlace(fromFrozen, static_cast<int>(place->page), pt)
                                          : std::nullopt;
            if (text) {
                at = p;
                break;
            }
        }
        if (text) {
            break;
        }
    }
    // Shown in the other view once it has its size (a tab just opened has none yet)
    auto show = [this, to = QPointer<DocumentSession>(to), reader = QPointer<TypstDocument>(reader), toFrozen,
                 text, at, fallback](auto& self, int tries) -> void {
        CanvasView* v = to ? window.tabs.view(window.tabs.indexOf(to)) : nullptr;
        if (!v || !reader) {
            return;
        }
        ViewController& vc = v->getViewController();
        if (vc.viewSize().isEmpty() || vc.pageCount() == 0) {
            if (tries > 0) {
                QTimer::singleShot(30, this, [self, tries]() mutable { self(self, tries - 1); });
            }
            return;
        }
        // (to the frozen pages: their places, once known; till then the same spot, as they are much the same pages)
        const TypstDocument::Frozen* f = toFrozen.get();
        const auto page = text && (!toFrozen || toFrozen->pages) ? reader->pagePlace(f, text->first, text->second)
                                                                 : std::nullopt;
        if (page) {
            const QSizeF ps = pageSize(*v, static_cast<size_t>(page->page));
            if (ps.width() > 0 && ps.height() > 0) {
                const QPointF pt(page->box.x() + (page->exact ? page->caret : 0), page->box.center().y());
                vc.showPlace({static_cast<size_t>(page->page), QPointF(pt.x() / ps.width(), pt.y() / ps.height())}, at);
                return;
            }
        }
        if (fallback) {
            vc.showPlace(*fallback, QPointF(vc.viewSize().width() / 2, vc.viewSize().height() / 2));
        }
    };
    QTimer::singleShot(0, this, [show]() mutable { show(show, 20); });
}

void TypstControl::linkReview() {
    fs::path main;
    const fs::path copy = currentCopy(&main);
    TypstDocument* d = copy.empty() ? nullptr : current();
    for (const auto& other: documents->all()) {
        if (other.get() != d) {
            other->setFrozen(nullptr);
        }
    }
    if (!d) {
        return;
    }
    auto f = frozenOf(copy, main);
    f->session = window.session();
    f->visible = [this, s = window.session()](int page, const QRectF& box) {
        const CanvasView* v = window.tabs.view(window.tabs.indexOf(s));
        return v && v->showsPlace(static_cast<size_t>(page), box);
    };
    if (CanvasView* v = window.view()) {
        v->setSourceLinked(true);
    }
    d->setFrozen(f);
}

void TypstControl::setLocked(bool on) {
    if (lockedNow == on) {
        return;
    }
    lockedNow = on;
    for (const auto& d: documents->all()) {
        d->setLocked(on);
    }
    Q_EMIT lockedChanged();
}

void TypstControl::tabsChanged() {
    std::vector<const DocumentSession*> open;
    for (int i = 0; i < window.tabs.count(); ++i) {
        DocumentSession* s = window.tabs.session(i);
        if (!s->isTypst()) {
            continue;
        }
        open.push_back(s);
        if (!documents->of(s)) {
            auto d = std::make_unique<TypstDocument>(*s, *queue, nullptr);
            d->setLocked(lockedNow);
            d->placeVisible = [this, s](int page, const QRectF& box) {
                const CanvasView* v = window.tabs.view(window.tabs.indexOf(s));
                return v && v->showsPlace(static_cast<size_t>(page), box);
            };
            connect(d.get(), &TypstDocument::undoRedoChanged, this, &TypstControl::undoRedoChanged);
            d->openTexts = [this](const TypstDocument& asking) {
                std::vector<std::pair<fs::path, QString>> texts;
                for (const auto& other: documents->all()) {
                    if (other.get() != &asking && !other->ownFile().empty()) {
                        texts.emplace_back(other->ownFile(), other->currentText());
                    }
                }
                return texts;
            };
            d->textOfFile = [this](const fs::path& file) {
                for (const auto& other: documents->all()) {
                    if (other->ownFile() == file) {
                        return other->currentText();
                    }
                }
                QFile f(qstr(file));
                return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.read(MAX_SOURCE)) : QString();
            };
            // A change of one file of a document: the others open of it make their pages again
            connect(d.get(), &TypstDocument::edited, this, [this, from = d.get()] {
                const fs::path changed = from->ownFile();
                for (const auto& other: documents->all()) {
                    if (other.get() == from) {
                        continue;
                    }
                    const auto& read = other->readFiles();
                    if (other->compiledFile() == from->compiledFile() ||
                        std::find(read.begin(), read.end(), qstr(changed)) != read.end()) {
                        other->soon();
                    }
                }
            });
            d->leaderOf = [this](const TypstDocument& asking) { return leaderOf(asking); };
            d->setMain(mainOf(d->ownFile()));
            connect(d.get(), &TypstDocument::placeInOtherFile, this,
                    [this, from = d.get()](const QString& file, int line, bool open) {
                        otherFile(*from, file, line, open);
                    });
            documents->add(std::move(d));
        }
    }
    documents->keepOnly(open);
    // A tap on the pages goes to its place in the source (a view belongs to its tab, wherever the tab goes)
    for (int i = 0; i < window.tabs.count(); ++i) {
        connect(window.tabs.view(i), &CanvasView::typesetTapped, this, &TypstControl::pageTapped, Qt::UniqueConnection);
    }
    TypstDocument* now = current();
    if (now) {
        now->begin();
    }
    if (!hopping && lastSession != window.session()) {
        carryPlace(lastSession, window.session());
    }
    lastSession = window.session();
    linkReview();
    if (now != shown || currentCopy() != shownCopy) {
        shown = now;
        shownCopy = currentCopy();
        Q_EMIT currentChanged();
        refreshReviews();
    }
}

namespace {

/// The .typ files that `file` names in an #include or #import, as they are (absolute, without "..").
std::vector<fs::path> includedBy(const fs::path& file) {
    QFile f(qstr(file));
    if (!f.open(QIODevice::ReadOnly)) {
        return {};
    }
    static const QRegularExpression named(QStringLiteral("\\b(?:include|import)\\s+\"([^\"@][^\"]*\\.typ)\""));
    const QString text = QString::fromUtf8(f.read(MAX_SOURCE));
    std::vector<fs::path> out;
    for (auto it = named.globalMatch(text); it.hasNext();) {
        const QString name = it.next().captured(1);
        // ("/x.typ" is from the document's folder: this file's, if it is the document)
        const fs::path p = name.startsWith(u'/') ? file.parent_path() / fs::path(name.mid(1).toStdString())
                                                 : file.parent_path() / fs::path(name.toStdString());
        out.push_back(p.lexically_normal());
    }
    return out;
}

/// The .typ files of `folder` (not below), at most `MAX`.
std::vector<fs::path> sourcesIn(const fs::path& folder) {
    constexpr size_t MAX = 200;
    std::vector<fs::path> out;
    std::error_code ec;
    for (const auto& entry: fs::directory_iterator(folder, ec)) {
        if (out.size() >= MAX) {
            break;
        }
        std::error_code e;
        if (entry.is_regular_file(e) && DocumentFiles::isTypstFile(entry.path())) {
            out.push_back(entry.path().lexically_normal());
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}
}  // namespace

TypstDocument* TypstControl::leaderOf(const TypstDocument& d) const {
    const fs::path compiled = d.compiledFile();
    if (compiled.empty()) {
        return nullptr;
    }
    TypstDocument* first = nullptr;
    for (const auto& other: documents->all()) {
        if (other->compiledFile() != compiled) {
            continue;
        }
        if (other->ownFile() == compiled) {
            return other.get();  // (the document's own tab)
        }
        if (!first) {
            first = other.get();
        }
    }
    return first;
}

fs::path TypstControl::mainOf(const fs::path& file) const {
    if (file.empty()) {
        return {};
    }
    const auto within = [](const fs::path& folder, const fs::path& f) {
        const fs::path rel = f.lexically_relative(folder);
        return !rel.empty() && *rel.begin() != "..";
    };
    // 1. What an open tab's pages read
    for (const auto& d: documents->all()) {
        const auto& read = d->readFiles();
        if (d->ownFile() != file && std::find(read.begin(), read.end(), qstr(file)) != read.end()) {
            return d->compiledFile();
        }
    }
    // 2. A file in its folder or above that includes it, and then the one that includes that
    constexpr int LEVELS = 4;
    fs::path wanted = file, found;
    std::vector<fs::path> seen{file};
    for (int chain = 0; chain < 8; ++chain) {
        fs::path by;
        fs::path folder = wanted.parent_path();
        for (int level = 0; level <= LEVELS && by.empty() && !folder.empty(); ++level) {
            std::vector<fs::path> candidates = sourcesIn(folder);
            // (a "main.typ" first: it is the document when two include the same file)
            std::stable_partition(candidates.begin(), candidates.end(),
                                  [](const fs::path& p) { return p.filename() == "main.typ"; });
            for (const fs::path& c: candidates) {
                if (std::find(seen.begin(), seen.end(), c) != seen.end() || !within(c.parent_path(), file)) {
                    continue;
                }
                const auto names = includedBy(c);
                if (std::find(names.begin(), names.end(), wanted) != names.end()) {
                    by = c;
                    break;
                }
            }
            if (folder == folder.parent_path()) {
                break;
            }
            folder = folder.parent_path();
        }
        if (by.empty()) {
            break;
        }
        found = by;
        seen.push_back(by);
        wanted = by;
    }
    return found;
}

void TypstControl::pageTapped(int page, QPointF at) {
    if (TypstDocument* d = current(); d && sender() == window.view()) {
        d->goToSource(page, at);
    }
}

void TypstControl::otherFile(const TypstDocument& from, const QString& file, int line, bool open) {
    if (!from.session() || !from.session()->textFile()) {
        return;
    }
    const fs::path path = (from.folder() / fs::path(file.toStdString())).lexically_normal();
    if (!open || !DocumentFiles::isTypstFile(path)) {
        Q_EMIT message({}, line > 0 ? tr("This is in %1, line %2").arg(file).arg(line) : tr("This is in %1").arg(file),
                       false);
        return;
    }
    // Review: the file goes into the source panel beside the frozen pages; the window stays on them
    const fs::path copy = reviewing() ? currentCopy() : fs::path();
    if (!copy.empty()) {
        reviewedFile = path;
    }
    hopping = !copy.empty();
    Q_EMIT fileRequested(qstr(path));
    if (!copy.empty()) {
        const int nowCopy = window.tabs.indexOfFile(copy);
        if (nowCopy >= 0 && nowCopy != window.tabs.currentIndex()) {
            window.tabs.setCurrentIndex(nowCopy);
        }
        tabsChanged();  // (the panel's file, now)
    }
    hopping = false;
    TypstDocument* there = current();
    if (there && there != &from && line > 0) {
        there->goToLine(line);
    }
}

// --- the editor ------------------------------------------------------------------------------------------------------

QVariantMap TypstControl::edit(QQuickTextDocument* editor, int anchor, int caret, const QString& action) const {
    QTextDocument* d = editor ? editor->textDocument() : nullptr;
    if (!d) {
        return {};
    }
    const typst::edit::Selection s{anchor, caret};
    typst::edit::Selection now = s;
    if (action == QLatin1String("indent")) {
        now = typst::edit::indent(*d, s);
    } else if (action == QLatin1String("unindent")) {
        now = typst::edit::unindent(*d, s);
    } else if (action == QLatin1String("newLine")) {
        now = typst::edit::newLine(*d, s);
    } else if (action == QLatin1String("comment")) {
        now = typst::edit::toggleComment(*d, s);
    } else if (action == QLatin1String("strong")) {
        now = typst::edit::surround(*d, s, QStringLiteral("*"));
    } else if (action == QLatin1String("emphasis")) {
        now = typst::edit::surround(*d, s, QStringLiteral("_"));
    } else if (action == QLatin1String("raw")) {
        now = typst::edit::surround(*d, s, QStringLiteral("`"));
    } else if (action == QLatin1String("formula")) {
        now = typst::edit::surround(*d, s, QStringLiteral("$"));
    } else if (action == QLatin1String("heading")) {
        now = typst::edit::heading(*d, s);
    } else if (action == QLatin1String("bulletList")) {
        now = typst::edit::toggleList(*d, s, QStringLiteral("- "));
    } else if (action == QLatin1String("numberedList")) {
        now = typst::edit::toggleList(*d, s, QStringLiteral("+ "));
    } else if (action == QLatin1String("table")) {
        const int at = std::max(s.anchor, s.caret);
        now = typst::edit::insertSnippet(*d, at, at, onOwnLine(*d, at,
                QStringLiteral("#table(\n  columns: 2,\n  [${Header}], [Header],\n  [Cell], [Cell],\n)\n")));
    } else if (action == QLatin1String("reference")) {
        const int from = std::min(s.anchor, s.caret), to = std::max(s.anchor, s.caret);
        now = typst::edit::insertSnippet(*d, from, to, QStringLiteral("@"));
    }
    return {{"anchor", now.anchor}, {"caret", now.caret}};
}

QString TypstControl::onOwnLine(const QTextDocument& d, int at, const QString& snippet) {
    // (a block of its own: a line before it if the cursor is not at the start of one)
    const QTextBlock b = d.findBlock(at);
    return at > b.position() && !b.text().left(at - b.position()).trimmed().isEmpty() ? u'\n' + snippet : snippet;
}

QVariantMap TypstControl::applySuggestion(QQuickTextDocument* editor, int from, int to, const QString& apply) const {
    QTextDocument* d = editor ? editor->textDocument() : nullptr;
    if (!d || from < 0) {
        return {};
    }
    const typst::edit::Selection now = typst::edit::insertSnippet(*d, from, to, apply);
    return {{"anchor", now.anchor}, {"caret", now.caret}};
}

QVariantMap TypstControl::insertFigure(QQuickTextDocument* editor, int anchor, int caret, const QUrl& picture) {
    QTextDocument* d = editor ? editor->textDocument() : nullptr;
    TypstDocument* typst = current();
    if (!d || !typst || typst->folder().empty()) {
        return {};
    }
    QString error;
    const auto name = typst::figures::keep(typst->folder(), localPathOf(picture).toStdString(), error);
    if (!name) {
        Q_EMIT message({}, error, true);
        return {};
    }
    const int at = std::max(anchor, caret);
    const typst::edit::Selection now =
            typst::edit::insertSnippet(*d, at, at, onOwnLine(*d, at, typst::figures::figureOf(*name)));
    return {{"anchor", now.anchor}, {"caret", now.caret}};
}

QVariantMap TypstControl::pasteFigures(QQuickTextDocument* editor, int anchor, int caret) {
    QTextDocument* d = editor ? editor->textDocument() : nullptr;
    TypstDocument* typst = current();
    if (!d || !typst || typst->folder().empty()) {
        return {};
    }
    QString error;
    const auto names = typst::figures::pasted(typst->folder(), QGuiApplication::clipboard()->mimeData(), error);
    if (!names) {
        Q_EMIT message({}, error, true);
        return {{"anchor", anchor}, {"caret", caret}};  // (taken: not pasted as text either)
    }
    if (names->empty()) {
        return {};
    }
    QString snippet;
    for (const QString& n: *names) {
        snippet += typst::figures::figureOf(n);
    }
    const int from = std::min(anchor, caret), to = std::max(anchor, caret);
    const typst::edit::Selection now = typst::edit::insertSnippet(*d, from, to, onOwnLine(*d, from, snippet));
    return {{"anchor", now.anchor}, {"caret", now.caret}};
}

QVariantMap TypstControl::find(QQuickTextDocument* editor, const QString& query, bool caseSensitive, bool wholeWord,
                               bool regex, int from, bool backward) const {
    const QTextDocument* d = editor ? editor->textDocument() : nullptr;
    if (!d || query.isEmpty()) {
        return {{"count", 0}, {"index", -1}};
    }
    replace::Options options;
    options.caseSensitive = caseSensitive;
    options.wholeWord = wholeWord;
    options.regex = regex;
    const QString text = typst::edit::textOf(*d);
    const std::string utf8 = text.toStdString();
    const auto matches = replace::find(utf8, query, QString(), options);
    if (matches.empty()) {
        return {{"count", 0}, {"index", -1}};
    }
    const size_t at = static_cast<size_t>(QStringView(text).left(std::max(0, from)).toUtf8().size());
    // The first one from there on (then from the top again), or the last one before it (then from the end)
    auto it = std::find_if(matches.begin(), matches.end(), [&](const replace::Match& m) { return m.begin >= at; });
    if (backward) {
        it = it == matches.begin() ? matches.end() - 1 : it - 1;
    } else if (it == matches.end()) {
        it = matches.begin();
    }
    return {{"count", static_cast<int>(matches.size())},
            {"index", static_cast<int>(it - matches.begin())},
            {"anchor", positionOf(utf8, it->begin)},
            {"caret", positionOf(utf8, it->end)}};
}

// --- export ----------------------------------------------------------------------------------------------------------

QUrl TypstControl::suggestedPdf() const {
    const TypstDocument* d = current();
    if (!d || !d->session() || !d->session()->textFile()) {
        return {};
    }
    fs::path pdf = d->session()->textFile()->path();
    pdf.replace_extension(".pdf");
    return QUrl::fromLocalFile(qstr(pdf));
}

void TypstControl::exportPdf(const QUrl& target) { exportPdf(QPointer<TypstDocument>(current()), target); }

void TypstControl::exportPdf(const QPointer<TypstDocument>& d, const QUrl& target) {
    QString path = localPathOf(target);
    if (d && d->pending()) {
        // (typed a moment ago: with it; also when another tab is current by then)
        connect(
                d, &TypstDocument::settled, this, [this, d, target] { exportPdf(d, target); },
                Qt::SingleShotConnection);
        return;
    }
    if (!d || !d->hasPages() || path.isEmpty()) {
        Q_EMIT message(tr("Export failed"), tr("There are no pages yet."), true);
        return;
    }
    if (QFileInfo(path).suffix().isEmpty()) {
        path += QStringLiteral(".pdf");
    }
    if (d->stale()) {
        Q_EMIT message({}, tr("The text has errors: the PDF shows it as it was before."), false);
    }
    write(d->result(), path);
}

void TypstControl::write(std::shared_ptr<const typst::Typeset> document, const QString& path) {
    window.services.jobs().start(
            [self = QPointer<TypstControl>(this), document = std::move(document), path] {
                std::string pdf;
                QString error;
                bool ok = document->exportPdf(pdf, error);
                if (ok && !fileio::writeFileAtomically(path, QByteArray::fromStdString(pdf))) {
                    ok = false;
                    error = tr("\"%1\" cannot be written.").arg(path);
                }
                QMetaObject::invokeMethod(
                        qApp,
                        [self, ok, error, path] {
                            if (!self) {
                                return;
                            }
                            if (ok) {
                                self->window.services.library().refresh();
                                Q_EMIT self->message({}, tr("Exported to %1").arg(QFileInfo(path).fileName()), false);
                            } else {
                                Q_EMIT self->message(tr("Export failed"), error, true);
                            }
                        },
                        Qt::QueuedConnection);
            },
            BackgroundJobs::Priority::Normal);
}

}  // namespace xqt

// --- review copies ---------------------------------------------------------------------------------------------------

namespace xqt {

void TypstControl::refreshReviews() {
    QVariantList now;
    if (const TypstDocument* d = current(); d && !d->compiledFile().empty()) {
        for (const typst::review::Copy& c: typst::review::list(d->compiledFile())) {
            now.push_back(QVariantMap{{"path", qstr(c.path)},
                                      {"name", QString::fromStdString(c.path.stem().string())},
                                      {"made", QLocale().toString(c.made, QLocale::ShortFormat)},
                                      {"notes", c.notes}});
        }
    }
    if (now != reviewList) {
        reviewList = now;
        Q_EMIT reviewsChanged();
    }
}

QString TypstControl::makeReviewCopy() {
    TypstDocument* d = current();
    if (!d || !d->session() || d->compiledFile().empty()) {
        return {};
    }
    // The texts the pages were made of, for the way between them and the source later
    typst::review::Sources sources;
    const TypstDocument* leader = leaderOf(*d) ? leaderOf(*d) : d;
    const fs::path folder = d->folder();
    std::vector<fs::path> files{d->compiledFile()};
    for (const QString& f: leader->readFiles()) {
        files.emplace_back(f.toStdString());
    }
    qint64 total = 0;
    for (const fs::path& f: files) {
        const QString ext = QString::fromStdString(f.extension().string()).toLower();
        const fs::path name = f.lexically_relative(folder);
        if ((ext != ".typ" && ext != ".bib" && ext != ".yml" && ext != ".yaml") || name.empty() ||
            *name.begin() == "..") {
            continue;
        }
        const QString key = f == d->compiledFile() ? QString() : QString::fromStdString(name.generic_string());
        if (sources.count(key) || !d->textOfFile) {
            continue;
        }
        QString text = d->textOfFile(f);
        total += text.size();
        if (total > MAX_SOURCE) {
            break;
        }
        sources[key] = std::move(text);
    }
    QString error;
    const fs::path made =
            typst::review::make(d->compiledFile(), d->session()->getDocument()->getPdfFilepath(), sources, error);
    if (made.empty()) {
        Q_EMIT message({}, error, true);
        return {};
    }
    refreshReviews();
    Q_EMIT message({}, d->stale() ? tr("Review copy made, of the last pages without errors") : tr("Review copy made"),
                   false);
    return qstr(made);
}

QString TypstControl::copyReviewToLibrary(const QString& path) {
    const TypstDocument* d = current();
    const fs::path main = d ? d->compiledFile() : fs::path();
    const QString root = window.services.library().rootPath();
    fs::path folder = main.parent_path();
    if (!root.isEmpty()) {
        const fs::path r = fs::path(root.toStdString()).lexically_normal();
        const fs::path relative = folder.lexically_relative(r);
        if (folder.empty() || relative.empty() || *relative.begin() == "..") {
            folder = r;  // (the document is not in the library: its folder)
        }
    }
    if (folder.empty()) {
        return {};
    }
    QString error;
    const fs::path copied = typst::review::copyTo(path.toStdString(), folder, error);
    if (copied.empty()) {
        Q_EMIT message({}, error, true);
        return {};
    }
    window.services.library().refresh();
    Q_EMIT message({}, tr("Copied to the library: %1").arg(QString::fromStdString(copied.filename().string())), false);
    return qstr(copied);
}

bool TypstControl::enterReview() {
    TypstDocument* d = current();
    if (!d || d->compiledFile().empty()) {
        return false;
    }
    if (!currentCopy().empty()) {
        return true;  // (already)
    }
    refreshReviews();
    QString copy = reviewList.isEmpty() ? makeReviewCopy() : reviewList.front().toMap().value("path").toString();
    if (copy.isEmpty()) {
        return false;
    }
    const int source = window.tabs.currentIndex();
    Q_EMIT fileRequested(copy);
    // (next to the source's tab)
    const int at = window.tabs.indexOfFile(copy.toStdString());
    if (at >= 0 && source >= 0 && at != source + 1) {
        window.tabs.moveTab(at, at > source ? source + 1 : source);
    }
    return !currentCopy().empty();
}

bool TypstControl::showSource() {
    fs::path main;
    if (currentCopy(&main).empty()) {
        return false;
    }
    TypstDocument* d = current();
    const fs::path file = d ? d->ownFile() : main;
    Q_EMIT fileRequested(qstr(file));
    return true;
}

bool TypstControl::resolveReview(const QString& path) {
    const fs::path copy = fs::absolute(fs::path(path.toStdString())).lexically_normal();
    fs::path main;
    if (!typst::review::isCopy(copy, &main)) {
        return false;
    }
    // Its tab closes (the notes in it are saved before: they go to the bin with it)
    if (const int tab = window.tabs.indexOfFile(copy); tab >= 0) {
        DocumentSession* s = window.tabs.session(tab);
        if (s && s->isModified()) {
            s->save();
        }
        const bool wasCurrent = tab == window.tabs.currentIndex();
        window.tabs.closeTab(tab);
        if (wasCurrent) {
            if (const int source = window.tabs.indexOfFile(main); source >= 0) {
                window.tabs.setCurrentIndex(source);
            }
        }
    }
    frozen.erase(copy);
    releaseResolved();  // (one resolved before: to the bin now)
    resolved = typst::review::hold(copy);
    resolvedFolder = copy.parent_path();
    releaseTimer.start();
    refreshReviews();
    Q_EMIT resolvedReview(QString::fromStdString(copy.stem().string()), SystemApps::canTrash());
    return !resolved.empty();
}

bool TypstControl::restoreReview() {
    releaseTimer.stop();
    const bool back = typst::review::restore(resolved);
    resolved.clear();
    refreshReviews();
    return back;
}

void TypstControl::releaseResolved() {
    releaseTimer.stop();
    if (!resolvedFolder.empty()) {
        typst::review::release(resolvedFolder);
    }
    resolved.clear();
    resolvedFolder.clear();
}

}  // namespace xqt
