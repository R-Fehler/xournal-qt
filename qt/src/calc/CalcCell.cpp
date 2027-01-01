#include "CalcCell.h"

#include <algorithm>
#include <cctype>
#include <optional>
#include <set>
#include <utility>

#include "CalcEngine.h"
#include "CalcSymbols.h"

namespace xqt::calc {

namespace {
constexpr size_t ROWS = 15;  ///< of one block

bool isDigit(char c) { return c >= '0' && c <= '9'; }
bool isWordSign(char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_'; }

std::string trimmed(const std::string& s) {
    const size_t from = s.find_first_not_of(" \t\r\n");
    return from == std::string::npos ? std::string() : s.substr(from, s.find_last_not_of(" \t\r\n") - from + 1);
}

int depthOf(const std::string& s) {
    int depth = 0;
    for (const char c: s) {
        depth += c == '(' || c == '[' ? 1 : c == ')' || c == ']' ? -1 : 0;
    }
    return depth;
}

/// The length of the UTF-8 sign at `at`
size_t signLength(const std::string& s, size_t at) {
    size_t end = at + 1;
    while (end < s.size() && (static_cast<unsigned char>(s[end]) & 0xC0) == 0x80) {
        ++end;
    }
    return end - at;
}

/// One letter that is a unit too, but rather a quantity where it stands alone (A for an area, not ampere)
bool ratherQuantity(const std::string& word) { return word.size() == 1 && std::isupper(static_cast<unsigned char>(word[0])) && word != "K"; }

const std::set<std::string>& signsInWords() {
    static const std::set<std::string> all{"to", "mod", "rem", "and", "or", "xor", "not", "per"};
    return all;
}
/// Functions with a variable of their own
const std::set<std::string>& withUnknowns() {
    static const std::set<std::string> all{"integrate", "diff", "solve", "solve2", "multisolve", "dsolve", "limit", "sum", "product", "integral", "extremum", "romberg", "montecarlo"};
    return all;
}
bool byChance(std::string word) {
    static const std::set<std::string> all{"now", "today", "tomorrow", "yesterday", "uptime", "time", "timestamp"};
    // (the engine knows most names in capitals too)
    std::transform(word.begin(), word.end(), word.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return word.starts_with("rand") || all.contains(word);
}
/// A constant's name that is more likely a value of one's own that was not given: rho is the "plastic number" 1.32, c_1 a
/// radiation constant and no is 0 for the engine
bool ratherForgotten(std::string name) {
    static const std::set<std::string> physics{"mu_0", "epsilon_0", "k_B", "N_A"};
    if (letterNode(name)) {
        return !physics.contains(name);
    }
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    static const std::set<std::string> words{"no", "yes", "gross", "gro", "plastic", "ppq"};
    return words.contains(name);
}
}  // namespace

int digitsLine(const CellLine& line) {
    std::string s;
    std::copy_if(line.expression.begin(), line.expression.end(), std::back_inserter(s), [](char c) { return c != ' ' && c != '\t'; });
    if (!line.name.empty() || !s.starts_with("digits(") || !s.ends_with(")")) {
        return -1;
    }
    s = s.substr(7, s.size() - 8);
    const bool number = !s.empty() && s.size() <= 2 && std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; });
    return number ? std::min(std::stoi(s), MOST_DECIMALS + 1) : MOST_DECIMALS + 1;
}

std::vector<CellLine> readCell(const std::string& code) {
    std::vector<std::string> lines;
    for (size_t at = 0; at < code.size();) {
        const size_t end = std::min(code.find('\n', at), code.size());
        std::string line = code.substr(at, end - at);
        line.resize(std::min(line.find('#'), line.size()));
        lines.push_back(std::move(line));
        at = end + 1;
    }
    std::vector<CellLine> out;
    for (size_t i = 0; i < lines.size(); ++i) {
        std::string text = trimmed(lines[i]);
        if (text.empty()) {
            continue;
        }
        CellLine one;
        one.line = static_cast<int>(i);
        if (depthOf(text) > 0) {
            // A matrix over several lines; a bracket that is never closed is only this line's mistake
            std::string more = text;
            for (size_t j = i + 1; j < lines.size() && depthOf(more) > 0; ++j) {
                more += ' ' + trimmed(lines[j]);
                if (depthOf(more) == 0) {
                    text = trimmed(more);
                    one.lines = static_cast<int>(j - i) + 1;
                    i = j;
                }
            }
        }
        // name = …
        int depth = 0;
        size_t sign = std::string::npos;
        for (size_t k = 0; k < text.size() && one.error.empty(); ++k) {
            depth += text[k] == '(' || text[k] == '[' ? 1 : text[k] == ')' || text[k] == ']' ? -1 : 0;
            if (text[k] != '=' || depth != 0) {
                continue;
            }
            const char before = k > 0 ? text[k - 1] : ' ';
            if (before == '<' || before == '>' || before == '!') {
                continue;
            }
            if (sign != std::string::npos || (k + 1 < text.size() && text[k + 1] == '=')) {
                one.error = "assign";
            }
            sign = k;
        }
        if (sign == std::string::npos) {
            one.expression = text;
        } else {
            one.name = trimmed(text.substr(0, sign > 0 && text[sign - 1] == ':' ? sign - 1 : sign));
            one.expression = trimmed(text.substr(sign + 1));
            if (one.error.empty()) {
                const size_t bracket = one.name.find('(');
                const std::string bare = trimmed(one.name.substr(0, bracket));
                one.error = bare.empty() || checkCellName(bare) == "name" || (bracket != std::string::npos && one.name.back() != ')') ? "assign" :
                            one.expression.empty()                                                                                   ? "empty" :
                                                                                                                                       "";
            }
        }
        if (one.error.empty() && text.find(":=") != std::string::npos && (sign == std::string::npos || one.expression.find(":=") != std::string::npos)) {
            one.error = "assign";
        }
        out.push_back(std::move(one));
    }
    return out;
}

std::string checkCellName(const std::string& name) {
    size_t at = 0;
    if (!name.empty() && static_cast<unsigned char>(name[0]) >= 0x80) {
        at = signLength(name, 0);
        if (greekFromSign(name.substr(0, at)).empty() || (at < name.size() && name[at] != '_')) {
            return "name";
        }
    } else if (name.empty() || !std::isalpha(static_cast<unsigned char>(name[0]))) {
        return "name";
    }
    if (name.size() > 32 || !std::all_of(name.begin() + static_cast<std::ptrdiff_t>(at), name.end(), isWordSign)) {
        return "name";
    }
    return signsInWords().contains(name) || name == "pi" || name == "π" || name == "ans" || name == "Ans" || name == "PreAns" || name.starts_with("xqt") ? "taken" : "";
}

std::string checkCell(const std::string& s, const CellNames& names, const std::vector<std::string>& parameters, std::vector<CellUnit>* units) {
    /// What is before the word: whether it can be a unit's place
    enum class Before {
        Nothing,       ///< the start, a sign
        Number,
        Value,         ///< a name
        Closed,        ///< a bracket, [3; 4] mm
        Unit,
        UnitSign,      ///< N/ or N*, close together
        UnitSignApart  ///< N / (what follows is a unit too, unless it looks like a quantity)
    };
    struct Open {
        bool call = false;      ///< of a function: it may have nothing in it
        bool unknowns = false;  ///< inside integrate(…)
        bool units = false;     ///< J/(kg K)
        bool matrix = false;
        Before after = Before::Closed;
    };
    std::vector<Open> open;
    Before before = Before::Nothing;
    std::optional<Before> power;  ///< behind ^: what it is of
    bool space = false;
    bool target = false;  ///< behind "to"
    bool plainDivision = false;  ///< 1/s

    const auto isUnitsPlace = [](Before b) { return b == Before::Unit || b == Before::UnitSign || b == Before::UnitSignApart; };
    const auto nothing = [&before] { return before == Before::Nothing || before == Before::UnitSign || before == Before::UnitSignApart; };
    const auto become = [&](Before b) {
        before = power ? *power : b;
        power.reset();
        plainDivision = false;
    };
    for (size_t i = 0; i < s.size();) {
        const char c = s[i];
        if (c == ' ' || c == '\t') {
            space = true;
            ++i;
            continue;
        }
        const bool spaceBefore = std::exchange(space, false);
        if (isDigit(c) || (c == '.' && i + 1 < s.size() && isDigit(s[i + 1]))) {
            const size_t from = i;
            if (c == '0' && i + 1 < s.size() && std::string("xXbBoO").find(s[i + 1]) != std::string::npos) {
                const char base = static_cast<char>(std::tolower(static_cast<unsigned char>(s[i + 1])));
                while (i < s.size() && isWordSign(s[i])) {
                    ++i;
                }
                // (0x1G would be the constant G for the engine)
                if (i == from + 2 || !std::all_of(s.begin() + static_cast<std::ptrdiff_t>(from + 2), s.begin() + static_cast<std::ptrdiff_t>(i), [base](char d) {
                        return base == 'x' ? std::isxdigit(static_cast<unsigned char>(d)) != 0 : d >= '0' && d <= (base == 'b' ? '1' : '7');
                    })) {
                    return "number:" + s.substr(from, i - from);
                }
            } else {
                while (i < s.size() && (isDigit(s[i]) || s[i] == '.')) {
                    ++i;
                }
                if (std::count(s.begin() + static_cast<std::ptrdiff_t>(from), s.begin() + static_cast<std::ptrdiff_t>(i), '.') > 1) {
                    return "number:" + s.substr(from, i - from);
                }
                if (i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
                    const size_t digits = i + 1 + (i + 1 < s.size() && (s[i + 1] == '-' || s[i + 1] == '+') ? 1 : 0);
                    if (digits < s.size() && isDigit(s[digits])) {
                        i = digits;
                        while (i < s.size() && isDigit(s[i])) {
                            ++i;
                        }
                        if (i < s.size() && s[i] == '.') {  // (1e5.2 would be 10 to the 5.2)
                            return "number:" + s.substr(from, s.find_first_not_of("0123456789.", i) - from);
                        }
                    }
                }
            }
            if (i < s.size() && s[i] == ',') {
                return "comma";
            }
            // (2 3 would be 23 for the engine. In a matrix the space is between two elements)
            const size_t next = s.find_first_not_of(" \t", i);
            if (next != std::string::npos && next > i && (isDigit(s[next]) || s[next] == '.') && !(!open.empty() && open.back().matrix)) {
                return "digits:" + s.substr(next, s.find_first_not_of("0123456789.", next) - next);
            }
            become(Before::Number);
            continue;
        }

        // A word: letters, or a sign as Ω, µm, °C, σ_max
        size_t end = i;
        std::string name;  // (with Greek letters by their names)
        if (static_cast<unsigned char>(c) >= 0x80) {
            const size_t length = signLength(s, i);
            const std::string sign = s.substr(i, length);
            const std::string greek = greekFromSign(sign);
            size_t to = i + length;
            while (to < s.size() && isWordSign(s[to])) {
                ++to;
            }
            if (to == i + length && to < s.size() && static_cast<unsigned char>(s[to]) >= 0x80 &&
                names.unit(s.substr(i, length + signLength(s, to)))) {  // (µΩ)
                to += signLength(s, to);
            }
            if (!greek.empty()) {
                const bool below = to > i + length && s[i + length] == '_';
                end = below || !(to > i + length && names.unit(s.substr(i, to - i))) ? (below ? to : i + length) : to;
                name = end == i + length ? greek : below ? greek + s.substr(i + length, to - i - length) : s.substr(i, end - i);
            } else if ((sign == "°" && to == i + length + 1) || names.unit(s.substr(i, to - i))) {  // (°C, Å)
                end = to;
                name = s.substr(i, to - i);
            }
        } else if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
            while (end < s.size() && isWordSign(s[end])) {
                ++end;
            }
            // kΩ
            size_t to = end;
            while (to < s.size() && (isWordSign(s[to]) || static_cast<unsigned char>(s[to]) >= 0x80)) {
                ++to;
            }
            if (to > end && names.unit(s.substr(i, to - i))) {
                end = to;
            }
            name = s.substr(i, end - i);
        }
        if (!name.empty()) {
            const std::string typed = s.substr(i, end - i);
            const bool call = end < s.size() && s[end] == '(';
            const auto becomeUnit = [&, begin = i, end](bool hides) {
                if (units) {
                    units->push_back({begin, end, name, hides});
                }
                become(Before::Unit);
            };
            i = end;
            if (signsInWords().contains(name)) {
                if (nothing() && name != "not") {
                    return "unfinished";
                }
                target = target || (name == "to" && open.empty());
                before = Before::Nothing;
                power.reset();
                continue;
            }
            const bool unknowns = std::any_of(open.begin(), open.end(), [](const Open& o) { return o.unknowns; });
            const bool together = (before == Before::Number || before == Before::Unit || before == Before::UnitSign || target);
            const bool unit = names.unit(typed);
            if (std::find(parameters.begin(), parameters.end(), name) != parameters.end()) {
                together && unit ? becomeUnit(true) : become(Before::Value);
                continue;
            }
            if (call && names.function(name)) {
                open.push_back({.call = true, .after = power.value_or(Before::Closed)});
                power.reset();
                plainDivision = false;
                before = Before::Nothing;
                ++i;
                continue;
            }
            if (names.value(name)) {
                if (call && names.engineFunction(typed)) {
                    return "product:" + name;
                }
                if (unknowns && (name == "x" || name == "y" || name == "z")) {
                    return "unknown:" + name;
                }
                together && unit ? becomeUnit(true) : become(Before::Value);
                continue;
            }
            if (byChance(name) && (names.engineFunction(typed) || names.constant(typed))) {
                return "chance:" + name;
            }
            if (call && names.engineFunction(typed)) {
                open.push_back({.call = true, .unknowns = withUnknowns().contains(name), .after = power.value_or(Before::Closed)});
                power.reset();
                plainDivision = false;
                before = Before::Nothing;
                ++i;
                continue;
            }
            static const std::set<std::string> WRITTEN{"hex", "hexadecimal", "bin", "binary", "oct", "octal", "dec", "decimal", "factors"};
            if (target && WRITTEN.contains(name)) {
                become(Before::Unit);
                continue;
            }
            const bool single = typed.size() == 1;
            const bool place = target || before == Before::Number || before == Before::Closed || before == Before::Unit || before == Before::UnitSign ||
                               (before == Before::UnitSignApart && !ratherQuantity(typed)) || (before == Before::Value && !single);
            if (unit && place) {
                becomeUnit(false);
                continue;
            }
            if (unit && plainDivision && !ratherQuantity(typed)) {  // 50/s, 1/K
                becomeUnit(false);
                continue;
            }
            if (name == "pi" || name == "e" || name == "i" || name == "inf" || name == "infinity" || name == "ans" || name == "Ans" ||
                (unknowns && (name == "x" || name == "y" || name == "z")) || (!single && !ratherForgotten(name) && names.constant(typed))) {
                become(Before::Value);
                continue;
            }
            if (call && !unit && name.size() > 1) {
                return "function:" + name;
            }
            return "missing:" + name;
        }

        const std::string sign = s.substr(i, signLength(s, i));
        i += sign.size();
        const bool apart = spaceBefore || (i < s.size() && s[i] == ' ');
        const auto times = [&] {
            before = isUnitsPlace(before) ? (apart ? Before::UnitSignApart : Before::UnitSign) : Before::Nothing;
            power.reset();
        };
        switch (c) {
            case ',': return "comma";
            case '(':
            case '[': {
                Open one;
                one.units = c == '(' && isUnitsPlace(before);
                one.matrix = c == '[';
                one.after = power ? *power : one.units ? Before::Unit : Before::Closed;
                power.reset();
                before = one.units ? Before::UnitSign : Before::Nothing;
                plainDivision = false;
                open.push_back(one);
                break;
            }
            case ')':
            case ']':
                if (open.empty() || open.back().matrix != (c == ']')) {
                    return "bracket";
                }
                if (nothing() && !(open.back().call && s[s.find_last_not_of(" \t", i - 2)] == '(')) {  // ((3 +) or (): the engine would do without)
                    return "unfinished";
                }
                before = open.back().after;
                power.reset();
                plainDivision = false;
                open.pop_back();
                break;
            case '^':
                if (nothing()) {
                    return "sign:^";  // (5 ^^ 2 is an "exclusive or" for the engine)
                }
                power = before;
                before = Before::Nothing;  // (2^m: no unit, whatever stands before the ^)
                break;
            case '*':
            case '/':
                if (nothing()) {
                    // 5 ** 2 and 7 // 2 are signs of the engine; of 5 */ 3 it would leave one out
                    const bool twice = i >= 2 && s[i - 2] == c && (i < 3 || s[i - 3] != c);
                    const bool plusMinus = c == '/' && i >= 2 && s[i - 2] == '+' && i < s.size() && s[i] == '-';
                    if (!twice && !plusMinus) {
                        return "sign:" + sign;
                    }
                }
                plainDivision = c == '/' && before == Before::Number && !apart;
                times();
                break;
            case '-':
            case '+':
                if (power) {
                    break;  // (m^-2)
                }
                before = Before::Nothing;
                break;
            case '!':
            case '%':
                if (nothing() && !(i < s.size() && s[i] == '=')) {
                    return "sign:" + sign;
                }
                break;
            case ';':
                if (nothing()) {
                    return "unfinished";  // (a 0 for the engine)
                }
                before = Before::Nothing;
                power.reset();
                plainDivision = false;
                break;
            case '.':
                if (nothing()) {
                    return "sign:" + sign;
                }
                if (i < s.size() && (s[i] == '*' || s[i] == '/' || s[i] == '^')) {
                    break;  // ([1 2] .* [3 4], each by each)
                }
                before = Before::Nothing;
                power.reset();
                break;
            default: {
                if (sign == "²" || sign == "³" || sign == "°" || sign == "‰") {
                    if (nothing()) {
                        return "sign:" + sign;
                    }
                    break;
                }
                if (sign == "π" || sign == "∞") {
                    become(Before::Value);
                    break;
                }
                // Whatever else the engine makes something of: feet and inches of ' and ", hours and minutes of 1:3, 53 of 5 ~ 3
                static const std::set<std::string> KNOWN{"=", "<", ">", "&", "|", "±", "√", "∛", "·", "⋅", "∙", "•", "×", "÷", "∕", "⁄", "−", "–", "≤", "≥", "≠"};
                if (!KNOWN.contains(sign)) {
                    return "sign:" + sign;
                }
                if (nothing() && (sign == "·" || sign == "⋅" || sign == "∙" || sign == "•" || sign == "×" || sign == "÷" || sign == "∕" || sign == "⁄")) {
                    return "sign:" + sign;
                }
                plainDivision = false;
                if (sign == "·" || sign == "×" || sign == "÷") {
                    times();
                    break;
                }
                before = Before::Nothing;
                power.reset();
            }
        }
    }
    // (the engine would do without what is missing)
    return !open.empty() ? "bracket" : nothing() ? "unfinished" : "";
}

std::string withUnitMarks(const std::string& expression, const std::vector<CellUnit>& units) {
    std::string out;
    size_t at = 0;
    for (const CellUnit& u: units) {
        out += expression.substr(at, u.begin - at) + UNIT_BEGINS + expression.substr(u.begin, u.end - u.begin) + UNIT_ENDS;
        at = u.end;
    }
    return out + expression.substr(at);
}

std::string withoutUnitMarks(std::string expression) {
    std::erase_if(expression, [](char c) { return c == UNIT_BEGINS || c == UNIT_ENDS; });
    return expression;
}

std::string cellNameTex(const std::string& name) {
    if (name.size() == 1) {
        return name;  // (also e, i and x, which are not letters of the calculator's)
    }
    if (const auto letter = letterNode(name)) {
        return letter->tex;
    }
    // load, load_max: a word, and what is below it
    const size_t line = name.find('_');
    if (line == std::string::npos || line == 0 || line + 1 == name.size() || name.find('_', line + 1) != std::string::npos) {
        std::string out = "\\mathrm{";
        for (const char c: name) {
            out += c == '_' ? "\\_" : std::string(1, c);
        }
        return out + "}";
    }
    return "{\\mathrm{" + name.substr(0, line) + "}}_{\\mathrm{" + name.substr(line + 1) + "}}";
}

namespace {
/// Signs that not every program that draws TeX has in \\mathrm: °C, kΩ, µm
std::string portable(std::string tex) {
    for (const auto& [sign, with]: {std::pair{"°", "{}^{\\circ}"}, {"Ω", "\\Omega"}, {"µ", "\\mu"}, {"μ", "\\mu"}, {"Å", "\\mathring{A}"}}) {
        for (size_t at = 0; (at = tex.find(sign, at)) != std::string::npos;) {
            // Out of the \\mathrm{…} it is in
            const std::string head = "\\mathrm{";
            const size_t from = tex.rfind(head, at), end = tex.find('}', at);
            const size_t size = std::string(sign).size();
            if (from == std::string::npos || end == std::string::npos || tex.find('}', from) != end) {
                tex.replace(at, size, with);
                at += std::string(with).size();
                continue;
            }
            const std::string before = tex.substr(from + head.size(), at - from - head.size()), after = tex.substr(at + size, end - at - size);
            const std::string all = (before.empty() ? "" : head + before + "}") + with + (after.empty() ? "" : head + after + "}");
            tex.replace(from, end + 1 - from, all);
            at = from + all.size();
            if (after.empty() && at < tex.size() && std::isalpha(static_cast<unsigned char>(tex[at]))) {
                tex.insert(at, " ");
            }
        }
    }
    return tex;
}
}  // namespace

std::string cellRow(const CellLine& line, const Result& result) {
    const auto red = [](const std::string& what) { return "\\textcolor{red}{" + what + "}"; };
    std::string left = result.understood.tex;
    std::string of;
    if (!line.name.empty()) {
        // f(x)=x^2, \sigma=\frac{F}{A}
        if (const size_t sign = left.find('='); sign != std::string::npos) {
            of = left.substr(sign + 1);
            left.resize(sign);
        } else {
            const size_t bracket = line.name.find('(');
            const std::string name = trimmed(line.name.substr(0, bracket));
            const size_t length = !name.empty() && static_cast<unsigned char>(name[0]) >= 0x80 ? signLength(name, 0) : 0;
            const std::string greek = length ? greekFromSign(name.substr(0, length)) : "";
            left = checkCellName(name).empty() ? cellNameTex(greek + name.substr(greek.empty() ? 0 : length)) : "";
        }
    }
    if (!result.ok) {
        const std::string& e = result.error;
        const size_t unknown = e.starts_with("notValue:") ? e.find(':', 9) : std::string::npos;
        const std::string why = unknown != std::string::npos ? cellNameTex(e.substr(unknown + 1)) + "\\left(" + e.substr(9, unknown - 9) + "\\right)\\,?" :
                                e.starts_with("missing:")                         ? cellNameTex(e.substr(8)) + "=\\,?" :
                                result.problem == Result::Problem::Timeout ? "\\ldots" :
                                                                             "?";
        return left + (left.empty() ? "&" : " &= ") + red(why);
    }
    std::string row = left;
    const auto bare = [](std::string t) {
        std::string out;
        for (size_t i = 0; i < t.size(); ++i) {
            if (t.compare(i, 2, "\\,") == 0) {
                ++i;
            } else if (t[i] != ' ' && t[i] != '{' && t[i] != '}') {
                out += t[i];
            }
        }
        return out;
    };
    bool lined = false;  // (at the first sign)
    const auto add = [&](const std::string& sign, const std::string& tex) {
        row += (lined ? " " : " &") + sign + " " + tex;
        lined = true;
    };
    if (!line.name.empty()) {
        add("=", of);
    }
    std::string last = line.name.empty() ? left : of;
    const auto addResult = [&](const Form& f, bool rounded) {
        if (f.empty() || bare(f.tex) == bare(last)) {
            return;
        }
        add(result.statement ? "\\Rightarrow" : rounded ? "\\approx" : "=", f.tex);
        last = f.tex;
    };
    if (result.given && !line.name.empty()) {
        return portable(row);
    }
    addResult(result.exact, false);
    if (!result.statement || result.exact.empty()) {
        addResult(result.decimal, result.decimal.rounded);
    }
    if (!lined) {
        row = "&" + row;
    }
    return portable(row);
}

std::string cellOutput(const std::vector<std::string>& rows) {
    std::string out;
    for (size_t i = 0; i < rows.size(); ++i) {
        const bool first = i % ROWS == 0;
        const bool last = i % ROWS == ROWS - 1 || i + 1 == rows.size();
        out += first ? (i ? "\n\n" : "") + std::string("$$\n\\begin{aligned}\n") : std::string();
        out += rows[i] + (last ? "\n\\end{aligned}\n$$" : " \\\\\n");
    }
    return out;
}

namespace {
/// 3 * m for 3 m, kN / m for kN/m: what is a value here is one in a cell too
std::string withSigns(std::string s, const std::set<std::string>& values) {
    if (values.empty()) {
        return s;
    }
    const auto isValue = [&](const std::string& n) { return values.contains(n); };
    // (every other word may be a unit: at worst there is a sign that was not needed)
    const CellNames names{.value = isValue,
                          .function = [](const std::string&) { return false; },
                          .unit = [](const std::string&) { return true; },
                          .engineFunction = [&](const std::string& n) { return !isValue(n); },
                          .constant = [](const std::string&) { return true; }};
    std::vector<CellUnit> units;
    checkCell(s, names, {}, &units);
    /// 12 / 3 m is 12/(3m) for the engine, 12 / 3 * m is not
    const auto divided = [&s](size_t at) {
        for (int depth = 0; at-- > 0;) {
            depth += s[at] == ')' || s[at] == ']' ? 1 : s[at] == '(' || s[at] == '[' ? -1 : 0;
            if (depth < 0 || (depth == 0 && std::string("*+-;=").find(s[at]) != std::string::npos)) {
                return false;
            }
            if (depth == 0 && s[at] == '/') {
                return true;
            }
        }
        return false;
    };
    for (size_t k = units.size(); k-- > 0;) {
        const CellUnit& u = units[k];
        size_t before = u.begin;
        while (before > 0 && s[before - 1] == ' ') {
            --before;
        }
        if (!u.hides || before == 0) {
            continue;
        }
        const char sign = s[before - 1];
        if (sign == '*' || sign == '/') {
            const size_t end = before - 1 > 0 && s[before - 2] == ' ' ? before - 2 : before - 1;
            s.replace(end, u.begin - end, std::string(" ") + sign + " ");
        } else if (sign == '(') {
            s.insert(u.begin, "1 * ");
        } else if (before >= 3 && s.compare(before - 2, 2, "to") == 0 && s[before - 3] == ' ') {
            continue;  // (… to m: a unit, whatever it is called)
        } else if (divided(u.begin)) {
            s.insert(u.end, ")");
            s.insert(u.begin, isDigit(sign) || sign == '.' ? "(" : "(1 * ");
        } else {
            s.replace(before, u.begin - before, " * ");
        }
    }
    return s;
}
}  // namespace

bool showsValue(const std::string& tex, const std::string& name) {
    const auto letter = letterNode(name);
    const std::string wanted = trimmed(letter ? letter->tex : name);
    for (size_t i = 0; i < tex.size();) {
        size_t end = i + 1;
        if (tex[i] == '\\') {
            while (end < tex.size() && std::isalpha(static_cast<unsigned char>(tex[end]))) {
                ++end;
            }
            if (tex.compare(i, end - i, "\\mathrm") == 0) {
                i = std::min(tex.find('}', end), tex.size() - 1) + 1;
                continue;
            }
        }
        if (tex.compare(i, end - i, wanted) == 0) {
            return true;
        }
        i = end;
    }
    return false;
}

std::string cellSource(const std::string& line, const std::string& decimal, const std::set<std::string>& values) {
    std::string s = trimmed(line);
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == ',') {
            const bool number = decimal == "," && i > 0 && isDigit(s[i - 1]) && i + 1 < s.size() && isDigit(s[i + 1]);
            s[i] = number ? '.' : ';';
        } else if (s[i] == '\n') {
            s[i] = ' ';
        }
    }
    if (const size_t at = s.find(":="); at != std::string::npos) {
        return trimmed(s.substr(0, at)) + " = " + withSigns(trimmed(s.substr(at + 2)), values);
    }
    s = withSigns(s, values);
    // An equation: the engine solves it for x
    int depth = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        depth += s[i] == '(' || s[i] == '[' ? 1 : s[i] == ')' || s[i] == ']' ? -1 : 0;
        if (depth == 0 && s[i] == '=' && (i == 0 || std::string("<>!=").find(s[i - 1]) == std::string::npos) && (i + 1 == s.size() || s[i + 1] != '=')) {
            return "solve(" + s + "; x)";
        }
    }
    return s;
}

std::vector<std::string> namesIn(const std::string& line) {
    const std::vector<CellLine> read = readCell(line);
    if (read.empty()) {
        return {};
    }
    const CellLine& l = read.front();
    std::vector<std::string> out, own;
    const auto words = [](const std::string& s, std::vector<std::string>& to) {
        for (size_t i = 0; i < s.size();) {
            size_t end = i;
            if (std::isalpha(static_cast<unsigned char>(s[i]))) {
                while (end < s.size() && isWordSign(s[end])) {
                    ++end;
                }
            } else if (static_cast<unsigned char>(s[i]) >= 0x80 && !greekFromSign(s.substr(i, signLength(s, i))).empty()) {
                end = i + signLength(s, i);
                while (end < s.size() && s[end] == '_' ? true : end > i + signLength(s, i) && end < s.size() && isWordSign(s[end])) {
                    ++end;
                }
            } else {
                // (12e3: no name)
                const bool digit = isDigit(s[i]);
                i += signLength(s, i);
                if (digit && i + 1 < s.size() && (s[i] == 'e' || s[i] == 'E') && (isDigit(s[i + 1]) || s[i + 1] == '-' || s[i + 1] == '+')) {
                    ++i;
                }
                continue;
            }
            std::string word = s.substr(i, end - i);
            if (static_cast<unsigned char>(word[0]) >= 0x80) {
                const size_t length = signLength(word, 0);
                word = greekFromSign(word.substr(0, length)) + word.substr(length);
            }
            if (std::find(to.begin(), to.end(), word) == to.end()) {
                to.push_back(word);
            }
            i = end;
        }
    };
    if (const size_t bracket = l.name.find('('); bracket != std::string::npos) {
        words(l.name.substr(bracket), own);
    }
    words(l.expression, out);
    std::erase_if(out, [&](const std::string& w) { return std::find(own.begin(), own.end(), w) != own.end(); });
    return out;
}

}  // namespace xqt::calc
