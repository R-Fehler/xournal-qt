/*
 * Xournal++
 *
 * Abstract interface for usage by the file parsers to be implemented by classes
 * constructing a Document.
 *
 * @author Xournal++ Team
 * https://github.com/xournalpp/xournalpp
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "util/Color.h"

#include "filesystem.h"

class LineStyle;
class PageType;
class Point;
class StrokeCapStyle;
class StrokeTool;
class TextAlignment;

namespace xoj::util {
struct Matrix;
template <typename T>
struct Size;
}  // namespace xoj::util

class DocumentBuilderInterface {
public:
    DocumentBuilderInterface() = default;
    virtual ~DocumentBuilderInterface() = default;

    virtual void addDocument(std::u8string creator, int fileVersion) = 0;
    /// xournal-qt: the page "Add page" adds in this document (qt/docs/features/add-page.md); after addDocument
    virtual void setDocumentAddPageChoice(const std::string& /*choice*/) {}
    virtual void finalizeDocument() = 0;
    virtual void addPage(double width, double height) = 0;
    /// xournal-qt: the page's space for notes (model/NoteSpace.h); after addPage
    virtual void setPageNoteSpace(double /*left*/, double /*top*/, double /*right*/, double /*bottom*/) {}
    /// xournal-qt: the page's bookmark label (qt/docs/features/bookmarks.md); after addPage
    virtual void setPageBookmark(const std::string& /*label*/) {}
    /// xournal-qt: the page's voice memos (qt/docs/features/audio.md); after addPage
    virtual void setPageAudio(const std::string& /*memos*/) {}
    virtual void finalizePage() = 0;
    virtual void addAudioAttachment(const fs::path& filename) = 0;
    virtual void setBgName(const std::string& name) = 0;
    virtual void setBgSolid(const PageType& bg, Color color) = 0;
    virtual void setBgPixmap(bool attach, const fs::path& filename) = 0;
    virtual void setBgPixmapCloned(size_t pageNr) = 0;
    virtual void setBgPdf(size_t pageno) = 0;
    virtual void loadBgPdf(bool attach, const fs::path& filename) = 0;
    virtual void addLayer(const std::optional<std::string_view>& name) = 0;
    virtual void finalizeLayer() = 0;
    virtual void addStroke(StrokeTool tool, Color color, double width, int fill, StrokeCapStyle capStyle,
                           const LineStyle& lineStyle, fs::path filename, size_t timestamp) = 0;
    /// xournal-qt: the stroke's fill color (qt/pen-styles); after addStroke
    virtual void setStrokeFillColor(Color /*color*/) {}
    /// xournal-qt: the group of the element begun last (stroke, text, image, teximage, link; qt/groups)
    virtual void setElementGroup(uint32_t /*group*/) {}
    /// xournal-qt: when the element begun last was made, ms since 1970 UTC (the same five tags; qt/timeline)
    virtual void setElementCreated(int64_t /*ms*/) {}
    /// xournal-qt: the data a plugin keeps on the element begun last (the same five tags; ADR 0008)
    virtual void setElementData(std::string /*data*/) {}
    virtual void setStrokePoints(std::vector<Point> pointVector, bool hasPressure) = 0;
    virtual void finalizeStroke() = 0;
    virtual void addText(std::string font, double size, xoj::util::Matrix matrix, Color color,
                         std::optional<double> wrap, std::optional<TextAlignment> align, bool justify,
                         fs::path filename, size_t timestamp) = 0;
    virtual void setTextContents(std::string contents) = 0;
    virtual void finalizeText() = 0;
    virtual void addImageLegacy(double left, double top, double right, double bottom,
                                std::optional<xoj::util::Size<double>> size) = 0;
    virtual void addImage(xoj::util::Matrix matrix) = 0;
    virtual void setImageData(std::string data) = 0;
    virtual void setImageAttachment(const fs::path& filename) = 0;
    virtual void finalizeImage() = 0;
    virtual void addTexImageLegacy(double left, double top, double right, double bottom, std::string text,
                                   std::optional<xoj::util::Size<double>> size) = 0;
    virtual void addTexImage(xoj::util::Matrix matrix, std::string text) = 0;
    virtual void setTexImageData(std::string data) = 0;
    virtual void setTexImageAttachment(const fs::path& filename) = 0;
    virtual void finalizeTexImage() = 0;
    virtual void addLink(TextAlignment align, std::string font, double size, xoj::util::Matrix matrix, Color color,
                         std::string url) = 0;
    virtual void setLinkContent(std::string contents) = 0;
    virtual void finalizeLink() = 0;

    /**
     * Store an error for retrieval through `getErrorMessages()` and print it
     * to the console as a warning.
     */
    virtual void logError(const std::string& error) = 0;
};
