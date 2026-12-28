/*
 * xournal-qt: the parts of Typst text that are shown in colours (TypstHighlighter), read line by line and without the
 * compiler: it works where the library is missing, while the text has errors, and on every key.
 *
 * It knows Typst's three modes (text, code after "#", formulas in "$ $") and what lasts over the end of a line: open
 * brackets, block comments, raw blocks, strings and formulas. It is not the compiler's parser: where a code expression
 * ends inside a text is decided by simple rules, so a colour can be wrong in odd places, never anything else.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QByteArray>
#include <QStringView>
#include <vector>

namespace xqt::typst {

enum class TokenKind {
    Heading,
    Strong,
    Emphasis,
    ListMark,
    Raw,      ///< `code`
    Label,    ///< <label> and @reference
    Link,     ///< https://…
    Escape,   ///< \# and the line break
    Formula,  ///< between $ and $
    Keyword,
    Function,
    String,
    Number,
    Comment,
    Mark,  ///< # $ and the signs around things
};

struct Token {
    qsizetype start = 0;
    qsizetype length = 0;
    TokenKind kind;
};

/// What is open at the end of a line, the innermost last ("": plain text). Opaque; equal: the same.
using OpenModes = QByteArray;

/// The tokens of a line (without its newline), a later one lying on top of those before; `open`: at the end of the
/// line before, then at the end of this one.
std::vector<Token> tokenize(QStringView line, OpenModes& open);

}  // namespace xqt::typst
