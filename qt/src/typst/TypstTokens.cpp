#include "TypstTokens.h"

#include <algorithm>
#include <array>
#include <string_view>

namespace xqt::typst {

namespace {
// The modes that can be open, one char each; digits are raw blocks (see RAW)
constexpr char TEXT = '[';        ///< a content block
constexpr char CODE = '{';        ///< a code block
constexpr char PAREN = '(';       ///< in code: arguments, arrays
constexpr char STATEMENT = 'L';   ///< #let, #set, …: code until the end of the line or a ";"
constexpr char BRANCH = 'I';      ///< #if, #for, #while: code until its block has ended
constexpr char EXPRESSION = 'E';  ///< #name: what follows without a space
constexpr char FORMULA = '$';
constexpr char COMMENT = '*';
constexpr char STRING = '"';
constexpr char RAW = 'a';  ///< 'a' + the number of backticks (3 to 20)

constexpr std::array<std::u16string_view, 22> KEYWORDS{
        u"let",    u"set",   u"show",     u"import",  u"include", u"if", u"else", u"for",  u"while", u"in",   u"as",
        u"return", u"break", u"continue", u"context", u"and",     u"or", u"not",  u"none", u"auto",  u"true", u"false"};

bool isKeyword(QStringView word) {
    return std::any_of(KEYWORDS.begin(), KEYWORDS.end(), [&](std::u16string_view k) { return word == QStringView(k); });
}
bool isNameStart(QChar c) { return c.isLetter() || c == u'_'; }
bool isName(QChar c) { return c.isLetterOrNumber() || c == u'_' || c == u'-'; }

class Lexer {
public:
    Lexer(QStringView line, OpenModes& open): line(line), open(open) {}

    std::vector<Token> run() {
        if (open.isEmpty() || open.back() == TEXT) {
            lineStart();
        }
        while (at < line.size()) {
            const qsizetype before = at;
            const qsizetype depth = open.size();
            step();
            if (at == before && open.size() == depth) {
                ++at;  // (never stand still)
            }
        }
        // What ends with the line
        while (!open.isEmpty() && (open.back() == STATEMENT || open.back() == EXPRESSION || open.back() == BRANCH)) {
            open.chop(1);
        }
        return std::move(tokens);
    }

private:
    char mode() const { return open.isEmpty() ? TEXT : open.back(); }
    QChar now() const { return peek(0); }
    QChar peek(qsizetype n) const { return at + n >= 0 && at + n < line.size() ? line[at + n] : QChar(); }
    bool ahead(QStringView text) const { return line.mid(at).startsWith(text); }
    void add(qsizetype start, qsizetype end, TokenKind kind) {
        if (end > start) {
            tokens.push_back({start, end - start, kind});
        }
    }
    void take(qsizetype n, TokenKind kind) {
        n = std::min(n, line.size() - at);
        add(at, at + n, kind);
        at += n;
    }

    void step() {
        const char m = mode();
        // (a raw block of 3 to 20 backticks; "{" lies above them)
        if (m >= RAW + 3 && m <= RAW + 20) {
            return raw(m - RAW);
        }
        switch (m) {
            case COMMENT:
                return comment();
            case STRING:
                return string();
            case FORMULA:
                return formula();
            case EXPRESSION:
                return expression();
            case TEXT:
                return text();
            default:
                return code();
        }
    }

    // --- everywhere ---
    bool commentHere() {
        if (ahead(u"//")) {
            take(line.size() - at, TokenKind::Comment);
            return true;
        }
        if (ahead(u"/*")) {
            take(2, TokenKind::Comment);
            open += COMMENT;
            return true;
        }
        return false;
    }
    void comment() {
        const qsizetype start = at;
        for (; at < line.size(); ++at) {
            if (ahead(u"*/")) {
                at += 2;
                open.chop(1);
                break;
            }
            if (ahead(u"/*")) {
                open += COMMENT;
                ++at;
            }
        }
        add(start, at, TokenKind::Comment);
    }
    void string() {
        const qsizetype start = at;
        for (; at < line.size(); ++at) {
            if (now() == u'\\') {
                ++at;
            } else if (now() == u'"') {
                ++at;
                open.chop(1);
                break;
            }
        }
        at = std::min(at, line.size());
        add(start, at, TokenKind::String);
    }
    bool rawHere() {
        if (now() != u'`') {
            return false;
        }
        qsizetype ticks = 1;
        while (peek(ticks) == u'`') {
            ++ticks;
        }
        if (ticks == 2) {
            take(2, TokenKind::Raw);
        } else if (ticks == 1) {
            const qsizetype end = line.indexOf(u'`', at + 1);
            take(end < 0 ? line.size() - at : end + 1 - at, TokenKind::Raw);
        } else {
            take(ticks, TokenKind::Raw);
            open += static_cast<char>(RAW + std::min<qsizetype>(ticks, 20));
        }
        return true;
    }
    void raw(int ticks) {
        const qsizetype start = at;
        for (int run = 0; at < line.size() && run < ticks; ++at) {
            run = now() == u'`' ? run + 1 : 0;
            if (run == ticks) {
                open.chop(1);
            }
        }
        add(start, at, TokenKind::Raw);
    }
    bool labelHere() {
        if (now() != u'<' || !isName(peek(1))) {
            return false;
        }
        qsizetype n = 1;
        while (isName(peek(n)) || peek(n) == u'.' || peek(n) == u':') {
            ++n;
        }
        if (peek(n) != u'>') {
            return false;
        }
        take(n + 1, TokenKind::Label);
        return true;
    }
    qsizetype nameLength(qsizetype from) const {
        qsizetype n = from;
        if (!isNameStart(peek(n))) {
            return 0;
        }
        while (isName(peek(n))) {
            ++n;
        }
        return n - from;
    }
    /// "#" and the code after it, in a text or a formula
    bool codeHere() {
        if (now() != u'#') {
            return false;
        }
        const QChar next = peek(1);
        if (next == u'(' || next == u'{' || next == u'[' || next == u'"' || next == u'$' || next == u'`') {
            take(1, TokenKind::Mark);
            open += EXPRESSION;
            return true;
        }
        const qsizetype n = nameLength(1);
        if (n == 0) {
            if (next.isDigit()) {
                take(1, TokenKind::Mark);
                number();
                return true;
            }
            return false;
        }
        const QStringView word = line.mid(at + 1, n);
        if (isKeyword(word)) {
            take(1 + n, TokenKind::Keyword);
            if (word == u"if" || word == u"for" || word == u"while") {
                open += BRANCH;
            } else if (word != u"none" && word != u"auto" && word != u"true" && word != u"false" && word != u"break" &&
                       word != u"continue") {
                open += STATEMENT;
            }
        } else {
            take(1 + n, TokenKind::Function);
            open += EXPRESSION;
        }
        return true;
    }
    void number() {
        const qsizetype start = at;
        while (at < line.size() &&
               (now().isLetterOrNumber() || now() == u'%' || (now() == u'.' && peek(1).isDigit()))) {
            ++at;
        }
        add(start, at, TokenKind::Number);
    }
    /// One of ( [ { $ " that opens something
    bool openHere() {
        switch (now().unicode()) {
            case u'(':
                open += PAREN;
                break;
            case u'[':
                open += TEXT;
                take(1, TokenKind::Mark);
                return true;
            case u'{':
                open += CODE;
                break;
            case u'$':
                open += FORMULA;
                break;
            case u'"':
                open += STRING;
                add(at, at + 1, TokenKind::String);
                ++at;
                return true;
            default:
                return false;
        }
        take(1, TokenKind::Mark);
        return true;
    }

    // --- text ---
    void lineStart() {
        qsizetype n = 0;
        while (peek(n).isSpace()) {
            ++n;
        }
        qsizetype signs = 0;
        while (peek(n + signs) == u'=') {
            ++signs;
        }
        if (signs > 0 && (peek(n + signs) == u' ' || n + signs >= line.size())) {
            add(n, line.size(), TokenKind::Heading);
            at = n + signs;
            return;
        }
        const QChar c = peek(n);
        const auto ends = [&](qsizetype length) { return peek(n + length).isSpace() || n + length >= line.size(); };
        if ((c == u'-' || c == u'+' || c == u'/') && ends(1)) {
            add(n, n + 1, TokenKind::ListMark);
            at = n + 1;
        } else if (c.isDigit()) {
            qsizetype digits = 1;
            while (peek(n + digits).isDigit()) {
                ++digits;
            }
            if (peek(n + digits) == u'.' && ends(digits + 1)) {
                add(n, n + digits + 1, TokenKind::ListMark);
                at = n + digits + 1;
            }
        }
    }
    /// *strong* and _emphasis_: from the sign to its partner in this line
    bool styledHere(char16_t sign, TokenKind kind, qsizetype& until) {
        if (now() != sign) {
            return false;
        }
        const bool inWord = at > 0 && line[at - 1].isLetterOrNumber() && peek(1).isLetterOrNumber();
        if (at < until || inWord) {
            ++at;
            return true;
        }
        for (qsizetype i = at + 1; i < line.size(); ++i) {
            if (line[i] == u'\\') {
                ++i;
            } else if (line[i] == sign) {
                add(at, i + 1, kind);
                until = i + 1;
                break;
            }
        }
        ++at;
        return true;
    }
    void text() {
        if (commentHere() || rawHere() || codeHere() || labelHere() ||
            styledHere(u'*', TokenKind::Strong, strongUntil) || styledHere(u'_', TokenKind::Emphasis, emphasisUntil)) {
            return;
        }
        const QChar c = now();
        if (c == u']' && !open.isEmpty()) {
            open.chop(1);
            take(1, TokenKind::Mark);
            branchEnded();
        } else if (c == u'\\') {
            take(ahead(u"\\u{") ? std::max<qsizetype>(line.indexOf(u'}', at) + 1 - at, 2) : 2, TokenKind::Escape);
        } else if (c == u'$') {
            openHere();
        } else if (c == u'@' && isNameStart(peek(1))) {
            qsizetype n = 1;
            while (isName(peek(n)) || ((peek(n) == u'.' || peek(n) == u':') && isName(peek(n + 1)))) {
                ++n;
            }
            take(n, TokenKind::Label);
        } else if (ahead(u"https://") || ahead(u"http://")) {
            qsizetype n = 0;
            while (at + n < line.size() && !peek(n).isSpace() && peek(n) != u']' && peek(n) != u')') {
                ++n;
            }
            take(n, TokenKind::Link);
        } else {
            ++at;
        }
    }

    // --- code ---
    /// After a block closed: "#if … { }" is over unless an "else" follows
    void branchEnded() {
        if (mode() != BRANCH) {
            return;
        }
        qsizetype n = 0;
        while (peek(n).isSpace()) {
            ++n;
        }
        if (!line.mid(at + n).startsWith(u"else")) {
            open.chop(1);
        }
    }
    /// After "#name": its arguments and fields, as long as nothing is between
    void expression() {
        const QChar c = now();
        if (c == u'(' || c == u'[' || c == u'{' || c == u'$' || c == u'"' || c == u'`') {
            const bool once = c == u'{' || c == u'$' || c == u'"' || c == u'`';
            if (once) {
                open.chop(1);
            }
            if (c == u'`') {
                rawHere();
            } else {
                openHere();
            }
        } else if (c == u'.' && isNameStart(peek(1))) {
            ++at;
            take(nameLength(0), TokenKind::Function);
        } else {
            open.chop(1);
            if (c == u';') {
                ++at;
            }
        }
    }
    void code() {
        if (commentHere() || rawHere() || labelHere() || openHere()) {
            return;
        }
        const QChar c = now();
        const char m = mode();
        if (c == u')' || c == u'}' || c == u']') {
            const char wanted = c == u')' ? PAREN : c == u'}' ? CODE : TEXT;
            // A statement in a block ends with it
            qsizetype i = open.size() - 1;
            while (i >= 0 && (open[i] == STATEMENT || open[i] == BRANCH || open[i] == EXPRESSION)) {
                --i;
            }
            if (i >= 0 && open[i] == wanted) {
                open.truncate(i);
                take(1, TokenKind::Mark);
                branchEnded();
            } else {
                ++at;
            }
        } else if (c == u';' && (m == STATEMENT || m == BRANCH)) {
            open.chop(1);
            ++at;
        } else if (c.isDigit()) {
            number();
        } else if (const qsizetype n = nameLength(0); n > 0) {
            const QStringView word = line.mid(at, n);
            const QChar after = peek(n);
            if (isKeyword(word)) {
                take(n, TokenKind::Keyword);
            } else if (after == u'(' || after == u'[') {
                take(n, TokenKind::Function);
            } else {
                at += n;
            }
        } else {
            ++at;
        }
    }

    // --- formulas ---
    void formula() {
        const qsizetype start = at;
        if (commentHere() || codeHere()) {
            return;
        }
        const QChar c = now();
        if (c == u'$') {
            open.chop(1);
            take(1, TokenKind::Mark);
            branchEnded();
        } else if (c == u'"') {
            openHere();
        } else if (c == u'\\') {
            take(2, TokenKind::Escape);
        } else if (c.isLetter()) {
            while (at < line.size() && line[at].isLetterOrNumber()) {
                ++at;
            }
            add(start, at, at - start > 1 ? TokenKind::Function : TokenKind::Formula);
        } else {
            ++at;
            add(start, at, TokenKind::Formula);
        }
    }

    QStringView line;
    OpenModes& open;
    qsizetype at = 0;
    qsizetype strongUntil = 0, emphasisUntil = 0;
    std::vector<Token> tokens;
};
}  // namespace

std::vector<Token> tokenize(QStringView line, OpenModes& open) { return Lexer(line, open).run(); }

}  // namespace xqt::typst
