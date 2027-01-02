/*
 * xournal-qt: Markdown written on the page, as in Typora or Obsidian's live preview.
 *
 * The text is shown formatted while it is typed. The block with the cursor shows its Markdown, the marks dimmed (a
 * heading keeps its size, bold stays bold). The cursor and the selection are places in the source. The page's text
 * flows over its pages (MarkdownSession), and the cursor goes with it from page to page.
 *
 * The box with the cursor is drawn by this editor (at once, as typed); the renderer leaves it out while it is
 * edited (Text::setInEditing), the other pages' boxes are drawn as always.
 *
 * Keys: typing, Enter (a new paragraph; in a list the next item, on an empty item the list ends; in code a line),
 * Shift+Enter (a line of the same paragraph), Backspace / Delete, the arrows (with Ctrl: words; Up / Down on the
 * lines as drawn), Home / End (the line; with Ctrl: the text), Shift for selecting, Ctrl+A / C / X / V, Ctrl+Z /
 * Ctrl+Shift+Z (in the text being written; afterwards the whole edit is one undo step), Ctrl+B / I / E / K (bold,
 * italic, code, link), Ctrl+1 / 2 / 3 / 0 (headings), Tab / Shift+Tab (list levels), Escape (done). The formatting
 * keys and the formatting bar's tools are md::format's (applyEdit).
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <algorithm>
#include <memory>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <QElapsedTimer>
#include <QPointF>
#include <QString>
#include <cairo.h>

#include "CanvasTextInput.h"
#include "MarkdownSession.h"
#include "editor/SourceEdit.h"
#include "MdEditSet.h"
#include "MdFormat.h"

namespace xoj::view {
class OverlayView;
}

class QTextDocument;

namespace xqt {

class SourceLanguage;

class CanvasView;
class DocumentSession;

class MarkdownEditor final: public CanvasTextInput {
public:
    /// Start writing on a page (page coordinates): the page's text (`pageText`), or the text box drawn at (x, y),
    /// or a new one there. The cursor goes where the page was tapped.
    MarkdownEditor(CanvasView& view, DocumentSession& session, size_t page, bool pageText, double x, double y,
                   const md::Style& style);
    /// Done: the edit is one undo step.
    ~MarkdownEditor() override;
    /// Back to the text as it was, instead.
    void cancel();
    /// MarkdownSession::addToStep
    void addToStep(UndoActionPtr action) { md.addToStep(std::move(action)); }

    CanvasPage& getPage() const override;
    bool contains(double x, double y) const override;
    /// A press on a page (page coordinates): on the text, the cursor goes there (true); elsewhere nothing (false).
    bool tap(CanvasPage& page, double x, double y);
    /// A press anywhere on a page of the text (a text file edited: TextFile), not only on the text: the cursor goes
    /// to the nearest place of the text on that page (true); false if the text is not on that page.
    bool tapAnywhere(CanvasPage& page, double x, double y);
    /// A press on a check box of the text being written (page coordinates): it is switched (the cursor stays).
    bool toggleCheckBox(CanvasPage& page, double x, double y);
    void mousePressed(double x, double y) override;
    void mouseMoved(double x, double y) override;
    void mouseReleased() override;
    /// How code in a fenced block is written, as in the source editor (EditorSettings; the app sets it): the command on
    /// keys ("": none), whether brackets and quotes are written in pairs, the spaces of a step.
    struct CodeKeys {
        std::function<QString(int key, int modifiers)> command;
        std::function<bool()> pairs;
        std::function<int()> indent;
        /// What may be written at this byte of a Markdown text, after what the input method is still writing (CellSuggestions.h);
        /// nullopt: not in a cell
        std::function<std::optional<CodeSuggestions>(const std::string& text, size_t cursor, const std::string& composed, bool asked)> suggest;
        /// The call there (CanvasTextInput::signature)
        std::function<QVariantMap(const std::string& text, size_t cursor, const std::string& composed)> signature;
    };
    /// These keys ask for suggestions
    static bool asksSuggestions(const QKeyEvent& e);
    bool inCell() const override;
    CodeSuggestions codeSuggestions(bool asked) const override;
    QVariantMap signature() const override;
    void replaceByCode(size_t bytes, const std::string& snippet) override;
    static void setCodeKeys(CodeKeys keys);
    bool keyPressed(const QKeyEvent* e, bool& finish) override;
    bool wantsKeyEvent(const QKeyEvent* e) const override;
    void inputMethodEvent(const QInputMethodEvent* e) override;
    QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;
    QRectF cursorRectOnPage() const override;
    std::string textBeforeCursor() const override;
    std::string referableText() const override;
    std::optional<md::obsidian::TypedLink> typedLink() const override;
    void replaceBeforeCursor(size_t bytes, const std::string& text) override;

    /// Draws the box with the cursor, the selection and the cursor (page coordinates of getPage()). A sticky note's
    /// text is clipped to the note, as it is drawn when done (with the "more below" mark when it goes on below).
    void paint(cairo_t* cr) const;
    /// A sticky note's text: the cursor is below the note's bottom (what is typed there is not seen: the window says
    /// so, qt/docs/features/sticky-notes.md)
    bool cursorBelowNote() const;
    /// The note of a note's text (page coordinates of getPage(); nothing: not a note's text)
    std::optional<QRectF> noteRect() const;
    void setFontSize(double size);
    /// The text's own size, chosen while writing (the format bar): sizes written as HTML at the selection give way to it.
    /// One undo step in the text being written.
    void chooseFontSize(double size);
    double fontSize() const { return md.fontSize(); }

    /// The handle that sets the width of a text box (MarkdownBoxResize): where it is (page coordinates of getPage(),
    /// at the middle of the box's right edge, just outside it). Nothing for the page's text, which goes from margin to
    /// margin.
    std::optional<QPointF> widthHandle() const;
    /// The text box's left edge and width (its wrap width; points).
    double boxLeft() const { return parts.empty() ? 0 : originOf(0).x(); }
    double boxWidth() const { return md.boxStyle().width; }
    /// A new width of the text box: its text flows anew at once (a drag; not an undo step, see recordWidthChange).
    void setBoxWidth(double width);
    /// The box's width was changed from `before` (a drag ended): one undo step in the text being written.
    void recordWidthChange(double before);

    /// What is written, to open it beside the page: a page (the page's text: its first page) and, for a text box, a
    /// point on it.
    struct Target {
        size_t page = 0;
        bool pageText = true;
        double x = 0;
        double y = 0;
    };
    Target target() const;
    /// This box is (a page of) the text being written.
    bool edits(const Text* box) const {
        return box && std::any_of(parts.begin(), parts.end(), [box](const Part& p) { return p.box == box; });
    }
    const std::string& text() const { return md.text(); }
    /// Where an offset of a box's own text is in text() (nothing: not a box of this text).
    std::optional<size_t> offsetInText(const Text* box, size_t local) const;
    /// The cursor and the other end of the selection (source offsets).
    size_t cursorPosition() const { return caret; }
    size_t anchorPosition() const { return anchor; }
    /// The selected part of the source ("": nothing selected), for the look-up actions (qt/docs/features/citations.md).
    QString selectedText() const {
        const size_t from = std::min(caret, anchor), to = std::max(caret, anchor);
        return QString::fromStdString(md.text().substr(from, to - from));
    }
    /// Put the cursor at a source offset (e.g. where it was before the text was read again).
    void setCursorPosition(size_t offset);
    /// A change made by a formatting tool (md::format, the formatting bar): text[from, to) is replaced, then the
    /// selection is set. One undo step in the text being written.
    void applyEdit(const md::format::Edit& change);
    /// The app's own changes of the text beside what is written (the results of cells, qt/docs/features/calc-cells.md): no step of
    /// their own, they belong to the last one, and what was undone can still be redone. The cursor, the selection and the view stay.
    void changeBeside(const md::EditSet& edits);
    /// The text on its pages (its other texts that change with it: MarkdownSession::changeOther)
    MarkdownSession& pages() { return md; }
    /// An input method is writing a word that is not in the text yet
    bool composing() const { return !preedit.empty(); }
    /// Plain text (a .txt): no Markdown formatting.
    bool isPlain() const { return plain; }
    /// Undo and redo in the text being written (Ctrl+Z / Ctrl+Shift+Z).
    bool canUndo() const { return !undoStack.empty(); }
    bool canRedo() const { return !redoStack.empty(); }
    void undo() { undoEdit(false); }
    void redo() { undoEdit(true); }

private:
    using Part = MarkdownSession::PagePart;

    // --- places ---------------------------------------------------------------------------------------------------
    size_t partOf(size_t offset) const;
    size_t localOf(size_t part, size_t offset) const;
    size_t sourceOf(size_t part, size_t local) const;
    /// The box's text as drawn (with the input method's text not yet typed, at the cursor).
    std::string shownText(size_t part) const;
    md::Style styleOf(size_t part) const;
    QPointF originOf(size_t part) const;
    /// The layout of a part's box (the box with the cursor: its block as source). Valid until the next layout.
    const md::Layout& layoutOf(size_t part) const;
    /// The source offset at a point of a part's page (page coordinates).
    size_t hit(size_t part, double x, double y) const;
    QRectF caretRect() const;
    QRectF boxRect(size_t part) const;

    // --- changes --------------------------------------------------------------------------------------------------
    enum class EditKind { Typing, Other };
    /// Replace source[from, to) by `with`; the cursor goes after it.
    void edit(size_t from, size_t to, const std::string& with, EditKind kind = EditKind::Other);
    void insert(const std::string& s, EditKind kind = EditKind::Typing);
    void removeSelection();
    bool hasSelection() const { return caret != anchor; }
    /// The text changed (or the cursor): the pages follow, the cursor is shown (and scrolled to).
    void changed(bool textChanged, bool follow = true);
    void moveCursor(size_t to, bool keepAnchor);
    void setCurrent(size_t part);
    /// A page's box is drawn otherwise (another block as its source, or formatted again): searched again.
    void drawnAsWrittenChanged(const PageRef& page);

    // --- keys -----------------------------------------------------------------------------------------------------
    void newLine(bool soft);
    /// The cursor at the end of a list item or quote line with nothing but its mark: where the mark begins (npos:
    /// not so).
    size_t emptyItemMark() const;
    void indent(bool in);
    /// The code of a fenced block: its lines without the fences and the last line break
    struct Code {
        size_t begin = 0;
        size_t end = 0;
        std::string language;
    };
    /// The one with the cursor and the whole selection
    std::optional<Code> codeHere() const;
    /// A command or a sign of the source editor (SourceLanguage) on that code: one undo step; false: it does nothing here
    bool codeCommand(const QString& command);
    bool codeTyped(QChar sign);
    bool codeDo(const std::function<std::optional<source::Selection>(const SourceLanguage&, QTextDocument&, source::Selection)>& what);
    static QString codeCommandOn(const QKeyEvent& e);
    /// A press: the cursor there; again the word, then the line; with Shift the selection goes to there
    void press(size_t part, size_t at, double x, double y);
    /// Where the block drawn as its source is (while the mouse selects it stays the one pressed on: nothing moves)
    size_t writingAt() const { return dragging && partOf(anchor) == current ? anchor : caret; }
    size_t verticalMove(bool down) const;
    size_t prevChar(size_t pos) const;
    size_t nextChar(size_t pos) const;
    /// The line of a bookmark comment (qt/docs/features/bookmarks.md, "Markdown") that `pos` is on: [its start, the
    /// start of the next line). It is not drawn, so the cursor is never on it: it goes past it (the way it moved; see
    /// outsideBookmark), and deleting next to it deletes the whole line.
    std::optional<std::pair<size_t, size_t>> bookmarkLineAt(size_t pos) const;
    size_t outsideBookmark(size_t pos, bool forward) const;
    size_t wordBoundary(size_t pos, bool forward) const;
    void undoEdit(bool redo);

    CanvasView& view;
    DocumentSession& session;
    MarkdownSession md;
    std::vector<Part> parts;
    size_t current = 0;           ///< the part with the cursor
    Text* editing = nullptr;      ///< its box, left out by the renderer while it is edited
    CanvasPage* page = nullptr;   ///< its page (with this editor's view)
    size_t rawBegin = md::NO_SOURCE;  ///< where the block drawn as its source begins (in the box's text)
    size_t caret = 0;
    size_t anchor = 0;
    size_t lastCaret = 0;         ///< the cursor as last shown (which way it moved)
    bool dragging = false;        ///< the mouse selects
    double dragShift = 0;         ///< the text pressed on went down by this, as its block is drawn with its fences now
    mutable std::pair<size_t, bool> cellAt{0, false};  ///< inCell() for this text and cursor (their hash)
    int clicks = 0;               ///< on one place
    QPointF clickedAt;
    QElapsedTimer sinceClick;
    std::string preedit;          ///< the input method's text not yet typed
    /// A step: the changes of the text (not whole texts, which would be too much for a long file).
    struct Change {
        md::EditSet edits;
        size_t caretBefore = 0;
        size_t caretAfter = 0;
        double widthBefore = 0;  ///< a change of the box's width (the text stays): from, to (0: not one)
        double widthAfter = 0;
        double sizeBefore = 0;  ///< a change of the text's font size: from, to (0: not one)
        double sizeAfter = 0;
    };
    std::vector<Change> undoStack;
    std::vector<Change> redoStack;
    bool lastWasTyping = false;
    size_t typedTo = 0;  ///< with it: what is typed there belongs to the last step
    bool plain = false;  ///< plain text (a .txt): no Markdown keys
    bool raw = false;    ///< a Markdown file's source (MdRaw.h): the Markdown keys, lines as they are typed
    QRectF lastArea;
    /// A sticky note's text: the note as it is now (its rectangle clips the text; read at every change)
    std::optional<sticky::Look> note;
};

}  // namespace xqt
