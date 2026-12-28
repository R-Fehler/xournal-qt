#include "TypstControl.h"

#include <QFileInfo>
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
#include "shell/TabManager.h"
#include "typst/RustTypesetter.h"
#include "typst/SourceEdit.h"

#include "AppServices.h"
#include "CanvasView.h"

namespace xqt {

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
                if (TypstDocument* d = documents->byId(done->document)) {
                    d->take(*done);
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
}

TypstControl::~TypstControl() {
    documents.reset();  // (each ends its work)
    queue.reset();
}

TypstDocument* TypstControl::current() const { return documents->of(window.session()); }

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
    if (now != shown) {
        shown = now;
        Q_EMIT currentChanged();
    }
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
    const fs::path path = from.session()->textFile()->path().parent_path() / fs::path(file.toStdString());
    if (!open || !DocumentFiles::isTypstFile(path)) {
        Q_EMIT message({}, line > 0 ? tr("This is in %1, line %2").arg(file).arg(line) : tr("This is in %1").arg(file),
                       false);
        return;
    }
    Q_EMIT fileRequested(qstr(path));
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
    }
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
