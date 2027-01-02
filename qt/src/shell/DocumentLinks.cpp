#include "DocumentLinks.h"

#include <algorithm>
#include <functional>
#include <map>
#include <shared_mutex>

#include <QCoreApplication>

#include "model/Document.h"
#include "model/DocumentOutline.h"
#include "model/Element.h"
#include "model/Layer.h"
#include "model/Text.h"
#include "model/XojPage.h"

#include "DocumentChapters.h"
#include "DocumentFiles.h"
#include "LibraryIndex.h"
#include "MarkdownFile.h"
#include "session/DocumentSession.h"
#include "session/TextDocument.h"
#include "session/TextFile.h"
#include "session/Vault.h"
#include "session/PageBookmarks.h"
#include "MdReferences.h"
#include "Paths.h"
#include "WikiFiles.h"

namespace xqt::DocumentLinks {

namespace {
bool fileExists(const fs::path& p) {
    std::error_code ec;
    return !p.empty() && fs::exists(p, ec);
}

/// The file the library opens for `file` (a PDF with its .xopp: the .xopp).
fs::path opened(const fs::path& file) {
    const DocumentItem item = DocumentFiles::itemOf(file);
    return item.valid() ? item.main() : file;
}

/// The text of a text document (a .md edited or shown), as its pages hold it.
std::string textOf(DocumentSession& s) {
    if (s.textFile()) {
        return s.currentText();
    }
    if (!s.shownFile().empty() && DocumentFiles::isMarkdownFile(s.shownFile())) {
        return MarkdownFile::read(s.shownFile());
    }
    return {};
}
/// What a label is called: "Figure 3: A gear", "1.2 The model" (`numbered`: the headings are), the text of a footnote.
QString nameOf(const md::Label& l, bool numbered) {
    const QString number = QString::fromStdString(l.number);
    const QString text = QString::fromStdString(l.text).simplified();
    const auto is = [&](const char* kind) { return l.id.rfind(kind, 0) == 0; };
    const auto captioned = [&](const QString& what) { return text.isEmpty() ? what : what + QStringLiteral(": ") + text; };
    if (is("fn:")) {
        return text;
    }
    if (is("fnref:")) {
        return QCoreApplication::translate("DocumentLinks", "Back to the text");
    }
    if (!l.automatic && is("fig:")) {
        return captioned(QString::fromStdString(md::refs::names()->figureTitle) + QLatin1Char(' ') + number);
    }
    if (!l.automatic && is("tbl:")) {
        return captioned(QString::fromStdString(md::refs::names()->tableTitle) + QLatin1Char(' ') + number);
    }
    if (!l.automatic && is("eq:")) {
        return QCoreApplication::translate("DocumentLinks", "Equation %1").arg(number);
    }
    return number.isEmpty() || !numbered ? text : number + QLatin1Char(' ') + text;
}
}  // namespace

std::vector<links::Chapter> chaptersOf(Document& doc) {
    std::vector<links::Chapter> chapters;
    {
        std::shared_lock lock(doc);
        std::map<size_t, int> firstPageOf;  // PDF page -> the first page showing it
        for (size_t i = 0; i < doc.getPageCount(); ++i) {
            const PageRef p = doc.getPage(i);
            if (p->getBackgroundType().isPdfPage()) {
                firstPageOf.emplace(p->getPdfPageNr(), static_cast<int>(i));
            }
        }
        std::function<void(const DocumentOutline&)> walk = [&](const DocumentOutline& entries) {
            for (const auto& e: entries) {
                if (&entries == &doc.getOutline() && PageBookmarks::isOutlineItem(e)) {
                    continue;  // (our bookmarks, not a chapter)
                }
                if (auto it = firstPageOf.find(e.dest.getPdfPage()); it != firstPageOf.end()) {
                    chapters.push_back({QString::fromStdString(e.title), it->second});
                }
                walk(e.children);
            }
        };
        walk(doc.getOutline());
    }
    if (chapters.empty()) {
        for (const auto& c: DocumentChapters::find(doc)) {
            chapters.push_back({QString::fromStdString(c.title), static_cast<int>(c.page)});
        }
    }
    return chapters;
}

std::vector<links::Page> pagesOf(Document& doc) {
    std::vector<links::Page> pages;
    std::shared_lock lock(doc);
    pages.reserve(doc.getPageCount());
    for (size_t i = 0; i < doc.getPageCount(); ++i) {
        const PageRef p = doc.getPage(i);
        links::Page page;
        if (p->getBackgroundType().isPdfPage()) {
            page.pdfPage = static_cast<int>(p->getPdfPageNr()) + 1;
        }
        const NoteSpace& s = p->getNoteSpace();
        page.paper = QRectF(s.left, s.top, p->getWidth() - s.left - s.right, p->getHeight() - s.top - s.bottom);
        for (const Layer* layer: p->getLayersView()) {
            for (const Element* e: layer->getElementsView()) {
                if (e->getType() == ELEMENT_TEXT) {
                    if (!page.text.isEmpty()) {
                        page.text += QLatin1Char(' ');
                    }
                    page.text += QString::fromStdString(static_cast<const Text*>(e)->getText());
                }
            }
        }
        pages.push_back(std::move(page));
    }
    return pages;
}

links::Place placeIn(DocumentSession& session, const links::Link& link) {
    Document& doc = *session.getDocument();
    if (!link.heading.isEmpty()) {  // (a heading, a figure, a footnote, …)
        std::shared_lock lock(doc);
        if (const auto anchor = TextDocument::Anchors(doc).find(link.heading.toStdString())) {
            links::Place place;
            place.page = static_cast<int>(anchor->page);
            place.rect = QRectF(anchor->rect.x, anchor->rect.y, anchor->rect.width, anchor->rect.height);
            place.name = nameOf(anchor->label, anchor->numberedSections);
            return place;
        }
    }
    const std::string text = textOf(session);
    if (!text.empty() || session.textFile()) {
        const links::TextPlace at = links::resolveInText(link, text);
        links::Place place;
        place.page = static_cast<int>(MarkdownFile::pageOf(doc, at.offset));
        place.note = at.note;
        if (link.heading.isEmpty() && link.line <= 0 && link.page > 0) {
            place = links::resolve(link, {}, pagesOf(doc));  // (a page of the text, as other viewers count them)
            place.rect = {};  // (the text flows: a part of its page is not the same part later)
            place.marked = false;
        }
        return place;
    }
    return links::resolve(link, chaptersOf(doc), pagesOf(doc));
}

fs::path targetOf(const links::Link& link, const fs::path& from, const fs::path& libraryRoot, const LibraryIndex* index) {
    const fs::path folder = from.empty() ? libraryRoot : from.parent_path();
    if (!link.wiki) {
        if (link.path.isEmpty()) {
            return from;  // this document
        }
        const fs::path file = links::resolvePath(folder, link.path);
        return fileExists(file) ? opened(file) : fs::path();
    }
    if (link.path.isEmpty()) {
        return from;  // ([[#Heading]])
    }
    const fs::path found = WikiFiles::find(
            link.path, folder,
            [](const fs::path& f) {
                std::error_code ec;
                return fs::is_regular_file(f, ec);
            },
            [&](const QString& name, bool byStem) {
                return index ? index->filesNamed(name, byStem) : std::vector<fs::path>{};
            });
    return found.empty() ? found : opened(found);
}

links::Link linkToFile(const fs::path& file, const fs::path& from) {
    links::Link link;
    link.path = from.empty() ? qstr(file.generic_string()) : links::relativePath(from, file);
    return link;
}

links::Link linkTo(DocumentSession& session, size_t page, const fs::path& from, const QString& chapter) {
    links::Link link = linkToFile(session.documentFile(), from);
    Document& doc = *session.getDocument();
    const std::string text = textOf(session);
    if (!text.empty() && chapter.isEmpty()) {
        // A .md: the heading above the page's start, else its line
        const std::vector<size_t> starts = MarkdownFile::pageStarts(doc);
        const size_t offset = page < starts.size() ? starts[page] : 0;
        link.line = 1 + static_cast<int>(std::count(text.begin(), text.begin() + static_cast<std::ptrdiff_t>(
                                                                                   std::min(offset, text.size())),
                                                    '\n'));
        return link;
    }
    if (!text.empty()) {
        link.heading = links::slug(chapter);
        const size_t at = std::min(links::resolveInText(link, text).offset, text.size());
        link.line = 1 + static_cast<int>(std::count(text.begin(), text.begin() + static_cast<std::ptrdiff_t>(at), '\n'));
        return link;
    }
    link.chapter = chapter;
    link.page = static_cast<int>(page) + 1;
    const std::vector<links::Page> pages = pagesOf(doc);
    if (page < pages.size()) {
        if (pages[page].pdfPage > 0) {
            link.pdfPage = pages[page].pdfPage;
        } else if (chapter.isEmpty()) {
            link.text = links::fingerprint(pages[page].text);
        }
    }
    return link;
}

QRectF linkRect(const links::Page& page, const QRectF& area) {
    const QRectF on = area & page.paper;
    return on.isEmpty() ? QRectF() : QRectF(on.translated(-page.paper.topLeft()).toAlignedRect());
}

links::Link linkToPlace(DocumentSession& session, size_t page, const fs::path& from, const QRectF& area) {
    links::Link link = linkTo(session, page, from);
    if (link.line <= 0 && !session.textFile()) {
        if (const std::vector<links::Page> pages = pagesOf(*session.getDocument()); page < pages.size()) {
            link.rect = linkRect(pages[page], area);
        }
    }
    return link;
}

std::vector<fs::path> backlinks(const std::vector<LinkRewrite::Source>& sources, const fs::path& target,
                                const std::vector<fs::path>& files) {
    std::vector<fs::path> found;
    const DocumentItem item = DocumentFiles::itemOf(target);
    const auto isTarget = [&](const fs::path& file) {
        return file == target || (item.valid() && item.has(file));
    };
    std::vector<fs::path> known = files;
    known.push_back(target);
    const WikiFiles wiki(known);
    for (const LinkRewrite::Source& s: sources) {
        if (isTarget(s.file)) {
            continue;
        }
        bool links = false;
        for (const QString& written: s.links) {
            const auto link = links::parse(written);
            if (link && !link->path.isEmpty() && isTarget(links::resolvePath(s.file.parent_path(), link->path))) {
                links = true;
                break;
            }
        }
        for (const QString& written: s.wikiLinks) {
            if (links) {
                break;
            }
            const auto link = links::parseWiki(written);
            links = link && isTarget(wiki.find(link->path, s.file.parent_path()));
        }
        if (links) {
            found.push_back(s.file);
        }
    }
    return found;
}

fs::path findMoved(const links::Link& link, const fs::path& from, const LibraryIndex& index) {
    const fs::path folder = from.parent_path();
    const auto closest = [&](const std::vector<fs::path>& files) {
        return *std::min_element(files.begin(), files.end(), [&](const fs::path& a, const fs::path& b) {
            return WikiFiles::distance(folder, a.parent_path()) < WikiFiles::distance(folder, b.parent_path());
        });
    };
    const QString name = link.path.section(QLatin1Char('/'), -1);
    if (!name.isEmpty()) {
        std::vector<fs::path> named = index.filesNamed(name);
        if (named.empty()) {
            // A PDF with its .xopp is indexed by the .xopp: the same name without the extension
            named = index.filesNamed(QString::fromStdString(fs::path(name.toStdString()).stem().string()), true);
        }
        if (!named.empty()) {
            return opened(closest(named));
        }
    }
    if (!link.text.isEmpty()) {
        if (const std::vector<fs::path> withText = index.filesWithPageText(link.text); !withText.empty()) {
            return opened(closest(withText));
        }
    }
    return {};
}

fs::path newNoteFor(const links::Link& link, const fs::path& from, const fs::path& libraryRoot) {
    if (from.empty() || link.path.isEmpty()) {
        return {};
    }
    const auto vault = Vault::of(from);
    const fs::path named = toPath(link.path);
    fs::path file;
    if (!link.wiki) {
        file = links::resolvePath(from.parent_path(), link.path);
    } else if (named.has_parent_path()) {
        file = (vault ? vault->root() : from.parent_path()) / named;
    } else {
        file = (vault ? vault->noteFolder(from) : from.parent_path()) / named;
    }
    if (link.wiki && !DocumentFiles::isMarkdownFile(file) && !DocumentFiles::isDocumentFile(file) &&
        !DocumentFiles::isImageFile(file) && !DocumentFiles::isTextFile(file)) {
        file += ".md";
    }
    std::error_code ec;
    const bool inside = isWithin(file, from.parent_path()) || (vault && isWithin(file, vault->root())) ||
                        (!libraryRoot.empty() && isWithin(file, libraryRoot));
    return DocumentFiles::isMarkdownFile(file) && inside && !fs::exists(file, ec) ? file.lexically_normal() : fs::path();
}

QString relinked(const QString& written, const fs::path& from, const fs::path& target) {
    links::Link l;
    l.path = from.empty() ? qstr(target.generic_string()) : links::relativePath(from, target);
    const qsizetype hash = written.indexOf(QLatin1Char('#'));
    return links::write(l) + (hash < 0 ? QString() : written.mid(hash));
}

}  // namespace xqt::DocumentLinks
