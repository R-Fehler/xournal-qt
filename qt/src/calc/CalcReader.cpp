#include "CalcReader.h"

#include <algorithm>
#include <cctype>
#include <optional>
#include <utility>

#include "CalcSymbols.h"

namespace xqt::calc {

namespace {

using Problem = Reading::Problem;
struct Failure {
    Problem problem;
    std::string what;
};
[[noreturn]] void fail(Problem p, std::string_view what) {
    std::string w(what.substr(0, 40));
    while (!w.empty() && what.size() > 40 && (static_cast<unsigned char>(w.back()) & 0x80)) {
        w.pop_back();  // (not within a sign)
    }
    throw Failure{p, w};
}

bool digit(char c) { return c >= '0' && c <= '9'; }
bool latin(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
bool space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

std::string trimmed(std::string_view s) {
    while (!s.empty() && space(s.front())) {
        s.remove_prefix(1);
    }
    while (!s.empty() && space(s.back())) {
        s.remove_suffix(1);
    }
    return std::string(s);
}
std::string without(std::string s, std::string_view what) {
    for (size_t at = 0; (at = s.find(what, at)) != std::string::npos;) {
        s.erase(at, what.size());
    }
    return s;
}
std::string replacedAll(std::string s, std::string_view from, std::string_view to) {
    for (size_t at = 0; (at = s.find(from, at)) != std::string::npos; at += to.size()) {
        s.replace(at, from.size(), to);
    }
    return s;
}

/// Units only, behind a number: the units (empty: it is something else)
Row unitsOfValue(const Row& r) {
    size_t i = !r.empty() && r[0].expr == "-" ? 1 : 0;
    const size_t start = i;
    while (i < r.size() && is(r[i], Role::Digit)) {
        ++i;
    }
    Row units(r.begin() + static_cast<std::ptrdiff_t>(i), r.end());
    const std::function<bool(const Row&)> only = [&](const Row& u) {
        return std::all_of(u.begin(), u.end(), [&](const Node& n) {
            return is(n, Role::Unit) || n.part == Part::Power || (n.part == Part::Fraction && only(n.boxes[0]) && only(n.boxes[1]));
        });
    };
    return i > start && only(units) ? units : Row();
}

/// The names of functions in notes, by the calculator's
std::string functionName(std::string_view n) {
    static constexpr std::pair<const char*, const char*> OTHER[] = {
            {"arcsin", "asin"}, {"arccos", "acos"}, {"arctan", "atan"}, {"arsinh", "asinh"}, {"arcosh", "acosh"},
            {"artanh", "atanh"}, {"lg", "log"},     {"log10", "log"},   {"nPr", "perm"},     {"nCr", "comb"},
            {"GCD", "gcd"},      {"LCM", "lcm"},    {"ggT", "gcd"},     {"kgV", "lcm"},      {"Pol", "pol"},
            {"Rec", "rec"}};
    for (const auto& [from, to]: OTHER) {
        if (n == from) {
            return to;
        }
    }
    static constexpr const char* OWN[] = {"sin",  "cos",   "tan",   "asin", "acos", "atan", "sinh", "cosh", "tanh", "asinh",
                                          "acosh", "atanh", "log",  "ln",   "perm", "comb", "gcd",  "lcm"};
    return std::any_of(std::begin(OWN), std::end(OWN), [&](const char* o) { return n == o; }) ? std::string(n) : std::string();
}

/// What LaTeX and the others share: the text, and pieces put together to a row.
class Reader {
public:
    Reader(std::string text, const Known& knows): s(std::move(text)), knows(knows) {}
    virtual ~Reader() = default;

    /// All of the text
    Row all() {
        Row r = row();
        if (p < s.size()) {
            fail(Problem::Incomplete, s.substr(p));
        }
        if (r.empty()) {
            fail(Problem::Incomplete, s);
        }
        return r;
    }

protected:
    std::string s;
    size_t p = 0;
    const Known& knows;
    int depth = 0;
    int integrals = 0;

    /// One piece of a formula, to the end of `out`
    virtual void item(Row& out) = 0;
    virtual void skip() = 0;
    /// At something that ends a row: a closing bracket, a separator that is not for a decimal, dx
    virtual bool atEnd() = 0;

    [[nodiscard]] char peek(size_t ahead = 0) const { return p + ahead < s.size() ? s[p + ahead] : '\0'; }
    bool eat(std::string_view what) {
        if (s.compare(p, what.size(), what) == 0) {
            p += what.size();
            return true;
        }
        return false;
    }
    struct Deeper {
        explicit Deeper(int& d): d(d) {
            if (++d > 40) {
                fail(Problem::TooLong, "");
            }
        }
        ~Deeper() { --d; }
        int& d;
    };

    Row row() {
        const Deeper deeper(depth);
        Row out;
        for (skip(); p < s.size() && !atEnd(); skip()) {
            const size_t before = p;
            item(out);
            if (p == before) {
                fail(Problem::Unknown, s.substr(p, 12));
            }
            if (out.size() > 400) {
                fail(Problem::TooLong, "");
            }
        }
        return out;
    }

    static Node part(Part kind, std::vector<Row> boxes) {
        Node n;
        n.part = kind;
        n.boxes = std::move(boxes);
        return n;
    }
    static Node closing() { return symbol(Role::Close, ")", ")"); }
    static void append(Row& to, Row what) { std::move(what.begin(), what.end(), std::back_inserter(to)); }
    static void appendInBrackets(Row& to, Row what) {
        to.push_back(symbol(Role::Open, "(", "("));
        append(to, std::move(what));
        to.push_back(closing());
    }
    /// A bracket around all of it is not needed in a box
    static Row stripped(Row r) {
        if (r.size() >= 2 && is(r[0], Role::Open) && r[0].expr == "(" && closeOf(r, 0) == r.size() - 1) {
            r.pop_back();
            r.erase(r.begin());
        }
        return r;
    }
    static void call(Row& to, const std::string& function, std::vector<Row> arguments) {
        to.push_back(*functionNode(function));
        for (size_t i = 0; i < arguments.size(); ++i) {
            if (i > 0) {
                to.push_back(symbol(Role::Separator, ";\\,", ";"));
            }
            append(to, stripped(std::move(arguments[i])));
        }
        to.push_back(closing());
    }

    /// `/`: a fraction of the value before it and the next one. 12 kN / 20 mm² is meant as it is written.
    void slash(Row& out) {
        size_t start = valueStart(out, out.size());
        while (start < out.size() && start > 0 && is(out[start], Role::Unit)) {
            const size_t before = valueStart(out, start);
            if (before == start || !(is(out[before], Role::Unit) || is(out[before], Role::Digit))) {
                break;
            }
            start = before;
        }
        if (start == out.size()) {
            fail(Problem::Incomplete, "/");
        }
        Row over(std::make_move_iterator(out.begin() + static_cast<std::ptrdiff_t>(start)), std::make_move_iterator(out.end()));
        out.resize(start);
        unitsOnly = is(over.back(), Role::Unit) || (over.size() > 1 && is(over[over.size() - 2], Role::Unit));
        Row under = factor();
        unitsOnly = false;
        const auto number = [](const Row& r) { return std::all_of(r.begin(), r.end(), [](const Node& n) { return is(n, Role::Digit) && n.expr != "."; }); };
        if (spacedNumber && start > 0 && is(out.back(), Role::Digit) && number(over) && number(under)) {
            // 1 3/4
            size_t whole = out.size();
            while (whole > 0 && is(out[whole - 1], Role::Digit)) {
                --whole;
            }
            Row w(std::make_move_iterator(out.begin() + static_cast<std::ptrdiff_t>(whole)), std::make_move_iterator(out.end()));
            out.resize(whole);
            out.push_back(part(Part::Mixed, {std::move(w), std::move(over), std::move(under)}));
        } else {
            out.push_back(part(Part::Fraction, {stripped(std::move(over)), stripped(std::move(under))}));
        }
        spacedNumber = false;
    }
    /// The next value with its powers and units
    Row factor() {
        Row f;
        skip();
        if (p >= s.size() || atEnd()) {
            fail(Problem::Incomplete, s);
        }
        if (peek() == '-') {
            item(f);
            skip();
        }
        item(f);
        while (p < s.size()) {
            const size_t before = p;
            skip();
            if (peek() == '^' || peek() == '!' || (is(f.back(), Role::Open)) ||
                ((is(f.back(), Role::Digit) || is(f.back(), Role::Unit) || f.back().part == Part::Power) && atUnit(f))) {
                item(f);
                continue;
            }
            p = before;
            break;
        }
        return f;
    }
    /// Units follow, for the value in `f`
    virtual bool atUnit(const Row& f) = 0;
    bool unitsOnly = false;     ///< behind `km/`: h is a unit
    bool spacedNumber = false;  ///< the number was apart from another: 1 3/4

    /// Digits, with either decimal sign. `comma`: a comma can be one here.
    void number(Row& out, bool comma) {
        if (!out.empty() && is(out.back(), Role::Digit)) {
            // (two numbers beside each other are none, except in 1 3/4)
            size_t end = p;
            while (digit(end < s.size() ? s[end] : '\0')) {
                ++end;
            }
            size_t slash = end;
            while (slash < s.size() && s[slash] == ' ') {
                ++slash;
            }
            if (slash >= s.size() || s[slash] != '/') {
                fail(Problem::Number, s.substr(p > 8 ? p - 8 : 0, end - (p > 8 ? p - 8 : 0)));
            }
            Row over;
            for (; p < end; ++p) {
                over.push_back(symbol(Role::Digit, std::string(1, s[p]), std::string(1, s[p])));
            }
            p = slash + 1;
            Row under;
            skip();
            while (digit(peek())) {
                under.push_back(symbol(Role::Digit, std::string(1, peek()), std::string(1, peek())));
                ++p;
            }
            size_t whole = out.size();
            while (whole > 0 && is(out[whole - 1], Role::Digit)) {
                --whole;
            }
            Row w(std::make_move_iterator(out.begin() + static_cast<std::ptrdiff_t>(whole)), std::make_move_iterator(out.end()));
            if (under.empty() || std::any_of(w.begin(), w.end(), [](const Node& n) { return n.expr == "."; })) {
                fail(Problem::Number, s);
            }
            out.resize(whole);
            out.push_back(part(Part::Mixed, {std::move(w), std::move(over), std::move(under)}));
            return;
        }
        const size_t start = p;
        int signs = 0;
        while (true) {
            if (digit(peek())) {
                out.push_back(symbol(Role::Digit, std::string(1, peek()), std::string(1, peek())));
                ++p;
                continue;
            }
            size_t length = 0;
            if (peek() == '.' && (digit(peek(1)) || p > start)) {
                length = 1;
            } else if (s.compare(p, 3, "{,}") == 0) {
                length = 3;
            } else if (comma && peek() == ',' && digit(peek(1)) && p > start) {
                length = 1;
            }
            if (length > 0) {
                if (++signs > 1) {
                    p += length;
                    while (digit(peek())) {
                        ++p;
                    }
                    fail(Problem::Number, s.substr(start, p - start));
                }
                out.push_back(symbol(Role::Digit, ".", "."));
                p += length;
                continue;
            }
            // 12\,000
            if (s.compare(p, 2, "\\,") == 0 && digit(peek(2)) && digit(peek(3)) && digit(peek(4)) && !digit(peek(5))) {
                p += 2;
                continue;
            }
            break;
        }
    }

    // --- Letters and x ---

    static bool isX(const Node& n) { return is(n, Role::Value) && n.expr == "x"; }
    static bool hasX(const Row& r) {
        return std::any_of(r.begin(), r.end(), [](const Node& n) { return isX(n) || std::any_of(n.boxes.begin(), n.boxes.end(), hasX); });
    }
    static void rename(Row& r, const std::string& expr) {
        for (Node& n: r) {
            if (is(n, Role::Value) && n.expr == expr) {
                n = *valueNode("x");
            }
            for (Row& b: n.boxes) {
                rename(b, expr);
            }
        }
    }
    /// The body of an integral or a sum over another letter than x, in x
    static Row inX(Row body, const std::string& variable) {
        if (variable != "x") {
            if (hasX(body)) {
                fail(Problem::Unsupported, "x, " + variable);
            }
            rename(body, valueNode(variable) ? variable : "xqt" + variable);
        }
        return stripped(std::move(body));
    }
    void letter(Row& out, const std::string& name) {
        if (ownCall(out, name)) {
            return;
        }
        if (const auto v = valueNode(name); v && name.size() == 1) {
            out.push_back(*v);
        } else if (const auto l = letterNode(name)) {
            // (those that have only one meaning)
            for (const Constant& c: constants()) {
                if (name == c.letter && name.find('_') != std::string::npos) {
                    out.push_back(*constantNode(c.expr));
                    return;
                }
            }
            out.push_back(*l);
        } else {
            fail(Problem::Unknown, name);
        }
    }
    /// A unit, also as kN/mm^2 or N·m
    bool unit(Row& out, const std::string& text) {
        std::string t = without(text, " ");
        const size_t line = t.find('/');
        if (line != std::string::npos && line > 0) {
            Row over;
            Row under;
            if (!unit(over, t.substr(0, line)) || !unit(under, t.substr(line + 1))) {
                return false;
            }
            out.push_back(part(Part::Fraction, {std::move(over), std::move(under)}));
            return true;
        }
        for (const char* dot: {"·", "⋅", "*"}) {
            if (const size_t at = t.find(dot); at != std::string::npos && at > 0) {
                return unit(out, t.substr(0, at)) && unit(out, t.substr(at + std::string(dot).size()));
            }
        }
        std::string power;
        for (const auto& [sign, n]: {std::pair("²", "2"), std::pair("³", "3")}) {
            if (t.ends_with(sign)) {
                power = n;
                t.resize(t.size() - std::string(sign).size());
            }
        }
        if (const size_t up = t.find('^'); up != std::string::npos) {
            power = without(without(t.substr(up + 1), "{"), "}");
            t.resize(up);
            if (power.empty() || !std::all_of(power.begin() + (power[0] == '-' ? 1 : 0), power.end(), digit)) {
                return false;
            }
        }
        std::optional<Node> u = unitNode(t);
        if (!u && !t.empty() && std::none_of(t.begin(), t.end(), [](char c) { return static_cast<unsigned char>(c) < 0x80 && !latin(c); }) && knows.unit && knows.unit(t)) {
            u = otherUnitNode(t);
        }
        if (!u) {
            return false;
        }
        out.push_back(*u);
        if (!power.empty()) {
            Row n;
            for (const char c: power) {
                n.push_back(c == '-' ? operatorNode("-") : symbol(Role::Digit, std::string(1, c), std::string(1, c)));
            }
            out.push_back(part(Part::Power, {std::move(n)}));
        }
        return true;
    }

    /// Signs that mean the same everywhere; false: none of them.
    bool sign(Row& out) {
        const auto one = [&](std::string_view what, Node n) {
            if (!eat(what)) {
                return false;
            }
            out.push_back(std::move(n));
            return true;
        };
        for (const auto& [from, to]: {std::pair("+/-", "±"), std::pair("±", "±"), std::pair("+", "+"), std::pair("-", "-"), std::pair("−", "-"), std::pair("*", "*"), std::pair("×", "*"),
                                      std::pair("·", "*"), std::pair("⋅", "*"), std::pair("÷", "/"), std::pair(":", "/"), std::pair("=", "=")}) {
            if (one(from, operatorNode(to))) {
                return true;
            }
        }
        if (one("!", symbol(Role::Postfix, "!", "!")) || one("π", *valueNode("pi")) || one("∞", *valueNode("infinity"))) {
            return true;
        }
        for (const auto& [from, n]: {std::pair("²", "2"), std::pair("³", "3")}) {
            if (eat(from)) {
                out.push_back(part(Part::Power, {{symbol(Role::Digit, n, n)}}));
                return true;
            }
        }
        if (eat("°")) {
            degrees(out);
            return true;
        }
        for (const char* minute: {"′", "″", "'"}) {
            if (!out.empty() && is(out.back(), Role::Digit) && eat(minute)) {
                out.push_back(symbol(Role::Sexagesimal, "^{\\circ}", ""));
                return true;
            }
        }
        if (static_cast<unsigned char>(peek()) >= 0x80) {
            for (const size_t length: {2, 3}) {
                if (const std::string g = greekFromSign(s.substr(p, length)); !g.empty()) {
                    p += length;
                    letter(out, g + below());
                    return true;
                }
            }
            size_t end = p + 1;
            while (end < s.size() && (static_cast<unsigned char>(s[end]) & 0xc0) == 0x80) {
                ++end;
            }
            const std::string what = s.substr(p, end - p);
            fail(Problem::Unknown, what);
        }
        return false;
    }
    /// ° behind a number, or of °C
    void degrees(Row& out) {
        const size_t before = p;
        skip();
        for (const char* scale: {"C", "F"}) {
            for (const std::string& written: {std::string("\\mathrm{") + scale + "}", std::string("\"") + scale + "\"", std::string(scale)}) {
                if (s.compare(p, written.size(), written) == 0 && !latin(peek(written.size()))) {
                    p += written.size();
                    out.push_back(*unitNode(std::string("°") + scale));
                    return;
                }
            }
        }
        p = before;
        if (out.empty()) {
            fail(Problem::Incomplete, "°");
        }
        out.push_back(symbol(Role::Sexagesimal, "^{\\circ}", ""));
    }
    /// What stands below a letter: "_max" ("": nothing)
    virtual std::string below() = 0;
    /// ( … ; … ) of a function of the user's: each value
    virtual std::vector<Row> valuesOfCall() = 0;
    /// A call of a function of the user's, its name read already; false: it is none
    bool ownCall(Row& out, const std::string& name) {
        if (!knows.functions.contains(name)) {
            return false;
        }
        const size_t behind = p;
        skip();
        if (peek() != '(') {
            p = behind;
            return false;
        }
        std::vector<Row> values = valuesOfCall();
        if (std::any_of(values.begin(), values.end(), [](const Row& r) { return r.empty(); })) {
            fail(Problem::Incomplete, name + "(");
        }
        out.push_back(ownFunctionNode(name));
        for (size_t i = 0; i < values.size(); ++i) {
            if (i > 0) {
                out.push_back(symbol(Role::Separator, ";\\,", ";"));
            }
            append(out, std::move(values[i]));
        }
        out.push_back(closing());
        return true;
    }
};

// --- LaTeX -----------------------------------------------------------------------------------------------------------------

class LatexReader: public Reader {
public:
    using Reader::Reader;

private:
    int bars = 0;
    bool pair = false;  ///< in nPr(5, 2): a comma separates

    std::string command() const {
        if (peek() != '\\') {
            return {};
        }
        size_t end = p + 1;
        while (end < s.size() && latin(s[end])) {
            ++end;
        }
        return s.substr(p + 1, std::max<size_t>(end - p - 1, 1));
    }
    void skip() override {
        static constexpr std::string_view IGNORED[] = {"left", "right", "big", "Big", "bigg", "Bigg", "bigl", "bigr", "Bigl", "Bigr", "displaystyle",
                                                       "textstyle", "limits", "nolimits", "quad", "qquad", ",", ";", ":", "!", " ", "nonumber", "notag"};
        while (p < s.size()) {
            if (space(peek()) || peek() == '~' || peek() == '&') {
                ++p;
                continue;
            }
            const std::string c = command();
            if (!c.empty() && std::find(std::begin(IGNORED), std::end(IGNORED), c) != std::end(IGNORED)) {
                p += c.size() + 1;
                if ((c == "left" || c == "right") && peek() == '.') {
                    ++p;
                }
                rightBar = c == "right";
                leftBar = c == "left";
                continue;
            }
            if (c == "label" || c == "tag") {
                p += c.size() + 1;
                (void) raw();
                continue;
            }
            break;
        }
    }
    bool rightBar = false;
    bool leftBar = false;

    /// dx, \mathrm{d}x
    size_t differential(std::string* variable = nullptr) const {
        for (const std::string_view d: {"\\mathrm{d}", "\\mathrm d", "\\text{d}", "\\dif", "\\dd", "d"}) {
            if (s.compare(p, d.size(), d) != 0) {
                continue;
            }
            size_t at = p + d.size();
            while (at < s.size() && s[at] == ' ') {
                ++at;
            }
            if (at < s.size() && latin(s[at]) && (at + 1 >= s.size() || !latin(s[at + 1]))) {
                if (variable) {
                    *variable = s[at];
                }
                return at + 1 - p;
            }
            if (at < s.size() && s[at] == '\\') {
                size_t end = at + 1;
                while (end < s.size() && latin(s[end])) {
                    ++end;
                }
                if (letterNode(s.substr(at + 1, end - at - 1))) {
                    if (variable) {
                        *variable = s.substr(at + 1, end - at - 1);
                    }
                    return end - p;
                }
            }
        }
        return 0;
    }
    bool atEnd() override {
        const char c = peek();
        return c == '}' || c == ')' || c == ']' || (c == '|' && bars > 0 && !leftBar) || (integrals > 0 && differential() > 0) || (pair && c == ',') ||
               (pair && c == ';');
    }
    bool atUnit(const Row&) override {
        const std::string c = command();
        return c == "mathrm" || c == "text" || c == "unit" || (peek() == '^' && s.compare(p, 7, "^\\circ ") == 0);
    }

    /// {…} as it is written
    std::string raw() {
        while (peek() == ' ') {
            ++p;
        }
        if (peek() != '{') {
            if (p >= s.size()) {
                fail(Problem::Incomplete, s);
            }
            if (const std::string c = command(); !c.empty()) {
                p += c.size() + 1;
                const bool wrap = c == "mathrm" || c == "text" || c == "textrm" || c == "mathit";
                return wrap ? raw() : "\\" + c;  // (F_\mathrm{max})
            }
            return std::string(1, s[p++]);
        }
        const size_t start = ++p;
        for (int d = 1; p < s.size(); ++p) {
            d += peek() == '{' ? 1 : peek() == '}' ? -1 : 0;
            if (d == 0) {
                return s.substr(start, p++ - start);
            }
        }
        fail(Problem::Incomplete, "{");
    }
    /// {…} or one sign, read
    Row argument() {
        while (peek() == ' ') {
            ++p;
        }
        if (eat("{")) {
            const int outside = std::exchange(bars, 0);
            const bool before = std::exchange(pair, false);
            Row r = row();
            bars = outside;
            pair = before;
            if (!eat("}")) {
                fail(Problem::Incomplete, p < s.size() ? s.substr(p) : "{");
            }
            return r;
        }
        Row r;
        if (digit(peek())) {
            r.push_back(symbol(Role::Digit, std::string(1, peek()), std::string(1, peek())));
            ++p;
        } else if (p < s.size()) {
            item(r);
        }
        if (r.empty()) {
            fail(Problem::Incomplete, s);
        }
        return r;
    }
    std::string below() override {
        const size_t before = p;
        while (peek() == ' ') {
            ++p;
        }
        if (!eat("_")) {
            p = before;
            return {};
        }
        std::string t = raw();
        for (const char* wrap: {"\\mathrm", "\\text", "\\textrm", "\\mathit", "{", "}", " ", ",", "\\"}) {
            t = without(t, wrap);
        }
        return "_" + t;
    }
    Row brackets(bool two = false, bool more = false) {
        ++p;
        const bool before = std::exchange(pair, two);
        const int outside = std::exchange(bars, 0);
        Row r = row();
        for (bool next = two; next && (peek() == ',' || peek() == ';'); next = more) {
            ++p;
            r.push_back(symbol(Role::Separator, ";\\,", ";"));
            append(r, row());
        }
        pair = before;
        bars = outside;
        if (peek() != ')' && peek() != ']') {
            fail(Problem::Incomplete, "(");
        }
        ++p;
        return r;
    }
    std::vector<Row> valuesOfCall() override {
        std::vector<Row> values(1);
        for (Node& n: brackets(true, true)) {
            if (is(n, Role::Separator)) {
                values.emplace_back();
            } else {
                values.back().push_back(std::move(n));
            }
        }
        return values;
    }
    void function(Row& out, std::string name) {
        std::optional<Row> power;
        std::optional<Row> base;
        for (skip(); peek() == '^' || peek() == '_'; skip()) {
            const bool up = peek() == '^';
            ++p;
            (up ? power : base) = argument();
        }
        const bool two = name == "perm" || name == "comb" || name == "gcd" || name == "lcm" || name == "pol" || name == "rec";
        if (power && power->size() == 2 && (*power)[0].expr == "-" && (*power)[1].expr == "1" && name[0] != 'l' && !two) {
            name.insert(0, "a");  // sin^{-1}
            power.reset();
        }
        Row in;
        if (peek() == '(' || peek() == '[') {
            in = brackets(two);
        } else {
            in = argumentWithoutBrackets();
        }
        if (in.empty()) {
            fail(Problem::Incomplete, name);
        }
        if (base) {
            if (name != "log") {
                fail(Problem::Unknown, name + "_");
            }
            out.push_back(part(Part::LogBase, {std::move(*base), std::move(in)}));
        } else {
            out.push_back(*functionNode(name));
            append(out, std::move(in));
            out.push_back(closing());
        }
        if (power) {
            out.push_back(part(Part::Power, {std::move(*power)}));
        }
    }
    /// \sin 2x: up to the next sign or function
    Row argumentWithoutBrackets() {
        Row in;
        for (skip(); p < s.size() && !atEnd(); skip()) {
            const std::string c = command();
            if (!in.empty() && (std::string_view("+-=*/").find(peek()) != std::string_view::npos || c == "cdot" || c == "times" || c == "div" ||
                                !functionName(c).empty() || peek() == '(')) {
                break;
            }
            item(in);
        }
        return in;
    }
    /// The limits below and above
    std::pair<std::string, std::string> limits(const std::string& of) {
        std::string from;
        std::string to;
        for (skip(); peek() == '_' || peek() == '^'; skip()) {
            const bool low = peek() == '_';
            ++p;
            (low ? from : to) = raw();
        }
        if (trimmed(from).empty() || trimmed(to).empty()) {
            fail(Problem::Incomplete, "\\" + of);
        }
        return {from, to};
    }
    Row read(const std::string& text) {
        const Deeper deeper(depth);
        LatexReader r(text, knows);
        r.depth = depth;
        return r.all();
    }
    void integral(Row& out) {
        const auto [from, to] = limits("int");
        ++integrals;
        const int outside = std::exchange(bars, 0);
        Row body = row();
        --integrals;
        bars = outside;
        std::string variable;
        const size_t length = differential(&variable);
        if (length == 0 || body.empty()) {
            fail(Problem::Incomplete, "\\int … dx");
        }
        p += length;
        out.push_back(part(Part::Integral, {inX(std::move(body), variable), read(from), read(to)}));
    }
    void sum(Row& out, Part kind) {
        const auto [from, to] = limits(kind == Part::Sum ? "sum" : "prod");
        const size_t equals = from.find('=');
        if (equals == std::string::npos) {
            fail(Problem::Incomplete, "\\sum_{" + from + "}");
        }
        const std::string variable = without(without(trimmed(from.substr(0, equals)), "{"), "}");
        Row body;
        for (skip(); p < s.size() && !atEnd() && peek() != '+' && peek() != '=' && !(peek() == '-' && !body.empty()); skip()) {
            item(body);
        }
        if (body.empty()) {
            fail(Problem::Incomplete, "\\sum");
        }
        out.push_back(part(kind, {inX(std::move(body), variable), read(from.substr(equals + 1)), read(to)}));
    }
    void fraction(Row& out) {
        const size_t start = p;
        const auto bare = [](std::string t) {
            for (const char* w: {"\\mathrm", "{", "}", " ", "\\,"}) {
                t = without(t, w);
            }
            return t;
        };
        const std::string over = bare(raw());
        const std::string under = bare(raw());
        if (over == "d" && under.size() == 2 && under[0] == 'd') {
            skip();
            if (peek() != '(' && peek() != '[') {
                fail(Problem::Incomplete, "\\frac{d}{d" + under.substr(1) + "}(…)_{" + under.substr(1) + "=…}");
            }
            Row body = brackets();
            skip();
            eat("|");
            skip();
            std::string at = eat("_") ? raw() : "";
            const size_t equals = at.find('=');
            if (equals == std::string::npos) {
                fail(Problem::Incomplete, "\\frac{d}{d" + under.substr(1) + "}(…)_{" + under.substr(1) + "=…}");
            }
            out.push_back(part(Part::Derivative, {inX(std::move(body), under.substr(1)), read(at.substr(equals + 1))}));
            return;
        }
        p = start;
        Row a = argument();
        Row b = argument();
        const auto number = [](const Row& r) {
            return !r.empty() && std::all_of(r.begin(), r.end(), [](const Node& n) { return is(n, Role::Digit) && n.expr != "."; });
        };
        if (!out.empty() && is(out.back(), Role::Digit) && number(a) && number(b)) {
            // 1 3/4, unless the number before has a decimal sign
            size_t whole = out.size();
            while (whole > 0 && is(out[whole - 1], Role::Digit)) {
                --whole;
            }
            Row w(out.begin() + static_cast<std::ptrdiff_t>(whole), out.end());
            if (number(w)) {
                out.resize(whole);
                out.push_back(part(Part::Mixed, {std::move(w), std::move(a), std::move(b)}));
                return;
            }
        }
        if (a.empty() || b.empty()) {
            fail(Problem::Incomplete, "\\frac");
        }
        out.push_back(part(Part::Fraction, {std::move(a), std::move(b)}));
    }
    /// Upright: a unit, a function, Ans
    void upright(Row& out, std::string t) {
        t = replacedAll(replacedAll(replacedAll(std::move(t), "\\mu", "µ"), "\\Omega", "Ω"), "^{\\circ}", "°");
        t = replacedAll(replacedAll(replacedAll(std::move(t), "^\\circ", "°"), "\\#", "#"), "\\cdot", "·");
        t = trimmed(without(without(std::move(t), "\\,"), "\\ "));
        if (ownCall(out, replacedAll(t, "\\_", "_"))) {
            return;
        }
        if (const std::string f = functionName(t); !f.empty()) {
            function(out, f);
        } else if (t == "Ans" || t == "PreAns" || t == "e" || t == "i") {
            out.push_back(*valueNode(t));
        } else if (t == "Ran#") {
            out.push_back(*valueNode("rand"));
        } else if (Row u; unit(u, without(t, " "))) {
            append(out, std::move(u));
        } else if (t.size() == 1 && latin(t[0])) {
            letter(out, t + below());
        } else {
            fail(Problem::Unknown, t);
        }
    }

    void item(Row& out) override {
        const char c = peek();
        if (digit(c) || (c == '.' && digit(peek(1)))) {
            number(out, !pair);
            return;
        }
        if (s.compare(p, 3, "{,}") == 0 && digit(peek(3))) {  // ({,}5)
            number(out, true);
            return;
        }
        if (c == '{') {
            append(out, argument());
            return;
        }
        if (c == '(' || c == '[') {
            appendInBrackets(out, brackets());
            return;
        }
        if (c == '|') {
            ++p;
            leftBar = false;
            ++bars;
            Row in = row();
            --bars;
            if (peek() != '|') {
                fail(Problem::Incomplete, "|");
            }
            ++p;
            out.push_back(part(Part::Abs, {std::move(in)}));
            return;
        }
        if (c == '^') {
            ++p;
            const size_t start = p;
            const std::string up = without(without(without(raw(), "{"), "}"), " ");
            if (up == "\\circ") {
                degrees(out);
                return;
            }
            if (up == "\\prime" || up == "\\prime\\prime") {
                out.push_back(symbol(Role::Sexagesimal, "^{\\circ}", ""));
                return;
            }
            p = start;
            if (out.empty()) {
                fail(Problem::Incomplete, "^");
            }
            out.push_back(part(Part::Power, {argument()}));
            return;
        }
        if (c == '/') {
            ++p;
            slash(out);
            return;
        }
        if (latin(c)) {
            ++p;
            letter(out, std::string(1, c) + below());
            return;
        }
        if (c == ';' || c == ',') {
            fail(Problem::Incomplete, s.substr(p > 6 ? p - 6 : 0, 12));
        }
        if (c != '\\') {
            if (!sign(out)) {
                fail(Problem::Unknown, std::string(1, c));
            }
            return;
        }
        const std::string name = command();
        const size_t start = p;
        p += name.size() + 1;
        if (name == "frac" || name == "dfrac" || name == "tfrac") {
            fraction(out);
        } else if (name == "sqrt") {
            skip();
            if (peek() == '[') {
                ++p;
                Row degree = row();
                if (!eat("]")) {
                    fail(Problem::Incomplete, "\\sqrt[");
                }
                Row of = argument();
                out.push_back(part(Part::NthRoot, {std::move(degree), std::move(of)}));
            } else {
                out.push_back(part(Part::Root, {argument()}));
            }
        } else if (name == "cdot" || name == "times" || name == "ast") {
            out.push_back(operatorNode("*"));
        } else if (name == "div") {
            out.push_back(operatorNode("/"));
        } else if (name == "blacktriangleright" || name == "to" || name == "rightarrow") {
            out.push_back(operatorNode("to"));
        } else if (name == "%") {
            out.push_back(symbol(Role::Postfix, "\\%", "*0.01", "%"));
        } else if (name == "pi") {
            out.push_back(*valueNode("pi"));
        } else if (name == "pm") {
            out.push_back(operatorNode("±"));
        } else if (name == "infty") {
            out.push_back(*valueNode("infinity"));
        } else if (name == "circ" || name == "degree") {
            degrees(out);
        } else if (name == "int") {
            integral(out);
        } else if (name == "sum") {
            sum(out, Part::Sum);
        } else if (name == "prod") {
            sum(out, Part::Product);
        } else if (name == "exp") {
            Row in = [&] { skip(); return peek() == '(' ? brackets() : argumentWithoutBrackets(); }();
            out.push_back(*valueNode("e"));
            out.push_back(part(Part::Power, {std::move(in)}));
        } else if (name == "binom") {
            Row a = argument();
            Row b = argument();
            call(out, "comb", {std::move(a), std::move(b)});
        } else if (name == "lvert" || name == "vert") {
            Row in;
            for (skip(); p < s.size() && command() != "rvert" && command() != "vert"; skip()) {
                item(in);
            }
            p += command().size() + 1;
            out.push_back(part(Part::Abs, {std::move(in)}));
        } else if (name == "mathrm" || name == "text" || name == "operatorname" || name == "textrm" || name == "unit") {
            upright(out, raw());
        } else if (name == "mathbf" || name == "boldsymbol" || name == "mathit" || name == "boxed" || name == "underline" || name == "bm") {
            append(out, argument());
        } else if (const std::string f = functionName(name); !f.empty()) {
            function(out, f);
        } else if (const std::string g = name.starts_with("var") ? name.substr(3) : name; letterNode(g) && g.size() > 1) {
            letter(out, g + below());
        } else {
            static constexpr std::string_view KNOWN[] = {"begin", "mp", "lim", "vec", "partial", "nabla", "le", "leq", "ge", "geq", "neq",
                                                         "iint", "oint", "min", "max", "det", "dots", "ldots", "cdots"};
            p = start;
            fail(std::find(std::begin(KNOWN), std::end(KNOWN), name) != std::end(KNOWN) ? Problem::Unsupported : Problem::Unknown, "\\" + name);
        }
    }
};

// --- Typst, Qalculate, plain text --------------------------------------------------------------------------------------------

class WordReader: public Reader {
public:
    WordReader(std::string text, const Known& knows, bool typst): Reader(std::move(text), knows), typst(typst) {}

private:
    bool typst;
    int commaSeparates = 0;
    int angles = 0;  ///< within sin( )
    int calls = 0;
    int bars = 0;

    void skip() override {
        while (p < s.size() && (space(peek()) || peek() == '&' || (typst && eatWord("thin")) || (typst && eatWord("quad")))) {
            if (p < s.size() && (space(peek()) || peek() == '&')) {
                ++p;
            }
        }
    }
    bool eatWord(std::string_view w) {
        if (s.compare(p, w.size(), w) != 0 || latin(peek(w.size())) || (p > 0 && latin(s[p - 1]))) {
            return false;
        }
        p += w.size();
        return true;
    }
    size_t differential(std::string* variable = nullptr) const {
        for (const std::string_view d: {"dif", "d"}) {
            size_t at = p + d.size();
            if (s.compare(p, d.size(), d) != 0 || (d == "dif" && (at >= s.size() || latin(s[at])))) {
                continue;
            }
            while (at < s.size() && s[at] == ' ') {
                ++at;
            }
            size_t end = at;
            while (end < s.size() && latin(s[end])) {
                ++end;
            }
            const std::string v = s.substr(at, end - at);
            if (v.size() == 1 || letterNode(v)) {
                if (variable) {
                    *variable = v;
                }
                return end - p;
            }
        }
        return 0;
    }
    bool atEnd() override {
        const char c = peek();
        return c == ')' || c == ']' || (calls > 0 && (c == ',' || c == ';')) || (c == '|' && bars > 0) || (integrals > 0 && differential() > 0);
    }
    [[nodiscard]] std::string word() const {
        size_t end = p;
        while (end < s.size() && (latin(s[end]) || (end > p && digit(s[end]) && s.compare(p, 5, "log10") == 0 && end < p + 5) ||
                                  (typst && s[end] == '.' && end + 1 < s.size() && latin(s[end + 1])))) {
            ++end;
        }
        return s.substr(p, end - p);
    }
    bool atUnit(const Row&) override {
        if (peek() == '"') {
            return typst;
        }
        if (!typst && s.compare(p, 2, "°") == 0 && (peek(2) == 'C' || peek(2) == 'F') && !latin(peek(3))) {
            return true;  // (600 J / 2 °C: not 300 J times °C)
        }
        const std::string w = word();
        return !typst && !w.empty() && w != "to" && w != "x" && unitNode(w) && peek(w.size()) != '(' && peek(w.size()) != '_';
    }
    std::string below() override {
        if (!eat("_")) {
            return {};
        }
        const bool open = eat("(");
        const bool quoted = eat("\"");
        size_t end = p;
        while (end < s.size() && (latin(s[end]) || digit(s[end]))) {
            ++end;
        }
        std::string t = s.substr(p, end - p);
        p = end;
        if ((quoted && !eat("\"")) || (open && !eat(")"))) {
            fail(Problem::Incomplete, "_");
        }
        return "_" + t;
    }
    /// (a, b) or (a; b)
    std::vector<Row> arguments() {
        skip();
        if (!eat("(")) {
            fail(Problem::Incomplete, s.substr(p > 8 ? p - 8 : 0, 12));
        }
        // With ; between them a comma is a decimal sign
        bool semicolon = false;
        int d = 1;
        for (size_t i = p; i < s.size() && d > 0; ++i) {
            d += s[i] == '(' ? 1 : s[i] == ')' ? -1 : 0;
            semicolon = semicolon || (d == 1 && s[i] == ';');
        }
        const int commas = std::exchange(commaSeparates, semicolon ? 0 : 1);
        const int outside = std::exchange(integrals, 0);
        const int barsOutside = std::exchange(bars, 0);
        ++calls;
        std::vector<Row> all;
        do {
            all.push_back(row());
        } while (eat(",") || eat(";"));
        --calls;
        commaSeparates = commas;
        integrals = outside;
        bars = barsOutside;
        if (!eat(")")) {
            fail(Problem::Incomplete, "(");
        }
        return all;
    }
    std::vector<Row> arguments(size_t count, const std::string& of) {
        std::vector<Row> all = arguments();
        if (all.size() != count || std::any_of(all.begin(), all.end(), [](const Row& r) { return r.empty(); })) {
            fail(Problem::Incomplete, of + "(");
        }
        return all;
    }
    std::vector<Row> valuesOfCall() override { return arguments(); }
    /// ( … ), without the brackets, or one piece
    Row group() {
        skip();
        if (peek() == '(') {
            std::vector<Row> one = arguments();
            if (one.size() != 1 || one[0].empty()) {
                fail(Problem::Incomplete, "(");
            }
            return std::move(one[0]);
        }
        Row r;
        if (peek() == '-') {
            item(r);
        }
        if (p >= s.size()) {
            fail(Problem::Incomplete, s);
        }
        item(r);
        return r;
    }
    void function(Row& out, const std::string& word) {
        std::string name = functionName(word);
        const bool two = name == "perm" || name == "comb" || name == "gcd" || name == "lcm" || name == "pol" || name == "rec";
        std::optional<Row> power;
        std::optional<Row> base;
        for (skip(); peek() == '^' || peek() == '_'; skip()) {
            const bool up = peek() == '^';
            ++p;
            (up ? power : base) = group();
        }
        if (power && power->size() == 2 && (*power)[0].expr == "-" && (*power)[1].expr == "1" && name[0] != 'l' && !two) {
            name.insert(0, "a");
            power.reset();
        }
        std::vector<Row> in;
        if (peek() == '(') {
            const bool angle = name == "sin" || name == "cos" || name == "tan";
            angles += angle ? 1 : 0;
            in = arguments();
            angles -= angle ? 1 : 0;
        } else {
            Row a;
            for (skip(); p < s.size() && !atEnd() && (a.empty() || std::string_view("+-=*/(").find(peek()) == std::string_view::npos); skip()) {
                const std::string w = this->word();
                if (!a.empty() && (w == "times" || w == "dot" || w == "div" || !functionName(w).empty())) {
                    break;
                }
                item(a);
            }
            in.push_back(std::move(a));
        }
        if (in.empty() || std::any_of(in.begin(), in.end(), [](const Row& r) { return r.empty(); }) || in.size() > 2 || (two && in.size() != 2)) {
            fail(Problem::Incomplete, word + "(");
        }
        if (name == "log" && (base || in.size() == 2)) {
            Row b = base ? std::move(*base) : std::move(in[1]);
            out.push_back(part(Part::LogBase, {std::move(b), std::move(in[0])}));
        } else if (base || (in.size() == 2 && !two)) {
            fail(Problem::Unknown, word);
        } else {
            out.push_back(*functionNode(name));
            for (size_t i = 0; i < in.size(); ++i) {
                if (i > 0) {
                    out.push_back(symbol(Role::Separator, ";\\,", ";"));
                }
                append(out, std::move(in[i]));
            }
            out.push_back(closing());
        }
        if (power) {
            out.push_back(part(Part::Power, {std::move(*power)}));
        }
    }
    /// integral_(a)^(b) … dif x, sum_(x=1)^(10) …
    void big(Row& out, Part kind) {
        std::string variable = "x";
        Row from;
        Row to;
        for (skip(); peek() == '_' || peek() == '^'; skip()) {
            const bool low = peek() == '_';
            ++p;
            Row r = group();
            if (low && kind != Part::Integral) {
                if (r.size() < 3 || !is(r[0], Role::Value) || r[1].expr != "=") {
                    fail(Problem::Incomplete, kind == Part::Sum ? "sum_(x=…)" : "product_(x=…)");
                }
                variable = r[0].expr.starts_with("xqt") ? r[0].expr.substr(3) : r[0].expr;
                r.erase(r.begin(), r.begin() + 2);
            }
            (low ? from : to) = std::move(r);
        }
        Row body;
        if (kind == Part::Integral) {
            ++integrals;
            const int outside = std::exchange(calls, 0);
            body = row();
            calls = outside;
            --integrals;
            const size_t length = differential(&variable);
            if (length == 0) {
                fail(Problem::Incomplete, "integral … dif x");
            }
            p += length;
        } else {
            for (skip(); p < s.size() && !atEnd() && peek() != '+' && peek() != '=' && !(peek() == '-' && !body.empty()); skip()) {
                item(body);
            }
        }
        if (from.empty() || to.empty() || body.empty()) {
            fail(Problem::Incomplete, kind == Part::Integral ? "integral" : kind == Part::Sum ? "sum" : "product");
        }
        out.push_back(part(kind, {inX(std::move(body), variable), std::move(from), std::move(to)}));
    }
    static std::string variableOf(const Row& r) {
        if (r.size() != 1 || !is(r[0], Role::Value)) {
            fail(Problem::Incomplete, "x");
        }
        return r[0].expr.starts_with("xqt") ? r[0].expr.substr(3) : r[0].expr;
    }
    void quoted(Row& out) {
        ++p;
        const size_t end = s.find('"', p);
        if (end == std::string::npos) {
            fail(Problem::Incomplete, "\"");
        }
        const std::string t = s.substr(p, end - p);
        if (!t.empty() && (digit(t[0]) || (t.size() > 1 && t[0] == ',' && digit(t[1])))) {
            WordReader inside(t[0] == ',' ? "." + t.substr(1) : t, knows, false);
            append(out, inside.all());
            p = end + 1;
            return;
        }
        p = end + 1;
        if (ownCall(out, t)) {
            return;
        }
        if (t == "Ans" || t == "PreAns" || t == "e" || t == "i") {
            out.push_back(*valueNode(t));
        } else if (t == "Ran#") {
            out.push_back(*valueNode("rand"));
        } else if (!functionName(t).empty()) {
            function(out, t);
        } else if (!typst && letterNode(t)) {
            letter(out, t);
        } else if (Row u; unit(u, t)) {
            append(out, std::move(u));
        } else {
            fail(Problem::Unknown, t);
        }
    }

    void item(Row& out) override {
        const char c = peek();
        if (digit(c) || (c == '.' && digit(peek(1)))) {
            number(out, !typst && commaSeparates == 0);
            if (!typst && (peek() == 'E' || peek() == 'e') && (digit(peek(1)) || ((peek(1) == '-' || peek(1) == '+') && digit(peek(2))))) {
                ++p;
                out.push_back(symbol(Role::Exponent, "{\\times}10", "E"));
                if (!digit(peek())) {
                    out.push_back(operatorNode(std::string(1, peek())));
                    ++p;
                }
                while (digit(peek())) {
                    out.push_back(symbol(Role::Digit, std::string(1, peek()), std::string(1, peek())));
                    ++p;
                }
            }
            return;
        }
        if (c == '(') {
            std::vector<Row> one = arguments();
            if (one.size() != 1) {
                fail(Problem::Incomplete, "(");
            }
            // (12*kN), as Qalculate has it, is 12 kN
            Row value;
            for (size_t i = 0; i < one[0].size(); ++i) {
                if (one[0][i].expr != "*" || i + 1 == one[0].size() || !is(one[0][i + 1], Role::Unit)) {
                    value.push_back(one[0][i]);
                }
            }
            const char next = peek();
            if (!typst && !unitsOfValue(value).empty() && is(value[0], Role::Digit) && (out.empty() || is(out.back(), Role::Operator)) && next != '^' &&
                next != '!' && next != '(' && !digit(next)) {
                append(out, std::move(value));
                return;
            }
            appendInBrackets(out, std::move(one[0]));
            return;
        }
        if (c == '^' || (c == '*' && peek(1) == '*')) {
            p += c == '^' ? 1 : 2;
            if (out.empty()) {
                fail(Problem::Incomplete, "^");
            }
            Row up = group();
            out.push_back(part(Part::Power, {std::move(up)}));
            return;
        }
        if (c == '/') {
            ++p;
            slash(out);
            return;
        }
        if (c == '|') {
            ++p;
            ++bars;
            Row in = row();
            --bars;
            if (!eat("|")) {
                fail(Problem::Incomplete, "|");
            }
            out.push_back(part(Part::Abs, {std::move(in)}));
            return;
        }
        if (c == '%') {
            ++p;
            out.push_back(symbol(Role::Postfix, "\\%", "*0.01", "%"));
            return;
        }
        if (c == '"') {
            if (!typst && !out.empty() && is(out.back(), Role::Digit)) {
                ++p;  // (seconds)
                out.push_back(symbol(Role::Sexagesimal, "^{\\circ}", ""));
                return;
            }
            quoted(out);
            return;
        }
        if (c == '[') {
            polar(out);
            return;
        }
        if (eat("√")) {
            out.push_back(part(Part::Root, {group()}));
            return;
        }
        if (eat("∫")) {
            big(out, Part::Integral);
            return;
        }
        if (eat("→") || eat("▸") || eat("->")) {
            out.push_back(operatorNode("to"));
            return;
        }
        if (static_cast<unsigned char>(c) >= 0x80 && !out.empty() && !typst && (is(out.back(), Role::Digit) || unitsOnly || out.back().expr == "*")) {
            // µm, Ω behind a number
            size_t end = p;
            while (end < s.size() && (static_cast<unsigned char>(s[end]) >= 0x80 || latin(s[end]))) {
                ++end;
            }
            if (const auto u = unitNode(s.substr(p, end - p))) {
                out.push_back(*u);
                p = end;
                return;
            }
        }
        if (!latin(c)) {
            if (c == ',' || c == ';' || c == ')') {
                fail(Problem::Incomplete, s.substr(p > 6 ? p - 6 : 0, 12));
            }
            if (!sign(out)) {
                fail(Problem::Unknown, std::string(1, c));
            }
            return;
        }
        name(out);
    }

    void name(Row& out) {
        // speed_of_light
        for (const Constant& k: constants()) {
            const std::string_view e = k.expr;
            if (s.compare(p, e.size(), e) == 0 && !latin(peek(e.size())) && peek(e.size()) != '_') {
                p += e.size();
                out.push_back(*constantNode(e));
                return;
            }
        }
        size_t end = p;
        while (end < s.size() && (latin(s[end]) || s[end] == '_' || (end > p && digit(s[end])))) {
            ++end;
        }
        const size_t from = std::exchange(p, end);
        if (ownCall(out, s.substr(from, end - from))) {
            return;
        }
        p = from;
        const std::string w = word();
        const size_t start = p;
        p += w.size();
        if (!typst && w == "deg" && angles > 0 && !out.empty() && is(out.back(), Role::Digit)) {
            degrees(out);
            return;
        }
        const auto arg = [&](size_t n) { return arguments(n, w); };
        if (w == "frac") {
            const size_t end = s.find(')', p);
            if (without(s.substr(p, end - p), " ").starts_with("(dif,dif")) {
                const std::string in = without(s.substr(p, end - p), " ");
                const std::string variable = in.substr(8);
                p = end + 1;
                Row body = group();
                skip();
                Row at = eat("_") ? group() : Row();
                if (at.size() < 3 || at[1].expr != "=") {
                    fail(Problem::Incomplete, "frac(dif, dif " + variable + ") (…)_(" + variable + "=…)");
                }
                at.erase(at.begin(), at.begin() + 2);
                out.push_back(part(Part::Derivative, {inX(std::move(body), variable), std::move(at)}));
                return;
            }
            std::vector<Row> a = arg(2);
            const auto whole = [](const Row& r) { return std::all_of(r.begin(), r.end(), [](const Node& n) { return is(n, Role::Digit) && n.expr != "."; }); };
            if (!out.empty() && is(out.back(), Role::Digit) && whole(a[0]) && whole(a[1])) {
                size_t from = out.size();
                while (from > 0 && is(out[from - 1], Role::Digit)) {
                    --from;
                }
                Row before(out.begin() + static_cast<std::ptrdiff_t>(from), out.end());
                if (whole(before)) {
                    out.resize(from);
                    out.push_back(part(Part::Mixed, {std::move(before), std::move(a[0]), std::move(a[1])}));
                    return;
                }
            }
            out.push_back(part(Part::Fraction, std::move(a)));
        } else if (w == "sqrt") {
            out.push_back(part(Part::Root, arg(1)));
        } else if (w == "cbrt") {
            out.push_back(part(Part::NthRoot, {{symbol(Role::Digit, "3", "3")}, std::move(arg(1)[0])}));
        } else if (w == "root") {
            std::vector<Row> a = arg(2);
            if (!typst) {
                std::swap(a[0], a[1]);  // (Qalculate: what of, then the degree)
            }
            out.push_back(part(Part::NthRoot, std::move(a)));
        } else if (w == "abs") {
            out.push_back(part(Part::Abs, arg(1)));
        } else if (w == "exp" && peek() == '(') {
            Row a = std::move(arg(1)[0]);
            out.push_back(*valueNode("e"));
            out.push_back(part(Part::Power, {std::move(a)}));
        } else if (w == "integrate" || ((w == "sum" || w == "product") && peek() == '(')) {
            std::vector<Row> a = arg(4);
            const std::string variable = variableOf(a[3]);
            out.push_back(part(w == "integrate" ? Part::Integral : w == "sum" ? Part::Sum : Part::Product,
                               {inX(std::move(a[0]), variable), std::move(a[1]), std::move(a[2])}));
        } else if (w == "diff" && peek() == '(') {
            std::vector<Row> a = arg(4);
            out.push_back(part(Part::Derivative, {inX(std::move(a[0]), variableOf(a[1])), std::move(a[3])}));
        } else if (w == "solve" && peek() == '(') {
            std::vector<Row> a = arg(2);
            const std::string variable = variableOf(a[1]);
            append(out, inX(std::move(a[0]), variable));
        } else if (w == "integral") {
            big(out, Part::Integral);
        } else if (w == "sum" || w == "product") {
            big(out, w == "sum" ? Part::Sum : Part::Product);
        } else if (w == "binom" && peek() == '(') {
            std::vector<Row> a = arg(2);
            call(out, "comb", std::move(a));
        } else if (w == "rand" && eat("()")) {
            out.push_back(*valueNode("rand"));
        } else if (w == "pi") {
            out.push_back(*valueNode("pi"));
        } else if (w == "infinity" || w == "inf" || (typst && w == "oo")) {
            out.push_back(*valueNode("infinity"));
        } else if (!functionName(w).empty()) {
            function(out, w);
        } else if (typst && (w == "times" || w == "dot" || w == "dot.op")) {
            out.push_back(operatorNode("*"));
        } else if (typst && w == "plus.minus") {
            out.push_back(operatorNode("±"));
        } else if (typst && w == "div") {
            out.push_back(operatorNode("/"));
        } else if (typst && w == "degree") {
            degrees(out);
        } else if (typst && (w == "prime" || w == "prime.double")) {
            out.push_back(symbol(Role::Sexagesimal, "^{\\circ}", ""));
        } else if (w == "to" || (typst && w == "arrow.r")) {
            out.push_back(operatorNode("to"));
        } else if (typst && (w == "mat" || w == "vec" || w == "lim")) {
            fail(Problem::Unsupported, w);
        } else if (!typst && (w == "Ans" || w == "ans" || w == "PreAns")) {
            out.push_back(*valueNode(w == "ans" ? "Ans" : w));
        } else if (Row u; !typst && peek() != '_' && w != "x" && unitHere(out, w) && unit(u, w)) {
            append(out, std::move(u));
        } else if (letterNode(w + "_1") || w.size() == 1) {
            letter(out, w + below());
        } else {
            p = start;
            fail(Problem::Unknown, w);
        }
    }
    /// In plain text: `w` stands where a unit does (behind a number, `12 kN` or `12*kN`), or can be nothing else
    bool unitHere(const Row& out, const std::string& w) const {
        if (w.size() > 1 && !letterNode(w)) {
            return true;
        }
        if (unitsOnly) {
            return unitNode(w).has_value();
        }
        size_t i = out.size();
        if (i > 1 && is(out[i - 1], Role::Operator) && out[i - 1].expr == "*") {
            --i;
        }
        // (behind another unit too: N m)
        return i > 0 && (is(out[i - 1], Role::Digit) || is(out[i - 1], Role::Unit) || (i == out.size() && out.back().expr == " to ") ||
                         (i > 1 && out[i - 1].part == Part::Power && is(out[i - 2], Role::Unit))) &&
               unitNode(w).has_value();
    }
    /// Pol and Rec as the calculator writes them for Qalculate
    void polar(Row& out) {
        const size_t middle = s.find(");", p);
        const size_t end = s.rfind(']');
        if (middle == std::string::npos || end == std::string::npos || end < middle) {
            fail(Problem::Unknown, "[");
        }
        const auto read = [&](const std::string& t) {
            WordReader r(t, knows, typst);
            return stripped(r.all());
        };
        const std::string second = s.substr(middle + 2, end - middle - 2);
        if (s.compare(p, 6, "[sqrt(") == 0 && second.starts_with("atan2(")) {
            WordReader r(second.substr(5), knows, typst);
            std::vector<Row> yx = r.arguments(2, "atan2");
            std::swap(yx[0], yx[1]);
            call(out, "pol", std::move(yx));
        } else if (const size_t cos = s.find("*cos(", p); cos < middle) {
            std::vector<Row> both;
            both.push_back(read(s.substr(p + 1, cos - p - 1)));
            both.push_back(read(s.substr(cos + 5, middle - cos - 5)));
            call(out, "rec", std::move(both));
        } else {
            fail(Problem::Unknown, "[");
        }
        p = end + 1;
    }
};

// --- Lines and their sides ---------------------------------------------------------------------------------------------------

enum class Kind { Latex, Typst, Plain };

struct Side {
    std::string relation;  ///< before it: "", "=", "~", "=>"
    std::string text;
};

/// A line at its =, ≈ and ⇒, outside of brackets
std::vector<Side> sidesOf(const std::string& line, Kind kind) {
    static const std::vector<std::pair<std::string, std::string>> LATEX{{"\\approx", "~"},     {"\\Rightarrow", "=>"}, {"\\Longrightarrow", "=>"},
                                                                       {"\\implies", "=>"},   {"\\coloneqq", "="},    {"\\simeq", "~"}};
    static const std::vector<std::pair<std::string, std::string>> WORDS{{"approx", "~"}, {"=>", "=>"}, {":=", "="}, {"==", "="}, {"<=", "!"}, {">=", "!"}};
    static const std::vector<std::pair<std::string, std::string>> SIGNS{{"≈", "~"}, {"⇒", "=>"}, {"=", "="}, {"<", "!"}, {">", "!"}, {"≤", "!"}, {"≥", "!"}};
    std::vector<Side> sides{{}};
    int depth = 0;
    bool quoted = false;
    for (size_t i = 0; i < line.size();) {
        const char c = line[i];
        quoted = kind == Kind::Typst && c == '"' ? !quoted : quoted;
        if (!quoted) {
            depth += c == '(' || c == '{' || c == '[' ? 1 : c == ')' || c == '}' || c == ']' ? -1 : 0;
            bool found = false;
            for (const auto* list: {kind == Kind::Latex ? &LATEX : &WORDS, &SIGNS}) {
                for (const auto& [text, relation]: *list) {
                    const bool letters = latin(text.back());
                    if (found || depth != 0 || line.compare(i, text.size(), text) != 0 ||
                        (letters && ((i + text.size() < line.size() && latin(line[i + text.size()])) || (latin(text[0]) && i > 0 && latin(line[i - 1]))))) {
                        continue;
                    }
                    if (relation == "!") {
                        fail(Problem::Unsupported, text);
                    }
                    sides.push_back({relation, {}});
                    i += text.size();
                    found = true;
                }
            }
            if (found) {
                continue;
            }
        }
        sides.back().text += c;
        ++i;
    }
    for (Side& side: sides) {
        side.text = trimmed(kind == Kind::Plain ? side.text : replacedAll(side.text, "&", " "));
    }
    return sides;
}

/// The lines of a piece, without what a LaTeX environment adds
std::vector<std::string> linesOf(std::string text, Kind kind) {
    std::vector<std::string> lines{""};
    if (kind == Kind::Latex) {
        for (const char* environment: {"aligned", "align*", "align", "gathered", "gather*", "gather", "equation*", "equation", "split"}) {
            text = replacedAll(replacedAll(std::move(text), std::string("\\begin{") + environment + "}", " "), std::string("\\end{") + environment + "}", " ");
        }
    }
    int depth = 0;
    for (size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        depth += c == '{' || c == '(' ? 1 : c == '}' || c == ')' ? -1 : 0;
        const bool row = kind == Kind::Latex  ? depth <= 0 && text.compare(i, 2, "\\\\") == 0 :
                         kind == Kind::Typst ? c == '\\' && (i + 1 == text.size() || space(text[i + 1])) :
                                               c == '\n';
        if (!row) {
            lines.back() += c;
            continue;
        }
        i += kind == Kind::Latex ? 1 : 0;
        if (kind == Kind::Latex && i + 1 < text.size() && text[i + 1] == '[') {
            i = std::min(text.find(']', i), text.size() - 1);  // (\\[2pt])
        }
        lines.emplace_back();
    }
    return lines;
}

Row read(const std::string& text, Kind kind, const Known& knows) {
    if (kind == Kind::Latex) {
        return LatexReader(text, knows).all();
    }
    return WordReader(text, knows, kind == Kind::Typst).all();
}

bool containsX(const Row& r) {
    // (that of an integral or a sum is its own)
    return std::any_of(r.begin(), r.end(), [](const Node& n) {
        const bool own = n.part == Part::Integral || n.part == Part::Sum || n.part == Part::Product || n.part == Part::Derivative;
        return (is(n, Role::Value) && n.expr == "x") || std::any_of(n.boxes.begin() + (own ? 1 : 0), n.boxes.end(), containsX);
    });
}

std::string textOf(const Row& r) { return Formula(r).tex({}); }

/// One line; nothing: it only goes on with the one before (&= …), or names a letter
std::optional<Formula> formulaOf(const std::string& line, Kind kind, const Known& knows, bool& loneLetter) {
    std::vector<Side> sides = sidesOf(line, kind);
    if (sides[0].text.empty()) {
        return std::nullopt;
    }
    Row left = read(sides[0].text, kind, knows);
    const bool lone = left.size() == 1 && is(left[0], Role::Value) && (left[0].expr == "x" || left[0].expr.starts_with("xqt"));
    if (sides.size() > 1 && sides[1].text.empty()) {
        sides.resize(1);  // (… =)
    }
    if (sides.size() == 1) {
        loneLetter = lone;
        return Formula(std::move(left));
    }
    if (lone && sides[1].relation == "=" && left[0].expr != "xqtAns" && left[0].expr != "xqtPreAns") {
        left.push_back(operatorNode("="));
        Row right = read(sides[1].text, kind, knows);
        std::move(right.begin(), right.end(), std::back_inserter(left));
        return Formula(std::move(left));
    }
    if (sides[1].relation == "=" && (sides.size() == 2 || sides[2].relation == "=>")) {
        // An equation, when there is an x to be found
        Row right;
        const bool x = containsX(left);
        try {
            right = read(sides[1].text, kind, knows);
        } catch (const Failure&) {
            if (x) {
                throw;
            }
        }
        if (x || containsX(right)) {
            left.push_back(operatorNode("="));
            std::move(right.begin(), right.end(), std::back_inserter(left));
            return Formula(std::move(left));
        }
    }
    if (const Row from = unitsOfValue(left); !from.empty()) {
        // 3.5 bar = 50.76 psi was a conversion
        try {
            const Row to = unitsOfValue(read(sides.back().text, kind, knows));
            if (!to.empty() && textOf(to) != textOf(from)) {
                left.push_back(operatorNode("to"));
                left.insert(left.end(), to.begin(), to.end());
            }
        } catch (const Failure&) {
            // (what the result was is not needed)
        }
    }
    return Formula(std::move(left));
}

void lookIntoAngles(const Row& r, Reading& out) {
    for (size_t i = 0; i < r.size(); ++i) {
        if (is(r[i], Role::Open) && (r[i].expr == "sin(" || r[i].expr == "cos(" || r[i].expr == "tan(")) {
            const std::function<void(const Row&, size_t, size_t)> look = [&](const Row& in, size_t from, size_t to) {
                for (size_t j = from; j < to; ++j) {
                    out.degreesInAngle = out.degreesInAngle || is(in[j], Role::Sexagesimal);
                    out.piInAngle = out.piInAngle || in[j].expr == "pi";
                    for (const Row& b: in[j].boxes) {
                        look(b, 0, b.size());
                    }
                }
            };
            look(r, i + 1, closeOf(r, i));
        }
        for (const Row& b: r[i].boxes) {
            lookIntoAngles(b, out);
        }
    }
}

}  // namespace

Reading readFormulas(std::string_view input, const Known& knows) {
    Reading out;
    if (input.size() > 50000) {
        out.issues.push_back({Problem::TooLong, ""});
        return out;
    }
    std::string text = replacedAll(replacedAll(std::string(input), "\r", ""), "\xc2\xa0", " ");
    // \( … \) and \[ … \] as $ … $ (not the [ of \\[2pt])
    for (const auto* sign: {"\\(", "\\)", "\\[", "\\]"}) {
        for (size_t at = 0; (at = text.find(sign, at)) != std::string::npos; ++at) {
            if (at == 0 || text[at - 1] != '\\') {
                text.replace(at, 2, "$");
            }
        }
    }
    text = replacedAll(std::move(text), "$$", "$");
    std::vector<std::string> pieces;
    const bool dollars = text.find('$') != std::string::npos;
    if (dollars) {
        // The formulas in a text
        for (size_t at = text.find('$'); at != std::string::npos;) {
            const size_t end = text.find('$', at + 1);
            pieces.push_back(text.substr(at + 1, end == std::string::npos ? end : end - at - 1));
            at = end == std::string::npos ? end : text.find('$', end + 1);
        }
    } else {
        pieces.push_back(text);
    }
    std::vector<Formula> names;
    for (const std::string& piece: pieces) {
        bool command = piece.find("{") != std::string::npos;
        for (size_t at = piece.find('\\'); at != std::string::npos && !command; at = piece.find('\\', at + 1)) {
            command = at + 1 < piece.size() && !space(piece[at + 1]);
        }
        const Kind kind = command ? Kind::Latex : dollars ? Kind::Typst : Kind::Plain;
        std::vector<std::string> lines;
        if (kind == Kind::Latex && !dollars && piece.find("\\begin") == std::string::npos && piece.find("\\\\") == std::string::npos) {
            lines = linesOf(piece, Kind::Plain);  // (one below the other, without any sign for it)
        } else {
            lines = linesOf(piece, kind);
        }
        for (const std::string& line: lines) {
            if (trimmed(line).empty() || trimmed(line).starts_with("```")) {
                continue;
            }
            if (out.formulas.size() >= 100) {
                out.issues.push_back({Problem::TooLong, ""});
                return out;
            }
            try {
                bool lone = false;
                std::optional<Formula> f = formulaOf(line, kind, knows, lone);
                if (!f) {
                    continue;
                }
                if (f->places() > 500) {
                    fail(Problem::TooLong, "");
                }
                if (f->hasEmptyBox() || f->broken()) {
                    fail(Problem::Incomplete, trimmed(line));
                }
                lookIntoAngles(f->nodes(), out);
                (lone && dollars ? names : out.formulas).push_back(std::move(*f));
            } catch (const Failure& f) {
                out.issues.push_back({f.problem, f.what});
            }
        }
    }
    if (out.formulas.empty() && out.issues.empty()) {
        out.formulas = std::move(names);  // (only $F$: then that is meant)
    }
    return out;
}

}  // namespace xqt::calc
