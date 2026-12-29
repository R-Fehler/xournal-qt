#include "SourceControl.h"

#include <algorithm>
#include <cctype>
#include <string>

#include <QKeyEvent>

#include "canvas/CanvasView.h"
#include "editor/SourceCode.h"
#include "session/DocumentSession.h"
#include "session/TextFile.h"
#include "shell/TabManager.h"
#include "undo/GroupUndoAction.h"

#include "MarkdownEditor.h"
#include "MarkdownFile.h"
#include "MarkdownSession.h"

namespace xqt {

namespace {
/// The pages follow after this (ms); a longer text later, as its pages take longer. Above MOST letters only when they
/// are needed (layPages).
constexpr int SOON = 150, LATER = 700;
constexpr qsizetype LONG = 50'000, MOST = 300'000;

/// What a plain text file is written in: prose, or code by the name of its file
std::unique_ptr<SourceLanguage> languageOf(const fs::path& file) {
    std::string name = file.extension().string();
    name = name.empty() ? file.filename().string() : name.substr(1);
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return std::tolower(c); });
    for (const char* prose: {"txt", "text", "log", "readme", "license", "copying", "authors", "todo"}) {
        if (name == prose) {
            return std::make_unique<SourceLanguage>();
        }
    }
    return std::make_unique<CodeLanguage>(QString::fromStdString(name), true);
}
size_t bytesTo(const QString& text, int position) { return static_cast<size_t>(text.left(position).toUtf8().size()); }
int positionAt(const std::string& text, size_t bytes) {
    return static_cast<int>(QString::fromUtf8(text.data(), static_cast<qsizetype>(std::min(bytes, text.size()))).size());
}
/// SourceControl::leaveKeysToWindow
class ReadOnlyKeys final: public QObject {
public:
    explicit ReadOnlyKeys(QObject* field): QObject(field) { field->installEventFilter(this); }
    bool eventFilter(QObject* field, QEvent* event) override {
        if (event->type() != QEvent::ShortcutOverride || !field->property("readOnly").toBool()) {
            return false;
        }
        const auto* key = static_cast<QKeyEvent*>(event);
        QVariant takes = key->matches(QKeySequence::Copy) || key->matches(QKeySequence::SelectAll);
        if (!takes.toBool()) {
            QMetaObject::invokeMethod(field, "takesKey", Q_RETURN_ARG(QVariant, takes), Q_ARG(QVariant, key->key()),
                                      Q_ARG(QVariant, static_cast<int>(key->modifiers())));
        }
        event->setAccepted(takes.toBool());
        return true;
    }
};
}  // namespace

// --- one text ----------------------------------------------------------------------------------------------------------

TextSource::TextSource(DocumentSession& session, std::unique_ptr<SourceDocument> document):
        shown(&session), source(std::move(document)) {
    soon.setSingleShot(true);
    connect(&soon, &QTimer::timeout, this, &TextSource::write);
    connect(&session, &DocumentSession::sourceTextChanged, this, [this] {
        if (const qsizetype length = source->currentText().size(); length <= MOST) {
            soon.start(length > LONG ? LATER : SOON);
        }
    });
}

TextSource::~TextSource() {
    if (shown) {
        finish();
    }
}

void TextSource::write() {
    soon.stop();
    if (!shown) {
        return;
    }
    const std::string text = shown->currentText();
    if (!pages) {
        pages = std::make_unique<MarkdownSession>(*shown);
        if (shown->textFile()->kind() == TextFile::Kind::Plain) {
            steps = std::make_unique<GroupUndoAction>();
            pages->recordInto(steps.get());
        }
        pages->begin(0, MarkdownFile::style(*shown));
    }
    if (pages->text() != text) {
        pages->update(text);
    }
    Q_EMIT pagesLaid();
}

void TextSource::finish() {
    soon.stop();
    if (pages) {
        pages->finish();
        pages.reset();
        steps.reset();
    }
}

void TextSource::layPages() {
    write();
    finish();  // (pages that are empty now go)
}

void TextSource::end() {
    if (shown) {
        layPages();
        disconnect(shown, nullptr, this, nullptr);
        disconnect(shown, nullptr, source.get(), nullptr);
        shown = nullptr;
    }
}

// --- the list ----------------------------------------------------------------------------------------------------------

int SourceDocuments::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(list.size());
}
QVariant SourceDocuments::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() >= rowCount() || role != Qt::UserRole) {
        return {};
    }
    return QVariant::fromValue<QObject*>(list[static_cast<size_t>(index.row())]->document());
}
QHash<int, QByteArray> SourceDocuments::roleNames() const { return {{Qt::UserRole, "document"}}; }

TextSource* SourceDocuments::of(const DocumentSession* session) const {
    const auto it = std::find_if(list.begin(), list.end(), [&](const auto& s) { return s->session() == session; });
    return session && it != list.end() ? it->get() : nullptr;
}

TextSource* SourceDocuments::add(std::unique_ptr<TextSource> source) {
    beginInsertRows({}, rowCount(), rowCount());
    list.push_back(std::move(source));
    endInsertRows();
    return list.back().get();
}

void SourceDocuments::keepOnly(const std::vector<const DocumentSession*>& sessions) {
    for (int row = rowCount() - 1; row >= 0; --row) {
        const auto at = list.begin() + row;
        if (std::find(sessions.begin(), sessions.end(), (*at)->session()) != sessions.end()) {
            continue;
        }
        (*at)->end();  // (its session goes right after)
        beginRemoveRows({}, row, row);
        TextSource* gone = at->release();
        list.erase(at);
        endRemoveRows();
        gone->deleteLater();  // (once the editor that shows it is gone)
    }
}

// --- the window --------------------------------------------------------------------------------------------------------

SourceControl::SourceControl(const WindowContext& window, QObject* parent):
        QObject(parent), window(window), beside(nullptr) {
    connect(&this->window.tabs, &TabManager::countChanged, this, &SourceControl::tabsChanged);
    placeSoon.setSingleShot(true);
    placeSoon.setInterval(120);
    connect(&placeSoon, &QTimer::timeout, this, &SourceControl::showPlace);
}

SourceControl::~SourceControl() = default;

SourceDocument* SourceControl::current() const {
    const TextSource* s = documents.of(window.session());
    return s ? s->document() : nullptr;
}

void SourceControl::add(DocumentSession& session) {
    const bool markdown = session.textFile()->kind() == TextFile::Kind::Markdown;
    std::unique_ptr<SourceDocument> d;
    if (markdown) {
        d = std::make_unique<MarkdownSource>(session, nullptr);
    } else {
        d = std::make_unique<SourceDocument>(session, languageOf(session.textFile()->path()), nullptr);
    }
    d->setLocked(lockedNow);
    connect(d.get(), &SourceDocument::undoRedoChanged, this, &SourceControl::undoRedoChanged);
    connect(d.get(), &SourceDocument::jumped, this, [this, d = d.get()](int from) { Q_EMIT jumped(d, from); });
    if (markdown) {
        connect(d.get(), &SourceDocument::cursorMoved, this, [this, d = d.get()](bool follow) {
            if (follow && d == current()) {
                placeSoon.start();
            }
        });
    }
    TextSource* added = documents.add(std::make_unique<TextSource>(session, std::move(d)));
    connect(added, &TextSource::pagesLaid, this, [this, added] {
        if (added->document() == current() && placeSoon.isActive()) {
            showPlace();
        }
    });
}

void SourceControl::tabsChanged() {
    std::vector<const DocumentSession*> open;
    for (int i = 0; i < window.tabs.count(); ++i) {
        DocumentSession* s = window.tabs.session(i);
        connect(window.tabs.view(i), &CanvasView::typesetTapped, this, &SourceControl::pageTapped, Qt::UniqueConnection);
        if (s->keepsSource() && !s->isTypst()) {
            open.push_back(s);
        }
    }
    documents.keepOnly(open);
    for (int i = 0; i < window.tabs.count(); ++i) {
        DocumentSession* s = window.tabs.session(i);
        if (s->keepsSource() && !s->isTypst() && !documents.of(s)) {
            add(*s);
        }
    }
    if (SourceDocument* now = current(); now != shown) {
        shown = now;
        Q_EMIT currentChanged();
        Q_EMIT undoRedoChanged();
    }
}

void SourceControl::setLocked(bool on) {
    if (lockedNow == on) {
        return;
    }
    lockedNow = on;
    if (on) {
        layPages();  // (they are read now)
    }
    for (const auto& s: documents.all()) {
        s->document()->setLocked(on);
    }
}

void SourceControl::layPages() {
    if (const DocumentSession* s = window.session()) {
        layPages(*s);
    }
}

void SourceControl::layPages(const DocumentSession& session) {
    if (TextSource* s = documents.of(&session)) {
        s->layPages();
    }
}

void SourceControl::leaveKeysToWindow(QObject* textField) {
    if (textField) {
        new ReadOnlyKeys(textField);
    }
}

void SourceControl::setBeside(bool on) {
    DocumentSession* s = window.session();
    CanvasView* view = window.view();
    if (!s || !view || !s->textFile() || s->textFile()->kind() != TextFile::Kind::Markdown || !s->isEditableText() ||
        s->isSourceBeside() == on) {
        return;
    }
    if (on) {
        // The cursor where it was on the pages, else at what is at the top of the view
        const MarkdownEditor* editor = view->getMarkdownEditor();
        const size_t at = editor ? editor->cursorPosition() : view->textAtTop().first;
        s->setSourceBeside(true);
        tabsChanged();
        if (SourceDocument* d = current()) {
            Q_EMIT d->cursorRequested(positionAt(s->currentText(), at));
        }
        return;
    }
    size_t at = 0;
    if (TextSource* source = documents.of(s)) {
        at = bytesTo(source->document()->currentText(), source->document()->cursorPosition());
        source->end();
    }
    s->setSourceBeside(false);
    tabsChanged();
    if (view->textMode() && view->ensureTextEditor()) {
        view->getMarkdownEditor()->setCursorPosition(at);
    }
}

void SourceControl::showPlace() {
    placeSoon.stop();
    const SourceDocument* d = current();
    if (CanvasView* v = window.view(); d && v) {
        v->keepTextInView(bytesTo(d->currentText(), d->cursorPosition()));
    }
}

void SourceControl::pageTapped(int page, QPointF at) {
    SourceDocument* d = current();
    CanvasView* v = window.view();
    if (!d || !v || sender() != v) {
        return;
    }
    if (const auto place = v->textOffsetAt(static_cast<size_t>(page), at)) {
        Q_EMIT d->cursorRequested(positionAt(window.session()->currentText(), *place));
    }
}

SourceDocument* SourceControl::of(const DocumentSession* session) const {
    const TextSource* source = documents.of(session);
    return source ? source->document() : nullptr;
}

}  // namespace xqt
