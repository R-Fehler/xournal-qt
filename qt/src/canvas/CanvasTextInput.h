/*
 * xournal-qt: text typed on the canvas (the text tool): a text box (TextEditor) or Markdown written on the page
 * (MarkdownEditor). The canvas item gives it the keys and the input method, the page the presses and drags.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <optional>
#include <string>
#include <vector>

#include <QRectF>
#include <QVariant>
#include <QVariantMap>

#include "model/OverlayBase.h"

#include "MdObsidian.h"

class QInputMethodEvent;
class QKeyEvent;

namespace xqt {

class CanvasPage;

class CanvasTextInput: public OverlayBase {
public:
    ~CanvasTextInput() override = default;
    /// The page with the cursor.
    virtual CanvasPage& getPage() const = 0;
    /// The point (page coordinates, of getPage()) is on the text.
    virtual bool contains(double x, double y) const = 0;
    virtual void mousePressed(double x, double y) = 0;
    virtual void mouseMoved(double x, double y) = 0;
    /// The press that selected (mouseMoved) ended
    virtual void mouseReleased() {}
    /// Returns false if the key is not for the editor. `finish` is set for Escape.
    virtual bool keyPressed(const QKeyEvent* e, bool& finish) = 0;
    /// Whether the editor wants this key instead of an application shortcut.
    virtual bool wantsKeyEvent(const QKeyEvent* e) const = 0;
    virtual void inputMethodEvent(const QInputMethodEvent* e) = 0;
    virtual QVariant inputMethodQuery(Qt::InputMethodQuery query) const = 0;
    /// The cursor, in page coordinates (of getPage()).
    virtual QRectF cursorRectOnPage() const = 0;

    // --- emoji (EmojiCompletion) --------------------------------------------------------------------------------
    /// The text of the cursor's line before the cursor (UTF-8), with the input method's text not yet typed at its
    /// end; empty while text is selected.
    virtual std::string textBeforeCursor() const = 0;
    /// The whole text, if it is Markdown with labels that can be referred to ("@fig:gear", MdReferences.h).
    virtual std::string referableText() const { return {}; }
    /// The [[link being typed there, if it is Markdown.
    virtual std::optional<md::obsidian::TypedLink> typedLink() const { return std::nullopt; }
    // --- code (`calc` and `js` cells) ---------------------------------------------------------------------------
    struct CodeSuggestions {
        struct Item {
            std::string label, detail, apply;  ///< apply: as source::insertSnippet takes it
            std::string arguments;             ///< of a function: "(Function; [Lower limit])"
        };
        size_t bytes = 0;  ///< of the end of textBeforeCursor(): what is replaced
        std::vector<Item> items;
    };
    /// The cursor is in the code of such a cell
    virtual bool inCell() const { return false; }
    /// What may be written there now. `asked`: with the keys for it (else only just after typing)
    virtual CodeSuggestions codeSuggestions(bool asked) const { (void)asked; return {}; }
    /// The function whose brackets the cursor is in, and its arguments ({}: none; SignatureHint.qml says what is in it)
    virtual QVariantMap signature() const { return {}; }
    virtual void replaceByCode(size_t bytes, const std::string& snippet) { replaceBeforeCursor(bytes, snippet); }

    /// Replaces the last `bytes` bytes of textBeforeCursor() by `text` (a shortcode by its emoji; 0: `text` is
    /// inserted at the cursor, in place of a selection). The input method's text not yet typed is dropped (its part
    /// before those bytes is kept, as typed).
    virtual void replaceBeforeCursor(size_t bytes, const std::string& text) = 0;
};

}  // namespace xqt
