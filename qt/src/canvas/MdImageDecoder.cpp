#include "MdImageDecoder.h"

#include <algorithm>
#include <cstring>
#include <list>
#include <mutex>

#include <QImage>
#include <QImageReader>
#include <QString>
#ifdef XQT_HAVE_SVG
#include <QBuffer>
#include <QPageLayout>
#include <QPainter>
#include <QPdfWriter>
#include <QSvgRenderer>
#include <poppler.h>
#endif

#include "util/PathUtil.h"

#include "MdImages.h"

namespace xqt::MdImageDecoder {

namespace {
QString qpath(const std::string& utf8) { return QString::fromUtf8(utf8.data(), static_cast<qsizetype>(utf8.size())); }

bool size(const std::string& path, int& width, int& height) {
    QImageReader reader(qpath(path));
    reader.setDecideFormatFromContent(true);  // (a fetched web picture has no suffix)
    reader.setAutoTransform(true);
    QSize s = reader.size();
    if (!s.isValid() || s.isEmpty()) {
        return false;
    }
    if (reader.transformation() & QImageIOHandler::TransformationRotate90) {
        s.transpose();  // (a photo taken upright: shown turned)
    }
    width = s.width();
    height = s.height();
    return true;
}

std::shared_ptr<md::images::Pixels> decode(const std::string& path, int width, int height) {
    QImageReader reader(qpath(path));
    reader.setDecideFormatFromContent(true);
    reader.setAutoTransform(true);
    QSize natural = reader.size();
    if (!natural.isValid()) {
        return nullptr;
    }
    // The size to decode at is the picture's upright size: before it is turned, width and height swap
    const bool turned = reader.transformation() & QImageIOHandler::TransformationRotate90;
    const QSize want = turned ? QSize(height, width) : QSize(width, height);
    if (want != natural) {
        reader.setScaledSize(want);  // (JPEG decodes smaller at once; SVG is drawn at that size)
    }
    QImage img = reader.read();
    if (img.isNull()) {
        return nullptr;
    }
    if (img.width() != width || img.height() != height) {
        img = img.scaled(width, height, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }
    img = img.convertToFormat(QImage::Format_ARGB32_Premultiplied);  // (Cairo's ARGB32, native byte order)
    auto out = std::make_shared<md::images::Pixels>();
    out->width = img.width();
    out->height = img.height();
    out->stride = static_cast<int>(img.bytesPerLine());
    out->data.resize(static_cast<size_t>(img.sizeInBytes()));
    std::memcpy(out->data.data(), img.constBits(), out->data.size());
    return out;
}

bool scalable(const std::string& path) {
    QImageReader reader(qpath(path));
    reader.setDecideFormatFromContent(true);
    return reader.format().startsWith("svg");
}

#ifdef XQT_HAVE_SVG
/// An SVG as a page of a PDF, which Cairo can draw as lines and letters (through Poppler, as the pages of PDFs).
class Drawing {
public:
    Drawing(const std::string& path, std::string stamp): stamp(std::move(stamp)) {
        QSvgRenderer svg(qpath(path));
        const QSizeF size = svg.isValid() ? QSizeF(svg.defaultSize()) : QSizeF();
        if (size.isEmpty()) {
            return;
        }
        QByteArray bytes;
        {
            QBuffer to(&bytes);
            to.open(QIODevice::WriteOnly);
            QPdfWriter pdf(&to);
            pdf.setResolution(1200);
            pdf.setPageLayout({QPageSize(size, QPageSize::Point, {}, QPageSize::ExactMatch), QPageLayout::Portrait, QMarginsF()});
            QPainter painter(&pdf);
            svg.render(&painter, QRectF(0, 0, pdf.width(), pdf.height()));
        }
        GBytes* data = g_bytes_new(bytes.constData(), static_cast<gsize>(bytes.size()));
        document = poppler_document_new_from_bytes(data, nullptr, nullptr);
        g_bytes_unref(data);
        page = document ? poppler_document_get_page(document, 0) : nullptr;
    }
    ~Drawing() {
        g_clear_object(&page);
        g_clear_object(&document);
    }
    Drawing(const Drawing&) = delete;
    Drawing& operator=(const Drawing&) = delete;

    bool draw(cairo_t* cr, double width, double height) {
        std::lock_guard lock(mtx);  // (a Poppler document is of one thread at a time)
        double w = 0, h = 0;
        if (!page) {
            return false;
        }
        poppler_page_get_size(page, &w, &h);
        if (w <= 0 || h <= 0) {
            return false;
        }
        cairo_scale(cr, width / w, height / h);
        poppler_page_render_for_printing(page, cr);
        return cairo_status(cr) == CAIRO_STATUS_SUCCESS;
    }
    const std::string stamp;

private:
    std::mutex mtx;
    PopplerDocument* document = nullptr;
    PopplerPage* page = nullptr;
};

bool drawLines(cairo_t* cr, const std::string& path, const std::string& stamp, double width, double height) {
    static std::mutex mtx;
    static std::list<std::shared_ptr<Drawing>> kept;  // (the last ones used)
    std::shared_ptr<Drawing> drawing;
    {
        std::lock_guard lock(mtx);
        const auto it = std::find_if(kept.begin(), kept.end(), [&](const auto& d) { return d->stamp == stamp; });
        if (it != kept.end()) {
            kept.splice(kept.begin(), kept, it);
        } else {
            kept.push_front(std::make_shared<Drawing>(path, stamp));
            if (kept.size() > 24) {
                kept.pop_back();
            }
        }
        drawing = kept.front();
    }
    return drawing->draw(cr, width, height);
}
#else
constexpr std::nullptr_t drawLines = nullptr;
#endif
}  // namespace

void install() {
    static bool done = false;
    if (done) {
        return;
    }
    done = true;
    md::images::setDecoder({size, decode, scalable, drawLines});
    const std::u8string web = Util::getCacheSubfolder("web-images").u8string();
    md::images::setWebCacheDir(std::string(web.begin(), web.end()));
}

}  // namespace xqt::MdImageDecoder
