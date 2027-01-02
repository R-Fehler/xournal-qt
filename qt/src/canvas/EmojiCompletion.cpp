#include "EmojiCompletion.h"

#include <algorithm>
#include <cctype>
#include <cstddef>

#include <QKeyEvent>

#include "CanvasTextInput.h"
#include "MdReferences.h"

namespace xqt {

namespace {
constexpr char CELL = '\x01';  ///< begins the query of a cell: the line before the cursor
}

void EmojiCompletion::takeCode(const CanvasTextInput& input, bool asked) {
    items.clear();
    CanvasTextInput::CodeSuggestions found = input.codeSuggestions(asked);
    codeBytes = found.bytes;
    for (auto& i: found.items) {
        if (items.size() == LIMIT) {
            break;
        }
        items.push_back({std::move(i.label), std::move(i.detail), std::move(i.apply), true, std::move(i.arguments), true});
    }
    current = -1;
}

bool EmojiCompletion::ask(const CanvasTextInput& input) {
    if (!input.inCell()) {
        return false;
    }
    dismissed.clear();
    query = CELL + input.textBeforeCursor();
    takeCode(input, true);
    return true;
}

bool EmojiCompletion::update(const CanvasTextInput* input, const LinkSource& links) {
    std::string typed;
    std::optional<md::obsidian::TypedLink> link;
    if (input && input->inCell()) {
        typed = CELL + input->textBeforeCursor();
    } else if (links && input && (link = input->typedLink())) {
        typed = "[[" + link->text;
    } else if (input) {
        const std::string before = input->textBeforeCursor();
        if (const std::string_view name = emoji::typedShortcode(before); !name.empty()) {
            typed = ":" + std::string(name);
        } else {
            typed = std::string(md::refs::typedReference(before));
        }
    }
    if (typed == query) {
        return false;
    }
    query = typed;
    const auto more = [&] {  // (in a cell: only the word is typed on)
        return query.empty() || query[0] != CELL ||
               std::all_of(query.begin() + static_cast<std::ptrdiff_t>(dismissed.size()), query.end(),
                           [](unsigned char c) { return std::isalnum(c) || c == '_' || c >= 0x80; });
    };
    if (query.rfind(dismissed, 0) != 0 || !more()) {
        dismissed.clear();  // (another shortcode; the one closed with Escape stays closed while it is typed on)
    }
    const bool was = active();
    items.clear();
    current = 0;
    if (!query.empty() && dismissed.empty()) {
        if (query[0] == CELL) {
            takeCode(*input, false);
        } else if (link) {
            for (LinkSuggestion& s: links(*link)) {
                items.push_back({std::move(s.name), std::move(s.detail), std::move(s.text), true});
            }
        } else if (query[0] == ':') {
            for (const emoji::Completion& c: emoji::complete(std::string_view(query).substr(1), LIMIT)) {
                items.push_back({c.emoji->emoji, std::string(c.name), c.emoji->emoji});
            }
        } else {
            for (md::refs::Suggestion& s: md::refs::complete(input->referableText(), query, LIMIT)) {
                items.push_back({std::move(s.shown), s.text.empty() ? s.id : std::move(s.text), "@" + s.id, true});
            }
        }
    }
    return was || active();
}

bool EmojiCompletion::keyPressed(const QKeyEvent* e, CanvasTextInput& input) {
    if (!active() || (e->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))) {
        return false;
    }
    const int n = static_cast<int>(items.size());
    switch (e->key()) {
        case Qt::Key_Up:
            current = current < 0 ? n - 1 : (current + n - 1) % n;
            return true;
        case Qt::Key_Down:
            current = (current + 1) % n;
            return true;
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Tab:
            if (current < 0 && e->key() != Qt::Key_Tab) {
                items.clear();
                return false;  // (a new line)
            }
            choose(std::max(current, 0), input);
            return true;
        case Qt::Key_Escape:
            dismiss();
            return true;
        default:
            return false;
    }
}

void EmojiCompletion::choose(int index, CanvasTextInput& input) {
    if (index < 0 || index >= static_cast<int>(items.size())) {
        return;
    }
    const std::string text = items[static_cast<size_t>(index)].text;
    const bool code = items[static_cast<size_t>(index)].code;
    const size_t bytes = query.size();
    items.clear();
    query.clear();
    if (code) {
        input.replaceByCode(codeBytes, text);
        query = CELL + input.textBeforeCursor();
    } else {
        input.replaceBeforeCursor(bytes, text);
    }
}

void EmojiCompletion::dismiss() {
    dismissed = query;
    items.clear();
}

}  // namespace xqt
