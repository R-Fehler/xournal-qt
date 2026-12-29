/*
 * xournal-qt: a Typst file as a document (DocumentSession; qt/docs/features/typst.md): its source is written beside the
 * pages, and its pages are those of the PDF that was made of it.
 *
 * The PDF is a file in the app's cache, not only in memory: the search, the selection of its text and printing read
 * the background PDF by its path, on their own threads. It lies where the merged PDFs of unsaved documents do
 * (MergedPdf.h), so that everything that asks for "the PDF this document annotates" knows it is the app's own.
 *
 * @license GNU GPLv2 or later
 */
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <shared_mutex>
#include <string>

#include "model/Document.h"
#include "model/XojPage.h"
#include "util/Util.h"

#include "DocumentSession.h"
#include "MergedPdf.h"
#include "TextFile.h"

namespace xqt {

namespace {
constexpr const char* PREFIX = "typst-";
/// More pages than this that come or go at once are told as one change: each of its own costs every list of pages some
/// ten milliseconds (4 s for the first 100 pages)
constexpr size_t MANY = 8;

void removeFile(const fs::path& file) {
    std::error_code ec;
    fs::remove(file, ec);
}
}  // namespace

bool DocumentSession::isTypst() const { return text && text->kind() == TextFile::Kind::Typst && !hasFilePath(); }

void DocumentSession::setSourceText(std::string source) {
    if (!keepsSource() || source == sourceText) {
        return;
    }
    sourceText = std::move(source);
    updateModified();
    Q_EMIT sourceTextChanged();
}

fs::path DocumentSession::nextTypesetPdf() {
    return MergedPdf::cacheFolder() / (PREFIX + std::to_string(Util::getPid()) + "-" + std::to_string(serialNo) + "-" +
                                       std::to_string(++typesetCount) + ".pdf");
}

bool DocumentSession::setTypesetPages(const fs::path& file, const std::vector<TypesetPage>& fresh, std::string& error) {
    if (!isTypst() || fresh.empty()) {
        return false;
    }
    fs::path before;
    size_t count = 0;
    {
        std::shared_lock lock(*doc);
        before = doc->getPdfFilepath();
        count = doc->getPageCount();
    }
    clearSelectionEndText();
    // (the views keep the pictures of the pages; which are drawn again is said below)
    keepingPictures = true;
    const bool ok = doc->readPdf(file, /*initPages=*/false, /*attachToDocument=*/false);
    keepingPictures = false;
    if (!ok) {
        error = doc->getLastErrorMsg();
        return false;
    }
    const bool many = std::max(count, fresh.size()) - std::min(count, fresh.size()) > MANY;
    // The pages it has no more go from the end, so that all others keep their numbers
    while (count > fresh.size()) {
        --count;
        if (currentPage >= count) {
            setCurrentPageNo(count - 1);
        }
        if (!many) {
            firePageDeleted(count);  // (as upstream: first the event, then the page)
        }
        std::unique_lock lock(*doc);
        doc->deletePage(count);
    }
    for (size_t i = 0; i < count; ++i) {
        bool resized = false;
        bool first = false;
        {
            std::unique_lock lock(*doc);
            const PageRef page = doc->getPage(i);
            if (resized = page->getWidth() != fresh[i].width || page->getHeight() != fresh[i].height; resized) {
                doc->setPageSize(page, fresh[i].width, fresh[i].height);
            }
            if (first = !page->getBackgroundType().isPdfPage(); first) {
                page->setBackgroundPdfPageNr(i);  // (the empty page before the first PDF)
            }
        }
        if (many) {
            continue;
        }
        if (resized) {
            firePageSizeChanged(i);
        }
        if (first || resized || i >= typesetHashes.size() || typesetHashes[i] != fresh[i].hash) {
            firePageChanged(i);
        }
    }
    for (; count < fresh.size(); ++count) {
        auto page = std::make_shared<XojPage>(fresh[count].width, fresh[count].height);
        page->setBackgroundPdfPageNr(count);
        {
            std::unique_lock lock(*doc);
            doc->insertPage(page, count);
        }
        if (!many) {
            firePageInserted(count);
        }
    }
    if (many) {
        fireDocumentChanged(DOCUMENT_CHANGE_COMPLETE);
    }
    typesetHashes.clear();
    for (const TypesetPage& page: fresh) {
        typesetHashes.push_back(page.hash);
    }
    if (before != file && MergedPdf::inCache(before)) {
        removeFile(before);
    }
    return true;
}

int DocumentSession::removeTypesetLeftovers(const std::function<bool(int64_t)>& alive) {
    int removed = 0;
    std::error_code ec;
    for (auto it = fs::directory_iterator(MergedPdf::cacheFolder(), ec); !ec && it != fs::directory_iterator();
         it.increment(ec)) {
        const std::string name = it->path().filename().string();
        long long pid = 0;
        if (name.rfind(PREFIX, 0) == 0 && std::sscanf(name.c_str() + std::strlen(PREFIX), "%lld-", &pid) == 1 &&
            !alive(pid)) {
            removeFile(it->path());
            ++removed;
        }
    }
    return removed;
}

}  // namespace xqt
