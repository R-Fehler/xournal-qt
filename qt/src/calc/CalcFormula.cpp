#include "CalcFormula.h"

#include <algorithm>
#include <cstdio>
#include <utility>

namespace xqt::calc {

namespace {

bool isSymbol(const Node& n, Role role) { return n.part == Part::Symbol && n.role == role; }

/// A value ends with this node (so what follows it directly is multiplied with it).
bool endsValue(const Node& n) {
    if (n.part != Part::Symbol) {
        return true;
    }
    return n.role == Role::Digit || n.role == Role::Value || n.role == Role::Unit || n.role == Role::Close ||
           n.role == Role::Postfix || n.role == Role::Sexagesimal;
}

/// Where the value ending before `index` starts: a number, a bracket with its function, a part, with the powers and
/// the signs behind it. `index` itself: nothing there is a value.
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

/// The bracket that closes the one opened at `open` (row.size(): it is left open).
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

// --- TeX -------------------------------------------------------------------------------------------------------------

struct TexWriter {
    const Formula::TexOptions& options;
    int place = 0;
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
                out += "{" + base + before + "}^{" + box(n.boxes[0]) + "}";
                any = true;
                continue;
            }
            const std::string before = mark();
            out += before;
            last = out.size();
            any = true;
            if (isSymbol(n, Role::Open)) {
                const size_t close = closeOf(row, i);
                if (close < to) {
                    // A bracket and its partner: one piece, as high as what is in it
                    const std::string name = n.tex.substr(0, n.tex.size() - 1);
                    out += "{" + name + "\\left(" + range(row, i + 1, close) + mark() + "\\right)}";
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
                out += n.tex + "^{" + digits + mark() + "}";
                marked = true;
                i = end - 1;
                continue;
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
                const std::string of = box(n.boxes[0]);
                const std::string from = box(n.boxes[1]);
                return "\\int_{" + from + "}^{" + box(n.boxes[2]) + "}{" + of + "}\\,dx";
            }
            case Part::Derivative: {
                const std::string of = box(n.boxes[0]);
                return "\\frac{d}{dx}\\left(" + of + "\\right)_{x=" + box(n.boxes[1]) + "}";
            }
            case Part::Sum:
            case Part::Product: {
                const std::string of = box(n.boxes[0]);
                const std::string from = box(n.boxes[1]);
                return std::string(n.part == Part::Sum ? "\\sum" : "\\prod") + "_{x=" + from + "}^{" +
                       box(n.boxes[2]) + "}\\left(" + of + "\\right)";
            }
        }
        if (n.expr == ".") {
            return options.decimal == "," ? "{,}" : options.decimal;
        }
        if (n.role == Role::Operator) {
            // A sign, not an operation, where no value stands before it (the marks hide that from TeX)
            return i > 0 && endsValue(row[i - 1]) ? "{}" + n.tex + "{}" : "{" + n.tex + "}";
        }
        return n.role == Role::Unit ? "\\," + n.tex : n.tex;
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
            case Role::Unit: factors.push_back(n.expr); break;
            case Role::Open: {
                const size_t close = std::min(closeOf(row, i), to);
                factors.push_back(n.expr + expressionOf(row, i + 1, close, inX) + ")");
                i = close;
                break;
            }
            case Role::Operator:
            case Role::Separator:
                flush();
                out += n.expr;
                break;
            case Role::Close: factors.emplace_back(")"); break;      // (one too many: the engine says so)
            case Role::Exponent: factors.emplace_back("1E"); break;  // (no number before it)
            case Role::Sexagesimal:  // (no number before it)
            case Role::Postfix: break;
        }
    }
    flush();
    return out;
}

}  // namespace

Node symbol(Role role, std::string tex, std::string expr) {
    Node n;
    n.role = role;
    n.tex = std::move(tex);
    n.expr = std::move(expr);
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

std::string Formula::expression() const { return expressionOf(root, 0, root.size(), false); }

namespace {
bool rowBroken(const Row& row) {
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

bool Formula::broken() const { return rowBroken(root); }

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
