#include "TextDocument.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <string_view>

#include "model/BackgroundConfig.h"
#include "model/Document.h"
#include "model/Layer.h"
#include "model/PageType.h"
#include "model/Text.h"
#include "model/XojPage.h"

#include "DocumentImages.h"
#include "MdBookmarks.h"
#include "MdBox.h"
#include "MdImages.h"
#include "MdPaginate.h"
#include "MdRaw.h"
#include "MdReferences.h"
#include "PageMargins.h"
#include "TextFile.h"

namespace xqt::TextDocument {

Text* pageBoxOf(const PageRef& page) {
    const Layer* layer = page ? md::markdownLayer(page) : nullptr;
    return layer ? PageMargins::pageBox(*layer, page) : nullptr;
}

bool isTextDocument(Document& doc) {
    if (doc.getPageCount() == 0) {
        return false;
    }
    const PageRef first = doc.getPage(0);
    if (pageBoxOf(first)) {
        return true;
    }
    // An empty text: its box is not saved (upstream drops empty texts), its Markdown layer is, and nothing else is in it
    const Layer* layer = md::markdownLayer(first);
    return layer && layer->getElementsView().begin() == layer->getElementsView().end();
}

bool hasMarkdownText(Document& doc) {
    for (size_t i = 0; i < doc.getPageCount(); ++i) {
        if (pageBoxOf(doc.getPage(i))) {
            return true;
        }
    }
    return false;
}

std::string flowText(Document& doc, size_t first, size_t* end, std::vector<md::Part>* parts) {
    std::vector<std::string> slices;
    size_t i = first;
    for (; i < doc.getPageCount(); ++i) {
        const Text* box = pageBoxOf(doc.getPage(i));
        if (!box || (i > first && !md::continues(box->getText()))) {
            break;  // (the flow ends before this page)
        }
        slices.push_back(box->getText());
    }
    if (end) {
        *end = std::max(i, first + 1);
    }
    if (parts) {
        parts->clear();
    }
    return slices.empty() ? std::string() : md::join(slices, parts);
}

Anchors::Anchors(Document& doc) {
    for (size_t i = 0; i < doc.getPageCount(); ++i) {
        for (const Layer* layer: doc.getPage(i)->getLayersView()) {
            for (const Element* e: layer->getElementsView()) {
                const auto* text = e->getType() == ELEMENT_TEXT ? static_cast<const Text*>(e) : nullptr;
                if (text && text->isMarkdown()) {
                    if (md::Document parsed = md::parse(text->getText()); !parsed.labels.empty()) {
                        boxes.push_back({i, text, std::move(parsed.labels), parsed.numberSections});
                    }
                }
            }
        }
    }
}

std::optional<Anchor> Anchors::find(const std::string& anchor) const {
    const Box* in = nullptr;
    const md::Label* found = nullptr;
    for (const Box& b: boxes) {
        const md::Label* l = md::refs::find(b.labels, anchor);
        // (the first one; a label that is written before the words of a heading)
        if (l && (!found || (found->automatic && !l->automatic))) {
            in = &b;
            found = l;
        }
    }
    if (!found) {
        return std::nullopt;
    }
    const std::string& source = in->text->getText();
    size_t end = std::min(found->offset + 1, source.size());
    while (end < source.size() && (static_cast<unsigned char>(source[end]) & 0xC0) == 0x80) {
        ++end;
    }
    Anchor a{in->page, *found, in->numberedSections, {}};
    if (const auto rects = md::sourceRects(*in->text, found->offset, end); !rects.empty()) {
        a.rect = rects.front();
    } else {
        const auto box = md::boxRect(*in->text);
        a.rect = {box.x, box.y, 1, 1};
    }
    return a;
}

bool hasTextBookmarks(Document& doc, size_t* end) {
    if (doc.getPageCount() == 0) {
        return false;
    }
    const Text* first = pageBoxOf(doc.getPage(0));
    if (!first || (md::isPlain(first->getText()) && !md::raw::isRaw(first->getText()))) {
        return false;  // (no text on page 1: bookmarks are the pages' own; a plain text has none)
    }
    size_t i = 1;
    while (i < doc.getPageCount()) {
        const Text* box = pageBoxOf(doc.getPage(i));
        if (!box || !md::continues(box->getText())) {
            break;
        }
        ++i;
    }
    if (end) {
        *end = i;
    }
    return true;
}

std::vector<std::pair<PageRef, std::optional<std::string>>> bookmarkChanges(Document& doc) {
    std::vector<std::pair<PageRef, std::optional<std::string>>> changes;
    size_t end = 0;
    if (!hasTextBookmarks(doc, &end)) {
        return changes;
    }
    for (size_t i = 0; i < end; ++i) {
        const PageRef page = doc.getPage(i);
        std::optional<std::string> label;
        if (const Text* box = pageBoxOf(page)) {
            if (const auto mark = md::bookmarks::ofPage(box->getText())) {
                label = mark->label;
            }
        }
        if (page->getBookmark() != label) {
            changes.emplace_back(page, std::move(label));
        }
    }
    return changes;
}

bool syncBookmarks(Document& doc) {
    const auto changes = bookmarkChanges(doc);
    for (const auto& [page, label]: changes) {
        page->setBookmark(label);
    }
    return !changes.empty();
}

std::string markdown(Document& doc) {
    std::string out;
    for (size_t i = 0; i < doc.getPageCount();) {
        if (!pageBoxOf(doc.getPage(i))) {
            ++i;
            continue;
        }
        size_t end = i + 1;
        std::string text = flowText(doc, i, &end);
        if (!out.empty()) {
            // (another flow: it starts on a page of its own, as it did)
            while (!out.empty() && out.back() == '\n') {
                out.pop_back();
            }
            out += std::string("\n\n") + PAGE_BREAK + "\n\n";
        }
        out += text;
        i = end;
    }
    return out;
}

std::string markdownName(const std::string& pdfName) {
    std::string stem = pdfName;
    const auto dot = stem.rfind('.');
    if (dot != std::string::npos && dot > 0) {
        stem.erase(dot);
    }
    constexpr std::string_view archive = ".archive";
    if (stem.size() > archive.size() && stem.compare(stem.size() - archive.size(), archive.size(), archive) == 0) {
        stem.erase(stem.size() - archive.size());
    }
    return (stem.empty() ? std::string("document") : stem) + ".md";
}

std::vector<Attachment> attachments(Document& doc, const std::string& pdfName) {
    std::vector<Attachment> out;
    if (isTextDocument(doc)) {
        Attachment md;
        md.name = markdownName(pdfName);
        md.data = flowText(doc);
        md.mime = "text/markdown";
        md.description = "The text of this PDF as Markdown (xournal-qt)";
        md.relationship = "/Alternative";
        out.push_back(std::move(md));
    }
    // The pictures of its Markdown (the text's, and those of Markdown boxes of any notes), under the paths their links
    // name (qt/docs/features/md-images.md)
    for (auto& [carried, data]: DocumentImages::picturesData(DocumentImages::carriedPicturesOf(doc))) {
        Attachment a;
        a.name = carried;
        a.data = std::move(data);
        a.mime = pictureMime(carried);
        a.description = "A picture of the Markdown of this PDF (xournal-qt)";
        a.relationship = "/Supplement";
        a.fixed = true;
        out.push_back(std::move(a));
    }
    return out;
}

std::string pictureMime(const std::string& name) {
    std::string ext = name.substr(name.find_last_of('.') == std::string::npos ? name.size() : name.find_last_of('.'));
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    static const std::pair<const char*, const char*> kinds[] = {
            {".png", "image/png"},   {".jpg", "image/jpeg"},    {".jpeg", "image/jpeg"}, {".gif", "image/gif"},
            {".webp", "image/webp"}, {".svg", "image/svg+xml"}, {".bmp", "image/bmp"},
    };
    for (const auto& [e, mime]: kinds) {
        if (ext == e) {
            return mime;
        }
    }
    return "application/octet-stream";
}

}  // namespace xqt::TextDocument
