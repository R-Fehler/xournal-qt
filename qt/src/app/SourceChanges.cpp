#include "SourceChanges.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QTextBlock>
#include <QTextDocument>
#include <algorithm>

#include "session/DocumentSession.h"
#include "session/TextFile.h"

#include "SourceDocument.h"

namespace xqt {

namespace {
/// A text up to this length (letters) is compared at every key; a longer one after a moment
constexpr qsizetype SHORT = 60'000, LONG = 400'000;
constexpr int MOMENT = 120, LATER = 500;
}  // namespace

SourceChanges::SourceChanges(SourceDocument& document):
        QObject(&document), document(document), session(document.session()) {
    later.setSingleShot(true);
    connect(&later, &QTimer::timeout, this, &SourceChanges::compare);
    if (session) {
        connect(&document, &SourceDocument::edited, this, &SourceChanges::soon);
        connect(session, &DocumentSession::fileTextChanged, this, [this] {
            letOld();
            compare();
        });
        compare();
    }
}

SourceChanges::~SourceChanges() = default;

void SourceChanges::soon() {
    const qsizetype length = document.currentText().size();
    if (length <= SHORT) {
        compare();
    } else if (!later.isActive()) {  // (while one types on, too)
        later.start(length <= LONG ? MOMENT : LATER);
    }
}

void SourceChanges::update() {
    if (later.isActive()) {
        compare();
    }
}

void SourceChanges::setCommitted(std::optional<QString> text) {
    std::optional<std::string> now = text ? std::optional(text->toStdString()) : std::nullopt;
    if (now != committed) {
        committed = std::move(now);
        letOld();
        compare();
    }
}

std::string SourceChanges::baseText(Base base) const {
    if (base == Committed) {
        return committed.value_or(std::string());
    }
    const TextFile* file = document.session() ? document.session()->textFile() : nullptr;
    return !file ? document.currentText().toStdString() : base == Saved ? file->text() : document.session()->textAsOpened();
}

void SourceChanges::compare() {
    later.stop();
    if (!document.session()) {
        return;  // (it closes)
    }
    const std::string now = document.currentText().toStdString();
    const std::string saved = baseText(Saved), opened = baseText(Opened);
    found[Saved] = diff::lines(saved, now);
    found[Opened] = opened == saved ? found[Saved] : diff::lines(opened, now);
    found[Committed] = committed ? diff::lines(*committed, now) : std::vector<diff::Hunk>();

    places.clear();
    for (const diff::Hunk& h: found[Saved]) {
        places.push_back({h.newLine, h.newCount, true});
    }
    // …and what was saved already, where nothing newer is
    const size_t newer = places.size();
    size_t from = 0;
    for (const diff::Hunk& h: found[older()]) {
        const int end = h.newLine + h.newCount;
        while (from < newer && places[from].line + places[from].count < h.newLine) {
            ++from;
        }
        int line = h.newLine;
        bool free = true;
        for (size_t i = from; i < newer && places[i].line <= end; ++i) {
            const Mark m = places[i];
            free = false;
            if (m.line > line) {
                places.push_back({line, std::min(m.line, end) - line, false});
            }
            line = std::max(line, m.line + m.count);
        }
        if (free || line < end) {
            places.push_back({line, end - line, false});
        }
    }
    std::sort(places.begin(), places.end(), [](const Mark& a, const Mark& b) { return std::pair(a.line, a.count) < std::pair(b.line, b.count); });
    Q_EMIT changed();
}

QVariantMap SourceChanges::summary(int base) const {
    int added = 0, removed = 0;
    const auto& list = found[base == Opened || base == Committed ? static_cast<size_t>(base) : Saved];
    for (const diff::Hunk& h: list) {
        added += h.newCount;
        removed += h.oldCount;
    }
    return {{"base", base}, {"count", static_cast<int>(list.size())}, {"added", added}, {"removed", removed}};
}

QVariantMap SourceChanges::latest() const { return summary(found[Saved].empty() ? older() : Saved); }

bool SourceChanges::has(int base, int hunk) const {
    return base >= Saved && base <= Committed && hunk >= 0 && hunk < static_cast<int>(found[static_cast<size_t>(base)].size());
}

QVariantMap SourceChanges::at(int line) const {
    for (const Base base: {Saved, older()}) {
        const auto& list = found[base];
        const auto it = std::find_if(list.begin(), list.end(), [&](const diff::Hunk& h) {
            return h.newCount == 0 ? line == h.newLine || line == h.newLine - 1 : line >= h.newLine && line < h.newLine + h.newCount;
        });
        if (it != list.end()) {
            return {{"base", base}, {"hunk", static_cast<int>(it - list.begin())}};
        }
    }
    return {};
}

QVariantMap SourceChanges::next(int position, bool backward) const {
    if (places.empty() || !document.editorText()) {
        return {};
    }
    const int line = document.editorText()->findBlock(position).blockNumber(), last = document.editorText()->blockCount() - 1;
    // (the line a removed text was before is its place: from there on to the next one)
    auto it = backward ? std::find_if(places.rbegin(), places.rend(), [&](const Mark& m) { return std::min(m.line + std::max(0, m.count - 1), last) < line; }).base()
                       : std::find_if(places.begin(), places.end(), [&](const Mark& m) { return std::min(m.line, last) > line; });
    if (backward) {
        it = it == places.begin() ? places.end() - 1 : it - 1;
    } else if (it == places.end()) {
        it = places.begin();
    }
    const auto& list = found[it->unsaved ? Saved : older()];
    for (size_t i = 0; i < list.size(); ++i) {
        const diff::Hunk& h = list[i];
        if (it->line >= h.newLine && it->line + it->count <= h.newLine + h.newCount) {
            const int base = it->unsaved ? Saved : older();
            return {{"base", base}, {"hunk", static_cast<int>(i)}, {"position", positionOf(base, static_cast<int>(i))}};
        }
    }
    return {};
}

int SourceChanges::positionOf(int base, int hunk) const {
    const QTextDocument* text = document.editorText();
    if (!text || !has(base, hunk)) {
        return -1;
    }
    return text->findBlockByNumber(std::min(found[static_cast<size_t>(base)][static_cast<size_t>(hunk)].newLine, text->blockCount() - 1)).position();
}

int SourceChanges::endOf(int base, int hunk) const {
    const QTextDocument* text = document.editorText();
    if (!text || !has(base, hunk)) {
        return -1;
    }
    const diff::Hunk& h = found[static_cast<size_t>(base)][static_cast<size_t>(hunk)];
    const QTextBlock last = text->findBlockByNumber(h.newLine + h.newCount - 1);
    return last.isValid() ? last.position() + last.length() - 1 : -1;
}

QString SourceChanges::oldText(int base, int hunk) const {
    if (!has(base, hunk)) {
        return {};
    }
    const diff::Hunk& h = found[static_cast<size_t>(base)][static_cast<size_t>(hunk)];
    return QString::fromStdString(baseText(static_cast<Base>(base))).split(u'\n').mid(h.oldLine, h.oldCount).join(u'\n');
}

void SourceChanges::copyOldText(int base, int hunk) const { QGuiApplication::clipboard()->setText(oldText(base, hunk)); }

void SourceChanges::undo(int base, int hunk) {
    update();
    if (has(base, hunk)) {
        const diff::Hunk h = found[static_cast<size_t>(base)][static_cast<size_t>(hunk)];
        document.replaceLines({{h.newLine, h.newCount, h.oldCount == 0 ? QStringList() : oldText(base, hunk).split(u'\n')}});
    }
}

void SourceChanges::undoAll(int base) {
    update();
    if (base < Saved || base > Committed) {
        return;
    }
    const QStringList lines = QString::fromStdString(baseText(static_cast<Base>(base))).split(u'\n');
    std::vector<SourceDocument::Lines> all;
    for (const diff::Hunk& h: found[static_cast<size_t>(base)]) {
        all.push_back({h.newLine, h.newCount, lines.mid(h.oldLine, h.oldCount)});
    }
    document.replaceLines(all);
}

const QTextDocument* SourceChanges::old(Base base) {
    auto& own = olds[base];
    if (!own) {
        own = std::make_unique<QTextDocument>();
        own->setUndoRedoEnabled(false);
        own->setPlainText(QString::fromStdString(baseText(base)));
        document.colour(*own);
        connect(own.get(), &QTextDocument::contentsChanged, this, &SourceChanges::oldColoured);
    }
    return own.get();
}

void SourceChanges::letOld() {
    for (auto& own: olds) {
        if (own) {
            own->disconnect(this);
            own.release()->deleteLater();
        }
    }
}

}  // namespace xqt
