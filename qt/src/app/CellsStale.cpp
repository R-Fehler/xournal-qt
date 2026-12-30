/*
 * xournal-qt: CellsControl's part for the outputs of `js` cells that are older than the code (qt/docs/features/calc-cells.md): where they
 * are, for the marks over the pages, what is asked about them before the document is saved, and running all cells.
 *
 * @license GNU GPLv2 or later
 */
#include <algorithm>
#include <mutex>
#include <shared_mutex>

#include "canvas/CanvasView.h"
#include "markdown/MdBox.h"
#include "markdown/MdText.h"
#include "model/Document.h"
#include "model/Text.h"
#include "model/XojPage.h"
#include "session/DocumentSession.h"
#include "session/TextDocument.h"
#include "session/TextFile.h"

#include "CellScript.h"
#include "CellsControl.h"
#include "CurrentDocument.h"
#include "MarkdownEditor.h"
#include "MarkdownImages.h"
#include "MarkdownSession.h"
#include "SourceControl.h"
#include "SourceDocument.h"
#ifdef XQT_HAVE_CALCULATOR
#include "CalcSheet.h"
#endif

namespace xqt {

std::vector<CellText> CellsControl::documentTexts() const {
    DocumentSession* s = window.session();
    if (!s || locked) {
        return {};
    }
    std::vector<CellText> all;
    if (s->textFile()) {
        if (s->textFile()->kind() != TextFile::Kind::Markdown || !s->isEditableText()) {
            return {};
        }
        const bool here = placeIsCurrent();
        CellText one{.target = {0, true, nullptr}, .written = here};
        if (here || s->keepsSource()) {
            one.text = here ? textOf(place) : s->currentText();
        } else {
            std::shared_lock lock(*s->getDocument());
            one.text = TextDocument::flowText(*s->getDocument());  // (as the editor on the pages takes it up)
        }
        if (md::cells::mayContain(one.text)) {
            one.cells = md::cells::find(one.text);
            all.push_back(std::move(one));
        }
        return all;
    }
    if (s->isReadOnly()) {
        return {};
    }
    MarkdownSession* p = pages();
    all = cellTexts(*s, p && &p->document() == s ? p : nullptr);
    for (CellText& t: all) {
        if (t.written) {
            t.text = textOf(place);
            t.cells = md::cells::find(t.text);
        }
    }
    return all;
}

bool CellsControl::plotsDiffer(const DocumentSession& document, const md::cells::Cell& cell) const {
    if (cell.output != md::cells::Cell::Output::Ours || cell.ranAs.empty()) {
        return false;
    }
    const std::vector<std::string> links = md::cells::pictures(cell);
    return std::any_of(links.begin(), links.end(), [&](const std::string& link) {
        const std::string ran = MarkdownImages::plotRun(document, link);
        return !ran.empty() && ran != cell.ranAs;
    });
}

std::vector<CellsControl::Stale> CellsControl::staleIn(const std::vector<CellText>& all) const {
    std::vector<Stale> out;
    std::vector<md::cells::Cell> flat;
    for (const CellText& t: all) {
        flat.insert(flat.end(), t.cells.begin(), t.cells.end());
    }
    size_t index = 0;
    for (size_t t = 0; t < all.size(); ++t) {
        for (size_t c = 0; c < all[t].cells.size(); ++c, ++index) {
            const md::cells::Cell& cell = all[t].cells[c];
            if (cell.language == "js" && cell.output == md::cells::Cell::Output::Ours &&
                (md::cells::outdated(flat, index) || plotsDiffer(*window.session(), cell))) {
                out.push_back({t, c, index, !md::cells::pictures(cell).empty()});
            }
        }
    }
    return out;
}

void CellsControl::lookForStale() {
    marksSoon.stop();
    const std::vector<CellText> all = documentTexts();
    hasScripts = std::any_of(all.begin(), all.end(), [](const CellText& t) {
        return std::any_of(t.cells.begin(), t.cells.end(), [](const auto& c) { return c.language == "js"; });
    });
    QVariantList now;
    std::vector<std::pair<CellText, size_t>> of;
    bool later = false;
    const std::vector<Stale> stale = hasScripts ? staleIn(all) : std::vector<Stale>();
    if (!stale.empty()) {
        struct Part {
            size_t page;
            const Text* box;
            md::Part part;
        };
        Document& doc = *window.session()->getDocument();
        std::shared_lock lock(doc);
        for (const Stale& s: stale) {
            const CellText& t = all[s.text];
            const md::cells::Cell& c = t.cells[s.cell];
            std::vector<Part> parts;
            if (t.target.pageText) {
                std::vector<md::Part> split;
                if (TextDocument::flowText(doc, t.target.page, nullptr, &split) != t.text) {
                    later = true;  // (the pages follow a source a moment later)
                    continue;
                }
                for (size_t i = 0; i < split.size() && t.target.page + i < doc.getPageCount(); ++i) {
                    parts.push_back({t.target.page + i, TextDocument::pageBoxOf(doc.getPage(t.target.page + i)), split[i]});
                }
            } else if (t.target.box) {
                parts.push_back({t.target.page, t.target.box, {0, t.text.size(), 0}});
            }
            // Below the code, or at the top of the page where the output begins on the next one
            const auto holds = [&](size_t offset) {
                return std::find_if(parts.begin(), parts.end(), [&](const Part& p) { return p.box && offset >= p.part.begin && offset <= p.part.end; });
            };
            const auto code = holds(c.codeEnd > c.codeBegin ? c.codeEnd - 1 : c.codeBegin);
            const auto output = std::find_if(parts.begin(), parts.end(), [&](const Part& p) { return p.box && c.outputBegin < p.part.end; });
            if (code == parts.end() || output == parts.end()) {
                continue;
            }
            const auto box = md::boxRect(*output->box);
            double y = box.y;
            if (code == output) {
                const auto local = [&](size_t offset) { return code->part.prefix + std::max(offset, code->part.begin) - code->part.begin; };
                for (const md::Rect& r: md::sourceRects(*code->box, local(c.codeBegin), local(c.codeEnd))) {
                    y = std::max(y, r.y + r.height);
                }
                y += 8;
            }
            now.append(QVariantMap{{"page", static_cast<int>(output->page)}, {"x", box.x + box.width}, {"y", y}});
            of.emplace_back(t, s.cell);
        }
    }
    laidLater = later ? laidLater + 1 : 0;
    if (later && laidLater < 6) {
        marksSoon.start(500);
    }
    markedCells = std::move(of);
    if (now != marks) {
        marks = std::move(now);
        Q_EMIT staleChanged();
    }
}

void CellsControl::goToStale(int index) {
    if (index >= 0 && index < static_cast<int>(markedCells.size())) {
        const auto [text, cell] = markedCells[static_cast<size_t>(index)];
        goTo(text, cell);
    }
}

bool CellsControl::goTo(const CellText& text, size_t cell, int line) {
    // Where it is in the text as the editor has it: the end of its code, or of this line of it
    const auto offsetIn = [&](const std::string& now) -> std::optional<size_t> {
        const std::vector<md::cells::Cell> all = md::cells::find(now);
        if (cell >= all.size() || cell >= text.cells.size() || all[cell].code != text.cells[cell].code) {
            return std::nullopt;
        }
        const md::cells::Cell& c = all[cell];
        size_t at = c.codeBegin;
        for (int i = 1; i < line && at < c.codeEnd; ++i) {
            at = md::text::nextLine(now, at);
        }
        return line > 0 ? md::text::lineEnd(now, std::min(at, c.codeEnd)) : c.codeEnd > c.codeBegin ? c.codeEnd - 1 : c.codeBegin;
    };
    DocumentSession* s = window.session();
    CanvasView* view = window.view();
    if (!s || !view || locked) {
        return false;
    }
    if (SourceDocument* source = place.source && (text.written || s->textFile()) ? place.source : sources.of(s)) {
        const std::string now = textOf({.source = source});
        const auto offset = offsetIn(now);
        if (offset) {
            source->jumpTo(static_cast<int>(QString::fromStdString(now.substr(0, *offset)).size()));
        }
        return offset.has_value();
    }
    if (MarkdownEditor* editor = view->getMarkdownEditor(); !editor || !(text.target.box ? editor->edits(text.target.box) : offsetIn(editor->text()).has_value())) {
        double x = 0, y = 0;
        {
            std::shared_lock lock(*s->getDocument());
            const PageRef page = text.target.page < s->getDocument()->getPageCount() ? s->getDocument()->getPage(text.target.page) : nullptr;
            const auto boxes = page ? md::boxesOf(*page) : std::vector<Text*>();
            const Text* box = text.target.box;
            if (!page || (box && std::find(boxes.begin(), boxes.end(), box) == boxes.end())) {
                return false;  // (it is gone meanwhile)
            }
            if (box) {
                x = box->getTransformation().shift.x + 1;
                y = box->getTransformation().shift.y + 1;
            }
        }
        view->startMarkdown(text.target.page, text.target.pageText, x, y);
    }
    MarkdownEditor* editor = view->getMarkdownEditor();
    const auto offset = editor ? offsetIn(editor->text()) : std::nullopt;
    if (!offset) {
        return false;
    }
    editor->setCursorPosition(*offset);
    return true;
}

bool CellsControl::placeIsCurrent() const {
    const MarkdownSession* p = pages();
    return place && placeAlive && (p ? &p->document() == window.session() : place.source == sources.of(window.session()));
}

// --- before saving, and running all of them ---------------------------------------------------------------------------------------------

std::string CellsControl::stateOf(const std::vector<CellText>& texts, const std::vector<Stale>& stale) const {
    std::vector<md::cells::Cell> flat;
    for (const CellText& t: texts) {
        flat.insert(flat.end(), t.cells.begin(), t.cells.end());
    }
    std::string state;
    for (const Stale& s: stale) {
        const md::cells::Cell& c = flat[s.index];
        state += md::cells::sourceSum(flat, s.index) + ' ' + c.ranAs + ' ' + md::cells::checksum(c.body);
        for (const std::string& link: md::cells::pictures(c)) {
            state += ' ' + link + ' ' + MarkdownImages::plotRun(*window.session(), link);
        }
        state += '\n';
    }
    return md::cells::checksum(state);
}

QVariantMap CellsControl::staleToAsk() const {
    const std::vector<CellText> texts = documentTexts();
    const std::vector<Stale> stale = staleIn(texts);
    if (stale.empty()) {
        return {};
    }
    if (const auto it = accepted.find(window.session()); it != accepted.end() && it->second == stateOf(texts, stale)) {
        return {};
    }
    const auto plots = static_cast<int>(std::count_if(stale.begin(), stale.end(), [](const Stale& s) { return s.plot; }));
    const int results = static_cast<int>(stale.size()) - plots;
    const QString somePlots = plots == 1 ? tr("1 plot") : tr("%1 plots").arg(plots);
    const QString someResults = results == 1 ? tr("1 result") : tr("%1 results").arg(results);
    QString words = plots > 0 && results > 0 ? tr("%1 and %2 are older than their code").arg(somePlots, someResults) :
                    stale.size() == 1        ? tr("%1 is older than its code").arg(plots > 0 ? somePlots : someResults) :
                                               tr("%1 are older than their code").arg(plots > 0 ? somePlots : someResults);
    if (texts.size() > 1) {
        QStringList numbers;
        for (const Stale& s: stale) {
            if (const QString n = QString::number(pageOf(texts[s.text], texts[s.text].cells[s.cell].begin) + 1); !numbers.contains(n)) {
                numbers.append(n);
            }
        }
        const QString lastOne = numbers.takeLast();
        words += numbers.isEmpty() ? tr(" (page %1)").arg(lastOne) : tr(" (pages %1 and %2)").arg(numbers.join(QStringLiteral(", ")), lastOne);
    }
    return {{"words", words}};
}

void CellsControl::acceptStale() {
    DocumentSession* s = window.session();
    const std::vector<CellText> texts = documentTexts();
    if (!s || texts.empty()) {
        return;
    }
    if (!accepted.contains(s)) {
        connect(s, &QObject::destroyed, this, [this](QObject* gone) { accepted.erase(gone); });
    }
    accepted[s] = stateOf(texts, staleIn(texts));
}

size_t CellsControl::pageOf(const CellText& text, size_t offset) const {
    if (!text.target.pageText) {
        return text.target.page;
    }
    Document& doc = *window.session()->getDocument();
    std::shared_lock lock(doc);
    std::vector<md::Part> parts;
    TextDocument::flowText(doc, text.target.page, nullptr, &parts);
    size_t page = 0;
    while (page + 1 < parts.size() && offset >= parts[page].end) {
        ++page;
    }
    return text.target.page + page;
}

void CellsControl::runAll(bool onlyStale) {
    if (runner && runner->busy()) {
        Q_EMIT allRan(false, tr("A cell is still running"));
        return;
    }
    look();
    bring();
    AllRun run;
    run.document = window.session();
    run.texts = documentTexts();
    const std::vector<Stale> stale = staleIn(run.texts);
    std::vector<std::string> sumCodes;
    std::vector<md::cells::Cell> flat;
    for (const CellText& t: run.texts) {
        for (const md::cells::Cell& c: t.cells) {
            flat.push_back(c);
            if (c.language == "calc") {
                sumCodes.push_back(c.code);
            }
        }
    }
    if (onlyStale ? stale.empty() : std::none_of(flat.begin(), flat.end(), [](const auto& c) { return c.language == "js"; })) {
        Q_EMIT allRan(true, {});
        return;
    }
#ifdef XQT_HAVE_CALCULATOR
    if (!sumCodes.empty()) {
        const QSignalBlocker quiet(&sheetNow());
        forAll = true;
        sheet->setCells(sumCodes);
        sheet->finish(1500);
    }
#endif
    std::vector<plugins::CellCode> codes;
    size_t index = 0, calcs = 0;
    for (size_t t = 0; t < run.texts.size(); ++t) {
        for (size_t c = 0; c < run.texts[t].cells.size(); ++c, ++index) {
            const md::cells::Cell& cell = run.texts[t].cells[c];
            if (cell.language != "js") {
                calcs += cell.language == "calc" ? 1 : 0;
                continue;
            }
            if (onlyStale && index > stale.back().index) {
                continue;
            }
            codes.push_back(codeOf(cell, calcs));
            run.cells.emplace_back(t, c);
            run.sums.push_back(md::cells::sourceSum(flat, index));
            run.wanted.push_back(cell.output != md::cells::Cell::Output::Changed &&
                                 (!onlyStale || std::any_of(stale.begin(), stale.end(), [index](const Stale& s) { return s.index == index; })));
        }
    }
    last = {};
    allProblem.clear();
    all = std::move(run);
    runnerNow().run(std::move(codes));
    lookAtCursor();
}

void CellsControl::giveUpAll() {
    if (all) {
        all->givenUp = true;
    }
}

void CellsControl::allRanWith(const plugins::CellRun& result) {
    const AllRun run = *std::exchange(all, std::nullopt);
    if (run.givenUp) {
        lookAtCursor();
        return;
    }
    const auto fail = [&](const QString& why) {
        allProblem = why;
        lookAtCursor();
        Q_EMIT allRan(false, why);
    };
    // The document as it was when it began
    const std::vector<CellText> now = run.document && run.document == window.session() ? documentTexts() : std::vector<CellText>();
    if (!std::equal(now.begin(), now.end(), run.texts.begin(), run.texts.end(), [](const CellText& a, const CellText& b) { return a.text == b.text; })) {
        fail(tr("The document was changed while it ran: run it again"));
        return;
    }
    const auto failAt = [&](size_t number, int line, const QString& why) {
        const auto [t, c] = run.cells[std::min(number, run.cells.size() - 1)];
        failed = {run.texts[t], c};
        failedLine = line;
        const int page = static_cast<int>(pageOf(run.texts[t], run.texts[t].cells[c].begin)) + 1;
        fail(line > 0 ? tr("The cell on page %1, line %2: %3").arg(page).arg(line).arg(why) : tr("The cell on page %1: %2").arg(page).arg(why));
    };
    if (!result.error.isEmpty()) {
        failAt(static_cast<size_t>(std::max(0, result.cell)), result.line, result.error);
        return;
    }
    std::vector<const std::string*> shownIn;
    for (const CellText& t: run.texts) {
        shownIn.push_back(&t.text);
    }
    std::vector<md::EditSet> edits(run.texts.size());
    for (size_t n = 0; n < run.cells.size() && n < result.outputs.size(); ++n) {
        if (!run.wanted[n]) {
            continue;
        }
        const auto [t, c] = run.cells[n];
        const md::cells::Cell& cell = run.texts[t].cells[c];
        QString error;
        const auto body = outputOf(result.outputs[n], cell, run.sums[n], shownIn, error);
        if (!body) {
            failAt(n, 0, error);
            return;
        }
        if (auto edit = md::cells::write(run.texts[t].text, cell, *body, run.sums[n])) {
            edits[t].push_back(std::move(*edit));
        }
    }
    if (!writeAll(run.texts, edits)) {
        fail(tr("The results could not be written"));
        return;
    }
    look();
    lookAtCursor();
    lookForStale();
    Q_EMIT allRan(true, {});
}

bool CellsControl::writeAll(const std::vector<CellText>& texts, const std::vector<md::EditSet>& edits) {
    const auto open = std::find_if(texts.begin(), texts.end(), [](const CellText& t) { return t.written; });
    const auto here = static_cast<size_t>(open - texts.begin());
    bool others = false;
    for (size_t t = 0; t < texts.size(); ++t) {
        others = others || (t != here && !edits[t].empty());
    }
    if (!others) {
        if (here < texts.size()) {
            applyStep(edits[here]);
        }
        return true;
    }
    // Several texts: one step of the pages, after that of what is being written, which goes on afterwards
    size_t cursor = 0;
    bool goOn = false;
    if (here < texts.size() && place.page) {
        cursor = md::movedBy(edits[here], cursorOf(place));
        goOn = true;
        window.view()->endTextEditing();
    } else if (here < texts.size() && endPanel) {
        endPanel();
    }
    const std::vector<CellText> now = documentTexts();  // (pages that held nothing any more are gone)
    std::vector<std::pair<replace::Target, std::string>> written;
    const CellText* again = nullptr;
    size_t n = 0;
    for (size_t t = 0; t < texts.size(); ++t) {
        if (t == here && texts[t].cells.empty()) {
            goOn = false;  // (no cells in it: not among those read again)
            continue;
        }
        if (n >= now.size() || now[n].cells.size() != texts[t].cells.size()) {
            return false;
        }
        if (t == here) {
            again = &now[n];
        }
        if (!edits[t].empty()) {
            written.emplace_back(now[n].target, md::applied(texts[t].text, edits[t]));
        }
        ++n;
    }
    replace::write(*window.session(), written);
    if (goOn && again) {
        double x = 0, y = 0;
        if (again->target.box) {
            x = again->target.box->getTransformation().shift.x + 1;
            y = again->target.box->getTransformation().shift.y + 1;
        }
        window.view()->startMarkdown(again->target.page, again->target.pageText, x, y);
        if (MarkdownEditor* editor = window.view()->getMarkdownEditor(); editor && cursor <= editor->text().size()) {
            editor->setCursorPosition(cursor);
        }
    }
    return true;
}

bool CellsControl::goToFailure() { return !failed.first.cells.empty() && goTo(failed.first, failed.second, failedLine); }

}  // namespace xqt
