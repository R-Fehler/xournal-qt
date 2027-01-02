/*
 * xournal-qt: pages, or a part of one, drawn as pictures off the UI thread: pages as images (AppPageFiles.cpp) and what
 * is sent to a collection (CollectControl.cpp).
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <memory>
#include <vector>

#include <QByteArray>
#include <QImage>
#include <QRectF>

#include "pdf/base/XojPdfPage.h"

class Document;

namespace xqt {
class DocumentSession;
}

namespace xqt::pagepictures {

/// Pages to draw: copies of them (the document may change or close meanwhile) with their PDF pages
struct Pages {
    std::shared_ptr<Document> copies;
    std::vector<XojPdfPageSPtr> pdfPages;
    std::vector<size_t> indices;  ///< their pages in the document
    size_t pageCount = 0;         ///< of the document
};
/// UI thread. Ends a selection and the writing of a text first.
Pages of(DocumentSession& s, const std::vector<size_t>& wanted);

/// Page `i` of them as a picture at `dpi` (less when it would have more than `maxPixels`: `capped`), in the normal
/// colours; on white paper unless `paper` is false (then transparent where nothing is drawn). `area` (page points;
/// null: all of it). Any thread.
QImage draw(const Pages& p, size_t i, int dpi, bool paper, bool opaque, double maxPixels, bool* capped,
            const QRectF& area = {});

QByteArray png(const QImage& image);

}  // namespace xqt::pagepictures
