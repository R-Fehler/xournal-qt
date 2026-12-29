#include "SourceDocument.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QMimeData>
#include <QQuickItem>
#include <QRegularExpression>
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
int positionOf(const char* utf8, size_t bytes) {
    return static_cast<int>(QString::fromUtf8(utf8, static_cast<qsizetype>(bytes)).size());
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
    findAgain.setSingleShot(true);
    connect(&findAgain, &QTimer::timeout, this, &SourceDocument::findHits);
}

SourceDocument::SourceDocument(std::unique_ptr<SourceLanguage> language, QObject* parent):
        QObject(parent), speaks(std::move(language)), own(true) {
    findAgain.setSingleShot(true);
    connect(&findAgain, &QTimer::timeout, this, &SourceDocument::findHits);
}

SourceDocument::~SourceDocument() = default;

void SourceDocument::begin(const QString& now) {
    text = now;
    composed.clear();
    fill();
}

DocumentSession* SourceDocument::session() const { return shown; }

bool SourceDocument::editable() const { return (own || (shown && shown->isEditableText())) && !locked && kept; }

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
    fill();
    following = true;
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
        if (own && !following && editor) {
            if (const QString now = source::textOf(*editor); now != text) {
                following = true;
                take(now);
                following = false;
                Q_EMIT written();
            }
        } else if (!following && kept && shown && editor) {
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

void SourceDocument::fill() {
    if (!editor) {
        return;
    }
    following = true;
    editor->setUndoRedoEnabled(false);
    QTextCursor all(editor);
    all.select(QTextCursor::Document);
    all.insertText(text);
    editor->setUndoRedoEnabled(true);
    following = false;
}

void SourceDocument::follow() {
    if (shown) {
        take(QString::fromStdString(shown->currentText()));
    }
}

void SourceDocument::take(const QString& now) {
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
    if (!search.query.isEmpty()) {
        findAgain.start(120);
    }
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

void SourceDocument::setIndent(int spaces) {
    // (a file of code goes on with the steps it has: another project's, or a Makefile's tabs)
    speaks->setIndent(speaks->name() == QLatin1String("code") ? source::indentIn(text).value_or(spaces) : spaces);
}

QVariantMap SourceDocument::edit(int anchor, int caret, const QString& command) {
    if (!editor) {
        return {};
    }
    const source::Selection before{anchor, caret};
    return mapOf(speaks->at(*editor, std::min(anchor, caret)).run(command, *editor, before).value_or(before));
}

QVariantMap SourceDocument::typed(int anchor, int caret, const QString& sign) {
    if (!editor || sign.size() != 1) {
        return {};
    }
    // (looking for the language there only for the signs that may be of a pair)
    if (sign != QLatin1String("\b") && (sign.front().isLetterOrNumber() || sign.front().isSpace())) {
        return {};
    }
    const auto now = speaks->at(*editor, std::min(anchor, caret)).typed(sign.front(), *editor, {anchor, caret});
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

void SourceDocument::findHits() {
    found.clear();
    if (editor && !search.query.isEmpty()) {
        replace::Options options;
        options.caseSensitive = search.caseSensitive;
        options.wholeWord = search.wholeWord;
        options.regex = search.regex;
        const std::string utf8 = source::textOf(*editor).toStdString();
        // (places of the QString, counted on from match to match)
        size_t byte = 0;
        int place = 0;
        const auto placeOf = [&](size_t wanted) {
            place += positionOf(utf8.data() + byte, wanted - byte);
            byte = wanted;
            return place;
        };
        for (const replace::Match& m: replace::find(utf8, search.query, QString(), options)) {
            const int from = placeOf(m.begin);
            found.emplace_back(from, placeOf(m.end));
        }
    }
    Q_EMIT hitsChanged();
}

void SourceDocument::clearHits() {
    findAgain.stop();
    if (!search.query.isEmpty()) {
        search = {};
        findHits();
    }
}

QVariantMap SourceDocument::find(const QString& query, bool caseSensitive, bool wholeWord, bool regex, int from,
                                 bool backward) {
    if (const Search now{query, caseSensitive, wholeWord, regex}; findAgain.isActive() || !(now == search)) {
        findAgain.stop();
        search = now;
        findHits();
    }
    if (found.empty()) {
        return {{"count", 0}, {"index", -1}};
    }
    // The first one from there on (then from the top again), or the last one before it (then from the end)
    auto it = std::find_if(found.begin(), found.end(), [&](const std::pair<int, int>& m) { return m.first >= from; });
    if (backward) {
        it = it == found.begin() ? found.end() - 1 : it - 1;
    } else if (it == found.end()) {
        it = found.begin();
    }
    return {{"count", static_cast<int>(found.size())},
            {"index", static_cast<int>(it - found.begin())},
            {"anchor", it->first},
            {"caret", it->second}};
}

QVariantList SourceDocument::outline() const {
    QVariantList list;
    for (const source::Landmark& l: speaks->outline(text)) {
        list.append(QVariantMap{{"title", l.title}, {"level", l.level}, {"position", l.position}});
    }
    return list;
}

void SourceDocument::jumpTo(int position) {
    Q_EMIT jumped(cursor);
    Q_EMIT cursorRequested(position);
}

int SourceDocument::homeOf(int position) const { return editor ? source::homeOf(*editor, position) : position; }

bool SourceDocument::goToPlace(const QString& place) {
    static const QRegularExpression form(QStringLiteral("^\\s*(-?\\d{1,9})\\s*(?:[:,]\\s*(\\d{1,9})\\s*)?$"));
    const QRegularExpressionMatch m = form.match(place);
    if (!editor || !m.hasMatch()) {
        return false;
    }
    int line = m.captured(1).toInt();
    line = std::clamp(line < 0 ? editor->blockCount() + 1 + line : line, 1, editor->blockCount());
    const QTextBlock b = editor->findBlockByNumber(line - 1);
    jumpTo(b.position() + std::clamp(m.captured(2).toInt() - 1, 0, b.length() - 1));
    return true;
}

void SourceDocument::setCursor(int position, bool follow) {
    cursor = position;
    Q_EMIT cursorMoved(follow);
}
void SourceDocument::suggest(int, bool) {}
void SourceDocument::stopSuggesting() {}
void SourceDocument::describe(int) {}
void SourceDocument::goToDefinition(int) { Q_EMIT definitionNotFound(); }

}  // namespace xqt
