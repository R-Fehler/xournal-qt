#include "PagePictures.h"

#include <algorithm>
#include <shared_mutex>

#include <QBuffer>
#include <QPainter>

#include "model/Document.h"
#include "model/PageType.h"
#include "model/XojPage.h"
#include "render/RegionImage.h"
#include "session/DocumentSession.h"
#include "session/PageFiles.h"

namespace xqt::pagepictures {

Pages of(DocumentSession& s, const std::vector<size_t>& wanted) {
    // (pages pasted just now: once their PDF pages are in the merged PDF)
    s.clearSelectionEndText();
    s.waitForMerges();
    Pages p;
    Document& doc = *s.getDocument();
    {
        std::shared_lock lock(doc);
        p.pageCount = doc.getPageCount();
        for (size_t i: wanted) {
            if (i < p.pageCount) {
                const PageRef page = doc.getPage(i);
                p.indices.push_back(i);
                p.pdfPages.push_back(page->getBackgroundType().isPdfPage() ? doc.getPdfPage(page->getPdfPageNr())
                                                                           : nullptr);
            }
        }
    }
    p.copies = pagefiles::subset(doc, p.indices);
    return p;
}

QImage draw(const Pages& p, size_t i, int dpi, bool paper, bool opaque, double maxPixels, bool* capped,
            const QRectF& area) {
    PageRef page;
    {
        std::shared_lock lock(*p.copies);
        page = p.copies->getPage(i);
    }
    region::Request request;
    const QRectF part = area.isNull() ? QRectF(0, 0, page->getWidth(), page->getHeight())
                                      : area & QRectF(0, 0, page->getWidth(), page->getHeight());
    if (part.isEmpty()) {
        return {};
    }
    request.area = xoj::util::Rectangle<double>(part.x(), part.y(), part.width(), part.height());
    request.scale = region::scaleFor(request.area, dpi / 72.0, 0, maxPixels);
    if (capped) {
        *capped = request.scale < dpi / 72.0 - 1e-9;
    }
    request.forScreen = false;  // (as printed: the normal colours, also in dark mode)
    request.paper = paper;
    QImage image = region::renderImage(*p.copies, page, request, p.pdfPages[i]);
    if (image.isNull() || !paper) {
        return image;
    }
    // On white paper (a PDF page that paints none: white as on the screen; JPEG has no transparency)
    QImage onWhite(image.size(), opaque ? QImage::Format_RGB32 : QImage::Format_ARGB32_Premultiplied);
    onWhite.setDotsPerMeterX(image.dotsPerMeterX());
    onWhite.setDotsPerMeterY(image.dotsPerMeterY());
    onWhite.fill(Qt::white);
    QPainter painter(&onWhite);
    painter.drawImage(0, 0, image);
    painter.end();
    return onWhite;
}

QByteArray png(const QImage& image) {
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return bytes;
}

}  // namespace xqt::pagepictures
