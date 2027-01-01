/*
 * xournal-qt: emoji shortcodes completed while typing on the page (text boxes, Markdown, the .md editor).
 *
 * ":" and at least two letters before the cursor (":smi") open a list of emoji (😄 smile, 😃 smiley, ...; the names are
 * GitHub's, EmojiData.h). Up / Down choose, Enter or Tab (or a tap on one) puts the emoji in place of the shortcode,
 * Escape closes the list until another shortcode is typed. Typing goes on as always.
 *
 * In a Markdown text "@" offers its labels the same way ("@fig:ge": fig. 3, A gear; MdReferences.h), and "[[" the
 * documents of the library (LinkSuggestion.h).
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <string>
#include <vector>

#include "EmojiData.h"
#include "LinkSuggestion.h"

class QKeyEvent;

namespace xqt {

class CanvasTextInput;

class EmojiCompletion {
public:
    struct Suggestion {
        std::string sign;  ///< the emoji, or how the label is referred to ("fig. 3"), or a document's name
        std::string name;  ///< its shortcode, or the label's caption, or the document's folder
        std::string text;  ///< what is put in place of what was typed
        bool label = false;
        std::string arguments = {};  ///< of a function in a cell
        bool code = false;  ///< of a cell: `text` is a snippet, and none is chosen until Up or Down (Enter is a new line; Tab takes the first)
    };
    static constexpr size_t LIMIT = 8;

    /// The text or the cursor of `input` changed (nullptr: nothing is being written): the suggestions follow.
    /// Returns whether they changed (shown, closed, others). `links`: who knows the documents to link to (may be empty).
    bool update(const CanvasTextInput* input, const LinkSource& links = {});
    /// The suggestions of a cell, asked for (Ctrl+Space); false: it is not in one
    bool ask(const CanvasTextInput& input);
    /// Whether suggestions are shown.
    bool active() const { return !items.empty(); }
    const std::vector<Suggestion>& suggestions() const { return items; }
    int selected() const { return current; }

    /// A key while the list is shown: Up / Down, Enter / Tab, Escape. Returns whether it took the key.
    bool keyPressed(const QKeyEvent* e, CanvasTextInput& input);
    /// Puts suggestion `index` in place of the shortcode typed.
    void choose(int index, CanvasTextInput& input);
    /// Closes the list until another shortcode is typed.
    void dismiss();

private:
    void takeCode(const CanvasTextInput& input, bool asked);
    size_t codeBytes = 0;   ///< what a suggestion of a cell replaces
    std::string query;      ///< the shortcode typed, with its ":", the reference with its "@", or the link with its "[["
    std::string dismissed;  ///< closed with Escape for this query
    std::vector<Suggestion> items;
    int current = 0;
};

}  // namespace xqt
