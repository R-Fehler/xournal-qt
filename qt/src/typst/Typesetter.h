/*
 * xournal-qt: what turns Typst text into pages (qt/docs/features/typst.md). The app only knows this interface: the
 * compiler behind it is a Rust library that is opened at run time (RustTypesetter.h, TypstLibrary.h) and may be
 * missing; tests use one of their own.
 *
 * Places in the source are positions in the QString that was given (UTF-16, as QTextDocument counts), whatever the
 * compiler counts in. Places on the pages are PDF points from a page's top left.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QRectF>
#include <QString>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "filesystem.h"

namespace xqt::typst {

/// An error or a warning, and where.
struct Diagnostic {
    bool error = true;
    QString message;
    QString hints;   ///< what the compiler suggests, a line each
    QString file;    ///< another file it is in (from the document's folder); "": the file asked for (Request::current), or no place
    int line = 0;    ///< from 1; 0: it has no place
    int column = 0;  ///< from 1, in characters
    qsizetype start = -1, end = -1;  ///< in the file asked for: the text it is about; -1: elsewhere, or no place
    /// As the compiler gave it: the file (from the document's folder; "": the document itself) and its bytes there
    /// (-1: no place), for the same diagnostic in another of the document's files (diagnosticsFor)
    QString source;
    qint64 startByte = -1, endByte = -1;
    bool operator==(const Diagnostic&) const = default;
};

/// `found` as they are for another file of the same document: `current` (from the document's folder, "": the
/// document itself) with the text `text`; `mainName`: the document's own name ("main.typ").
inline std::vector<Diagnostic> diagnosticsFor(std::vector<Diagnostic> found, const QString& current,
                                              const QString& text, const QString& mainName) {
    const auto position = [&](qint64 wanted) {
        qint64 byte = 0;
        qsizetype i = 0;
        for (; i < text.size() && byte < wanted; ++i) {
            const char16_t c = text[i].unicode();
            byte += c < 0x80 ? 1 : c < 0x800 || QChar::isSurrogate(c) ? 2 : 3;
        }
        return i;
    };
    for (Diagnostic& d: found) {
        const bool here = d.source == current;
        d.file = here ? QString() : d.source.isEmpty() ? mainName : d.source;
        d.start = d.end = -1;
        if (here && d.startByte >= 0 && d.startByte <= d.endByte) {
            d.start = position(d.startByte);
            d.end = position(d.endByte);
        }
    }
    return found;
}

/// A place in the source, or in a file the document includes.
struct SourcePlace {
    QString file;            ///< from the document's folder; "": the file asked for (Request::current)
    qsizetype position = 0;  ///< (in another file: the line, from 1)
};
/// A place on the pages.
struct PagePlace {
    int page = 0;       ///< from 0
    QRectF box;         ///< what stands there
    double caret = 0;   ///< where in the box the place is, from its left
    bool exact = true;  ///< false: what is nearest to the place
};

/// Something that may be written at the cursor (Typeset::suggest)
struct Suggestion {
    enum Kind { Syntax, Function, Type, Parameter, Constant, Path, Package, Label, Font, Symbol };
    Kind kind = Syntax;
    QString label;   ///< shown
    QString apply;   ///< written; `${name}` marks a place to fill in
    QString detail;  ///< a line about it
};
/// They replace the text from `from` to the cursor
struct Suggestions {
    qsizetype from = -1;
    std::vector<Suggestion> items;
};
/// What a thing in the text is (Typeset::describe)
struct Description {
    QString text;
    bool code = false;  ///< Typst code (shown as such), else a text
};
/// Where something is defined (Typeset::definition)
struct Definition {
    /// From the document's folder ("" the document itself), as Diagnostic::source
    QString file;
    /// Bytes of its UTF-8; -1, -1: the file as a whole
    qint64 startByte = -1, endByte = -1;
    /// The same in the file asked for, when it is there (else -1)
    qsizetype start = -1, end = -1;
};


/// A labelled element or a figure of a document (Typeset::landmarks)
struct Landmark {
    bool figure = false;
    QString label;  ///< without <>; "" none
    QString title;  ///< a figure's caption, else its text
    int page = 0;   ///< 0-based
    QPointF at;     ///< points from the page's top left
    QString file;   ///< from the document's folder ("" the document itself)
    qint64 startByte = 0;  ///< where it is written in that file
};

/// A document that was made: its places, and its PDF for others. Any thread, one call at a time.
class Typeset {
public:
    virtual ~Typeset() = default;
    /// What of the source a place of a page comes from.
    virtual std::optional<SourcePlace> sourceAt(int page, QPointF at) const = 0;
    /// Where a position of the file asked for (Request::current) is on the pages.
    virtual std::optional<PagePlace> pageOf(qsizetype position) const = 0;
    /// The PDF to give away, with the structure that screen readers use. False if it cannot be made (`error`).
    virtual bool exportPdf(std::string& pdf, QString& error) const = 0;
    /// The same document, its places those of another of its files (as Request::current, with its text); nullptr: it
    /// cannot be had so.
    virtual std::shared_ptr<const Typeset> forFile(const QString& current, const QString& text) const = 0;

    // Writing help (qt/docs/features/typst.md, "Writing help"): about the file asked for as it is *now* (`text`, which
    // may differ from what was compiled), at `position` in it. Slow on a big document (up to `limitMs`): ask on a
    // thread of its own. Without it (an older library, the tests' fake): nothing.
    /// What may be written there; `asked`: Ctrl+Space, not only typed
    virtual Suggestions suggest(const QString& text, qsizetype position, bool asked, int limitMs) const {
        (void)text, (void)position, (void)asked, (void)limitMs;
        return {};
    }
    /// What the thing there is
    virtual std::optional<Description> describe(const QString& text, qsizetype position, int limitMs) const {
        (void)text, (void)position, (void)limitMs;
        return std::nullopt;
    }
    /// Where the thing there is defined, if in a file of the document
    virtual std::optional<Definition> definition(const QString& text, qsizetype position, int limitMs) const {
        (void)text, (void)position, (void)limitMs;
        return std::nullopt;
    }
    /// Its labelled elements and figures, in its order (Go to a heading, when searching)
    virtual std::vector<Landmark> landmarks(int limitMs) const {
        (void)limitMs;
        return {};
    }
};

enum class Status {
    Ok,           ///< the document is there (perhaps with warnings)
    Errors,       ///< the source has errors
    TimedOut,     ///< it took longer than allowed
    Cancelled,    ///< cancel()
    OutOfMemory,  ///< it wanted more memory than allowed
    Failed,       ///< the compiler could not do its work (the reason is a Diagnostic without a place)
};

struct Page {
    double width = 0, height = 0;
    quint64 hash = 0;  ///< the same as long as the page looks the same
};

struct Result {
    Status status = Status::Failed;
    std::string pdf;  ///< the pages, for the screen
    std::vector<Page> pages;
    std::vector<Diagnostic> diagnostics;
    std::vector<QString> files;               ///< the other files the document read or looked for (absolute)
    std::vector<QString> missingPackages;     ///< packages it imports that are not here ("@preview/name:1.2.3")
    std::shared_ptr<const Typeset> document;  ///< (Ok)
};

struct Request {
    QString text;
    fs::path file;    ///< the document (absolute): its folder is what it may read
    int limitMs = 0;  ///< 0: as long as it takes
    /// Texts that win over files of the folder (absolute): files open in the window, not yet saved
    std::vector<std::pair<fs::path, QString>> overlays;
    /// The file whose places are asked for (an included one, from the document's folder, "a/b.typ"), and its text;
    /// "": the document itself
    QString current;
    QString currentText;
};

/// Typesets one text after the other, each much like the one before. One thread calls typeset().
class Typesetter {
public:
    virtual ~Typesetter() = default;
    /// Waits until it is done, the limit is over, or cancel() was called.
    virtual Result typeset(const Request& request) = 0;
    /// Any thread: the running call returns at once as Cancelled, and so do all after it. A typesetter that returned
    /// Cancelled, TimedOut or OutOfMemory is of no use any more: make another.
    virtual void cancel() = 0;
};

/// Makes a typesetter; nullptr and `why` when there is none here.
using Factory = std::function<std::unique_ptr<Typesetter>(QString* why)>;

}  // namespace xqt::typst
