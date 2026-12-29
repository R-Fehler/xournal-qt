#include "SourceDocument.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QMimeData>
#include <QQuickItem>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <algorithm>
#include <utility>

#include "editor/SourceEdit.h"
#include "editor/SourceHighlighter.h"
#include "session/DocumentSession.h"
#include "session/TextReplace.h"

namespace xqt {

namespace {
/// One Unicode text in two countings: bytes of UTF-8 (TextReplace) and positions of a QString.
int positionOf(const std::string& utf8, size_t bytes) {
    return static_cast<int>(QString::fromUtf8(utf8.data(), static_cast<qsizetype>(bytes)).size());
}
QVariantMap mapOf(const source::Selection& s) { return {{"anchor", s.anchor}, {"caret", s.caret}}; }
}  // namespace

SourceDocument::SourceDocument(DocumentSession& session, std::unique_ptr<SourceLanguage> language, QObject* parent):
        QObject(parent),
        shown(&session),
        text(QString::fromStdString(session.currentText())),
        speaks(std::move(language)) {
    connect(&session, &DocumentSession::sourceTextChanged, this, &SourceDocument::follow);
    connect(&session, &DocumentSession::filePathChanged, this, &SourceDocument::editableChanged);
}

SourceDocument::~SourceDocument() = default;

DocumentSession* SourceDocument::session() const { return shown; }

bool SourceDocument::editable() const { return shown && shown->isEditableText() && !locked && kept; }

void SourceDocument::setLocked(bool on) {
    if (locked != on) {
        locked = on;
        Q_EMIT editableChanged();
    }
}

void SourceDocument::attach(QQuickTextDocument* quick) {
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
    if (const bool as = source::textOf(*editor) == text; as != kept) {
        kept = as;
        Q_EMIT editableChanged();
    }
    highlighter = speaks->highlight(editor);
    attached();
    following = false;
    connect(editor, &QTextDocument::undoAvailable, this, &SourceDocument::undoRedoChanged);
    connect(editor, &QTextDocument::redoAvailable, this, &SourceDocument::undoRedoChanged);
    connect(editor, &QTextDocument::contentsChanged, this, [this] {
        // (also told when only the colours changed: setSourceText does nothing then)
        if (!following && kept && shown && editor) {
            following = true;
            shown->setSourceText(source::textOf(*editor).toStdString());
            following = false;
        }
    });
}

void SourceDocument::step(bool back) {
    QTextCursor c(editor);
    back ? editor->undo(&c) : editor->redo(&c);
    stepped();
    Q_EMIT cursorRequested(c.position());
    setCursor(c.position(), true);
}

void SourceDocument::undo() {
    if (canUndo()) {
        step(true);
    }
}

void SourceDocument::redo() {
    if (canRedo()) {
        step(false);
    }
}

void SourceDocument::follow() {
    if (!shown) {
        return;
    }
    const QString now = QString::fromStdString(shown->currentText());
    // The part in which they differ
    const qsizetype most = std::min(text.size(), now.size());
    qsizetype front = 0, back = 0;
    while (front < most && text[front] == now[front]) {
        ++front;
    }
    while (back < most - front && text[text.size() - 1 - back] == now[now.size() - 1 - back]) {
        ++back;
    }
    const Difference d{front, text.size() - front - back, now.size() - front - back};
    if (d.removed == 0 && d.added == 0) {
        return;
    }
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
    textChanged(d);
}

void SourceDocument::textChanged(const Difference&) {}

void SourceDocument::setMarks(const std::vector<SourceMark>& marks) {
    if (highlighter) {
        const bool was = std::exchange(following, true);
        highlighter->setMarks(marks);
        following = was;
    }
    Q_EMIT marksChanged();
}

int SourceDocument::positionOfMark(int index) const { return highlighter ? highlighter->positionOf(index) : -1; }

QHash<int, int> SourceDocument::markedLines() const {
    return highlighter ? highlighter->markedLines() : QHash<int, int>();
}

void SourceDocument::goToLine(int line) {
    qsizetype at = 0;
    for (int i = 1; i < line; ++i) {
        const qsizetype end = text.indexOf(u'\n', at);
        if (end < 0) {
            break;
        }
        at = end + 1;
    }
    Q_EMIT cursorRequested(static_cast<int>(at));
}

QVariantMap SourceDocument::edit(int anchor, int caret, const QString& command) {
    if (!editor) {
        return {};
    }
    const source::Selection before{anchor, caret};
    return mapOf(speaks->run(command, *editor, before).value_or(before));
}

QVariantMap SourceDocument::typed(int anchor, int caret, const QString& sign) {
    if (!editor || sign.size() != 1) {
        return {};
    }
    const auto now = speaks->typed(sign.front(), *editor, {anchor, caret});
    return now ? mapOf(*now) : QVariantMap();
}

QVariantMap SourceDocument::pasteLink(int anchor, int caret) {
    const QMimeData* data = QGuiApplication::clipboard()->mimeData();
    const QString address = data && data->hasText() ? data->text().trimmed() : QString();
    if (!editor || anchor == caret || !source::isAddress(address)) {
        return {};
    }
    QTextCursor c(editor);
    c.setPosition(anchor);
    c.setPosition(caret, QTextCursor::KeepAnchor);
    const QString words = c.selectedText();
    if (words.contains(QChar::ParagraphSeparator) || source::isAddress(words)) {
        return {};
    }
    const QString link = speaks->link(address, words);
    if (link.isEmpty()) {
        return {};
    }
    c.insertText(link);
    return mapOf({c.position(), c.position()});
}

QVariantMap SourceDocument::statusOf(int anchor, int caret) const {
    if (!editor) {
        return {};
    }
    const QTextBlock line = editor->findBlock(caret);
    const int from = std::min(anchor, caret), to = std::max(anchor, caret);
    const source::Counts n = source::count(from == to ? text : text.mid(from, to - from));
    return {{"line", line.blockNumber() + 1},
            {"column", caret - line.position() + 1},
            {"words", n.words},
            {"characters", n.characters},
            {"of", from != to}};
}

QVariantMap SourceDocument::applySuggestion(int from, int to, const QString& apply) {
    if (!editor || from < 0) {
        return {};
    }
    return mapOf(source::insertSnippet(*editor, from, to, apply));
}

QVariantMap SourceDocument::find(const QString& query, bool caseSensitive, bool wholeWord, bool regex, int from,
                                 bool backward) const {
    if (!editor || query.isEmpty()) {
        return {{"count", 0}, {"index", -1}};
    }
    replace::Options options;
    options.caseSensitive = caseSensitive;
    options.wholeWord = wholeWord;
    options.regex = regex;
    const QString now = source::textOf(*editor);
    const std::string utf8 = now.toStdString();
    const auto matches = replace::find(utf8, query, QString(), options);
    if (matches.empty()) {
        return {{"count", 0}, {"index", -1}};
    }
    const size_t at = static_cast<size_t>(QStringView(now).left(std::max(0, from)).toUtf8().size());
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

void SourceDocument::setCursor(int position, bool) { cursor = position; }
void SourceDocument::suggest(int, bool) {}
void SourceDocument::stopSuggesting() {}
void SourceDocument::describe(int) {}
void SourceDocument::goToDefinition(int) { Q_EMIT definitionNotFound(); }

}  // namespace xqt
