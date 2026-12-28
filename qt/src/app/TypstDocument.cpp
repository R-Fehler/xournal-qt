#include "TypstDocument.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QPointer>
#include <QThreadPool>
#include <QQuickItem>
#include <QTextCursor>
#include <QTextDocument>
#include <algorithm>
#include <atomic>

#include "session/DocumentSession.h"
#include "session/TextFile.h"
#include "typst/TextMap.h"
#include "typst/SourceEdit.h"
#include "typst/TypstHighlighter.h"
#include "typst/TypstPackages.h"
#include "shell/NetFetch.h"

namespace xqt {

namespace {
int pauseMs = 250;
constexpr int SLOW_MS = 1500;
/// Files of the document's folder that are watched for changes: more than a document of this kind uses
constexpr size_t MAX_WATCHED = 200;

quint64 nextNumber() {
    static std::atomic<quint64> last{0};
    return ++last;
}

struct Difference {
    qsizetype at = 0, removed = 0, added = 0;
};
/// The part in which two texts differ.
Difference difference(QStringView before, QStringView after) {
    const qsizetype most = std::min(before.size(), after.size());
    qsizetype front = 0;
    while (front < most && before[front] == after[front]) {
        ++front;
    }
    qsizetype back = 0;
    while (back < most - front && before[before.size() - 1 - back] == after[after.size() - 1 - back]) {
        ++back;
    }
    return {front, before.size() - front - back, after.size() - front - back};
}
}  // namespace

void TypstDocument::setPause(int ms) { pauseMs = ms; }

TypstDocument::TypstDocument(DocumentSession& session, typst::TypesetQueue& queue, QObject* parent):
        QObject(parent),
        shown(&session),
        queue(&queue),
        number(nextNumber()),
        text(QString::fromStdString(session.currentText())) {
    pause.setSingleShot(true);
    connect(&pause, &QTimer::timeout, this, &TypstDocument::ask);
    slowTimer.setSingleShot(true);
    slowTimer.setInterval(SLOW_MS);
    connect(&slowTimer, &QTimer::timeout, this, [this] {
        slowNow = true;
        Q_EMIT slowChanged();
    });
    spotTimer.setSingleShot(true);
    spotTimer.setInterval(30);  // (a held arrow key: not a search in the document for each step)
    connect(&spotTimer, &QTimer::timeout, this, &TypstDocument::updateSpot);
    typed.setSingleShot(true);
    filesChanged.setSingleShot(true);
    filesChanged.setInterval(300);
    connect(&filesChanged, &QTimer::timeout, this, &TypstDocument::refresh);
    connect(&files, &QFileSystemWatcher::fileChanged, this, [this] { filesChanged.start(); });
    connect(&files, &QFileSystemWatcher::directoryChanged, this, [this] { filesChanged.start(); });
    connect(&session, &DocumentSession::sourceTextChanged, this, &TypstDocument::textChanged);
    connect(&session, &DocumentSession::filePathChanged, this, [this] {
        Q_EMIT editableChanged();
        if (begun) {
            pause.start(pauseMs);  // (renamed or moved: other files are beside it now)
        }
    });
}

TypstDocument::~TypstDocument() {
    if (queue) {
        queue->stop(number);
    }
}

DocumentSession* TypstDocument::session() const { return shown; }

bool TypstDocument::editable() const { return shown && shown->isEditableText() && !locked && kept; }

void TypstDocument::setLocked(bool on) {
    if (locked != on) {
        locked = on;
        Q_EMIT editableChanged();
    }
}

void TypstDocument::attach(QQuickTextDocument* quick) {
    if (editor) {
        disconnect(editor, nullptr, this, nullptr);
        delete highlighter;
    }
    editor = quick ? quick->textDocument() : nullptr;
    if (!editor) {
        return;
    }
    // Only the lines in view are drawn (Qt's text field does this by itself for a long text it is given as its `text`;
    // this one comes into its document): else a key in 100 pages takes some 70 ms
    if (auto* field = qobject_cast<QQuickItem*>(quick->parent())) {
        field->setFlag(QQuickItem::ItemObservesViewport, true);
    }
    following = true;
    {
        // (without a step to undo)
        editor->setUndoRedoEnabled(false);
        QTextCursor all(editor);
        all.select(QTextCursor::Document);
        all.insertText(text);
        editor->setUndoRedoEnabled(true);
    }
    // A text with characters the editor cannot keep as they are (U+2029) is not written to
    if (const bool as = typst::edit::textOf(*editor) == text; as != kept) {
        kept = as;
        Q_EMIT editableChanged();
    }
    highlighter = new typst::TypstHighlighter(editor);
    highlighter->setDiagnostics(found);
    following = false;
    connect(editor, &QTextDocument::undoAvailable, this, &TypstDocument::undoRedoChanged);
    connect(editor, &QTextDocument::redoAvailable, this, &TypstDocument::undoRedoChanged);
    connect(editor, &QTextDocument::contentsChanged, this, [this] {
        // (also told when only the colours changed: setSourceText does nothing then)
        if (!following && kept && shown && editor) {
            following = true;
            shown->setSourceText(typst::edit::textOf(*editor).toStdString());
            following = false;
        }
    });
}

void TypstDocument::undo() {
    if (canUndo()) {
        QTextCursor c(editor);
        editor->undo(&c);
        typed.stop();
        Q_EMIT cursorRequested(c.position());
        setCursor(c.position(), true);
    }
}

void TypstDocument::redo() {
    if (canRedo()) {
        QTextCursor c(editor);
        editor->redo(&c);
        typed.stop();
        Q_EMIT cursorRequested(c.position());
        setCursor(c.position(), true);
    }
}

void TypstDocument::textChanged() {
    if (!shown) {
        return;
    }
    const QString now = QString::fromStdString(shown->currentText());
    const Difference d = difference(text, now);
    if (d.removed == 0 && d.added == 0) {
        return;
    }
    changes.push_back({asked, d.at, d.removed, d.added});
    if (editor && !following) {
        // Changed elsewhere (read again from the file, recovered): one step of the editor's undo history
        following = true;
        QTextCursor c(editor);
        c.setPosition(static_cast<int>(d.at));
        c.setPosition(static_cast<int>(d.at + d.removed), QTextCursor::KeepAnchor);
        c.insertText(now.mid(d.at, d.added));
        following = false;
    }
    text = now;
    Q_EMIT edited();
    // The cursor moves with it (told before or after): the pages stay
    typed.start(0);
    if (spotTimer.isActive()) {
        followSpot = false;
    }
    if (begun) {
        pause.start(pauseMs);
    }
}

void TypstDocument::begin() {
    if (!begun) {
        begun = true;
        ask();
    }
}

void TypstDocument::refresh() {
    begun = true;
    pause.stop();
    ask();
}

void TypstDocument::ask() {
    if (!shown || !queue || !shown->textFile()) {
        return;
    }
    // Another tab makes the pages of this document: it is asked, and its result taken
    if (TypstDocument* leader = leaderOf ? leaderOf(*this) : nullptr; leader && leader != this) {
        if (leader->last && !leader->pending() && answered == 0 && adopt(*leader->last)) {
            return;  // (the pages there are, at once: they have this text, as it was not open before)
        }
        if (!leader->begun) {
            leader->begin();
        } else if (!leader->pending()) {
            leader->soon();  // (a change of this text already asked it: TypstControl, `edited`)
        }
        return;
    }
    typst::TypesetQueue::Job job;
    job.document = number;
    job.number = ++asked;
    const fs::path own = ownFile();
    job.request.text = text;
    job.request.file = own;
    if (openTexts) {
        job.request.overlays = openTexts(*this);
    }
    if (!mainFile.empty() && mainFile != own) {
        // (a part of another document: that one is made, with this text in it, and the places are this file's)
        job.request.file = mainFile;
        job.request.text = textOfFile ? textOfFile(mainFile) : QString();
        job.request.current = QString::fromStdString(own.lexically_relative(mainFile.parent_path()).generic_string());
        job.request.currentText = text;
        job.request.overlays.emplace_back(own, text);
    }
    job.pdf = shown->nextTypesetPdf();
    setWorking(true);
    queue->start(std::move(job));
}

void TypstDocument::setWorking(bool on) {
    if (on && !slowTimer.isActive() && !slowNow) {
        slowTimer.start();
    } else if (!on) {
        slowTimer.stop();
        if (slowNow) {
            slowNow = false;
            Q_EMIT slowChanged();
        }
    }
    if (workingNow != on) {
        workingNow = on;
        Q_EMIT workingChanged();
    }
}

void TypstDocument::stop() {
    pause.stop();
    if (workingNow && queue && !queue->stop(number)) {
        // (it only waited for another document's: no answer comes)
        answered = asked;
        setWorking(false);
        setResult(QStringLiteral("stopped"), tr("Stopped."), {});
    }
}

// --- writing help ----------------------------------------------------------------------------------------------------

namespace {
/// How long one question may take (an answer that comes later is of no use while typing)
constexpr int HELP_LIMIT_MS = 2000;

QString kindName(typst::Suggestion::Kind k) {
    switch (k) {
        case typst::Suggestion::Syntax: return QStringLiteral("syntax");
        case typst::Suggestion::Function: return QStringLiteral("function");
        case typst::Suggestion::Type: return QStringLiteral("type");
        case typst::Suggestion::Parameter: return QStringLiteral("parameter");
        case typst::Suggestion::Constant: return QStringLiteral("constant");
        case typst::Suggestion::Path: return QStringLiteral("path");
        case typst::Suggestion::Package: return QStringLiteral("package");
        case typst::Suggestion::Label: return QStringLiteral("label");
        case typst::Suggestion::Font: return QStringLiteral("font");
        case typst::Suggestion::Symbol: return QStringLiteral("symbol");
    }
    return {};
}
}  // namespace

template <class Work, class Deliver>
void TypstDocument::help(quint64 TypstDocument::*counter, Work work, Deliver deliver) {
    const quint64 number = ++(this->*counter);
    QPointer<TypstDocument> me(this);
    QThreadPool::globalInstance()->start([me, number, counter, work = std::move(work), deliver = std::move(deliver)] {
        auto answer = work();
        QMetaObject::invokeMethod(
                QCoreApplication::instance(),
                [me, number, counter, deliver, answer = std::move(answer)] {
                    if (me && me->*counter == number) {
                        deliver(*me, answer);
                    }
                },
                Qt::QueuedConnection);
    });
}

void TypstDocument::suggest(int position, bool asked) {
    if (!document) {
        Q_EMIT suggested(position, -1, {});
        return;
    }
    // A call whose bracket is not closed yet (it is being written): asked as if it were, for its parameters
    QString now = text;
    const qsizetype lineStart = now.lastIndexOf(u'\n', std::max(0, position - 1)) + 1;
    const QStringView line = QStringView(now).mid(lineStart, std::max<qsizetype>(0, position - lineStart));
    if (line.count(u'(') > line.count(u')')) {
        now.insert(std::clamp<qsizetype>(position, 0, now.size()), u')');
    }
    help(&TypstDocument::suggestAsked,
         [doc = document, now = std::move(now), position, asked] {
             return doc->suggest(now, position, asked, HELP_LIMIT_MS);
         },
         [position](TypstDocument& d, const typst::Suggestions& found) {
             QVariantList items;
             items.reserve(static_cast<qsizetype>(found.items.size()));
             for (const typst::Suggestion& s: found.items) {
                 items.push_back(QVariantMap{{"label", s.label},
                                             {"apply", s.apply},
                                             {"detail", s.detail},
                                             {"kind", kindName(s.kind)}});
             }
             Q_EMIT d.suggested(position, static_cast<int>(found.from), items);
         });
}

void TypstDocument::stopSuggesting() { ++suggestAsked; }

void TypstDocument::describe(int position) {
    if (!document) {
        return;
    }
    help(&TypstDocument::describeAsked,
         [doc = document, now = text, position] { return doc->describe(now, position, HELP_LIMIT_MS); },
         [position](TypstDocument& d, const std::optional<typst::Description>& found) {
             Q_EMIT d.described(position, found ? found->text : QString(), found && found->code);
         });
}

void TypstDocument::goToDefinition(int position) {
    if (!document) {
        Q_EMIT definitionNotFound();
        return;
    }
    help(&TypstDocument::definitionAsked,
         [doc = document, now = text, position] { return doc->definition(now, position, HELP_LIMIT_MS); },
         [](TypstDocument& d, const std::optional<typst::Definition>& found) {
             if (!found) {
                 Q_EMIT d.definitionNotFound();
                 return;
             }
             if (found->file == d.currentName()) {
                 if (found->start >= 0) {
                     Q_EMIT d.selectionRequested(static_cast<int>(found->start), static_cast<int>(found->end));
                 }
                 return;
             }
             // Another file: its line (from its text as it is open, or on the disk)
             const QString name = found->file.isEmpty()
                                          ? QString::fromStdString(d.compiledFile().filename().string())
                                          : found->file;
             int line = 0;
             if (found->startByte >= 0 && d.textOfFile) {
                 const QByteArray there = d.textOfFile((d.folder() / name.toStdString()).lexically_normal()).toUtf8();
                 line = 1 + static_cast<int>(there.left(found->startByte).count('\n'));
             }
             Q_EMIT d.placeInOtherFile(name, line, true);
         });
}

bool TypstDocument::adopt(const typst::TypesetQueue::Done& done) {
    if (!shown) {
        return false;
    }
    typst::TypesetQueue::Done mine = done;
    mine.document = number;
    mine.number = ++asked;
    if (!done.pdf.empty()) {
        // (each tab removes its PDF when the next one comes: this one gets a copy of its own)
        std::error_code ec;
        mine.pdf = shown->nextTypesetPdf();
        if (!fs::copy_file(done.pdf, mine.pdf, fs::copy_options::overwrite_existing, ec)) {
            --asked;
            return false;
        }
    }
    const QString current = currentName();
    const QString mainName = QString::fromStdString(compiledFile().filename().string());
    if (done.result.document) {
        mine.result.document = done.result.document->forFile(current, text);
    }
    mine.result.diagnostics = typst::diagnosticsFor(done.result.diagnostics, current, text, mainName);
    take(mine);
    return true;
}

QString TypstDocument::currentName() const {
    const fs::path own = ownFile();
    const fs::path compiled = compiledFile();
    return own == compiled ? QString() : QString::fromStdString(own.lexically_relative(compiled.parent_path()).generic_string());
}

void TypstDocument::take(const typst::TypesetQueue::Done& done) {
    if (done.result.status == typst::Status::Ok) {
        last = done;
        last->result.pdf.clear();
    }
    answered = done.number;
    const bool newest = done.number == asked;
    if (newest) {
        setWorking(false);
    } else {
        slowTimer.start();  // (the next one runs now)
        if (slowNow) {
            slowNow = false;
            Q_EMIT slowChanged();
        }
    }
    const auto& result = done.result;
    if (!done.why.isEmpty()) {
        setResult(QStringLiteral("missing"), done.why, {});
        return;
    }
    if (newest && (result.status == typst::Status::Ok || result.status == typst::Status::Errors ||
                   result.status == typst::Status::Failed)) {
        setMissing(result.missingPackages);
    }
    switch (result.status) {
        case typst::Status::Ok:
            show(done);
            break;
        case typst::Status::Errors:
        case typst::Status::Failed:
            watch(result.files);
            setResult(QStringLiteral("errors"), {}, result.diagnostics);
            break;
        case typst::Status::TimedOut:
            setResult(QStringLiteral("stopped"),
                      tr("Stopped: it took longer than %1 seconds.").arg(typst::TypesetQueue::LIMIT_MS / 1000), {});
            break;
        case typst::Status::OutOfMemory:
            setResult(QStringLiteral("stopped"), tr("Stopped: it needs too much memory."), {});
            break;
        case typst::Status::Cancelled:
            if (newest) {
                setResult(QStringLiteral("stopped"), tr("Stopped."), {});
            }
            break;
    }
    if (newest && !pause.isActive()) {
        Q_EMIT settled();
    }
}

// --- packages ---------------------------------------------------------------------------------------------------------

namespace {
/// An archive bigger than this is no package (the largest of Typst Universe are a few MB).
constexpr qint64 MAX_ARCHIVE = 64LL << 20;
constexpr int DOWNLOAD_TIMEOUT_MS = 60000;
}  // namespace

QString TypstDocument::localPackageFolder() const { return typst::localPackageFolder(); }

// --- a part of another document --------------------------------------------------------------------------------------

fs::path TypstDocument::ownFile() const {
    if (!shown || !shown->textFile()) {
        return {};
    }
    std::error_code ec;
    return fs::absolute(shown->textFile()->path(), ec).lexically_normal();
}

QString TypstDocument::mainName() const {
    if (mainFile.empty()) {
        return {};
    }
    const fs::path own = ownFile();
    // (as it is seen from this file's folder: "../main.typ" is clearer than an absolute path)
    return QString::fromStdString(mainFile.lexically_relative(own.parent_path()).generic_string());
}

void TypstDocument::setMain(const fs::path& main) {
    const fs::path m = main == ownFile() || alone ? fs::path() : main.lexically_normal();
    if (m == mainFile) {
        return;
    }
    mainFile = m;
    Q_EMIT mainChanged();
    soon();
}

void TypstDocument::compileAlone() {
    alone = true;
    setMain({});
}

void TypstDocument::soon() {
    if (begun) {
        pause.start(pauseMs);
    }
}
QString TypstDocument::downloadedPackageFolder() const { return typst::downloadedPackageFolder(); }

void TypstDocument::setPackageState(const QString& state, const QString& message) {
    packageState = state;
    packageMessage = message;
    Q_EMIT packagesChanged();
}

void TypstDocument::setMissing(const std::vector<QString>& missing) {
    if (packageState == QLatin1String("downloading")) {
        return;  // (the pages are made again when they are all there)
    }
    QStringList d, o;
    for (const QString& spec: missing) {
        (typst::packageUrl(spec).isValid() ? d : o) << spec;
    }
    if (d == downloadable && o == others) {
        return;
    }
    downloadable = d;
    others = o;
    Q_EMIT packageListChanged();
    const QStringList all = d + o;
    if (all.isEmpty()) {
        dismissed.clear();
        setPackageState({});
    } else if (all == dismissed) {
        setPackageState({});
    } else {
        setPackageState(QStringLiteral("asking"));
    }
}

void TypstDocument::dismissPackages() {
    dismissed = downloadable + others;
    setPackageState({});
}

void TypstDocument::downloadPackages() {
    if (downloadable.isEmpty() || packageState == QLatin1String("downloading")) {
        return;
    }
    downloads.clear();
    for (const QString& spec: downloadable) {
        downloads.push_back({spec, {typst::packageUrl(spec)}, {}});
    }
    packageDone = 0;
    packageTotal = static_cast<int>(downloads.size());
    setPackageState(QStringLiteral("downloading"));
    downloadNext();
}

bool TypstDocument::downloadFromRepository(const QString& spec, const QString& repository) {
    if (packageState == QLatin1String("downloading") || !others.contains(spec)) {
        return false;
    }
    const QList<QUrl> urls = typst::repositoryArchives(repository, spec);
    if (urls.isEmpty()) {
        setPackageState(QStringLiteral("failed"),
                        tr("%1 is not the address of a repository (like https://github.com/owner/name).").arg(repository));
        return false;
    }
    downloads = {{spec, urls, repository.trimmed()}};
    packageDone = 0;
    packageTotal = 1;
    setPackageState(QStringLiteral("downloading"));
    downloadNext();
    return true;
}

QString TypstDocument::rememberedRepository(const QString& spec) const { return typst::rememberedRepository(spec); }

void TypstDocument::downloadNext() {
    if (downloads.empty()) {
        // (the next result says what is still missing: perhaps what these need in turn)
        downloadable.clear();
        others.clear();
        dismissed.clear();
        Q_EMIT packageListChanged();
        setPackageState({});
        refresh();
        return;
    }
    Download& job = downloads.front();
    const QUrl url = job.urls.takeFirst();
    QPointer<TypstDocument> self(this);
    const auto failed = [self](const QString& message) {
        self->downloads.clear();
        self->setPackageState(QStringLiteral("failed"), message);
    };
    NetFetch::instance().get(url, DOWNLOAD_TIMEOUT_MS, MAX_ARCHIVE, [self, failed](const NetFetch::Reply& r) {
        if (!self || self->downloads.empty()) {
            return;
        }
        const Download job = self->downloads.front();
        if (!r.error.isEmpty()) {
            if (r.status == 404 && !job.urls.isEmpty()) {
                self->downloadNext();  // (the tag has the other form)
                return;
            }
            failed(job.repository.isEmpty() ? tr("%1 could not be downloaded: %2").arg(job.spec, r.error)
                                            : tr("%1 could not be downloaded from %2: %3")
                                                      .arg(job.spec, r.url.toString(), r.error));
            return;
        }
        // (unpacking writes many files: not on the window's thread)
        QThreadPool::globalInstance()->start([self, failed, job, body = r.body] {
            QString error;
            const bool ok = typst::installPackage(job.spec, body, !job.repository.isEmpty(), &error);
            QMetaObject::invokeMethod(qApp, [self, failed, job, ok, error] {
                if (!self) {
                    return;
                }
                if (!ok) {
                    failed(tr("%1 could not be unpacked: %2").arg(job.spec, error));
                    return;
                }
                if (!job.repository.isEmpty()) {
                    typst::rememberRepository(job.spec, job.repository);
                }
                if (!self->downloads.empty()) {
                    self->downloads.erase(self->downloads.begin());
                }
                ++self->packageDone;
                Q_EMIT self->packagesChanged();
                self->downloadNext();
            });
        });
    });
}

void TypstDocument::show(const typst::TypesetQueue::Done& done) {
    if (!shown) {
        return;
    }
    std::vector<DocumentSession::TypesetPage> pages;
    pages.reserve(done.result.pages.size());
    for (const typst::Page& p: done.result.pages) {
        pages.push_back({p.width, p.height, p.hash});
    }
    const bool followed = spot && visible(*spot);
    std::string error;
    if (!shown->setTypesetPages(done.pdf, pages, error)) {
        setResult(QStringLiteral("errors"), {},
                  {{true, tr("The pages cannot be shown: %1").arg(QString::fromStdString(error))}});
        return;
    }
    const bool first = !document;
    document = done.result.document;
    shownText = done.number;
    // (what was changed before this text was asked for is in it)
    std::erase_if(changes, [&](const Change& c) { return c.before < done.number; });
    watch(done.result.files);
    setResult(QStringLiteral("ok"), {}, done.result.diagnostics);
    if (followed && !followSpot && !frozenPages) {
        // (seen before: the pages only move if the new ones have taken it out of view, not to put it in the middle)
        const auto now = document->pageOf(toShown(cursor));
        followSpot = now && !visible(*now);
    }
    updateSpot();
    if (first) {
        Q_EMIT firstPages();
    }
    Q_EMIT pagesUpdated();
}

void TypstDocument::setResult(const QString& state, const QString& message,
                              std::vector<typst::Diagnostic> diagnostics) {
    std::stable_sort(diagnostics.begin(), diagnostics.end(),
                     [](const typst::Diagnostic& a, const typst::Diagnostic& b) { return a.error && !b.error; });
    // Their places are in the text that was asked for: where they are now
    for (typst::Diagnostic& d: diagnostics) {
        if (d.start < 0 || !d.file.isEmpty()) {
            continue;
        }
        for (const Change& c: changes) {
            if (c.before < answered) {
                continue;
            }
            for (qsizetype* p: {&d.start, &d.end}) {
                *p = *p >= c.at + c.removed ? *p + c.added - c.removed : std::min(*p, c.at + c.added);
            }
        }
    }
    stateName = state;
    stateMessage = message;
    staleNow = state != QLatin1String("ok") && document;
    found = std::move(diagnostics);
    errors = static_cast<int>(
            std::count_if(found.begin(), found.end(), [](const typst::Diagnostic& d) { return d.error; }));
    if (highlighter) {
        const bool was = std::exchange(following, true);
        highlighter->setDiagnostics(found);
        following = was;
    }
    Q_EMIT resultChanged();
}

QVariantList TypstDocument::diagnostics() const {
    QVariantList list;
    for (const typst::Diagnostic& d: found) {
        list.append(QVariantMap{{"error", d.error},
                                {"message", d.message},
                                {"hints", d.hints},
                                {"file", d.file},
                                {"line", d.line},
                                {"column", d.column}});
    }
    return list;
}

QHash<int, int> TypstDocument::markedLines() const {
    return highlighter ? highlighter->markedLines() : QHash<int, int>();
}

bool TypstDocument::goToDiagnostic(int index) {
    if (index < 0 || index >= static_cast<int>(found.size())) {
        return false;
    }
    const typst::Diagnostic& d = found[static_cast<size_t>(index)];
    if (!d.file.isEmpty()) {
        Q_EMIT placeInOtherFile(d.file, d.line, true);
        return true;
    }
    if (d.start < 0) {
        return false;
    }
    const int at = highlighter ? highlighter->positionOf(index) : -1;
    Q_EMIT cursorRequested(at >= 0 ? at : static_cast<int>(d.start));
    return true;
}

void TypstDocument::goToLine(int line) {
    qsizetype at = 0;
    for (int i = 1; i < line; ++i) {
        const qsizetype end = text.indexOf(u'\n', at);
        if (end < 0) {
            break;
        }
        at = end + 1;
    }
    followSpot = true;  // (the pages go there, also when they are still to come)
    Q_EMIT cursorRequested(static_cast<int>(at));
}

// --- places ------------------------------------------------------------------------------

qsizetype TypstDocument::toNow(qsizetype p) const {
    for (const Change& c: changes) {
        p = p >= c.at + c.removed ? p + c.added - c.removed : std::min(p, c.at + c.added);
    }
    return std::clamp<qsizetype>(p, 0, text.size());
}

qsizetype TypstDocument::toShown(qsizetype p) const {
    for (auto c = changes.rbegin(); c != changes.rend(); ++c) {
        p = p >= c->at + c->added ? p + c->removed - c->added : std::min(p, c->at + c->removed);
    }
    return std::max<qsizetype>(p, 0);
}

bool TypstDocument::goToSource(int page, const QPointF& at) {
    if (frozenReady()) {
        return frozenSource(page, at);
    }
    const auto place = document ? document->sourceAt(page, at) : std::nullopt;
    if (!place) {
        return false;
    }
    if (!place->file.isEmpty()) {
        // (it is opened there: the pages of a document lead into all of its files)
        Q_EMIT placeInOtherFile(place->file, static_cast<int>(place->position), true);
        return true;
    }
    Q_EMIT cursorRequested(static_cast<int>(toNow(place->position)));
    return true;
}

void TypstDocument::setCursor(int position, bool follow) {
    cursor = position;
    // (typing: show() follows if the pages showed the place)
    followSpot = !typed.isActive() && (followSpot || follow);
    spotTimer.start();
}

bool TypstDocument::showInPages() {
    followSpot = true;
    updateSpot();
    return spot.has_value();
}

bool TypstDocument::visible(const typst::PagePlace& place) const {
    if (frozenPages) {
        return frozenPages->visible && frozenPages->visible(place.page, place.box);
    }
    return placeVisible && placeVisible(place.page, place.box);
}

// --- review: frozen pages ----------------------------------------------------------------------------------------------

void TypstDocument::setFrozen(std::shared_ptr<Frozen> frozen) {
    if (frozen == frozenPages) {
        return;
    }
    frozenPages = std::move(frozen);
    updateSpot();
}

std::shared_ptr<const typst::Typeset> TypstDocument::frozenFor(const Frozen& f, const QString& name, QString* old) {
    const Frozen* frozenPages = &f;
    if (!frozenPages->pages) {
        return nullptr;
    }
    const auto text = frozenPages->sources.find(name);
    if (text == frozenPages->sources.end()) {
        return nullptr;  // (a file the copy was not made of)
    }
    if (old) {
        *old = text->second;
    }
    if (name.isEmpty()) {
        return frozenPages->pages;
    }
    auto& kept = frozenPages->files[name];
    if (!kept) {
        kept = frozenPages->pages->forFile(name, text->second);
    }
    return kept;
}

QString TypstDocument::textNow(const QString& name) const {
    if (name == currentName()) {
        return text;
    }
    const fs::path file =
            (folder() / (name.isEmpty() ? compiledFile().filename() : fs::path(name.toStdString()))).lexically_normal();
    return textOfFile ? textOfFile(file) : QString();
}

std::optional<std::pair<QString, qsizetype>> TypstDocument::sourcePlace(const Frozen* frozen, int page,
                                                                         QPointF at) const {
    if (frozen) {
        QString old;
        const auto pages = frozenFor(*frozen, {}, &old);
        const auto place = pages ? pages->sourceAt(page, at) : std::nullopt;
        if (!place) {
            return std::nullopt;
        }
        qsizetype position = place->position;
        if (!place->file.isEmpty()) {
            const auto file = frozenFor(*frozen, place->file, &old);
            const auto there = file ? file->sourceAt(page, at) : std::nullopt;
            if (!there || !there->file.isEmpty()) {
                return std::nullopt;
            }
            position = there->position;
        }
        return std::pair{place->file, typst::TextMap(old, textNow(place->file)).toAfter(position)};
    }
    const auto place = document ? document->sourceAt(page, at) : std::nullopt;
    if (!place) {
        return std::nullopt;
    }
    if (place->file.isEmpty()) {
        return std::pair{currentName(), toNow(place->position)};
    }
    // (another file: its own places)
    const auto file = document->forFile(place->file, textNow(place->file));
    const auto there = file ? file->sourceAt(page, at) : std::nullopt;
    if (!there || !there->file.isEmpty()) {
        return std::nullopt;
    }
    return std::pair{place->file, there->position};
}

std::optional<typst::PagePlace> TypstDocument::pagePlace(const Frozen* frozen, const QString& file,
                                                         qsizetype position) const {
    if (frozen) {
        QString old;
        const auto pages = frozenFor(*frozen, file, &old);
        return pages ? pages->pageOf(typst::TextMap(old, textNow(file)).toBefore(position)) : std::nullopt;
    }
    if (!document) {
        return std::nullopt;
    }
    if (file == currentName()) {
        return document->pageOf(toShown(position));
    }
    const auto other = document->forFile(file, textNow(file));
    return other ? other->pageOf(position) : std::nullopt;
}

std::optional<typst::PagePlace> TypstDocument::frozenSpot() const {
    QString old;
    const auto pages = frozenFor(currentName(), &old);
    if (!pages) {
        return std::nullopt;
    }
    return pages->pageOf(typst::TextMap(old, text).toBefore(cursor));
}

bool TypstDocument::frozenSource(int page, const QPointF& at) {
    const auto pages = frozenFor({}, nullptr);
    auto place = pages ? pages->sourceAt(page, at) : std::nullopt;
    if (!place) {
        return false;
    }
    QString old;
    qsizetype position = place->position;
    if (!place->file.isEmpty()) {
        // (in another file: its line; its own places say where in it)
        const auto file = frozenFor(place->file, &old);
        const auto there = file ? file->sourceAt(page, at) : std::nullopt;
        if (!there || !there->file.isEmpty()) {
            return false;
        }
        position = there->position;
    } else {
        frozenFor({}, &old);
    }
    const QString name = place->file;
    if (name == currentName()) {
        Q_EMIT cursorRequested(static_cast<int>(typst::TextMap(old, text).toAfter(position)));
        return true;
    }
    // Another file: its line now
    const QString now = textOfFile ? textOfFile((folder() / fs::path(name.isEmpty() ? compiledFile().filename()
                                                                                    : fs::path(name.toStdString())))
                                                    .lexically_normal())
                                   : QString();
    const qsizetype p = typst::TextMap(old, now).toAfter(position);
    Q_EMIT placeInOtherFile(name.isEmpty() ? QString::fromStdString(compiledFile().filename().string()) : name,
                            static_cast<int>(QStringView(now).left(p).count(u'\n')) + 1, true);
    return true;
}

void TypstDocument::updateSpot() {
    spotTimer.stop();
    spot = frozenPages ? frozenSpot() : document ? document->pageOf(toShown(cursor)) : std::nullopt;
    if (frozenPages && !spot) {
        followSpot = false;
    }
    if (document && !spot) {
        followSpot = false;  // (nowhere on the pages: nothing to wait for)
    }
    DocumentSession* scrolled = frozenPages ? frozenPages->session.data() : shown.data();
    if (followSpot && spot && scrolled) {
        followSpot = false;
        // (a picture or a table is bigger than the view may be: its beginning)
        QRectF to = spot->box;
        to.setHeight(std::min(to.height(), 120.0));
        if (spot->exact && to.width() > 200) {
            to = QRectF(to.x() + spot->caret - 40, to.y(), 80, to.height());
        }
        Q_EMIT scrolled->scrollToRectRequested(static_cast<qulonglong>(spot->page), to.adjusted(-10, -20, 10, 20));
    }
    Q_EMIT spotChanged();
}

// --- the files it reads ----------------------------------------------------------------------------------------------

void TypstDocument::watch(const std::vector<QString>& wanted) {
    lastFiles = wanted;
    // A file that is not there (yet): its folder tells when it comes
    QStringList paths;
    for (const QString& f: wanted) {
        const QFileInfo info(f);
        const QString path = info.exists() ? f : info.absolutePath();
        if (!paths.contains(path) && QFileInfo::exists(path) && paths.size() < static_cast<qsizetype>(MAX_WATCHED)) {
            paths << path;
        }
    }
    const QStringList before = files.files() + files.directories();
    for (const QString& p: before) {
        if (!paths.contains(p)) {
            files.removePath(p);
        }
    }
    for (const QString& p: paths) {
        if (!before.contains(p)) {
            files.addPath(p);
        }
    }
}

}  // namespace xqt
