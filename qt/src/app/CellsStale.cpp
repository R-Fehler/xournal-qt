/*
 * xournal-qt: CellsControl's part for the outputs of `js` cells that are older than the code (qt/docs/features/calc-cells.md): where they
 * are, for the marks over the pages.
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

#include "CellsControl.h"
#include "CurrentDocument.h"
#include "MarkdownEditor.h"
#include "MarkdownImages.h"
#include "MarkdownSession.h"
#include "SourceControl.h"
#include "SourceDocument.h"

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
        CellText one{.target = {0, true, nullptr}, .written = static_cast<bool>(place)};
        if (place || s->keepsSource()) {
            one.text = place ? textOf(place) : s->currentText();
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

}  // namespace xqt
