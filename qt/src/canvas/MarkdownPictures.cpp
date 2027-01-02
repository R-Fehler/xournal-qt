#include "MarkdownPictures.h"

#include <algorithm>
#include <cmath>
#include <mutex>
#include <shared_mutex>

#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QImageWriter>
#include <QObject>
#include <QSaveFile>
#include <QTransform>

#include "model/Document.h"
#include "model/Layer.h"
#include "model/Text.h"
#include "model/XojPage.h"
#include "session/DocumentImages.h"
#include "session/DocumentSession.h"
#include "session/FileIo.h"
#include "session/StickyNote.h"

#include "CanvasView.h"
#include "FindReplace.h"
#include "MarkdownEditor.h"
#include "MarkdownImages.h"
#include "MarkdownSession.h"
#include "MdBox.h"
#include "MdImages.h"

namespace xqt::MarkdownPictures {

std::optional<Picture> at(DocumentSession& session, size_t page, double x, double y) {
    Document* doc = session.getDocument();
    std::shared_lock lock(*doc);
    if (page >= doc->getPageCount()) {
        return std::nullopt;
    }
    const PageRef p = doc->getPage(page);
    // The page's Markdown layer, or the sticky note there (it lies on top)
    const Layer* note = sticky::noteAt(*p, x, y);
    const Layer* layer = note ? (sticky::openNoteAt(*p, x, y) ? note : nullptr) : md::markdownLayer(p);
    if (!layer || !layer->isVisible()) {
        return std::nullopt;
    }
    std::optional<Picture> found;  // (the last drawn is on top)
    for (const Element* e: layer->getElementsView()) {
        const auto* text = static_cast<const Text*>(e);
        if (e->getType() != ELEMENT_TEXT || !text->isMarkdown()) {
            continue;
        }
        const auto hit = md::imageAt(*text, x, y);
        const std::string source = text->getText();
        if (!hit || hit->source == md::NO_SOURCE || hit->source + hit->sourceLength > source.size()) {
            continue;
        }
        Picture& out = found.emplace();
        out.page = page;
        out.box = text;
        out.from = hit->source;
        out.to = hit->source + hit->sourceLength;
        out.source = source.substr(hit->source, hit->sourceLength);
        out.link = hit->link;
        const md::images::Info info = md::images::info(hit->link);
        out.size = QSize(info.width, info.height);
        if (md::images::kindOf(hit->link) == md::images::LinkKind::Local) {
            out.file = QString::fromStdString(info.path);
        }
    }
    return found;
}

bool canChange(const Picture& picture) {
    if (picture.file.isEmpty()) {
        return false;
    }
    QImageReader reader(picture.file);
    reader.setDecideFormatFromContent(true);
    return reader.canRead() && !reader.format().startsWith("svg");
}

namespace {
QRect pixelsOf(QSize size, const QRectF& part) {
    const QRectF r = part.normalized().intersected(QRectF(0, 0, 1, 1));
    const int x = std::clamp(static_cast<int>(std::lround(r.left() * size.width())), 0, size.width() - 1);
    const int y = std::clamp(static_cast<int>(std::lround(r.top() * size.height())), 0, size.height() - 1);
    const int right = std::clamp(static_cast<int>(std::lround(r.right() * size.width())), x + 1, size.width());
    const int bottom = std::clamp(static_cast<int>(std::lround(r.bottom() * size.height())), y + 1, size.height());
    return {x, y, right - x, bottom - y};
}
}  // namespace

QSize sizeAfter(QSize size, const Change& change) {
    if (size.isEmpty()) {
        return size;
    }
    if (change.turns % 2 != 0) {
        size.transpose();
    }
    size = pixelsOf(size, change.part).size();
    if (change.width > 0) {
        const double scale = static_cast<double>(change.width) / size.width();
        size = QSize(change.width, std::max(1, static_cast<int>(std::lround(size.height() * scale))));
    }
    return size;
}

QImage changed(const QImage& image, const Change& change) {
    if (image.isNull()) {
        return image;
    }
    const int turns = ((change.turns % 4) + 4) % 4;
    QImage out = turns == 0 ? image : image.transformed(QTransform().rotate(90.0 * turns));
    const QSize size = sizeAfter(image.size(), change);
    if (const QRect part = pixelsOf(out.size(), change.part); part != out.rect()) {
        out = out.copy(part);
    }
    return out.size() == size ? out : out.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

std::optional<std::string> writeChanged(const QString& file, const Change& change, QString& error) {
    QImageReader reader(file);
    reader.setDecideFormatFromContent(true);
    reader.setAutoTransform(true);  // (a photo taken upright: its pixels turned, as it is shown)
    const QByteArray had = reader.format().toLower();
    const QImage image = reader.read();
    const QFileInfo in(file);
    if (image.isNull()) {
        error = QObject::tr("\"%1\" cannot be read.").arg(in.fileName());
        return std::nullopt;
    }
    QByteArray format = had;
    if ((format != "jpeg" && format != "jpg" && format != "webp" && format != "bmp") ||
        !QImageWriter::supportedImageFormats().contains(format)) {
        format = "png";
    }
    const QString suffix = format == had && !in.suffix().isEmpty() ? in.suffix() : QString::fromLatin1(format);
    const QByteArray folder = in.absolutePath().toUtf8();
    const std::string name = MarkdownImages::freeName(
            fs::path(std::u8string(folder.begin(), folder.end())), (in.completeBaseName() + QLatin1Char('.') + suffix).toStdString());
    QSaveFile to(in.absolutePath() + QLatin1Char('/') + QString::fromStdString(name));
    bool ok = to.open(QIODevice::WriteOnly);
    if (ok) {
        QImageWriter writer(&to, format);
        if (format != "png") {
            writer.setQuality(92);
        }
        ok = writer.write(changed(image, change)) && to.commit();
    }
    if (!ok) {
        error = QObject::tr("The picture could not be saved in %1.").arg(in.absolutePath());
        return std::nullopt;
    }
    md::images::changed();
    return name;
}

std::string withFile(std::string_view source, std::string_view link, const std::string& name) {
    const size_t slash = link.rfind('/');
    if (source.substr(0, 3) == "![[") {  // (Obsidian's "![[figure.png|200]]": the name as it is)
        const size_t size = std::min(source.find('|'), source.find("]]"));
        return "![[" + std::string(link.substr(0, slash == std::string_view::npos ? 0 : slash + 1)) + name +
               std::string(source.substr(std::min(size, source.size())));
    }
    const std::string folder(slash == std::string_view::npos ? std::string_view() : link.substr(0, slash + 1));
    // (a folder with blanks written as "<my notes/a.png>": it needs no "<" then)
    const std::string address = DocumentImages::linkEncoded(md::images::percentDecoded(folder)) +
                                DocumentImages::linkEncoded(name);
    std::string out(source);
    if (const size_t at = link.empty() ? std::string_view::npos : source.rfind(link); at != std::string_view::npos) {
        size_t from = at;
        size_t to = at + link.size();
        if (from > 0 && to < source.size() && source[from - 1] == '<' && source[to] == '>') {
            --from;
            ++to;
        }
        // (written as an address, not as the picture's words)
        if (from > 0 && (source[from - 1] == '(' || source[from - 1] == '"' || source[from - 1] == '\'' ||
                         source[from - 1] == '=' || source[from - 1] == ' ')) {
            return out.replace(from, to - from, address);
        }
    }
    const size_t open = source.find('[');
    const size_t close = source.find(']');
    const std::string words = open != std::string_view::npos && close != std::string_view::npos && close > open
                                      ? std::string(source.substr(open + 1, close - open - 1))
                                      : std::string();
    return "![" + words + "](" + address + ")";
}

bool relink(DocumentSession& session, CanvasView* view, const Picture& picture, const std::string& with) {
    if (session.isReadOnly()) {
        return false;
    }
    MarkdownEditor* editor = view ? view->getMarkdownEditor() : nullptr;
    const auto there = [&] {
        Document* doc = session.getDocument();
        std::shared_lock lock(*doc);
        if (picture.page >= doc->getPageCount()) {
            return false;
        }
        const PageRef page = doc->getPage(picture.page);
        const auto boxes = md::boxesOf(*page);
        return std::find(boxes.begin(), boxes.end(), picture.box) != boxes.end() &&
               picture.box->getText().compare(picture.from, picture.source.size(), picture.source) == 0;
    };
    if (!there()) {
        return false;
    }
    if (editor && editor->edits(picture.box)) {
        // One of the steps of the text being written; the cursor stays where it is in the text
        const size_t from = *editor->offsetInText(picture.box, picture.from);
        const size_t to = from + picture.source.size();
        const auto moved = [&](size_t offset) {
            return offset >= to ? offset - picture.source.size() + with.size() : std::min(offset, from + with.size());
        };
        if (editor->text().compare(from, picture.source.size(), picture.source) != 0) {
            return false;
        }
        editor->applyEdit({from, to, with, moved(editor->anchorPosition()), moved(editor->cursorPosition())});
        return true;
    }
    if (editor) {
        view->endTextEditing();  // (another text: done first)
        if (!there()) {
            return false;
        }
    }
    for (const replace::Target& t: replace::targets(session)) {
        if (t.pageText ? t.page > picture.page : t.box != picture.box) {
            continue;
        }
        MarkdownSession md(session);
        if (!replace::begin(session, md, t)) {
            continue;
        }
        for (const MarkdownSession::PagePart& part: md.parts()) {
            if (part.box != picture.box) {
                continue;
            }
            const size_t from = part.part.begin + picture.from - std::min(picture.from, part.part.prefix);
            std::string text = md.text();
            if (text.compare(from, picture.source.size(), picture.source) != 0) {
                return false;
            }
            md.update(text.replace(from, picture.source.size(), with));
            md.finish();  // (one undo step)
            return true;
        }
    }
    return false;
}

}  // namespace xqt::MarkdownPictures
