/*
 * xournal-qt: the pictures drawn in a Markdown text, one by one (qt/docs/features/md-images.md, "The menu of a
 * picture"): which one is at a place, and a turned, cropped or smaller copy of it in place of it. The copy is a new file
 * beside the old one, which stays; the text's link then names the copy, as one undo step.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <optional>
#include <string>
#include <string_view>

#include <QImage>
#include <QRectF>
#include <QSize>
#include <QString>

class Text;

namespace xqt {
class CanvasView;
class DocumentSession;
}

namespace xqt::MarkdownPictures {

/// A picture of a Markdown text (the page's, a text box's or a sticky note's).
struct Picture {
    size_t page = 0;
    const Text* box = nullptr;  ///< the text it is in (compared only: it may be gone)
    size_t from = 0;            ///< where it is written in the box's text
    size_t to = 0;
    std::string source;         ///< what is written there: "![A gear](notes.assets/gear.png)"
    std::string link;           ///< its address
    QString file;               ///< the file shown ("": a picture from the web)
    QSize size;                 ///< pixels
};

/// The picture drawn at a place of a page (page coordinates). Takes the document's lock (shared).
std::optional<Picture> at(DocumentSession& session, size_t page, double x, double y);

/// The app can write a changed copy of it: a picture of pixels (not SVG) in a file.
bool canChange(const Picture& picture);

/// A change, in this order.
struct Change {
    int turns = 0;               ///< quarter turns clockwise (0-3)
    QRectF part{0, 0, 1, 1};     ///< what stays of the turned picture (fractions of it)
    int width = 0;               ///< then this many pixels wide, the height with it (0: as it is)
    bool isNone() const { return turns % 4 == 0 && part == QRectF(0, 0, 1, 1) && width <= 0; }
};
/// How big the changed picture is.
QSize sizeAfter(QSize size, const Change& change);
QImage changed(const QImage& image, const Change& change);

/// A changed copy of a picture file written beside it, under a free name ("gear (2).png"; a kind that is not written,
/// or a GIF, becomes a PNG): its file name, or nullopt with `error`.
std::optional<std::string> writeChanged(const QString& file, const Change& change, QString& error);

/// What is written for a picture, with another file of the same folder: "![A gear](notes.assets/gear%20(2).png)", an
/// <img>'s src. One written by reference ("![A gear][1]") gets an address of its own.
std::string withFile(std::string_view source, std::string_view link, const std::string& name);

/// The text with this in place of what was written for the picture: one undo step (in the text being written: one of its
/// steps). `view`: the view that may be writing it (may be null). False if the picture is not there any more, or the
/// text may not change.
bool relink(DocumentSession& session, CanvasView* view, const Picture& picture, const std::string& with);

}  // namespace xqt::MarkdownPictures
