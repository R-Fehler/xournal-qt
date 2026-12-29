#include "CalcFormula.h"

#include <algorithm>
#include <map>
#include <set>
#include <cctype>
#include <charconv>
#include <cstdio>
#include <utility>

namespace xqt::calc {

namespace {

bool isSymbol(const Node& n, Role role) { return is(n, role); }

/// A value ends with this node (so what follows it directly is multiplied with it).
bool endsValue(const Node& n) {
    if (n.part != Part::Symbol) {
        return true;
    }
    return n.role == Role::Digit || n.role == Role::Value || n.role == Role::Unit || n.role == Role::Close ||
           n.role == Role::Postfix || n.role == Role::Sexagesimal;
}

}  // namespace

size_t valueStart(const Row& row, size_t index) {
    size_t i = index;
    while (i > 0 && (isSymbol(row[i - 1], Role::Postfix) || row[i - 1].part == Part::Power)) {
        --i;
    }
    if (i == 0) {
        return index;
    }
    const Node& last = row[i - 1];
    if (isSymbol(last, Role::Digit)) {
        while (i > 0 && isSymbol(row[i - 1], Role::Digit)) {
            --i;
        }
        return i;
    }
    if (isSymbol(last, Role::Close)) {
        int depth = 0;
        while (i > 0) {
            --i;
            depth += isSymbol(row[i], Role::Close) ? 1 : isSymbol(row[i], Role::Open) ? -1 : 0;
            if (depth == 0) {
                return i;
            }
        }
        return index;
    }
    return endsValue(last) ? i - 1 : index;
}

size_t closeOf(const Row& row, size_t open) {
    int depth = 0;
    for (size_t i = open; i < row.size(); ++i) {
        depth += isSymbol(row[i], Role::Open) ? 1 : isSymbol(row[i], Role::Close) ? -1 : 0;
        if (depth == 0) {
            return i;
        }
    }
    return row.size();
}

namespace {

// --- TeX -------------------------------------------------------------------------------------------------------------

/// Which of 2°30°15° the sign at `i` is: 0 °, 1 ′, 2 ″.
int sexagesimalAt(const Row& row, size_t i) {
    int n = 0;
    while (n < 2) {
        size_t j = i;
        while (j > 0 && isSymbol(row[j - 1], Role::Digit)) {
            --j;
        }
        if (j == i || j == 0 || !isSymbol(row[j - 1], Role::Sexagesimal)) {
            break;
        }
        i = j - 1;
        ++n;
    }
    return n;
}

/// Where what a formula is converted to starts (row.size(): it is not)
size_t conversionAt(const Row& row) {
    return static_cast<size_t>(std::find_if(row.begin(), row.end(), [](const Node& n) { return n.expr == " to "; }) - row.begin());
}

/// What a symbol stands for in `values` (nullptr: nothing). `inX`: x is the variable of an integral or a sum there.
const std::string* valueOf(const Formula::Values& values, const Node& n, bool inX) {
    const auto v = n.expr == "x" ? (inX ? values.end() : values.find("xqtX")) : values.find(n.expr);
    return v == values.end() ? nullptr : &v->second;
}

/// The value of the letter at `i`: in brackets, unless it stands alone or is a plain number and no value stands beside it (2A is not 23)
std::string valueInPlace(const Row& row, size_t i, const std::string& value, bool typst) {
    const bool beside = (i > 0 && endsValue(row[i - 1])) ||
                        (i + 1 < row.size() && row[i + 1].part != Part::Power && !isSymbol(row[i + 1], Role::Operator) &&
                         !isSymbol(row[i + 1], Role::Close) && !isSymbol(row[i + 1], Role::Separator) && !isSymbol(row[i + 1], Role::Postfix));
    const bool plain = !beside && !value.empty() && std::all_of(value.begin(), value.end(), [](char c) {
        return std::isdigit(static_cast<unsigned char>(c)) || c == '.' || c == ',' || c == '{' || c == '}' || c == '"';
    });
    // (all there is in a box, or on its side of the =)
    const bool alone = i + 1 == row.size() && (i == 0 || (isSymbol(row[i - 1], Role::Operator) && row[i - 1].expr == "="));
    return plain || alone ? value : typst ? "(" + value + ")" : "\\left(" + value + "\\right)";
}

struct TexWriter {
    const Formula::TexOptions& options;
    const Formula::Values* values = nullptr;  ///< to be pasted elsewhere (Formula::latex)
    int place = 0;
    int inX = 0;
    bool marked = false;  ///< the next place has its mark already (behind the digits of a power of ten)

    std::string mark(bool emptyBox = false) {
        if (marked) {
            marked = false;
            return {};
        }
        const int n = place++;
        if (!options.marks) {
            return {};
        }
        char out[96];
        // (MARK_HEIGHT written out: printf would write it with the language's decimal comma)
        static_assert(Formula::MARK_HEIGHT == 0.4);
        std::snprintf(out, sizeof(out), "\\textcolor{#%06x}{\\rule{0em}{0.4em}}",
                      Formula::MARK_COLOR + (emptyBox ? Formula::EMPTY_BOX : 0) + static_cast<uint32_t>(std::min(n, Formula::MAX_PLACES)));
        return out;
    }

    std::string box(const Row& row) {
        if (row.empty()) {
            return options.marks ? mark(true) + "\\phantom{0}" : mark(true) + "{\\square}";
        }
        std::string out = range(row, 0, row.size());
        return out + mark();
    }

    std::string boxInX(const Row& row) {
        ++inX;
        std::string out = box(row);
        --inX;
        return out;
    }

    /// The nodes [from, to), each with the mark of the place before it.
    std::string range(const Row& row, size_t from, size_t to) {
        std::string out;
        size_t last = 0;  // (where the last piece starts in `out`: what a power belongs to)
        bool any = false;
        for (size_t i = from; i < to; ++i) {
            const Node& n = row[i];
            if (n.part == Part::Power) {
                const std::string before = mark();
                std::string base = any ? out.substr(last) : std::string("\\square");
                out.resize(any ? last : out.size());
                last = any ? last : out.size();
                out += values ? base : "{" + base + before + "}";
                out += "^{" + box(n.boxes[0]) + "}";
                any = true;
                continue;
            }
            const std::string before = mark();
            out += before;
            last = out.size();
            any = true;
            if (isSymbol(n, Role::Open)) {
                const size_t close = closeOf(row, i);
                if (close < to || (values && close >= to)) {  // (one left open is closed for elsewhere)
                    // A bracket and its partner: one piece, as high as what is in it
                    const std::string name = n.tex.substr(0, n.tex.size() - 1);
                    const std::string in = "\\left(" + range(row, i + 1, std::min(close, to)) + mark() + "\\right)";
                    out += values ? name + in : "{" + name + in + "}";
                    i = close;
                    continue;
                }
            }
            if (isSymbol(n, Role::Exponent)) {
                // ×10ˣ: the digits typed behind it are its exponent, the cursor behind them too
                size_t end = i + 1;
                if (end < to && isSymbol(row[end], Role::Operator) && (row[end].expr == "-" || row[end].expr == "+")) {
                    ++end;
                }
                while (end < to && isSymbol(row[end], Role::Digit)) {
                    ++end;
                }
                const std::string digits = range(row, i + 1, end);
                out += (values ? std::string("\\times 10") : n.tex) + "^{" + digits + mark() + "}";
                marked = true;
                i = end - 1;
                continue;
            }
            if (values && (n.part == Part::Fraction || n.part == Part::Mixed) && i > 0 && isSymbol(row[i - 1], Role::Digit)) {
                out += "\\cdot ";  // (2 and a half would be read as a mixed number)
            }
            out += node(row, i);
        }
        return out;
    }

    std::string node(const Row& row, size_t i) {
        const Node& n = row[i];
        switch (n.part) {
            case Part::Symbol: break;
            case Part::Fraction: {
                const std::string over = box(n.boxes[0]);
                return "\\frac{" + over + "}{" + box(n.boxes[1]) + "}";
            }
            case Part::Mixed: {
                const std::string whole = box(n.boxes[0]);
                const std::string over = box(n.boxes[1]);
                return "{" + whole + "\\,\\frac{" + over + "}{" + box(n.boxes[2]) + "}}";
            }
            case Part::Root: return "\\sqrt{" + box(n.boxes[0]) + "}";
            case Part::NthRoot: {
                const std::string degree = box(n.boxes[0]);
                return "\\sqrt[" + degree + "]{" + box(n.boxes[1]) + "}";
            }
            case Part::Power: break;
            case Part::LogBase: {
                const std::string base = box(n.boxes[0]);
                return "\\log_{" + base + "}\\left(" + box(n.boxes[1]) + "\\right)";
            }
            case Part::Abs: return "\\left|" + box(n.boxes[0]) + "\\right|";
            case Part::Integral: {
                const std::string of = boxInX(n.boxes[0]);
                const std::string from = box(n.boxes[1]);
                return "\\int_{" + from + "}^{" + box(n.boxes[2]) + "}{" + of + "}\\,dx";
            }
            case Part::Derivative: {
                const std::string of = boxInX(n.boxes[0]);
                return "\\frac{d}{dx}\\left(" + of + "\\right)_{x=" + box(n.boxes[1]) + "}";
            }
            case Part::Sum:
            case Part::Product: {
                const std::string of = boxInX(n.boxes[0]);
                const std::string from = box(n.boxes[1]);
                return std::string(n.part == Part::Sum ? "\\sum" : "\\prod") + "_{x=" + from + "}^{" +
                       box(n.boxes[2]) + "}\\left(" + of + "\\right)";
            }
        }
        if (n.expr == ".") {
            return options.decimal == "," ? "{,}" : options.decimal;
        }
        if (n.role == Role::Sexagesimal) {
            const int which = sexagesimalAt(row, i);
            return which == 0 ? n.tex : which == 1 ? "^{\\prime}" : "^{\\prime\\prime}";
        }
        if (values) {
            if (const std::string* v = valueOf(*values, n, inX > 0)) {
                return valueInPlace(row, i, *v, false);
            }
            if (n.role == Role::Operator) {
                return n.tex;
            }
        }
        if (n.role == Role::Operator) {
            // A sign, not an operation, where no value stands before it (the marks hide that from TeX)
            return i > 0 && endsValue(row[i - 1]) ? "{}" + n.tex + "{}" : "{" + n.tex + "}";
        }
        return n.role == Role::Unit ? "\\," + n.tex : n.tex;
    }
};

// --- Typst -------------------------------------------------------------------------------------------------------------

struct TypstWriter {
    const std::string& decimal;
    const Formula::Values& values;
    mutable int inX = 0;

    [[nodiscard]] std::string boxInX(const Row& row) const {
        ++inX;
        std::string out = box(row);
        --inX;
        return out;
    }
    [[nodiscard]] std::string box(const Row& row) const {
        return row.empty() ? std::string("square") : range(row, 0, row.size());
    }
    [[nodiscard]] std::string digits(const Row& row, size_t& i, size_t to) const {
        std::string number;
        bool comma = false;
        for (; i < to && isSymbol(row[i], Role::Digit); ++i) {
            const bool point = row[i].expr == ".";
            comma = comma || (point && decimal == ",");
            number += point ? decimal : row[i].expr;
        }
        return comma ? "\"" + number + "\"" : number;  // (a comma would separate)
    }
    [[nodiscard]] std::string range(const Row& row, size_t from, size_t to) const {
        std::string out;
        const auto add = [&](const std::string& piece) { out += (out.empty() ? "" : " ") + piece; };
        for (size_t i = from; i < to; ++i) {
            const Node& n = row[i];
            if (n.part == Part::Power) {
                out += (out.empty() ? "square^(" : "^(") + box(n.boxes[0]) + ")";
                continue;
            }
            if (n.part != Part::Symbol) {
                if ((n.part == Part::Fraction || n.part == Part::Mixed) && i > 0 && isSymbol(row[i - 1], Role::Digit)) {
                    add("dot");  // (2 and a half would be read as a mixed number)
                }
                add(part(n));
                continue;
            }
            switch (n.role) {
                case Role::Digit: add(digits(row, i, to)); --i; break;
                case Role::Open: {
                    const size_t close = std::min(closeOf(row, i), to);
                    add((n.typst.empty() ? n.tex : n.typst) + range(row, i + 1, close) + ")");
                    i = close;
                    break;
                }
                case Role::Exponent: {
                    size_t end = i + 1;
                    std::string sign;
                    if (end < to && isSymbol(row[end], Role::Operator) && (row[end].expr == "-" || row[end].expr == "+")) {
                        sign = row[end++].expr;
                    }
                    const std::string number = digits(row, end, to);
                    add("times 10^(" + sign + number + ")");
                    i = end - 1;
                    break;
                }
                case Role::Sexagesimal: {
                    const int which = sexagesimalAt(row, i);
                    add(which == 0 ? "degree" : which == 1 ? "prime" : "prime.double");
                    break;
                }
                case Role::Postfix: out += n.typst.empty() ? n.tex : n.typst; break;
                case Role::Separator: out += ";"; break;
                case Role::Unit: add("thin " + n.typst); break;
                default: {
                    const std::string* v = valueOf(values, n, inX > 0);
                    add(v ? valueInPlace(row, i, *v, true) : n.typst.empty() ? n.tex : n.typst);
                }
            }
        }
        return out;
    }
    [[nodiscard]] std::string part(const Node& n) const {
        const auto b = [&](size_t i) { return box(n.boxes[i]); };
        switch (n.part) {
            case Part::Symbol:
            case Part::Power: break;
            case Part::Fraction: return "frac(" + b(0) + ", " + b(1) + ")";
            case Part::Mixed: return b(0) + " frac(" + b(1) + ", " + b(2) + ")";
            case Part::Root: return "sqrt(" + b(0) + ")";
            case Part::NthRoot: return "root(" + b(0) + ", " + b(1) + ")";
            case Part::LogBase: return "log_(" + b(0) + ") (" + b(1) + ")";
            case Part::Abs: return "abs(" + b(0) + ")";
            case Part::Integral: return "integral_(" + b(1) + ")^(" + b(2) + ") " + boxInX(n.boxes[0]) + " thin dif x";
            case Part::Derivative: return "frac(dif, dif x) (" + boxInX(n.boxes[0]) + ")_(x=" + b(1) + ")";
            case Part::Sum: return "sum_(x=" + b(1) + ")^(" + b(2) + ") (" + boxInX(n.boxes[0]) + ")";
            case Part::Product: return "product_(x=" + b(1) + ")^(" + b(2) + ") (" + boxInX(n.boxes[0]) + ")";
        }
        return {};
    }
};

// --- The expression ----------------------------------------------------------------------------------------------------

std::string expressionOf(const Row& row, size_t from, size_t to, bool inX);

std::string boxExpression(const Row& row, bool inX) { return "(" + expressionOf(row, 0, row.size(), inX) + ")"; }

std::string partExpression(const Node& n, bool inX) {
    const auto b = [&](size_t i, bool x) { return boxExpression(n.boxes[i], x); };
    switch (n.part) {
        case Part::Symbol: break;
        case Part::Fraction: return "(" + b(0, inX) + "/" + b(1, inX) + ")";
        case Part::Mixed: return "(" + b(0, inX) + "+" + b(1, inX) + "/" + b(2, inX) + ")";
        case Part::Root: return "sqrt(" + b(0, inX) + ")";
        case Part::NthRoot: return "root(" + b(1, inX) + ";" + b(0, inX) + ")";
        case Part::Power: return "^" + b(0, inX);
        case Part::LogBase: return "log(" + b(1, inX) + ";" + b(0, inX) + ")";
        case Part::Abs: return "abs(" + b(0, inX) + ")";
        case Part::Integral: return "integrate(" + b(0, true) + ";" + b(1, inX) + ";" + b(2, inX) + ";x)";
        case Part::Derivative: return "diff(" + b(0, true) + ";x;1;" + b(1, inX) + ")";
        case Part::Sum: return "sum(" + b(0, true) + ";" + b(1, inX) + ";" + b(2, inX) + ";x)";
        case Part::Product: return "product(" + b(0, true) + ";" + b(1, inX) + ";" + b(2, inX) + ";x)";
    }
    return {};
}

std::string expressionOf(const Row& row, size_t from, size_t to, bool inX) {
    std::string out;
    std::vector<std::string> factors;  // (values side by side: multiplied, and together before × and ÷)
    const auto flush = [&] {
        if (factors.size() == 1) {
            out += factors[0];
        } else if (!factors.empty()) {
            out += "(";
            for (size_t i = 0; i < factors.size(); ++i) {
                out += (i ? "*" : "") + factors[i];
            }
            out += ")";
        }
        factors.clear();
    };
    // ± belongs to the values beside it, before × and +: 5 ± 0.2 mm is (5 ± 0.2) mm, 5 mm ± 0.2 mm as it says, ± 2% of the value
    std::string certain;
    std::set<std::string> units;
    const auto isUnit = [&](const std::string& f) { return units.contains(f.substr(f.starts_with("(") ? 1 : 0, f.find('^') - (f.starts_with("(") ? 1 : 0))); };
    bool withUnit = false;
    const auto uncertain = [&] {
        if (certain.empty() || factors.empty()) {
            return;
        }
        size_t n = 1;
        std::string error = factors[0];
        const bool percent = error.ends_with("*0.01)");
        for (; withUnit && !percent && n < factors.size() && isUnit(factors[n]); ++n) {
            error += "*" + factors[n];
        }
        factors.erase(factors.begin(), factors.begin() + static_cast<std::ptrdiff_t>(n));
        factors.insert(factors.begin(), "uncertainty(" + certain + ";" + error + (percent ? ";1)" : ";0)"));
        certain.clear();
    };
    for (size_t i = from; i < to; ++i) {
        const Node& n = row[i];
        if (n.part == Part::Power || isSymbol(n, Role::Postfix)) {
            if (factors.empty()) {
                factors.emplace_back();  // (nothing to raise: the engine says so)
            }
            factors.back() = "(" + factors.back() + (n.part == Part::Power ? partExpression(n, inX) : n.expr) + ")";
            continue;
        }
        if (n.part != Part::Symbol) {
            factors.push_back(partExpression(n, inX));
            continue;
        }
        switch (n.role) {
            case Role::Digit: {
                std::string number;
                for (; i < to && isSymbol(row[i], Role::Digit); ++i) {
                    number += row[i].expr;
                }
                // ×10ˣ belongs to its number: 1/2ᴇ3 is 1/2000
                if (i < to && isSymbol(row[i], Role::Exponent)) {
                    number += "E";
                    ++i;
                    if (i < to && isSymbol(row[i], Role::Operator) && (row[i].expr == "-" || row[i].expr == "+")) {
                        number += row[i++].expr;
                    }
                    for (; i < to && isSymbol(row[i], Role::Digit); ++i) {
                        number += row[i].expr;
                    }
                }
                --i;
                if (i + 1 < to && isSymbol(row[i + 1], Role::Sexagesimal)) {
                    // 2°30°15°: each further one a sixtieth
                    std::string sum = number;
                    ++i;
                    for (const char* part: {"/60", "/3600"}) {
                        std::string next;
                        size_t j = i + 1;
                        for (; j < to && isSymbol(row[j], Role::Digit); ++j) {
                            next += row[j].expr;
                        }
                        if (next.empty() || j >= to || !isSymbol(row[j], Role::Sexagesimal)) {
                            break;
                        }
                        sum += "+" + next + part;
                        i = j;
                    }
                    number = "(" + sum + ")";
                }
                factors.push_back(number);
                break;
            }
            case Role::Value: factors.push_back(n.expr == "x" ? (inX ? "x" : "xqtX") : n.expr); break;
            case Role::Unit:
                units.insert(n.expr);
                factors.push_back(n.expr);
                break;
            case Role::Open: {
                const size_t close = std::min(closeOf(row, i), to);
                if (n.expr == "pol(" || n.expr == "rec(") {
                    // (two numbers from two: for the engine a vector)
                    size_t between = i + 1;
                    while (between < close && !isSymbol(row[between], Role::Separator)) {
                        ++between;
                    }
                    const std::string a = "(" + expressionOf(row, i + 1, between, inX) + ")";
                    const std::string b = "(" + expressionOf(row, std::min(between + 1, close), close, inX) + ")";
                    factors.push_back(n.expr == "pol(" ? "[sqrt(" + a + "^2+" + b + "^2);atan2(" + b + ";" + a + ")]" :
                                                         "[" + a + "*cos(" + b + ");" + a + "*sin(" + b + ")]");
                    i = close;
                    break;
                }
                factors.push_back(n.expr + expressionOf(row, i + 1, close, inX) + ")");
                i = close;
                break;
            }
            case Role::Operator:
            case Role::Separator:
                uncertain();
                if (n.expr == "+/-" && !factors.empty() && i + 1 < to) {
                    withUnit = std::any_of(factors.begin(), factors.end(), isUnit);
                    std::swap(out, certain);  // (flush() writes to out)
                    flush();
                    std::swap(out, certain);
                    break;
                }
                flush();
                out += n.expr;
                break;
            case Role::Close: factors.emplace_back(")"); break;      // (one too many: the engine says so)
            case Role::Exponent: factors.emplace_back("1E"); break;  // (no number before it)
            case Role::Sexagesimal:  // (no number before it)
            case Role::Postfix: break;
        }
    }
    uncertain();
    flush();
    return out;
}

}  // namespace

Node symbol(Role role, std::string tex, std::string expr, std::string typst) {
    Node n;
    n.role = role;
    n.tex = std::move(tex);
    n.expr = std::move(expr);
    n.typst = std::move(typst);
    return n;
}

size_t Formula::boxesOf(Part part) {
    switch (part) {
        case Part::Symbol: return 0;
        case Part::Root:
        case Part::Power:
        case Part::Abs: return 1;
        case Part::Fraction:
        case Part::NthRoot:
        case Part::LogBase:
        case Part::Derivative: return 2;
        case Part::Mixed:
        case Part::Integral:
        case Part::Sum:
        case Part::Product: return 3;
    }
    return 0;
}

void Formula::clear() {
    root.clear();
    cursor = {};
}

Row& Formula::rowOf(const std::vector<Step>& path) {
    Row* r = &root;
    for (const Step& s: path) {
        r = &(*r)[s.node].boxes[s.box];
    }
    return *r;
}

bool Formula::full() const {
    // (far beyond what is typed; the formula is laid out as a whole, and a deep one recursively)
    return cursor.path.size() >= 12 || places() >= 400;
}

void Formula::insert(Node symbol) {
    if (full()) {
        return;
    }
    Row& r = row();
    r.insert(r.begin() + static_cast<std::ptrdiff_t>(cursor.index), std::move(symbol));
    ++cursor.index;
}

void Formula::insert(const Row& nodes) {
    for (const Node& n: nodes) {
        insert(n);
    }
}

const Node* Formula::before() { return cursor.index == 0 ? nullptr : &row()[cursor.index - 1]; }

void Formula::replaceBefore(size_t count, Node symbol) {
    Row& r = row();
    count = std::min(count, cursor.index);
    const auto end = r.begin() + static_cast<std::ptrdiff_t>(cursor.index);
    r.erase(end - static_cast<std::ptrdiff_t>(count), end);
    cursor.index -= count;
    insert(std::move(symbol));
}

void Formula::insertPart(Part part, bool takeBefore) {
    if (full()) {
        return;
    }
    Row& r = row();
    Node n;
    n.part = part;
    n.boxes.resize(boxesOf(part));
    size_t box = 0;
    if (takeBefore) {
        const size_t start = valueStart(r, cursor.index);
        if (start < cursor.index) {
            const auto a = r.begin() + static_cast<std::ptrdiff_t>(start);
            const auto b = r.begin() + static_cast<std::ptrdiff_t>(cursor.index);
            n.boxes[0].assign(std::make_move_iterator(a), std::make_move_iterator(b));
            r.erase(a, b);
            cursor.index = start;
            box = 1;
        }
    }
    r.insert(r.begin() + static_cast<std::ptrdiff_t>(cursor.index), std::move(n));
    cursor.path.push_back({cursor.index, box});
    cursor.index = 0;
}

void Formula::insertPower(std::string_view digits) {
    if (full()) {
        return;
    }
    Node n;
    n.part = Part::Power;
    n.boxes.resize(1);
    for (const char c: digits) {
        n.boxes[0].push_back(c == '-' ? symbol(Role::Operator, "-", "-") :
                                        symbol(Role::Digit, std::string(1, c), std::string(1, c)));
    }
    insert(std::move(n));
}

void Formula::backspace() {
    if (cursor.index > 0) {
        Row& r = row();
        Node& before = r[cursor.index - 1];
        const bool filled = std::any_of(before.boxes.begin(), before.boxes.end(), [](const Row& b) { return !b.empty(); });
        if (filled) {
            // Into it, to the end of its last box
            const size_t box = before.boxes.size() - 1;
            const size_t end = before.boxes[box].size();
            cursor.path.push_back({cursor.index - 1, box});
            cursor.index = end;
            return;
        }
        --cursor.index;
        r.erase(r.begin() + static_cast<std::ptrdiff_t>(cursor.index));
        return;
    }
    if (cursor.path.empty()) {
        return;
    }
    const Step step = cursor.path.back();
    if (step.box > 0) {
        // To the end of the box before
        cursor.path.back().box = step.box - 1;
        cursor.index = row().size();
        return;
    }
    cursor.path.pop_back();
    Row& r = row();
    Row kept;
    for (Row& b: r[step.node].boxes) {
        std::move(b.begin(), b.end(), std::back_inserter(kept));
    }
    const auto at = r.erase(r.begin() + static_cast<std::ptrdiff_t>(step.node));
    r.insert(at, std::make_move_iterator(kept.begin()), std::make_move_iterator(kept.end()));
    cursor.index = step.node;
}

void Formula::collect(const Row& r, std::vector<Step>& path, std::vector<Cursor>& to) const {
    for (size_t i = 0; i < r.size(); ++i) {
        to.push_back({path, i});
        for (size_t b = 0; b < r[i].boxes.size(); ++b) {
            path.push_back({i, b});
            collect(r[i].boxes[b], path, to);
            path.pop_back();
        }
    }
    to.push_back({path, r.size()});
}

std::vector<Formula::Cursor> Formula::allPlaces() const {
    std::vector<Cursor> all;
    std::vector<Step> path;
    collect(root, path, all);
    return all;
}

int Formula::place() const {
    const auto all = allPlaces();
    return static_cast<int>(std::find(all.begin(), all.end(), cursor) - all.begin());
}

int Formula::places() const { return static_cast<int>(allPlaces().size()); }

void Formula::setPlace(int place) {
    const auto all = allPlaces();
    cursor = all[static_cast<size_t>(std::clamp(place, 0, static_cast<int>(all.size()) - 1))];
}

bool Formula::move(Move where) {
    const Cursor from = cursor;
    switch (where) {
        case Move::Left: setPlace(std::max(0, place() - 1)); break;
        case Move::Right: setPlace(place() + 1); break;
        case Move::Start: cursor = {}; break;
        case Move::End: cursor = {{}, root.size()}; break;
        case Move::Up:
        case Move::Down: {
            // The nearest part around the cursor with a box above (below) this one
            const bool up = where == Move::Up;
            for (size_t depth = cursor.path.size(); depth > 0; --depth) {
                const Step step = cursor.path[depth - 1];
                const std::vector<Step> outside(cursor.path.begin(),
                                                cursor.path.begin() + static_cast<std::ptrdiff_t>(depth - 1));
                const Part part = rowOf(outside)[step.node].part;
                int to = -1;
                switch (part) {
                    case Part::Fraction: to = up ? (step.box == 1 ? 0 : -1) : (step.box == 0 ? 1 : -1); break;
                    case Part::Mixed: to = up ? (step.box == 2 ? 1 : -1) : (step.box == 1 ? 2 : -1); break;
                    case Part::Integral:
                    case Part::Sum:
                    case Part::Product:
                        // (the upper limit is above what is summed, the lower below)
                        to = up ? (step.box == 0 ? 2 : step.box == 1 ? 0 : -1) : (step.box == 0 ? 1 : step.box == 2 ? 0 : -1);
                        break;
                    case Part::NthRoot: to = up ? (step.box == 1 ? 0 : -1) : (step.box == 0 ? 1 : -1); break;
                    case Part::LogBase:
                    case Part::Derivative: {
                        const size_t low = part == Part::LogBase ? 0 : 1;
                        to = up ? (step.box == low ? static_cast<int>(1 - low) : -1) :
                                  (step.box != low ? static_cast<int>(low) : -1);
                        break;
                    }
                    case Part::Power:
                        if (!up) {  // (down, out of the exponent)
                            cursor = {outside, step.node + 1};
                            return true;
                        }
                        break;
                    case Part::Symbol:
                    case Part::Root:
                    case Part::Abs: break;
                }
                if (to >= 0) {
                    cursor.path.resize(depth);
                    cursor.path.back().box = static_cast<size_t>(to);
                    cursor.index = std::min(from.path.size() == depth ? from.index : 0, row().size());
                    return true;
                }
            }
            break;
        }
    }
    return !(cursor == from);
}

std::string Formula::tex(const TexOptions& options) const {
    TexWriter w{options};
    if (root.empty()) {
        return options.marks ? w.mark() + "\\phantom{0}" : std::string();  // (a formula has to have a size)
    }
    std::string out = w.range(root, 0, root.size());
    return out + w.mark();
}

std::string Formula::latex(const std::string& decimal, const Values& values, bool rightSide) const {
    const TexOptions options{.decimal = decimal};
    TexWriter w{options, &values};
    const size_t from = target().empty() ? 0 : 2;
    std::string out = w.range(root, from, conversionAt(root));
    if (from > 0 && !rightSide) {
        out = root[0].tex + " = " + out;
    }
    while (!out.empty() && out.back() == ' ') {
        out.pop_back();
    }
    return out;
}

std::string Formula::typst(const std::string& decimal, const Values& values, bool rightSide) const {
    const size_t from = target().empty() ? 0 : 2;
    const std::string out = TypstWriter{decimal, values}.range(root, from, conversionAt(root));
    return from > 0 && !rightSide ? (root[0].typst.empty() ? root[0].tex : root[0].typst) + " = " + out : out;
}

namespace {
/// uncertainty(5;0.2;0) as (5+/-0.2), which can be read here and in Qalculate
std::string plusMinusSigns(std::string s) {
    static const std::string WORD = "uncertainty(";
    for (size_t at = 0; (at = s.rfind(WORD)) != std::string::npos;) {  // (the inner ones first)
        std::vector<std::string> parts(1);
        size_t end = at + WORD.size();
        for (int depth = 0; end < s.size() && (depth > 0 || s[end] != ')'); ++end) {
            depth += s[end] == '(' ? 1 : s[end] == ')' ? -1 : 0;
            if (s[end] == ';' && depth == 0) {
                parts.emplace_back();
            } else {
                parts.back() += s[end];
            }
        }
        if (parts.size() != 3) {
            break;
        }
        const auto one = [](const std::string& v) {
            const bool number = std::all_of(v.begin(), v.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)) || c == '.'; });
            return number ? v : "(" + v + ")";
        };
        const std::string error = parts[2] == "1" ? "(" + one(parts[0]) + "*" + one(parts[1]) + ")" : one(parts[1]);
        s.replace(at, std::min(end + 1, s.size()) - at, "(" + one(parts[0]) + "+/-" + error + ")");
    }
    return s;
}
}  // namespace

std::string Formula::qalculate(const Values& values) const {
    const std::string in = expression();
    const auto letter = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; };
    std::string out;
    for (size_t i = 0; i < in.size();) {
        if (letter(in[i])) {
            size_t end = i;
            while (end < in.size() && letter(in[end])) {
                ++end;
            }
            const std::string word = in.substr(i, end - i);
            const auto v = values.find(word);
            if (word.starts_with("xqt") && end < in.size() && in[end] == '(') {
                out += word.substr(3);  // (a function of the user's)
                i = end;
                continue;
            }
            // (a letter without a value: "F" is an unknown there too, and not a farad)
            out += v != values.end() ? "(" + v->second + ")" : word.starts_with("xqt") && word != "xqtX" ? "\"" + word.substr(3) + "\"" : word;
            i = end;
            continue;
        }
        if (in[i] == '(' && (i == 0 || !letter(in[i - 1]))) {
            // Brackets around a plain number
            size_t end = i + 1;
            while (end < in.size() && (std::isdigit(static_cast<unsigned char>(in[end])) || in[end] == '.')) {
                ++end;
            }
            if (end > i + 1 && end < in.size() && in[end] == ')') {
                out += in.substr(i + 1, end - i - 1);
                i = end + 1;
                continue;
            }
        }
        out += in[i++];
    }
    return plusMinusSigns(std::move(out));
}

std::string Formula::target() const {
    if (root.size() < 2 || !isSymbol(root[0], Role::Value) || !isSymbol(root[1], Role::Operator) || root[1].expr != "=") {
        return {};
    }
    const std::string& e = root[0].expr;
    if (e == "x") {
        // (x = 2x + 3 is an equation)
        const std::string right = expressionOf(root, 2, root.size(), false);
        return right.find("xqtX") == std::string::npos ? "X" : "";
    }
    return e.starts_with("xqt") && e != "xqtAns" && e != "xqtPreAns" ? e.substr(3) : "";
}

std::vector<std::string> Formula::letters() const {
    std::vector<std::string> out;
    const std::string in = expression();
    for (size_t at = 0; (at = in.find("xqt", at)) != std::string::npos;) {
        size_t end = at;
        while (end < in.size() && (std::isalnum(static_cast<unsigned char>(in[end])) || in[end] == '_')) {
            ++end;
        }
        const std::string name = in.substr(at + 3, end - at - 3);
        if (name != "Ans" && name != "PreAns" && (end == in.size() || in[end] != '(') && std::find(out.begin(), out.end(), name) == out.end()) {
            out.push_back(name);
        }
        at = end;
    }
    return out;
}

namespace {
bool ofWord(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }
/// The bracket that closes the one at `at`
size_t bracketEnd(const std::string& s, size_t at) {
    int depth = 0;
    for (; at < s.size(); ++at) {
        depth += s[at] == '(' || s[at] == '[' ? 1 : s[at] == ')' || s[at] == ']' ? -1 : 0;
        if (depth == 0) {
            return at;
        }
    }
    return s.size();
}
bool oneWord(const std::string& s) {
    return !s.empty() && std::all_of(s.begin(), s.end(), [](char c) { return ofWord(c) || c == '.'; });
}
/// Without brackets around all of it
std::string bare(std::string s) {
    while (s.size() > 1 && s[0] == '(' && bracketEnd(s, 0) == s.size() - 1) {
        s = s.substr(1, s.size() - 2);
    }
    return s;
}
std::string forPro(const std::string& in, const std::string& angle, const std::set<std::string>& letters, bool solved) {
    // (units that a letter with a value would hide)
    static const std::map<std::string, std::string> LONG{{"m", "meter"}, {"g", "gram"}, {"s", "second"}, {"h", "hour"}, {"N", "newton"}, {"J", "joule"},
                                                         {"W", "watt"}, {"V", "volt"}, {"A", "ampere"}, {"H", "henry"}, {"T", "tesla"}, {"C", "coulomb"},
                                                         {"K", "kelvin"}, {"L", "liter"}};
    std::string out;
    for (size_t i = 0; i < in.size();) {
        if (ofWord(in[i])) {
            size_t end = i;
            while (end < in.size() && ofWord(in[end])) {
                ++end;
            }
            std::string word = in.substr(i, end - i);
            i = end;
            const bool takes = word == "sin" || word == "cos" || word == "tan";
            const bool gives = word == "asin" || word == "acos" || word == "atan" || word == "atan2";
            if (!angle.empty() && (takes || gives) && i < in.size() && in[i] == '(') {
                const size_t close = bracketEnd(in, i);
                const std::string inside = bare(forPro(in.substr(i + 1, close - i - 1), angle, letters, solved));
                out += takes ? word + "(" + (oneWord(inside) ? inside : "(" + inside + ")") + " " + angle + ")" :
                               "(" + word + "(" + inside + ")*" + (angle == "deg" ? "180" : "200") + "/pi)";
                i = std::min(close + 1, in.size());
                continue;
            }
            if (word.starts_with("xqt")) {
                word = solved && word == "xqtX" ? "x" : word.substr(3);
            } else if (const auto name = LONG.find(word); name != LONG.end() && letters.contains(word)) {
                word = name->second;
            }
            out += word;
            continue;
        }
        if (in[i] == '(') {
            const bool call = i > 0 && ofWord(in[i - 1]);
            const size_t close = bracketEnd(in, i);
            const std::string inside = bare(forPro(in.substr(i + 1, close - i - 1), angle, letters, solved));
            out += oneWord(inside) && !call ? inside : "(" + inside + ")";
            i = std::min(close + 1, in.size());
            continue;
        }
        out += in[i++];
    }
    return out;
}
}  // namespace

std::string Formula::pro(const std::string& angle, const std::set<std::string>& letters, bool solved) const {
    const std::string out = bare(forPro(plusMinusSigns(expression()), angle, letters, solved));
    const std::string to = target();
    return solved && !equation() ? out + "=0" : to.empty() || solved ? out : to + " := " + out;
}

bool Formula::hasAngles() const {
    const std::string in = expression();
    for (const char* name: {"sin(", "cos(", "tan(", "atan2("}) {
        if (in.find(name) != std::string::npos) {
            return true;
        }
    }
    return false;
}

bool Formula::equation() const {
    return target().empty() && std::any_of(root.begin(), root.end(), [](const Node& n) { return isSymbol(n, Role::Operator) && n.expr == "="; });
}

// --- As text: S<role> and three texts, each with its length; P<part> and its boxes; each row in ( ) ---------------------

namespace {
void save(const Row& row, std::string& out) {
    out += '(';
    for (const Node& n: row) {
        if (n.part == Part::Symbol) {
            out += "S" + std::to_string(static_cast<int>(n.role));
            for (const std::string* s: {&n.tex, &n.expr, &n.typst}) {
                out += "," + std::to_string(s->size()) + ":" + *s;
            }
        } else {
            out += "P" + std::to_string(static_cast<int>(n.part));
            for (const Row& b: n.boxes) {
                save(b, out);
            }
        }
    }
    out += ')';
}

struct Loader {
    std::string_view text;
    size_t at = 0;
    int nodes = 0;

    bool eat(char c) {
        if (at < text.size() && text[at] == c) {
            ++at;
            return true;
        }
        return false;
    }
    bool number(size_t& to) {
        const auto [end, error] = std::from_chars(text.data() + at, text.data() + text.size(), to);
        if (error != std::errc()) {
            return false;
        }
        at = static_cast<size_t>(end - text.data());
        return true;
    }
    bool row(Row& to, int depth) {
        if (depth > 14 || !eat('(')) {
            return false;
        }
        while (!eat(')')) {
            Node n;
            size_t kind = 0;
            if (++nodes > 1000) {
                return false;
            }
            if (eat('S')) {
                if (!number(kind) || kind > static_cast<size_t>(Role::Sexagesimal)) {
                    return false;
                }
                n.role = static_cast<Role>(kind);
                for (std::string* s: {&n.tex, &n.expr, &n.typst}) {
                    size_t length = 0;
                    if (!eat(',') || !number(length) || !eat(':') || length > text.size() - at) {
                        return false;
                    }
                    *s = text.substr(at, length);
                    at += length;
                }
            } else if (eat('P')) {
                if (!number(kind) || kind == 0 || kind > static_cast<size_t>(Part::Product)) {
                    return false;
                }
                n.part = static_cast<Part>(kind);
                n.boxes.resize(Formula::boxesOf(n.part));
                for (Row& b: n.boxes) {
                    if (!row(b, depth + 1)) {
                        return false;
                    }
                }
            } else {
                return false;
            }
            to.push_back(std::move(n));
        }
        return true;
    }
};
}  // namespace

std::string Formula::saved() const {
    std::string out;
    save(root, out);
    return out;
}

bool Formula::load(std::string_view text) {
    clear();
    Loader l{text};
    if (!l.row(root, 0) || l.at != text.size()) {
        clear();
        return false;
    }
    cursor.index = root.size();
    return true;
}

std::string Formula::expression() const { return expressionOf(root, target().empty() ? 0 : 2, root.size(), false); }

namespace {
bool rowBroken(const Row& row) {
    // Pol and Rec: of two values
    for (size_t i = 0; i < row.size(); ++i) {
        if (isSymbol(row[i], Role::Open) && (row[i].expr == "pol(" || row[i].expr == "rec(")) {
            int depth = 0;
            int separators = 0;
            for (size_t j = i, close = closeOf(row, i); j < close; ++j) {
                depth += isSymbol(row[j], Role::Open) ? 1 : isSymbol(row[j], Role::Close) ? -1 : 0;
                separators += depth == 1 && isSymbol(row[j], Role::Separator) ? 1 : 0;
            }
            if (separators != 1) {
                return true;
            }
        }
    }
    // One decimal sign in a number
    int signs = 0;
    for (const Node& n: row) {
        signs = !isSymbol(n, Role::Digit) ? 0 : signs + (n.expr == "." ? 1 : 0);
        if (signs > 1) {
            return true;
        }
    }
    // ; only between the values of a function that takes several
    std::vector<bool> several;
    for (const Node& n: row) {
        if (isSymbol(n, Role::Open)) {
            several.push_back(n.expr == "pol(" || n.expr == "rec(" || n.expr == "gcd(" || n.expr == "lcm(" || n.expr == "perm(" || n.expr == "comb(" || n.expr.starts_with("xqt"));
        } else if (isSymbol(n, Role::Close) && !several.empty()) {
            several.pop_back();
        } else if (isSymbol(n, Role::Separator) && (several.empty() || !several.back())) {
            return true;
        }
    }
    bool value = false;  // (a value stands before)
    for (size_t i = 0; i < row.size(); ++i) {
        const Node& n = row[i];
        if (n.part == Part::Power || isSymbol(n, Role::Postfix) || isSymbol(n, Role::Sexagesimal)) {
            if (!value) {
                return true;
            }
        } else if (isSymbol(n, Role::Operator)) {
            const bool sign = n.expr == "-" || n.expr == "+";
            if ((!value && !sign) || i + 1 == row.size() || isSymbol(row[i + 1], Role::Close)) {
                return true;
            }
            value = false;
        } else if (isSymbol(n, Role::Separator)) {
            if (!value || i + 1 == row.size()) {
                return true;
            }
            value = false;
        } else if (isSymbol(n, Role::Exponent)) {
            if (i == 0 || !isSymbol(row[i - 1], Role::Digit) || i + 1 == row.size()) {
                return true;
            }
            value = false;
        } else if (isSymbol(n, Role::Open)) {
            if (i + 1 == row.size()) {
                return true;
            }
            value = false;
        } else if (isSymbol(n, Role::Close)) {
            if (!value) {
                return true;
            }
        } else {
            value = true;
        }
        if (std::any_of(n.boxes.begin(), n.boxes.end(), rowBroken)) {
            return true;
        }
    }
    int depth = 0;
    for (const Node& n: row) {
        depth += isSymbol(n, Role::Open) ? 1 : isSymbol(n, Role::Close) ? -1 : 0;
        if (depth < 0) {
            return true;
        }
    }
    return false;
}
}  // namespace

bool Formula::broken() const {
    return rowBroken(root) ||
           std::count_if(root.begin(), root.end(), [](const Node& n) { return isSymbol(n, Role::Operator) && n.expr == "="; }) > 1;
}

bool Formula::hasEmptyBox(bool goThere) {
    for (const Cursor& c: allPlaces()) {
        if (!c.path.empty() && c.index == 0 && rowOf(c.path).empty()) {
            if (goThere) {
                cursor = c;
            }
            return true;
        }
    }
    return false;
}

}  // namespace xqt::calc
