#include "CellTexts.h"

#include <mutex>
#include <shared_mutex>

#include "model/Document.h"
#include "model/Text.h"
#include "session/DocumentSession.h"
#include "session/TextDocument.h"

#include "MarkdownSession.h"

namespace xqt {

std::vector<CellText> cellTexts(DocumentSession& session, const MarkdownSession* written) {
    std::vector<CellText> found;
    std::vector<md::cells::Spot> spots;
    if (written && written->active()) {
        const auto parts = written->parts();
        found.push_back({.target = {written->pageIndex(), written->isPageText(), parts.empty() ? nullptr : parts.front().box}, .written = true});
        spots.push_back({written->pageIndex(), parts.empty() ? 0 : parts.front().x, parts.empty() ? 0 : parts.front().y});
    }
    if (session.textFile()) {
        return found;
    }
    const std::vector<replace::Target> all = replace::targets(session);
    {
        Document* doc = session.getDocument();
        std::shared_lock lock(*doc);
        for (const replace::Target& t: all) {
            if (written && written->edits(t.box)) {
                continue;
            }
            CellText one{.target = t, .text = t.pageText ? TextDocument::flowText(*doc, t.page) : t.box->getText()};
            if (md::cells::mayContain(one.text)) {
                const auto& at = t.box->getTransformation().shift;
                spots.push_back({t.page, at.x, at.y});
                found.push_back(std::move(one));
            }
        }
    }
    std::vector<CellText> out;
    for (const size_t i: md::cells::readingOrder(spots)) {
        if (!found[i].written) {
            found[i].cells = md::cells::find(found[i].text);
            if (found[i].cells.empty()) {
                continue;
            }
        }
        out.push_back(std::move(found[i]));
    }
    return out;
}

}  // namespace xqt
