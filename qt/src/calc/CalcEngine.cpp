#include "CalcEngine.h"
#include "CalcCell.h"
#include "CalcIntegral.h"
#include "CalcReader.h"
#include "CalcSymbols.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <condition_variable>
#include <deque>
#include <future>
#include <map>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>
#include <set>
#include <vector>

#include <libqalculate/qalculate.h>

namespace xqt::calc {

namespace {

constexpr int WORKING_DIGITS = 20;       ///< calculated with
constexpr int SHOWN_DIGITS = 10;    ///< shown
constexpr int MAX_EXACT_DIGITS = 10;  ///< a fraction with more digits than this is shown as a decimal

constexpr const char* MATRIX_POWER = "xqtmatrixpower";  ///< only drawn: A⁻¹
constexpr const char* MATRIX_PRODUCT = "xqtmatrixproduct";  ///< only drawn: B·A

/// Where the parts of the sums and products of a formula are, and which of the variables comes first in it
struct Places {
    explicit Places(MathStructure& of) { note(of); }
    ~Places() {
        for (MathStructure* one: held) {
            one->unref();
        }
    }
    Places(const Places&) = delete;
    Places& operator=(const Places&) = delete;
    void note(MathStructure& m) {
        if (m.isVariable()) {
            variables.emplace(m.variable(), variables.size() + 1);
        }
        for (size_t i = 0; i < m.size(); ++i) {
            if (m.isAddition() || m.isMultiplication()) {
                parts[&m[i]] = i;
                m[i].ref();  // (else a new one could come to stand where one was that is gone)
                held.push_back(&m[i]);
            }
            note(m[i]);
        }
    }
    /// The first of the variables in it (0: there is none)
    [[nodiscard]] size_t variableIn(const MathStructure& m) const {
        if (m.isVariable()) {
            const auto it = variables.find(m.variable());
            return it == variables.end() ? 0 : it->second;
        }
        size_t first = 0;
        for (size_t i = 0; i < m.size() && first == 0; ++i) {
            first = variableIn(m[i]);
        }
        return first;
    }
    std::map<const MathStructure*, size_t> parts;
    std::vector<MathStructure*> held;
    std::map<const Variable*, size_t> variables;
};

/// How a result is written.
struct Style {
    PrintOptions print;
    std::string decimal;
    bool typst = false;  ///< Typst's math, else TeX
    bool zeros = false;  ///< decimals keep the zeros at their end
    int decimals = -1;   ///< Request::decimals
    bool pro = false;    ///< vectors as such, functions and unknowns as in a formula
    const std::map<const Variable*, std::string>* letters = nullptr;  ///< the memories' names
    const std::map<const MathFunction*, std::string>* functions = nullptr;  ///< the names of the user's
    bool primes = false;           ///< y' for diff(y; x), in a differential equation
    const Places* typed = nullptr;  ///< sums and products in the order typed (the engine sorts them)

    [[nodiscard]] std::string fraction(const std::string& a, const std::string& b) const {
        return typst ? "frac(" + a + ", " + b + ")" : "\\frac{" + a + "}{" + b + "}";
    }
    [[nodiscard]] std::string root(const std::string& of, const std::string& degree = {}) const {
        return typst ? (degree.empty() ? "sqrt(" + of + ")" : "root(" + degree + ", " + of + ")") :
                       "\\sqrt" + (degree.empty() ? "" : "[" + degree + "]") + "{" + of + "}";
    }
    [[nodiscard]] std::string power(const std::string& base, const std::string& exponent) const {
        return typst ? base + "^(" + exponent + ")" : "{" + base + "}^{" + exponent + "}";
    }
    [[nodiscard]] std::string brackets(const std::string& of) const {
        return typst ? "(" + of + ")" : "\\left(" + of + "\\right)";
    }
    [[nodiscard]] const char* times() const { return typst ? " times " : "\\times "; }
    [[nodiscard]] const char* thin() const { return typst ? " thin " : "\\,"; }
    /// Upright letters: a unit, a name
    [[nodiscard]] std::string name(const std::string& n) const;
    /// An unknown: a single letter is italic
    [[nodiscard]] std::string unknown(const std::string& n) const { return pro && n.size() == 1 && std::isalpha(static_cast<unsigned char>(n[0])) ? n : name(n); }
};

std::string replaced(std::string s, const std::string& what, const std::string& with) {
    for (size_t at = 0; (at = s.find(what, at)) != std::string::npos; at += with.size()) {
        s.replace(at, what.size(), with);
    }
    return s;
}

/// A number with so many decimals; one below 1 with as many digits that count (0.0167, not 0.02 or 0.00). -1: as `print` says
std::string shownNumber(const Number& n, PrintOptions print, int decimals) {
    if (decimals >= 0 && !n.isInteger() && n.isReal()) {
        const double size = std::abs(n.floatValue());
        print.use_max_decimals = true;
        print.max_decimals = decimals;
        if (size < 1 && size > 1e-10) {  // (smaller ones have a power of ten)
            print.max_decimals = std::max(decimals, std::max(1, decimals) - 1 - static_cast<int>(std::floor(std::log10(size))));
        }
    } else if (decimals >= 0) {
        print.use_max_decimals = true;  // (1.23·10¹¹)
        print.max_decimals = decimals;
    }
    return n.print(print);
}

/// Without the zeros at the end of its decimals (an approximate number is printed with all its digits: 0.5000000000).
std::string withoutZeros(const std::string& s) {
    std::string out;
    const auto digit = [](char c) { return c >= '0' && c <= '9'; };
    for (size_t i = 0; i < s.size();) {
        if ((s[i] == '.' || s[i] == ',') && i > 0 && digit(s[i - 1]) && i + 1 < s.size() && digit(s[i + 1])) {
            size_t end = i + 1;
            while (end < s.size() && digit(s[end])) {
                ++end;
            }
            size_t kept = end;
            while (kept > i + 1 && s[kept - 1] == '0') {
                --kept;
            }
            out += kept == i + 1 ? "" : s.substr(i, kept - i);
            i = end;
        } else {
            out += s[i++];
        }
    }
    return out;
}

/// Something divided by zero is left as it is by the engine.
bool dividesByZero(const MathStructure& m) {
    if ((m.isPower() && m[0].isZero() && m[1].isNumber() && m[1].number().isNegative()) ||
        (m.type() == STRUCT_DIVISION && m[1].isZero()) || (m.type() == STRUCT_INVERSE && m[0].isZero())) {
        return true;
    }
    for (size_t i = 0; i < m.size(); ++i) {
        if (dividesByZero(m[i])) {
            return true;
        }
    }
    return false;
}

/// A printed number as TeX: 1.5E-6 with its power of ten.
std::string numberTex(std::string s, const Style& style) {
    if (const size_t at = s.find("±"); at != std::string::npos) {
        // 5.00±0.20, (5.00±0.20)E-6: the digits say how exact it is, so its zeros stay
        const size_t end = s.rfind(")E");
        const std::string power = end == std::string::npos ? "" : s.substr(end + 2);
        const size_t first = s.starts_with("(") && !power.empty() ? 1 : 0;
        Style one = style;
        one.zeros = true;
        const std::string both = numberTex(s.substr(first, at - first), one) + (style.typst ? " plus.minus " : "\\pm ") +
                                 numberTex(s.substr(at + std::string("±").size(), (power.empty() ? s.size() : end) - at - std::string("±").size()), one);
        return power.empty() ? both : style.brackets(both) + style.times() + (style.typst ? "10^(" + power + ")" : "10^{" + power + "}");
    }
    s = replaced(std::move(s), "−", "-");
    s = style.zeros ? s : withoutZeros(s);
    std::string exponent;
    if (const size_t e = s.find_first_of("Ee"); e != std::string::npos) {
        exponent = s.substr(e + 1);
        s.resize(e);
        if (!exponent.empty() && exponent[0] == '+') {
            exponent.erase(0, 1);
        }
    }
    if (style.decimal == "," && s.find('.') != std::string::npos) {
        s = replaced(std::move(s), ".", style.typst ? "," : "{,}");
        if (style.typst) {  // (a comma would separate)
            s = s[0] == '-' ? "-\"" + s.substr(1) + "\"" : "\"" + s + "\"";
        }
    }
    if (exponent.empty()) {
        return s;
    }
    const std::string ten = style.typst ? "10^(" + exponent + ")" : "10^{" + exponent + "}";
    return (s == "1" ? "" : s == "-1" ? "-" : s + style.times()) + ten;
}

std::string texOf(const MathStructure& m, const Style& style);
std::string functionTex(const MathStructure& m, const Style& style);
bool isDsolve(const MathStructure& m) { return m.isFunction() && m.size() > 0 && m.function()->referenceName() == "dsolve"; }
/// The function a differential equation is of (y), for TeX and for Typst
std::pair<std::string, std::string> unknownOfDsolve(const MathStructure& m, Style style) {
    const std::function<const MathStructure*(const MathStructure&)> in = [&](const MathStructure& s) -> const MathStructure* {
        if (s.isFunction() && s.function()->id() == FUNCTION_ID_DIFFERENTIATE && s.size() > 0) {
            return &s[0];
        }
        for (size_t i = 0; i < s.size(); ++i) {
            if (const MathStructure* found = in(s[i])) {
                return found;
            }
        }
        return nullptr;
    };
    const MathStructure* y = in(m);
    if (!y) {
        return {"y", "y"};
    }
    style.typst = false;
    std::string tex = texOf(*y, style);
    style.typst = true;
    return {std::move(tex), texOf(*y, style)};
}

bool isHalf(const MathStructure& m) {
    return m.isNumber() ? m.number().equals(Number(1, 2)) :
                          m.type() == STRUCT_DIVISION && m[0].isOne() && m[1].isNumber() && m[1].number().equals(Number(2, 1));
}

/// a > 3, a and b: what is drawn with a sign of its own, beside those of sums and products
bool isStatement(const MathStructure& m) {
    switch (m.type()) {
        case STRUCT_COMPARISON:
        case STRUCT_LOGICAL_AND:
        case STRUCT_LOGICAL_OR:
        case STRUCT_LOGICAL_XOR:
        case STRUCT_LOGICAL_NOT:
        case STRUCT_BITWISE_AND:
        case STRUCT_BITWISE_OR:
        case STRUCT_BITWISE_XOR:
        case STRUCT_BITWISE_NOT: return true;
        default: return false;
    }
}

/// Has a ± that no bracket, root or fraction is around
bool openUncertainty(const std::string& t) {
    int depth = 0;
    for (size_t i = 0; i < t.size(); ++i) {
        depth += t[i] == '{' || t[i] == '(' ? 1 : t[i] == '}' || t[i] == ')' ? -1 : 0;
        if (depth == 0 && (t.compare(i, 4, "\\pm ") == 0 || t.compare(i, 10, "plus.minus") == 0)) {
            return true;
        }
    }
    return false;
}

std::string inBrackets(const MathStructure& m, const Style& style) {
    const std::string t = texOf(m, style);
    const bool needed = m.isAddition() || (m.isMultiplication() && t.starts_with("-")) || m.type() == STRUCT_NEGATE || isStatement(m) ||
                        (m.isNumber() && (m.number().isNegative() || (m.number().hasImaginaryPart() && m.number().hasRealPart()))) || openUncertainty(t);
    return needed ? style.brackets(t) : t;
}

/// What stands before an exponent. Without brackets it would only belong to the last part of 2·3, 3 m or 2i, and of 2/3 and 2³ one
/// could not tell.
std::string baseOf(const MathStructure& m, const Style& style) {
    const std::string t = texOf(m, style);
    bool whole = false;
    switch (m.type()) {
        case STRUCT_VARIABLE:
        case STRUCT_SYMBOLIC:
        case STRUCT_VECTOR: whole = true; break;
        case STRUCT_UNIT: whole = !t.starts_with("{}"); break;
        case STRUCT_NUMBER: whole = std::all_of(t.begin(), t.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)) || std::string(".,{}\"").find(c) != std::string::npos; }); break;
        case STRUCT_POWER: whole = isHalf(m[1]); break;
        case STRUCT_FUNCTION: {
            const auto id = m.function()->id();
            whole = id != FUNCTION_ID_INTEGRATE && id != FUNCTION_ID_DIFFERENTIATE && id != FUNCTION_ID_LIMIT && !openUncertainty(t) && m.function()->referenceName() != MATRIX_POWER &&
                    m.function()->referenceName() != MATRIX_PRODUCT;
            break;
        }
        default: break;
    }
    return whole ? t : style.brackets(t);
}

std::string Style::name(const std::string& n) const {
    std::string out;
    for (const char c: n) {
        const bool special = typst ? c == '"' || c == '\\' : c == '_' || c == '%' || c == '#' || c == '&' || c == '$';
        out += special ? std::string("\\") + c : std::string(1, c);
    }
    return typst ? "\"" + out + "\"" : "\\mathrm{" + out + "}";
}

/// Something with a matrix or a vector in it, by itself or by the value of a name
bool hasMatrix(const MathStructure& m) {
    if (m.isVector() || (m.isVariable() && m.variable()->isKnown() && static_cast<KnownVariable*>(m.variable())->get().isVector())) {
        return true;
    }
    for (size_t i = 0; i < m.size(); ++i) {
        if (hasMatrix(m[i])) {
            return true;
        }
    }
    return false;
}

/// The terms of a sum, the factors of a product: in the order typed, if that is known
std::vector<const MathStructure*> partsOf(const MathStructure& m, const Style& style) {
    std::vector<const MathStructure*> parts;
    for (size_t i = 0; i < m.size(); ++i) {
        parts.push_back(&m[i]);
    }
    if (!style.typed) {
        return parts;
    }
    const auto& places = style.typed->parts;
    if (std::all_of(parts.begin(), parts.end(), [&](const MathStructure* p) { return places.contains(p); })) {
        std::stable_sort(parts.begin(), parts.end(), [&](const MathStructure* a, const MathStructure* b) { return places.at(a) < places.at(b); });
    } else {
        // (a fraction is put together anew.) Without this the order would be that in which the session made its variables
        std::vector<size_t> at;
        std::vector<const MathStructure*> with;
        for (size_t i = 0; i < parts.size(); ++i) {
            if (style.typed->variableIn(*parts[i]) > 0) {
                at.push_back(i);
                with.push_back(parts[i]);
            }
        }
        std::stable_sort(with.begin(), with.end(), [&](const MathStructure* a, const MathStructure* b) { return style.typed->variableIn(*a) < style.typed->variableIn(*b); });
        for (size_t i = 0; i < at.size(); ++i) {
            parts[at[i]] = with[i];
        }
    }
    return parts;
}

/// A result, formatted for display (MathStructure::format), as TeX or for Typst.
std::string texOf(const MathStructure& m, const Style& style) {
    const std::string space = style.typst ? " " : "";
    switch (m.type()) {
        case STRUCT_NUMBER: {
            const Number& n = m.number();
            if (n.isPlusInfinity() || n.isMinusInfinity()) {
                return std::string(n.isMinusInfinity() ? "-" : "") + (style.typst ? "infinity" : "\\infty ");
            }
            if (n.isRational() && !n.isInteger() && style.print.number_fraction_format == FRACTION_FRACTIONAL) {
                Number top = n.numerator();
                const bool negative = top.isNegative();
                if (negative) {
                    top.negate();
                }
                return (negative ? "-" : "") + style.fraction(top.print(style.print), n.denominator().print(style.print));
            }
            if (n.hasImaginaryPart()) {
                std::string out = n.hasRealPart() ? texOf(MathStructure(n.realPart()), style) : "";
                Number im = n.imaginaryPart();
                const bool negative = im.isNegative();
                if (negative) {
                    im.negate();
                }
                out += negative ? "-" : out.empty() ? "" : "+";
                return out + (im.isOne() ? "" : texOf(MathStructure(im), style) + space) + "i";
            }
            return numberTex(shownNumber(n, style.print, style.decimals), style);
        }
        case STRUCT_NEGATE: return "-" + inBrackets(m[0], style);
        case STRUCT_ADDITION: {
            const auto parts = partsOf(m, style);
            std::string out;
            for (size_t i = 0; i < parts.size(); ++i) {
                std::string t = texOf(*parts[i], style);
                if (isStatement(*parts[i]) || openUncertainty(t)) {
                    t = style.brackets(t);
                }
                out += (i > 0 && !t.starts_with("-") ? "+" : "") + t;
            }
            return out;
        }
        case STRUCT_MULTIPLICATION: {
            const auto parts = partsOf(m, style);
            if (parts.size() == 2 && (parts[0]->isMinusOne() || (parts[0]->type() == STRUCT_NEGATE && (*parts[0])[0].isOne())) && !parts[1]->isUnit()) {
                return "-" + inBrackets(*parts[1], style);
            }
            std::string out;
            for (size_t i = 0; i < parts.size(); ++i) {
                const auto isUnit = [&](size_t j) { return j < parts.size() && parts[j]->containsType(STRUCT_UNIT, true) == 1; };
                if (i > 0 && parts[i]->isOne() && isUnit(i + 1)) {
                    continue;  // (100 km/h: the engine reads 100 times 1 km/h)
                }
                std::string t = inBrackets(*parts[i], style);
                if (i + 1 < parts.size() && parts[i]->isFunction() && parts[i]->function()->id() == FUNCTION_ID_LIMIT) {
                    t = style.brackets(t);
                }
                // (a digit behind something is never only put beside it: 200 × 5 %, 5 × 3², 2 × 3/4)
                size_t first = t.find_first_not_of('{');
                const std::string fraction = style.typst ? "frac(" : "\\frac{";
                if (first != std::string::npos && !isUnit(i) && t.compare(first, fraction.size(), fraction) == 0) {
                    first = t.find_first_not_of("{(", first + fraction.size());
                }
                const bool digit = first != std::string::npos && (std::isdigit(static_cast<unsigned char>(t[first])) != 0 || t[first] == '.');
                out += i == 0 ? "" : parts[i]->isNumber() || digit ? style.times() :
                       isUnit(i) || (t == "e" && std::isdigit(static_cast<unsigned char>(out.back())) != 0) ? style.thin() :  // (6 e - 1 is not 6e-1)
                                                                                                             space;
                out += t;
            }
            return out;
        }
        case STRUCT_DIVISION: return style.fraction(texOf(m[0], style), texOf(m[1], style));
        case STRUCT_INVERSE:
            if (m[0].isVector()) {
                return style.power(baseOf(m[0], style), "-1");
            }
            return style.fraction("1", texOf(m[0], style));
        case STRUCT_POWER:
            return isHalf(m[1]) ? style.root(texOf(m[0], style)) : style.power(baseOf(m[0], style), texOf(m[1], style));
        case STRUCT_UNIT:
            if (!m.prefix() && m.unit() == CALCULATOR->getDegUnit()) {
                return style.typst ? "degree" : "{}^{\\circ}";
            }
            return style.name((m.prefix() ? m.prefix()->preferredDisplayName(true, true).name : "") +
                              m.unit()->preferredDisplayName(true, true, m.isPlural() && !style.pro).name);
        case STRUCT_VARIABLE:
            if (m.variable() == CALCULATOR->getVariableById(VARIABLE_ID_PI)) {
                return style.typst ? "pi" : "\\pi ";
            }
            if (m.variable() == CALCULATOR->getVariableById(VARIABLE_ID_E)) {
                return "e";
            }
            if (m.variable() == CALCULATOR->getVariableById(VARIABLE_ID_I)) {
                return "i";
            }
            if (style.letters && style.letters->contains(m.variable())) {
                const std::string& name = style.letters->at(m.variable());
                const auto letter = letterNode(name);
                return letter ? style.typst ? letter->typst : letter->tex : style.typst ? style.name(name) : cellNameTex(name);
            }
            return style.unknown(m.variable()->preferredDisplayName(true, true).name);
        case STRUCT_SYMBOLIC: return style.unknown(m.symbol());
        case STRUCT_FUNCTION:
            if (m.function()->id() == FUNCTION_ID_SQRT && m.size() == 1) {
                return style.root(texOf(m[0], style));
            }
            if (m.function()->id() == FUNCTION_ID_CBRT && m.size() == 1) {
                return style.root(texOf(m[0], style), "3");
            }
            if (m.function()->id() == FUNCTION_ID_ROOT && m.size() == 2) {
                return style.root(texOf(m[0], style), texOf(m[1], style));
            }
            if (m.function()->referenceName() == MATRIX_POWER && m.size() == 2) {
                return style.power(baseOf(m[0], style), texOf(m[1], style));
            }
            if (m.function()->referenceName() == MATRIX_PRODUCT) {
                std::string out;
                for (size_t i = 0; i < m.size(); ++i) {
                    // (r·(v·w) is not (r·v)·w)
                    const bool product = i > 0 && (m[i].isMultiplication() || (m[i].isFunction() && m[i].function()->referenceName() == MATRIX_PRODUCT));
                    out += (i == 0 ? "" : space) + (product ? style.brackets(texOf(m[i], style)) : inBrackets(m[i], style));
                }
                return out;
            }
            if (style.pro) {
                return functionTex(m, style);
            }
            return style.name(m.print(style.print));
        case STRUCT_VECTOR:
        case STRUCT_LOGICAL_OR: {
            std::string out;
            if (m.isVector() && (style.pro || (m.isMatrix() && m.columns() > 1))) {
                // A matrix by its rows, a vector as one row
                const bool matrix = m.isMatrix();
                for (size_t i = 0; i < (matrix ? m.size() : 1); ++i) {
                    const MathStructure& row = matrix ? m[i] : m;
                    out += i ? style.typst ? "; " : "\\\\" : "";
                    for (size_t j = 0; j < row.size(); ++j) {
                        out += (j ? style.typst ? ", " : "&" : "") + texOf(row[j], style);
                    }
                }
                return style.typst ? "mat(" + out + ")" : "\\begin{pmatrix}" + out + "\\end{pmatrix}";
            }
            if (style.pro) {
                for (size_t i = 0; i < m.size(); ++i) {
                    out += (i ? style.typst ? " \" or \" " : "\\;\\mathrm{or}\\;" : "") + texOf(m[i], style);
                }
                return out;
            }
            for (size_t i = 0; i < m.size(); ++i) {
                out += (i ? style.typst ? "; " : ";\\;" : "") + texOf(m[i], style);
            }
            return out;
        }
        case STRUCT_COMPARISON:
            if (m.comparisonType() == COMPARISON_EQUALS) {
                return texOf(m[0], style) + "=" + texOf(m[1], style);
            }
            if (style.pro) {
                const auto type = m.comparisonType();
                const char* sign = type == COMPARISON_LESS           ? "<" :
                                   type == COMPARISON_GREATER        ? ">" :
                                   type == COMPARISON_EQUALS_LESS    ? (style.typst ? "<=" : "\\leq ") :
                                   type == COMPARISON_EQUALS_GREATER ? (style.typst ? ">=" : "\\geq ") :
                                                                       (style.typst ? "!=" : "\\neq ");
                return texOf(m[0], style) + sign + texOf(m[1], style);
            }
            return style.name(m.print(style.print));
        case STRUCT_LOGICAL_AND:
        case STRUCT_LOGICAL_XOR:
        case STRUCT_BITWISE_AND:
        case STRUCT_BITWISE_OR:
        case STRUCT_BITWISE_XOR: {
            const std::string sign = m.type() == STRUCT_LOGICAL_AND ? "and" : m.type() == STRUCT_LOGICAL_XOR || m.type() == STRUCT_BITWISE_XOR ? "xor" : m.type() == STRUCT_BITWISE_AND ? "&" : "|";
            std::string out;
            for (size_t i = 0; i < m.size(); ++i) {
                const bool simple = !isStatement(m[i]) || m[i].isComparison();
                const std::string t = texOf(m[i], style);
                out += (i ? style.typst ? " \"" + sign + "\" " : "\\;" + style.name(sign) + "\\;" : "") + (simple ? t : style.brackets(t));
            }
            return out;
        }
        case STRUCT_LOGICAL_NOT:
        case STRUCT_BITWISE_NOT: return style.name("not") + style.brackets(texOf(m[0], style));
        default: return style.name(m.print(style.print));
    }
}

/// sin(2x), dsolve(…): the engine's name and its values, without the unit of an angle in radians
std::string functionTex(const MathStructure& m, const Style& style) {
    if (style.functions && style.functions->contains(m.function())) {
        std::string values;
        for (size_t i = 0; i < m.size(); ++i) {
            values += (i == 0 ? "" : style.typst ? "; " : ";\\,") + texOf(m[i], style);
        }
        const std::string& name = style.functions->at(m.function());
        const auto letter = letterNode(name);
        return (letter ? style.typst ? letter->typst + " " : letter->tex : style.typst ? style.name(name) : cellNameTex(name)) + style.brackets(values);
    }
    static const std::set<std::string> KNOWN{"sin", "cos", "tan", "sinh", "cosh", "tanh", "ln", "exp"};
    const std::string called = m.function()->preferredDisplayName(true, false).name;
    // What was not given is no part of it
    size_t given = m.size();
    while (given > 1 && (m[given - 1].isUndefined() || (m.function()->id() == FUNCTION_ID_INTEGRATE && given > 4))) {
        --given;
    }
    const auto variableOf = [&](size_t at) {
        if (at < given && !m[at].isUndefined()) {
            return texOf(m[at], style);
        }
        const MathStructure x(CALCULATOR->getVariableById(VARIABLE_ID_X));
        return m[0].contains(x, true) > 0 ? std::string("x") : std::string();
    };
    if (m.function()->id() == FUNCTION_ID_INTEGRATE && !variableOf(3).empty()) {
        const bool limits = given > 2 && !m[1].isUndefined() && !m[2].isUndefined();
        const std::string from = limits ? texOf(m[1], style) : "";
        const std::string to = limits ? texOf(m[2], style) : "";
        const std::string of = m[0].isAddition() ? style.brackets(texOf(m[0], style)) : texOf(m[0], style);
        return style.typst ? "integral" + (limits ? "_(" + from + ")^(" + to + ")" : "") + " " + of + " thin dif " + variableOf(3) :
                             "\\int" + (limits ? "_{" + from + "}^{" + to + "}" : "") + " " + of + "\\,d" + variableOf(3);
    }
    if (style.primes && m.function()->id() == FUNCTION_ID_DIFFERENTIATE && m[0].isVariable() && !m[0].variable()->isKnown()) {
        return texOf(m[0], style) + "'";
    }
    if (isDsolve(m)) {  // y' = x, y(2) = 5
        Style inside(style);
        inside.primes = true;
        std::string out = texOf(m[0], inside);
        if (m.size() > 2 && !m[1].isUndefined()) {
            const auto [y, yTypst] = unknownOfDsolve(m, style);
            out += (style.typst ? ", quad " + yTypst : ",\\quad " + y) + style.brackets(texOf(m[2], style)) + (style.typst ? " = " : "=") + texOf(m[1], style);
        }
        return out;
    }
    if (m.function()->id() == FUNCTION_ID_DIFFERENTIATE && !variableOf(1).empty() && (given < 3 || m[2].isOne()) && (given < 4 || m[3].isUndefined())) {
        const std::string x = variableOf(1);
        return (style.typst ? "(dif)/(dif " + x + ") " : "\\frac{d}{d" + x + "}") + style.brackets(texOf(m[0], style));
    }
    if (m.function()->id() == FUNCTION_ID_UNCERTAINTY && m.size() == 3 && m[2].isZero()) {
        return texOf(m[0], style) + (style.typst ? " plus.minus " : "\\pm ") + texOf(m[1], style);
    }
    if (m.function()->id() == FUNCTION_ID_LIMIT && given > 1 && !variableOf(2).empty() && (given < 4 || m[3].isZero())) {
        const std::string to = texOf(m[1], style);
        const std::string of = m[0].isAddition() ? style.brackets(texOf(m[0], style)) : texOf(m[0], style);
        return style.typst ? "lim_(" + variableOf(2) + " -> " + to + ") " + of : "\\lim_{" + variableOf(2) + "\\to " + to + "} " + of;
    }
    std::string in;
    for (size_t i = 0; i < given; ++i) {
        MathStructure a(m[i]);
        if (a.isMultiplication()) {
            for (size_t j = a.size(); j-- > 0;) {
                if (a[j].isUnit() && a[j].unit() == CALCULATOR->getRadUnit()) {
                    a.delChild(j + 1, true);
                    break;
                }
            }
        }
        in += (i ? style.typst ? "; " : ";\\," : "") + texOf(a, style);
    }
    return (KNOWN.contains(called) ? (style.typst ? called : "\\" + called) : style.name(called)) + style.brackets(in);
}

/// 1/√2 as √2/2, the way it is taught.
void rootsOutOfDenominators(MathStructure& m) {
    for (size_t i = 0; i < m.size(); ++i) {
        rootsOutOfDenominators(m[i]);
    }
    if (m.isPower() && m[0].isNumber() && m[0].number().isInteger() && m[0].number().isPositive() && m[1].isNumber() &&
        m[1].number().equals(Number(-1, 2))) {
        MathStructure root(m[0]);
        root.raise(MathStructure(1, 2, 0));
        MathStructure out(Number(m[0].number()));
        out.number().recip();
        out.multiply(root);
        m = out;
    }
    if (m.isMultiplication()) {
        // The numbers of nested products together
        Number number(1, 1);
        MathStructure rest;
        rest.clear();
        std::vector<MathStructure> others;
        const std::function<void(const MathStructure&)> take = [&](const MathStructure& f) {
            if (f.isMultiplication()) {
                for (size_t i = 0; i < f.size(); ++i) {
                    take(f[i]);
                }
            } else if (f.isNumber() && !f.number().hasImaginaryPart()) {
                number.multiply(f.number());
            } else {
                others.push_back(f);
            }
        };
        take(m);
        if (!others.empty()) {
            MathStructure out(number);
            size_t from = 0;
            if (number.isOne()) {
                out = others[0];
                from = 1;
            }
            for (size_t i = from; i < others.size(); ++i) {
                out.multiply(others[i], out.isMultiplication());
            }
            m = out;
        }
    }
}

/// Nothing is left that could not be calculated: tan 90°, 0⁰, a factorial of 3.5, ∞/∞. For an integral that is not finite
/// libqalculate may give the antiderivative instead (eˣ + C): no result either.
bool finished(const MathStructure& m, bool solved = false) {
    if (m.isFunction() || m.isSymbolic() || (m.isPower() && m[0].isZero()) || (m.isNumber() && m.number().includesInfinity())) {
        return false;
    }
    if (m.isVariable() && (m.variable() == CALCULATOR->getVariableById(VARIABLE_ID_C) ||
                           (!solved && m.variable() == CALCULATOR->getVariableById(VARIABLE_ID_X)))) {
        return false;
    }
    for (size_t i = 0; i < m.size(); ++i) {
        if (!finished(m[i], solved)) {
            return false;
        }
    }
    return true;
}

bool isComplex(const MathStructure& m) {
    if (m.isNumber() && m.number().hasImaginaryPart()) {
        return true;
    }
    for (size_t i = 0; i < m.size(); ++i) {
        if (isComplex(m[i])) {
            return true;
        }
    }
    return false;
}

/// A number too large or small for a double, by its sign (0: it is 0) and the logarithm of its size
struct Wide {
    int sign = 0;
    double log = 0;
    double value() const { return sign == 0 ? 0 : sign * std::exp(log); }
};
/// What libqalculate leaves standing far out, as e^(−10¹²) or 10³⁶/(e^(10¹²)−1): numbers, sums, products and powers. Nothing
/// for anything else, and where a sum has lost its digits.
std::optional<Wide> wide(const MathStructure& m) {
    if (m.isNumber()) {
        if (!m.number().isReal() || m.number().includesInfinity()) {
            return std::nullopt;
        }
        if (m.number().isZero()) {
            return Wide{};
        }
        Number size(m.number());
        size.abs();
        return size.ln() ? std::optional(Wide{m.number().isNegative() ? -1 : 1, size.floatValue()}) : std::nullopt;
    }
    if (m.isMultiplication()) {
        Wide all{1, 0};
        for (size_t i = 0; i < m.size(); ++i) {
            const auto one = wide(m[i]);
            if (!one) {
                return std::nullopt;
            }
            all = {all.sign * one->sign, all.log + one->log};
        }
        return all;
    }
    if (m.isAddition()) {
        std::vector<Wide> terms;
        double most = -std::numeric_limits<double>::infinity();
        for (size_t i = 0; i < m.size(); ++i) {
            const auto one = wide(m[i]);
            if (!one) {
                return std::nullopt;
            }
            if (one->sign != 0) {
                terms.push_back(*one);
                most = std::max(most, one->log);
            }
        }
        double sum = 0;  // (in units of the largest)
        for (const Wide& t: terms) {
            sum += t.sign * std::exp(t.log - most);
        }
        if (terms.empty()) {
            return Wide{};
        }
        return std::abs(sum) < 1e-3 ? std::nullopt : std::optional(Wide{sum < 0 ? -1 : 1, most + std::log(std::abs(sum))});
    }
    if (m.isPower()) {
        const auto base = wide(m[0]);
        const auto exponent = wide(m[1]);
        if (!base || !exponent || base->sign <= 0 || !std::isfinite(exponent->value())) {
            // (e^(−10⁴⁰⁰) too)
            return base && exponent && base->sign > 0 && base->log != 0 && (base->log > 0) == (exponent->sign < 0) ? std::optional(Wide{}) :
                                                                                                                  std::nullopt;
        }
        return Wide{1, base->log * exponent->value()};
    }
    return std::nullopt;
}

/// The end of the word that starts at `at`
size_t wordEnd(const std::string& s, size_t at) {
    while (at < s.size() && (std::isalnum(static_cast<unsigned char>(s[at])) || s[at] == '_')) {
        ++at;
    }
    return at;
}
/// Behind the bracket that closes the one at `at`
size_t bracketEnd(const std::string& s, size_t at) {
    int depth = 0;
    for (; at < s.size(); ++at) {
        depth += s[at] == '(' ? 1 : s[at] == ')' ? -1 : 0;
        if (depth == 0) {
            return at + 1;
        }
    }
    return s.size();
}

bool mentions(const std::string& expression, const std::string& name);

/// The same in radians: sin(A) as sin((A)*pi/180), asin(A) as (asin(A)*180/pi), for angles of which `half` is half a turn.
/// Integrals are calculated so: libqalculate finds ∫ 1/(1+x²) by an arc tangent, which is no angle, but it would give it in
/// degrees.
std::string inRadians(const std::string& s, const std::string& half) {
    std::string out;
    for (size_t i = 0; i < s.size();) {
        const size_t end = wordEnd(s, i);
        if (end == i) {
            out += s[i++];
            continue;
        }
        const std::string word = s.substr(i, end - i);
        const bool takes = word == "sin" || word == "cos" || word == "tan";
        const bool gives = word == "asin" || word == "acos" || word == "atan" || word == "atan2";
        if ((takes || gives) && end < s.size() && s[end] == '(') {
            const size_t close = bracketEnd(s, end);
            const std::string in = inRadians(s.substr(end, close - end), half);
            const bool says = mentions(in, "deg") || mentions(in, "rad") || mentions(in, "gra");  // (its unit)
            out += takes ? word + (says ? in : "(" + in + "*pi/" + half + ")") : "(" + word + in + "*" + half + "/pi)";
            i = close;
        } else {
            out += word;
            i = end;
        }
    }
    return out;
}

/// The integrals in an expression that stand for a value of their own (not those inside another function of x)
std::vector<std::string> callsIn(const std::string& s, const std::string& function) {
    std::vector<std::string> found;
    for (size_t i = 0; i < s.size();) {
        const size_t end = wordEnd(s, i);
        const std::string word = s.substr(i, end - i);
        if (end < s.size() && s[end] == '(' && (word == "integrate" || word == "sum" || word == "product" || word == "diff" || word == function)) {
            const size_t close = bracketEnd(s, end);
            if (word == function) {
                found.push_back(s.substr(i, close - i));
            }
            i = close;
        } else {
            i = std::max(end, i + 1);
        }
    }
    return found;
}

/// `name` stands in the expression as a word of its own.
bool mentions(const std::string& expression, const std::string& name) {
    const auto letter = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; };
    for (size_t at = 0; (at = expression.find(name, at)) != std::string::npos; at += name.size()) {
        const size_t end = at + name.size();
        if ((at == 0 || !letter(expression[at - 1])) && (end == expression.size() || !letter(expression[end]))) {
            return true;
        }
    }
    return false;
}

/// 2.504166… as 2° 30′ 15″
Form degreesOf(double value, const std::string& decimal) {
    long long hundredths = std::llround(std::abs(value) * 360000.0);
    const bool rounded = std::abs(std::abs(value) * 360000.0 - static_cast<double>(hundredths)) > 1e-4;
    const std::string sign = value < 0 && hundredths > 0 ? "-" : "";
    const long long d = hundredths / 360000;
    hundredths %= 360000;
    const long long m = hundredths / 6000;
    hundredths %= 6000;
    std::string s = std::to_string(hundredths / 100);
    std::string part = std::to_string(100 + hundredths % 100).substr(1);
    while (!part.empty() && part.back() == '0') {
        part.pop_back();
    }
    const auto seconds = [&](const std::string& point) { return part.empty() ? s : s + point + part; };
    const std::string whole = sign + std::to_string(d);
    const std::string min = std::to_string(m);
    Form f;
    f.tex = whole + "^{\\circ}\\," + min + "^{\\prime}\\," + seconds(decimal == "," ? "{,}" : ".") + "^{\\prime\\prime}";
    f.typst = whole + " degree " + min + " prime " + (decimal == "," && !part.empty() ? "\"" + seconds(",") + "\"" : seconds(".")) + " prime.double";
    f.text = whole + "°" + min + "'" + seconds(decimal) + "\"";
    f.rounded = rounded;
    return f;
}

/// 12 as 2² × 3
Form factorsOf(long long n) {
    Form f;
    const auto add = [&](long long prime, int times) {
        const std::string b = std::to_string(prime);
        const std::string e = std::to_string(times);
        const bool first = f.tex.empty();
        f.tex += (first ? "" : "\\times ") + b + (times > 1 ? "^{" + e + "}" : "");
        f.typst += (first ? "" : " times ") + b + (times > 1 ? "^(" + e + ")" : "");
        f.text += (first ? "" : " * ") + b + (times > 1 ? "^" + e : "");
    };
    for (long long p = 2; p * p <= n; p += p == 2 ? 1 : 2) {
        int times = 0;
        for (; n % p == 0; n /= p) {
            ++times;
        }
        if (times) {
            add(p, times);
        }
    }
    if (n > 1) {
        add(n, 1);
    }
    return f;
}

/// An exact result that says more than its decimals: a fraction, roots, multiples of π, and short.
bool worthShowing(const MathStructure& m, int& parts) {
    if (++parts > 12) {
        return false;
    }
    switch (m.type()) {
        case STRUCT_NUMBER: {
            const Number& n = m.number();
            if (n.hasImaginaryPart()) {
                return worthShowing(MathStructure(n.realPart()), parts) &&
                       worthShowing(MathStructure(n.imaginaryPart()), parts);
            }
            if (!n.isRational() || n.isApproximate()) {
                return false;
            }
            // (a fraction as long as the display is a decimal, as on the school calculators)
            Number size = n.numerator();
            size.abs();
            if (!n.isInteger()) {
                size.multiply(n.denominator());
            }
            return size.isLessThan(Number(1, 1, MAX_EXACT_DIGITS));
        }
        case STRUCT_VARIABLE:
            return m.variable() == CALCULATOR->getVariableById(VARIABLE_ID_PI) ||
                   m.variable() == CALCULATOR->getVariableById(VARIABLE_ID_E);
        case STRUCT_VECTOR:  // (the solutions of an equation)
        case STRUCT_ADDITION:
        case STRUCT_MULTIPLICATION:
        case STRUCT_POWER:
            for (size_t i = 0; i < m.size(); ++i) {
                if (!worthShowing(m[i], parts)) {
                    return false;
                }
            }
            return true;
        default: return false;
    }
}

/// Only a number (or a vector of some) with its unit: 12 kN, 9.81 m/s². Written another way it says nothing new.
bool isQuantity(const MathStructure& m) {
    int numbers = 0, units = 0;
    const std::function<bool(const MathStructure&)> look = [&](const MathStructure& p) {
        if (p.isNumber()) {
            numbers += p.isOne() ? 0 : 1;
            return true;
        }
        if (p.isUnit()) {
            ++units;
            return true;
        }
        if (p.isVector()) {
            for (size_t i = 0; i < p.size(); ++i) {
                const MathStructure& one = p[i];
                if (!one.isNumber() && !one.isVector() && !(one.type() == STRUCT_NEGATE && one[0].isNumber())) {
                    return false;
                }
            }
            ++numbers;
            return true;
        }
        if (p.isPower()) {
            return p[0].isUnit() && ++units > 0 && (p[1].isNumber() || (p[1].type() == STRUCT_NEGATE && p[1][0].isNumber()));
        }
        if (!p.isMultiplication() && !p.isDivision() && !p.isInverse() && p.type() != STRUCT_NEGATE) {
            return false;
        }
        for (size_t i = 0; i < p.size(); ++i) {
            if (!look(p[i])) {
                return false;
            }
        }
        return true;
    };
    return look(m) && numbers <= 1 && units > 0;
}

/// Where a text stands that proExpression reads
struct Inside {
    const std::map<std::string, std::string>* values = nullptr;  ///< what the parameters are
    const OwnFunction* of = nullptr;                             ///< in this definition
    std::set<std::string>* uses = nullptr;                       ///< it is being defined: what it needs
    std::string defining;                                        ///< …this one
    bool draw = false;
    int depth = 0;
    std::set<std::string> bound = {};                            ///< the variables of the integrals, sums… around it: no parameter's value may bring one along
};

/// integrate(…), diff(…): what is inside its first value has a variable of its own
struct Bound {
    size_t level = 0;             ///< brackets open around its values
    std::set<std::string> names;  ///< x
    size_t at = 0;                ///< the value it is at
    size_t place = 0;             ///< that of its variable
};

}  // namespace

/// What a session has of its own
struct Scope {
    std::map<std::string, KnownVariable*> variables;
    std::set<std::string> assigned;  ///< those with a value of the user's
    std::map<std::string, OwnFunction> own;  ///< the functions of the user's
    std::set<std::string> uncertain;  ///< those with a value ± something (any other rounded one is an interval for the engine too)
    bool hasAnswer = false;
};

/// …as it was at a mark: the values themselves, as its variables go on changing
struct Kept {
    std::map<std::string, MathStructure> values;
    std::set<std::string> assigned;
    std::map<std::string, OwnFunction> own;
    std::set<std::string> uncertain;
    bool hasAnswer = false;
};

struct Engine::Private: Scope {
    struct Job {
        int session = 0;
        Request request;
        Done done;
        bool reset = false;                          ///< no calculation: clears the memories
        std::map<std::string, std::string> restore;  ///< none either: fills them
        std::map<std::string, OwnFunction> functions = {};
        std::function<void(const std::vector<NameInfo>&)> list = nullptr;  ///< none either: gives the functions
        bool close = false;                                                ///< none either: this session is over
        std::function<void(Private&)> other = nullptr;                     ///< none either: something else, in the session's scope
    };
    std::mutex mutex;
    std::condition_variable wake;
    std::deque<Job> jobs;
    bool stopping = false;
    std::thread thread;

    int sessions = 0;  ///< the newest one's number

    // The engine's thread only
    int session = 0;               ///< whose scope this is now
    std::map<int, Scope> others;   ///< …and those of the other sessions
    std::map<int, std::map<int, Kept>> marks;  ///< by session and number
    std::vector<KnownVariable*> unused;  ///< of sessions that are over
    int made = 0;
    std::map<std::string, MathFunction*> ownDrawn;         ///< what stands for one while a line is drawn, by its name and number of values
    std::vector<UnknownVariable*> parameterDrawn;          ///< …and for a parameter in its definition

    /// Goes to the scope of a session
    void enter(int to) {
        if (to != session) {
            others[session] = std::exchange(static_cast<Scope&>(*this), Scope{});
            if (const auto s = others.find(to); s != others.end()) {
                static_cast<Scope&>(*this) = std::move(s->second);
                others.erase(s);
            }
            session = to;
        }
        for (const char* name: {"Ans", "PreAns", "M"}) {
            variable(name);
        }
    }
    void forgetAll() {
        for (auto& [name, v]: variables) {
            v->set(MathStructure(0, 1, 0));
        }
        assigned.clear();
        uncertain.clear();
        own.clear();
        hasAnswer = false;
    }

    /// Everything as it was at a mark
    void become(const Kept& kept) {
        forgetAll();
        for (const auto& [name, value]: kept.values) {
            if (KnownVariable* v = variable(name)) {
                v->set(value);
            }
        }
        assigned = kept.assigned;
        own = kept.own;
        uncertain = kept.uncertain;
        hasAnswer = kept.hasAnswer;
    }
    [[nodiscard]] Kept keptNow() const {
        Kept out{.values = {}, .assigned = assigned, .own = own, .uncertain = uncertain, .hasAnswer = hasAnswer};
        for (const auto& [name, v]: variables) {
            if (assigned.contains(name) || (hasAnswer && (name == "Ans" || name == "PreAns"))) {
                out.values.emplace(name, v->get());
            }
        }
        return out;
    }

    /// A line of a cell: "" or what is wrong with its words (CalcCell.h)
    /// `typed` gets marks around its units, which are read as units then whatever has a value; `hidden`: the names that have one
    std::string checkWords(std::string& typed, std::vector<std::string>& hidden, const std::vector<std::string>& parameters = {}) {
        const CellNames names{
                .value = [this](const std::string& n) { return assigned.contains(n); },
                .function = [this](const std::string& n) { return own.contains(n); },
                .unit = [this](const std::string& n) { return isUnit(n); },
                .engineFunction = [](const std::string& n) { return CALCULATOR->getActiveFunction(n) != nullptr; },
                .constant =
                        [](const std::string& n) {
                            Variable* v = CALCULATOR->getActiveVariable(n);
                            return v && v->isKnown() && !n.starts_with("xqt");
                        }};
        if (typed.find_first_of(std::string{UNIT_BEGINS, UNIT_ENDS}) != std::string::npos) {
            return "sign:?";
        }
        std::vector<CellUnit> units;
        std::string why = checkCell(typed, names, parameters, &units);
        for (const CellUnit& u: units) {
            if (u.hides && std::find(hidden.begin(), hidden.end(), u.name) == hidden.end()) {
                hidden.push_back(u.name);
            }
        }
        typed = why.empty() ? withUnitMarks(typed, units) : typed;
        return why;
    }
    std::map<std::string, bool> units;  ///< looked up before
    /// Only units, with their prefixes: kN, µm, °C, Nm
    bool isUnit(const std::string& word) {
        if (const auto known = units.find(word); known != units.end()) {
            return known->second;
        }
        ParseOptions parse;
        parse.unknowns_enabled = false;
        parse.functions_enabled = false;
        parse.variables_enabled = false;
        MathStructure m;
        CALCULATOR->clearMessages();
        CALCULATOR->parse(&m, CALCULATOR->unlocalizeExpression(word, parse), parse);
        bool said = CALCULATOR->message() != nullptr;
        // …and that is what the engine reads: of Min (mega-inches) it would make the smallest of nothing
        MathStructure read;
        CALCULATOR->parse(&read, CALCULATOR->unlocalizeExpression("5 " + word, ParseOptions()), ParseOptions());
        said = said || contains(read, [](const MathStructure& s) { return s.isFunction() || s.isVariable() || s.isSymbolic(); });
        CALCULATOR->clearMessages();
        const std::function<bool(const MathStructure&)> only = [&only](const MathStructure& s) {
            if (s.isUnit()) {
                return !s.unit()->isCurrency();
            }
            if (!s.isMultiplication() || s.size() == 0) {
                return false;
            }
            for (size_t i = 0; i < s.size(); ++i) {
                if (!only(s[i])) {
                    return false;
                }
            }
            return true;
        };
        return units[word] = !said && only(m);
    }

    [[nodiscard]] bool isUncertain(const std::string& expression) const {
        return mentions(expression, "uncertainty") || std::any_of(uncertain.begin(), uncertain.end(), [&](const std::string& name) { return mentions(expression, "xqt" + name); });
    }

    /// The same by what the engine calls the letters
    [[nodiscard]] bool usesUncertain(const std::string& expression) const {
        return std::any_of(uncertain.begin(), uncertain.end(), [&](const std::string& u) { return mentions(expression, variables.at(u)->referenceName()); });
    }
    /// A name in it has a temperature in °C
    [[nodiscard]] bool usesDegrees(const std::string& expression) const {
        return std::any_of(variables.begin(), variables.end(), [&](const auto& v) {
            return hasDegrees(MathStructure(v.second)) && (mentions(expression, "xqt" + v.first) || mentions(expression, v.second->referenceName()));
        });
    }
    /// One to go on with on the keys: no unknowns in it, no x = 3
    /// The value without its units, in SI units; {}: it has none
    static std::vector<std::vector<double>> plainNumbers(MathStructure m) {
        const auto one = [](MathStructure v) -> std::optional<double> {
            EvaluationOptions eval;
            eval.approximation = APPROXIMATION_APPROXIMATE;
            eval.auto_post_conversion = POST_CONVERSION_BASE;
            eval.mixed_units_conversion = MIXED_UNITS_CONVERSION_NONE;
            eval.parse_options.angle_unit = ANGLE_UNIT_RADIANS;
            v.eval(eval);
            MathStructure base = CALCULATOR->convertToBaseUnits(v, eval);
            // A number and units: those with a prefix count as many, and the engine's gram is a thousandth of SI's
            double value = 1;
            for (size_t i = 0; i < (base.isMultiplication() ? base.size() : 1); ++i) {
                const MathStructure& part = base.isMultiplication() ? base[i] : base;
                const MathStructure& unit = part.isPower() ? part[0] : part;
                if (part.isNumber() && part.number().isReal()) {
                    value *= part.number().floatValue();
                } else if (unit.isUnit() && (!part.isPower() || part[1].isNumber())) {
                    const double times = (unit.prefix() ? unit.prefix()->value().floatValue() : 1) * (unit.unit()->referenceName() == "g" ? 0.001 : 1);
                    value *= std::pow(times, part.isPower() ? part[1].number().floatValue() : 1);
                } else {
                    return std::nullopt;
                }
            }
            return value;
        };
        std::vector<std::vector<double>> out;
        CALCULATOR->startControl(LOOK_LIMIT_MS);
        const bool matrix = m.isMatrix();
        bool good = true;
        for (size_t i = 0; good && i < (matrix ? m.size() : 1); ++i) {
            const MathStructure& row = matrix ? m[i] : m;
            out.emplace_back();
            for (size_t j = 0; good && j < (row.isVector() ? row.size() : 1); ++j) {
                const auto n = one(row.isVector() ? row[j] : row);
                good = n.has_value() && std::isfinite(*n);  // (1e310 is no Infinity: then there is no value)
                out.back().push_back(n.value_or(0));
            }
        }
        good = good && !CALCULATOR->aborted();
        CALCULATOR->stopControl();
        CALCULATOR->clearMessages();
        return good ? out : std::vector<std::vector<double>>();
    }
    static bool isValue(const MathStructure& m) { return !m.containsUnknowns() && !m.isComparison() && !m.isLogicalOr() && !m.isLogicalAnd(); }
    /// The result of the newest calculation, of the keys or of Pro (there also with unknowns)
    void answer(const MathStructure& m, bool plusMinus) {
        variables["PreAns"]->set(MathStructure(variables["Ans"]->get()));
        variables["Ans"]->set(m);
        noteUncertain("PreAns", uncertain.contains("Ans"));
        noteUncertain("Ans", plusMinus);
        hasAnswer = true;
    }

    void noteUncertain(const std::string& name, bool is) {
        if (is) {
            uncertain.insert(name);
        } else {
            uncertain.erase(name);
        }
    }

    void run() {
        std::unique_lock lock(mutex);
        while (true) {
            wake.wait(lock, [this] { return stopping || !jobs.empty(); });
            if (stopping) {
                return;
            }
            const Job job = std::move(jobs.front());
            jobs.pop_front();
            lock.unlock();
            start();
            enter(job.session);
            if (job.reset) {
                forgetAll();
            }
            if (job.other) {
                job.other(*this);
            }
            if (job.close) {
                marks.erase(job.session);
                forgetAll();
                for (const auto& [name, v]: variables) {
                    unused.push_back(v);
                }
                variables.clear();
                enter(0);
                others.erase(job.session);
            }
            for (const auto& [name, expression]: job.restore) {
                if (KnownVariable* v = variable(name); v && expression.size() < 2000) {
                    EvaluationOptions eval;
                    eval.approximation = APPROXIMATION_EXACT;
                    eval.parse_options.unknowns_enabled = false;
                    CALCULATOR->startControl(LOOK_LIMIT_MS);
                    const MathStructure m = CALCULATOR->calculate(expression, eval);
                    const bool good = !CALCULATOR->aborted() && messages().empty() && finished(m);
                    CALCULATOR->stopControl();
                    if (good) {
                        v->set(m);
                        assigned.insert(name);
                        hasAnswer = hasAnswer || name == "Ans";
                        if (expression.find("+/-") != std::string::npos) {
                            uncertain.insert(name);
                        }
                    }
                }
            }
            for (const auto& [name, f]: job.functions) {
                if (canBeFunction(name).empty() && !f.parameters.empty() && f.parameters.size() <= MAX_PARAMETERS && f.body.size() <= 4000) {
                    own[name] = f;  // (one that calls itself, in a file changed by hand, ends at MAX_DEPTH)
                }
            }
            if (job.done) {
                hearAgain();
                job.done(job.request.cell ? calculateCellLine(job.request) : job.request.pro ? calculatePro(job.request) : calculate(job.request));
            }
            if (job.list) {
                job.list(allNames());
            }
            lock.lock();
        }
    }

    void start() {
        if (CALCULATOR) {
            return;
        }
        new Calculator(true);  // (without the names of a language: the keys say what is meant)
        CALCULATOR->loadGlobalDefinitions();
        CALCULATOR->useDecimalPoint();
        CALCULATOR->setPrecision(WORKING_DIGITS);
        for (const char* dose: DOSES) {
            if (::Unit* u = CALCULATOR->getActiveUnit(dose)) {
                u->setSystem("");  // (never chosen for a result: (5 m/s)^2 is no radiation dose)
            }
        }
        for (::Unit* u: CALCULATOR->units) {
            if (u->referenceName() == "Gy_p_s") {
                u->setSystem("");  // (nor is 100 W/kg)
            }
        }
        // 5 aC are attocoulombs, though the engine knows abcoulombs (10 C) by this name too
        if (::Unit* u = CALCULATOR->getActiveUnit("aC")) {
            for (size_t i = u->countNames(); i > 0; --i) {
                if (u->getName(i).name == "aC") {
                    u->removeName(i);
                }
            }
        }
    }
    static constexpr std::array<const char*, 2> DOSES{"Gy", "Sv"};

    /// The memory of this name, made when it is new (nullptr: that is none). For the engine they have numbers: its names
    /// do not tell a from A.
    KnownVariable* variable(const std::string& name) {
        if (const auto v = variables.find(name); v != variables.end()) {
            return v->second;
        }
        if (name.empty() || name.size() > 32 || variables.size() >= 1000 || !std::isalpha(static_cast<unsigned char>(name[0]))) {
            return nullptr;
        }
        if (!unused.empty()) {
            KnownVariable* v = unused.back();
            unused.pop_back();
            return variables[name] = v;
        }
        auto* v = new KnownVariable("", "xqtvar" + std::to_string(1000 + made++), MathStructure(0, 1, 0));
        return variables[name] = static_cast<KnownVariable*>(CALCULATOR->addVariable(v));
    }

    /// The words xqtNAME as what the engine calls them (`solve`: xqtX as the unknown x); xqtf(…) as its definition with the
    /// values in it. `wrong`: what cannot be meant.
    std::string named(const std::string& in, bool solve, std::string& wrong) {
        std::string out;
        for (size_t i = 0; i < in.size() && wrong.empty();) {
            const size_t end = wordEnd(in, i);
            if (end == i) {
                out += in[i++];
                continue;
            }
            const std::string word = in.substr(i, end - i);
            i = end;
            if (word.starts_with("xqt") && end < in.size() && in[end] == '(') {
                const std::string name = word.substr(3);
                const auto f = own.find(name);
                if (f == own.end()) {
                    wrong = "function:" + name;
                    break;
                }
                i = bracketEnd(in, end);
                const std::vector<std::string> values = valuesIn(in.substr(end + 1, i - end - 2), ".");
                if (values.size() != f->second.parameters.size()) {
                    wrong = "values:" + signature(name, f->second);
                    break;
                }
                std::map<std::string, std::string> given;
                for (size_t v = 0; v < values.size(); ++v) {
                    given[f->second.parameters[v]] = named(values[v], solve, wrong);
                }
                if (wrong.empty()) {
                    given = eachOneValue(std::move(given), f->second);
                    const std::string body = solvedBody(f->second, given, wrong, 1);
                    out += "(" + proExpression(body, f->second.decimal, wrong, {.values = &given, .of = &f->second, .depth = 1}) + ")";
                }
                continue;
            }
            KnownVariable* v = word.starts_with("xqt") && !(solve && word == "xqtX") ? variable(word.substr(3)) : nullptr;
            out += v ? v->referenceName() : solve && word == "xqtX" ? "x" : word;
        }
        return out;
    }
    int passed = 0;  ///< values with an uncertainty given to functions in this calculation
    /// f(5 ± 1) for f(x) = x − x: the x is one value wherever it stands, not one of its own each time
    std::map<std::string, std::string> eachOneValue(std::map<std::string, std::string> given, const OwnFunction& f) {
        for (auto& [parameter, value]: given) {
            const bool uncertainOne = value.find("±") != std::string::npos || value.find("+/-") != std::string::npos || mentions(value, "uncertainty");
            if (!uncertainOne || f.body.find(parameter) == f.body.rfind(parameter) || passed >= 50) {
                continue;
            }
            KnownVariable* v = variable("xqtpassed" + std::to_string(passed));
            if (!v) {
                continue;
            }
            EvaluationOptions eval;
            eval.approximation = APPROXIMATION_APPROXIMATE;
            eval.parse_options.angle_unit = ANGLE_UNIT_RADIANS;
            CALCULATOR->startControl(LOOK_LIMIT_MS);
            const MathStructure m = CALCULATOR->calculate(value, eval);
            const bool good = !CALCULATOR->aborted() && messages().empty() && finished(m);
            CALCULATOR->stopControl();
            if (good) {
                v->set(m);
                ++passed;
                value = "(" + v->referenceName() + ")";
            }
        }
        return given;
    }
    /// Has a function of the user's: xqtf(
    static bool callsOwn(const std::string& in) {
        for (size_t at = 0; (at = in.find("xqt", at)) != std::string::npos;) {
            at = wordEnd(in, at);
            if (at < in.size() && in[at] == '(') {
                return true;
            }
        }
        return false;
    }

    /// Some calculations (integrals to infinity, what was stopped) leave the engine silent: it would give no message any more, and
    /// what it said was wrong would look right for the rest of the session.
    static void hearAgain() {
        while (CALCULATOR->endTemporaryStopMessages() >= 0) {
        }
        for (int i = 0; i < 100 && !CALCULATOR->usesIntervalArithmetic(); ++i) {
            CALCULATOR->endTemporaryStopIntervalArithmetic();
        }
        CALCULATOR->clearMessages();
    }

    /// Only a warning for the engine, but what it calculated is not what was typed, or only under a condition nobody would read
    static bool changesMeaning(const std::string& warning) {
        static constexpr std::array<const char*, 11> SUCH{"Additional arguments", "Misplaced",         "Floating point", "were expanded with zeroes", "Elements were removed", "Too many elements",
                                                          "Original value",       "solution requires", "requires that",  "Unexpected unit",           "Conversion of only part"};
        return std::any_of(SUCH.begin(), SUCH.end(), [&](const char* s) { return warning.find(s) != std::string::npos; });
    }
    static std::string messages() {
        std::string out;
        for (; CALCULATOR->message(); CALCULATOR->nextMessage()) {
            if (CALCULATOR->message()->type() == MESSAGE_ERROR || changesMeaning(CALCULATOR->message()->message())) {
                out += (out.empty() ? "" : "\n") + CALCULATOR->message()->message();
            }
        }
        return out;
    }

    /// A solve(…) that leaves a real solution out without a word, as the engine does for e^x + e^-x = 5. Looked for by changes of the
    /// sign of the equation's two sides; what cannot be looked at so is left as it is.
    static bool losesSolution(const std::string& solve, EvaluationOptions eval) {
        eval.approximation = APPROXIMATION_APPROXIMATE;
        CALCULATOR->startControl(LOOK_LIMIT_MS);
        const MathStructure call = CALCULATOR->parse(solve, eval.parse_options);
        std::vector<double> found;
        const std::function<bool(const MathStructure&)> read = [&](const MathStructure& m) {
            if (m.isNumber() && !m.number().includesInfinity()) {
                found.push_back(m.number().hasImaginaryPart() ? std::numeric_limits<double>::quiet_NaN() : m.number().floatValue());
                return true;
            }
            for (size_t i = 0; i < m.size(); ++i) {
                if (!read(m[i])) {
                    return false;
                }
            }
            return m.isVector() && m.size() > 0;
        };
        const bool readable = read(CALCULATOR->calculate(solve, eval)) && call.isFunction() && call.size() > 0 && call[0].isComparison() &&
                              call[0].comparisonType() == COMPARISON_EQUALS;
        bool lost = false;
        if (readable) {
            MathStructure difference(call[0][0]);
            difference.subtract(call[0][1]);
            MathStructure unknown;
            for (const int id: {VARIABLE_ID_Z, VARIABLE_ID_Y, VARIABLE_ID_X}) {
                const MathStructure one(CALCULATOR->getVariableById(id));
                if (difference.contains(one)) {
                    unknown = one;
                }
            }
            const auto at = [&](double x) {
                Number n;
                n.setFloat(x);
                MathStructure m(difference);
                m.replace(unknown, MathStructure(n));
                m.eval(eval);
                return m.isNumber() && m.number().isReal() ? m.number().floatValue() : std::numeric_limits<double>::quiet_NaN();
            };
            std::vector<double> places{0.0123};
            for (double x = 0.0437; x < 1000; x *= 1.25) {
                places.push_back(x);
                places.insert(places.begin(), -x);
            }
            double from = 0, value = std::numeric_limits<double>::quiet_NaN();
            for (size_t i = 0; i < places.size() && unknown.isVariable() && !lost && !CALCULATOR->aborted(); ++i) {
                const double next = at(places[i]);
                if (value * next < 0) {
                    double low = from, high = places[i], below = value;
                    for (int k = 0; k < 50; ++k) {
                        const double middle = (low + high) / 2, v = at(middle);
                        (v * below > 0 ? low : high) = middle;
                        below = v * below > 0 ? v : below;
                    }
                    // (a pole changes the sign too)
                    const bool root = std::abs(at(low)) < 1e-6 * std::min(std::abs(value), std::abs(next));
                    lost = root && std::none_of(found.begin(), found.end(), [&](double f) { return std::abs(f - low) < 1e-6 * (1 + std::abs(low)); });
                }
                from = places[i];
                value = next;
            }
            lost = lost && !CALCULATOR->aborted();
        }
        CALCULATOR->stopControl();
        messages();
        return lost;
    }

    /// integrate(f;a;b;x) to infinity by numbers (CalcIntegral), written so that it can stand in its place. `late`: not in time.
    static std::optional<std::string> integralByNumbers(const std::string& integral, EvaluationOptions eval, int limit, bool& late) {
        std::vector<std::string> parts(1);
        int depth = 0;
        for (size_t i = integral.find('(') + 1; i + 1 < integral.size(); ++i) {
            const char c = integral[i];
            depth += c == '(' || c == '[' ? 1 : c == ')' || c == ']' ? -1 : 0;
            if (c == ';' && depth == 0) {
                parts.emplace_back();
            } else {
                parts.back() += c;
            }
        }
        if (parts.size() < 3) {
            return std::nullopt;
        }
        struct Late {};
        eval.approximation = APPROXIMATION_APPROXIMATE;
        const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(limit);
        const auto valueOf = [&](MathStructure m) {
            const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(until - std::chrono::steady_clock::now()).count();
            if (left <= 0) {
                throw Late{};
            }
            m.eval(eval);
            if (!m.isNumber() || !m.number().isReal()) {
                if (m.isNumber() && m.number().isPlusInfinity()) {
                    return std::numeric_limits<double>::infinity();
                }
                if (m.isNumber() && m.number().isMinusInfinity()) {
                    return -std::numeric_limits<double>::infinity();
                }
                if (const auto size = wide(m); size && std::isfinite(size->value())) {
                    return size->value();
                }
                return std::numeric_limits<double>::quiet_NaN();  // (a unit, a letter, a complex number, no value)
            }
            return m.number().floatValue();
        };
        std::optional<double> result;
        CALCULATOR->startControl(limit);
        try {
            const MathStructure f = CALCULATOR->parse(parts[0], eval.parse_options);
            const MathStructure x(CALCULATOR->getVariableById(VARIABLE_ID_X));
            const double from = valueOf(CALCULATOR->parse(parts[1], eval.parse_options));
            const double to = valueOf(CALCULATOR->parse(parts[2], eval.parse_options));
            result = integrateToInfinity([&](double at) {
                Number n;
                n.setFloat(at);
                MathStructure m(f);
                m.replace(x, MathStructure(n));
                return valueOf(std::move(m));
            }, from, to);
        } catch (const Late&) {
            late = true;
        }
        late = late || CALCULATOR->aborted();
        CALCULATOR->stopControl();
        messages();
        if (!result || late) {
            return std::nullopt;
        }
        char text[40];
        std::snprintf(text, sizeof text, "(%.12e)", *result);
        std::string number = text;
        std::replace(number.begin(), number.end(), ',', '.');  // (the locale's)
        return replaced(number, "e", "E");
    }

    Result calculate(const Request& r) {
        Result out;
        const int limit = r.keep ? LIMIT_MS : LOOK_LIMIT_MS;
        EvaluationOptions eval;
        eval.parse_options.unknowns_enabled = false;
        eval.parse_options.angle_unit = r.angle == Angle::Degrees ? ANGLE_UNIT_DEGREES :
                                        r.angle == Angle::Radians ? ANGLE_UNIT_RADIANS :
                                                                    ANGLE_UNIT_GRADIANS;
        // (`x` is the variable of an equation as of an integral, not the memory X)
        const bool calls = callsOwn(r.expression);
        std::string typed = r.expression;
        if (r.angle != Angle::Radians && (calls || mentions(typed, "integrate"))) {
            // (the user's functions are written in radians)
            typed = inRadians(typed, r.angle == Angle::Degrees ? "180" : "200");
            eval.parse_options.angle_unit = ANGLE_UNIT_RADIANS;
        }
        for (const char* answer: {"Ans", "PreAns"}) {
            if (mentions(typed, std::string("xqt") + answer) && !isValue(variables[answer]->get())) {
                out.error = "letters";
                out.problem = Result::Problem::NoResult;
                return out;
            }
        }
        passed = 0;
        std::string expression = named(typed, r.solve, out.error);
        expression = withDifferences(expression);
        if (!out.error.empty()) {
            out.problem = out.error == "long" ? Result::Problem::Timeout : Result::Problem::NoResult;
            return out;
        }
        if (r.solve) {
            if (expression.find('=') == std::string::npos) {
                expression += "=0";
            }
            expression = "solve(" + expression + ";x)";
        }
        CALCULATOR->clearMessages();
        // Each integral has to have a value: two that have none could cancel out
        bool byNumbers = false;
        for (const std::string& one: callsIn(expression, "integrate")) {
            const bool toInfinity = mentions(one, "infinity");
            if ((one == expression && !toInfinity) || r.solve) {
                continue;  // (seen by its result)
            }
            eval.approximation = APPROXIMATION_APPROXIMATE;
            CALCULATOR->startControl(limit);
            const MathStructure value = CALCULATOR->calculate(one, eval);
            const bool aborted = CALCULATOR->aborted();
            CALCULATOR->stopControl();
            const std::string said = messages();
            if (!aborted && toInfinity && (!said.empty() || value.isUndefined() || !finished(value))) {
                // No antiderivative found, or not finite
                bool late = false;
                if (const auto number = integralByNumbers(one, eval, limit, late)) {
                    for (size_t at = 0; (at = expression.find(one, at)) != std::string::npos; at += number->size()) {
                        expression.replace(at, one.size(), *number);
                    }
                    byNumbers = true;
                    continue;
                }
                out.error = "undefined";
                out.problem = late ? Result::Problem::Timeout : Result::Problem::NoResult;
                return out;
            }
            if (aborted || !said.empty() || value.isUndefined() || !finished(value)) {
                out.error = said.empty() ? "undefined" : said;
                out.problem = aborted ? Result::Problem::Timeout : Result::Problem::NoResult;
                return out;
            }
        }
        MathStructure exact;
        eval.approximation = APPROXIMATION_EXACT;
        // (on this thread: libqalculate's own way with a time limit starts another and may kill it)
        const auto within = [&](MathStructure& to) {
            CALCULATOR->startControl(limit);
            to = CALCULATOR->calculate(expression, eval);
            const bool aborted = CALCULATOR->aborted();
            CALCULATOR->stopControl();
            return !aborted;
        };
        const bool plusMinus = passed > 0 || isUncertain(r.expression) || (calls && (expression.find("+/-") != std::string::npos || expression.find("±") != std::string::npos || usesUncertain(expression)));
        if (byNumbers || plusMinus || !within(exact)) {
            exact.setUndefined();  // (then only the decimal is shown)
        }
        messages();
        MathStructure decimal;
        eval.approximation = APPROXIMATION_APPROXIMATE;
        const bool inTime = within(decimal);
        const std::string error = messages();
        const bool complexAsked = mentions(r.expression, "i");
        if (r.solve && !complexAsked) {
            // Only the real solutions
            for (MathStructure* m: {&exact, &decimal}) {
                if (!m->isLogicalOr() && !m->isVector()) {
                    continue;
                }
                std::vector<MathStructure> real;
                for (size_t i = 0; i < m->size(); ++i) {
                    if (!isComplex((*m)[i])) {
                        real.push_back((*m)[i]);
                    }
                }
                if (real.empty()) {
                    continue;  // (said below)
                }
                MathStructure out(real[0]);
                if (real.size() > 1) {
                    out.clearVector();
                    for (const MathStructure& one: real) {
                        out.addChild(one);
                    }
                }
                *m = out;
            }
            if ((exact.isVector() ? exact.size() : 1) != (decimal.isVector() ? decimal.size() : 1)) {
                exact = decimal;
            }
        }
        if (!inTime) {
            out.problem = Result::Problem::Timeout;
            return out;
        }
        if (!error.empty() || decimal.isUndefined() || dividesByZero(decimal) || !finished(decimal, r.solve)) {
            out.error = error.empty() ? "undefined" : error;
            out.problem = Result::Problem::NoResult;
            return out;
        }
        if (isComplex(decimal) && !complexAsked &&
            std::none_of(variables.begin(), variables.end(), [&](const auto& v) {
                return mentions(r.expression, "xqt" + v.first) && isComplex(v.second->get());
            })) {
            // (complex numbers only for who asks for them)
            out.problem = Result::Problem::Complex;
            return out;
        }
        if (!r.solve && (expression.find("°") != std::string::npos || hasDegrees(decimal) || usesDegrees(expression))) {
            bool wrong = false;
            const auto kelvin = differenceInKelvin(expression, decimal, eval, wrong);
            if (wrong) {
                out.error = "undefined";
                out.problem = Result::Problem::NoResult;
                return out;
            }
            if (kelvin) {
                CALCULATOR->startControl(limit);
                decimal = *kelvin;
                decimal.eval(eval);
                eval.approximation = plusMinus ? APPROXIMATION_APPROXIMATE : APPROXIMATION_EXACT;
                exact = *kelvin;
                exact.eval(eval);
                CALCULATOR->stopControl();
                messages();
            }
        }
        out.ok = true;

        CALCULATOR->startControl(limit);
        CALCULATOR->setPrecision(SHOWN_DIGITS);
        Style style;
        style.decimal = r.decimal;
        style.print.interval_display = plusMinus ? INTERVAL_DISPLAY_PLUSMINUS : INTERVAL_DISPLAY_SIGNIFICANT_DIGITS;
        style.print.min_exp = r.engineering ? -3 : SHOWN_DIGITS;
        style.print.use_unicode_signs = UNICODE_SIGNS_ON;
        style.print.use_denominator_prefix = false;
        style.print.division_sign = DIVISION_SIGN_SLASH;
        style.print.multiplication_sign = MULTIPLICATION_SIGN_X;
        const auto written = [&](MathStructure m) {
            format(m, style.print);
            Form f;
            style.typst = false;
            f.tex = texOf(m, style);
            style.typst = true;
            f.typst = texOf(m, style);
            PrintOptions plain = style.print;
            plain.decimalpoint_sign = r.decimal;
            for (size_t i = 0; i < (m.isVector() ? m.size() : 1); ++i) {
                MathStructure part(m.isVector() ? m[i] : m);
                if (part.isVector() && part.size() == 1) {  // (Pol, Rec)
                    part = MathStructure(part[0]);
                }
                const std::string one = part.print(plain);
                const std::string minus = replaced(one, "−", "-");
                f.text += (i ? "; " : "") + (plusMinus ? minus : withoutZeros(minus));
            }
            if (r.solve) {
                f.tex.insert(0, "x=");
                f.typst.insert(0, "x=");
                f.text.insert(0, "x=");
            }
            return f;
        };
        int parts = 0;
        const bool worth = worthShowing(exact, parts);
        const bool rational = exact.isNumber() && exact.number().isRational() && !exact.isApproximate();
        if (worth && !(rational && exact.number().isInteger())) {
            MathStructure m(exact);
            rootsOutOfDenominators(m);
            style.print.number_fraction_format = FRACTION_FRACTIONAL;
            out.exact = written(m);
        }
        style.print.number_fraction_format = FRACTION_DECIMAL;
        out.decimal = written(decimal);
        if (out.exact.tex == out.decimal.tex) {
            out.exact = {};
        }
        if (rational) {
            // Rounded when what is written is another number
            out.decimal.rounded = losesDigits(exact, style.print);
            Number size(exact.number());
            size.abs();
            if (!out.exact.empty() && size.isGreaterThan(Number(1, 1))) {
                Number whole(size);
                whole.trunc();
                size.subtract(whole);
                const std::string sign = exact.number().isNegative() ? "-" : "";
                const std::string w = sign + whole.print();
                const std::string a = size.numerator().print();
                const std::string b = size.denominator().print();
                out.mixed = {w + "\\,\\frac{" + a + "}{" + b + "}", w + " frac(" + a + ", " + b + ")", w + " " + a + "/" + b, false};
            }
            if (exact.number().isInteger() && size.isGreaterThan(Number(1, 1)) && size.isLessThan(Number(1, 1, 12)) &&
                !exact.number().isNegative()) {
                out.factors = factorsOf(std::stoll(size.print()));
            }
        } else {
            out.decimal.rounded = byNumbers || (!plusMinus && !(exact.isNumber() && exact.number().isInteger()) && decimal.isApproximate());
        }
        if (!r.solve && !plusMinus && decimal.isNumber() && decimal.number().isReal() && std::abs(decimal.number().floatValue()) < 1e9) {
            out.degrees = degreesOf(decimal.number().floatValue(), r.decimal);
        }
        CALCULATOR->setPrecision(WORKING_DIGITS);
        CALCULATOR->stopControl();
        CALCULATOR->clearMessages();

        if (r.keep && !r.solve) {
            const MathStructure& whole = worth || rational ? exact : decimal;
            const MathStructure kept = whole.isVector() && whole.size() > 0 ? MathStructure(whole[0]) : whole;  // (Pol, Rec: the first)
            if (r.addToMemory != 0) {
                MathStructure sum(variables["M"]->get());
                MathStructure more(kept);
                if (r.addToMemory < 0) {
                    more.calculateNegate(eval);
                }
                sum.calculateAdd(more, eval);
                variables["M"]->set(sum);
                assigned.insert("M");
                if (plusMinus) {
                    uncertain.insert("M");
                }
            }
            if (!r.onlyStore) {
                answer(kept, plusMinus);
            }
            if (KnownVariable* v = r.store.empty() ? nullptr : variable(r.store)) {
                v->set(kept);
                assigned.insert(r.store);
                noteUncertain(r.store, plusMinus);
            }
        }
        looked = decimal;
        if (r.keep) {
            tellState(out, style);
        }
        return out;
    }

    // --- Pro: the engine's own syntax --------------------------------------------------------------------------------

    MathStructure looked;  ///< what the keys' calculation gave last, as a decimal

    /// Functions that reach files or programs, or define things in the engine behind the calculator's back. (libqalculate is
    /// built without the first ones; here they are not even asked.)
    static const std::set<std::string>& blocked() {
        static const std::set<std::string> names = [] {
            std::set<std::string> out{"load", "export", "plot", "command", "save", "uptime"};
            for (const int id: {FUNCTION_ID_SAVE, FUNCTION_ID_LOAD, FUNCTION_ID_EXPORT, FUNCTION_ID_PLOT, FUNCTION_ID_COMMAND}) {
                if (MathFunction* f = CALCULATOR->getFunctionById(id)) {
                    for (size_t i = 1; i <= f->countNames(); ++i) {
                        out.insert(lower(f->getName(i).name));
                    }
                }
            }
            return out;
        }();
        return names;
    }
    static std::string lower(std::string s) {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return s;
    }

    /// Units one meets; with every SI unit. The other three hundred are the rare ones.
    static const std::vector<const char*>& commonUnits() {
        static const std::vector<const char*> all{"deg", "gra", "arcmin", "arcsec", "rpm", "ha", "acre", "min", "h", "d", "week", "month", "year",
                                                  "t", "lb", "oz", "u", "L", "gal", "in", "ft", "yd", "mi", "nmi", "Å", "au", "ly", "cal", "Btu", "eV",
                                                  "hp", "PS", "bar", "atm", "psi", "mmHg", "Torr", "lbf", "°F", "knot", "mph", "gee",
                                                  "bit", "B", "dB", "P", "St", "pt", "tsp", "tbsp", "cup", "gauss", "Ci"};
        return all;
    }

    static std::vector<std::string> otherNames(const ExpressionItem& item, const std::string& but) {
        std::vector<std::string> out;
        for (size_t i = 1; i <= item.countNames(); ++i) {
            const std::string& n = item.getName(i).name;
            if (n != but && std::find(out.begin(), out.end(), n) == out.end()) {
                out.push_back(n);
            }
        }
        return out;
    }
    /// What a constant or one of a unit is, in SI units ("" when that says nothing more)
    static std::string worthOf(const std::string& expression, const std::string& name) {
        const auto in = [&](AutoPostConversion units) -> std::string {
            EvaluationOptions eval;
            eval.approximation = APPROXIMATION_APPROXIMATE;
            eval.parse_options.angle_unit = ANGLE_UNIT_RADIANS;
            eval.auto_post_conversion = units;
            eval.mixed_units_conversion = MIXED_UNITS_CONVERSION_NONE;
            CALCULATOR->startControl(100);
            MathStructure m = CALCULATOR->calculate(expression, eval);
            std::string out;
            if (!CALCULATOR->aborted() && messages().empty() && finished(m)) {
                PrintOptions print;
                print.interval_display = INTERVAL_DISPLAY_SIGNIFICANT_DIGITS;
                print.number_fraction_format = FRACTION_DECIMAL;
                print.use_unicode_signs = UNICODE_SIGNS_ON;
                print.multiplication_sign = MULTIPLICATION_SIGN_DOT;
                print.division_sign = DIVISION_SIGN_SLASH;
                print.use_unit_prefixes = false;
                m.format(print);
                out = withoutPadding(m.print(print), ".");
            }
            CALCULATOR->stopControl();
            CALCULATOR->clearMessages();
            return out == name || out == "1 " + name || out.size() > 60 ? "" : out;
        };
        CALCULATOR->setPrecision(SHOWN_DIGITS);
        std::string out = in(POST_CONVERSION_OPTIMAL_SI);
        if (out.empty()) {
            out = in(POST_CONVERSION_BASE);  // (a newton is a newton: kg·m/s²)
        }
        CALCULATOR->setPrecision(WORKING_DIGITS);
        return out;
    }

    /// What the library says an argument is, without what says nothing ("a free value", the limits of its numbers)
    static std::string whatOf(std::string what) {
        for (const char* nothing: {" >= -2147483648", " and <= 2147483647", " <= 2147483647", " and <= 4294967295"}) {
            if (const size_t at = what.find(nothing); at != std::string::npos) {
                what.erase(at, std::string(nothing).size());
            }
        }
        if (const size_t at = what.find(" that fulfills the condition"); at != std::string::npos) {
            what.erase(at);
        }
        return what == "a free value" ? "" : what == "an unknown variable/symbol" ? "an unknown, as x" : what;
    }

    static std::vector<NameInfo> allNames() {
        std::vector<NameInfo> out;
        for (MathFunction* f: CALCULATOR->functions) {
            const std::string name = f->preferredInputName(false, false).name;
            if (name.starts_with("xqt") || !f->isActive() || f->isHidden() || name.empty() || blocked().contains(lower(name))) {
                continue;
            }
            std::string arguments;
            std::vector<NameInfo::Argument> list;
            const int all = f->maxargs() < 0 ? f->minargs() : f->maxargs();
            for (int i = 1; i <= all; ++i) {
                const Argument* a = f->getArgumentDefinition(static_cast<size_t>(i));
                const std::string one = a && !a->name().empty() ? a->name() : "Value";
                arguments += (i > 1 ? "; " : "") + (i > f->minargs() ? "[" + one + "]" : one);
                const bool optional = i > f->minargs();
                const std::string preset = optional ? f->getDefaultValue(static_cast<size_t>(i)) : "";
                list.push_back({one, a ? whatOf(a->printlong()) : "", preset == "undefined" ? "" : preset, optional});
            }
            out.push_back({NameInfo::Kind::Function, true, name, otherNames(*f, name), f->title(false), f->category(),
                           arguments + (f->maxargs() < 0 ? "; …" : ""), f->description()});
            out.back().list = std::move(list);
            out.back().more = f->maxargs() < 0;
        }

        static const std::set<std::string> NO_CONSTANTS{"Unknowns", "Utilities"};
        static const std::set<std::string> RARE_CONSTANTS{"Large Numbers", "Traditional Numbers", "Matrices & Vectors", "Date & Time",
                                                          "Physical Constants/Conversion factors for energy equivalents", "Physical Constants/Compton Wavelength",
                                                          "Physical Constants/Particle Mass in MeV*c^(-2)", "Physical Constants/Particle Mass in u"};
        for (Variable* v: CALCULATOR->variables) {
            const std::string name = v->preferredInputName(false, false).name;
            if (!v->isActive() || v->isHidden() || !v->isKnown() || name.empty() || name.starts_with("xqt") || name == "undefined" || name == "true" || name == "false" ||
                NO_CONSTANTS.contains(v->category()) || blocked().contains(lower(name))) {
                continue;
            }
            out.push_back({NameInfo::Kind::Constant, !RARE_CONSTANTS.contains(v->category()), name, otherNames(*v, name), v->title(false),
                           v->category(), worthOf(name, name), v->description()});
        }

        std::map<const ::Unit*, std::string> common;  // by the name one writes: year, not a_j
        for (const char* name: commonUnits()) {
            common.emplace(CALCULATOR->getActiveUnit(name), name);
        }
        for (::Unit* u: CALCULATOR->units) {
            // (km/h is written as such; money needs the rates of the day)
            const bool dose = std::any_of(DOSES.begin(), DOSES.end(), [&](const char* d) { return u->hasName(d); });
            if (!u->isActive() || u->isHidden() || u->subtype() == SUBTYPE_COMPOSITE_UNIT || u->isCurrency()) {
                continue;
            }
            const std::string name = common.contains(u) ? common.at(u) : u->preferredInputName(true, true).name;
            out.push_back({NameInfo::Kind::Unit, u->isSIUnit() || dose || common.contains(u), name, otherNames(*u, name), u->title(false), u->category(), worthOf("1 " + name, name), u->description()});
        }
        std::sort(out.begin(), out.end(), [](const NameInfo& a, const NameInfo& b) { return lower(a.name) < lower(b.name); });
        return out;
    }

    // --- Functions of the user's

    static constexpr size_t MAX_PARAMETERS = 8;
    static constexpr int MAX_DEPTH = 24;
    static std::string signature(const std::string& name, const OwnFunction& f) {
        std::string out = name + "(";
        for (size_t i = 0; i < f.parameters.size(); ++i) {
            out += (i == 0 ? "" : "; ") + f.parameters[i];
        }
        return out + ")";
    }
    static std::string trimmed(const std::string& s) {
        const size_t from = s.find_first_not_of(" \t");
        return from == std::string::npos ? std::string() : s.substr(from, s.find_last_not_of(" \t") - from + 1);
    }
    static std::string withGreekName(std::string name) {
        for (const size_t length: {2, 3}) {
            if (name.size() >= length) {
                if (const std::string g = greekFromSign(name.substr(0, length)); !g.empty()) {
                    name = g + name.substr(length);
                }
            }
        }
        return name;
    }
    /// Behind the bracket that closes the one at `at`, of any kind (npos: none does)
    static size_t closing(const std::string& s, size_t at) {
        int depth = 0;
        for (; at < s.size(); ++at) {
            depth += s[at] == '(' || s[at] == '[' ? 1 : s[at] == ')' || s[at] == ']' ? -1 : 0;
            if (depth == 0) {
                return at + 1;
            }
        }
        return std::string::npos;
    }
    /// "1,5; g(2, 3)": by ; or , outside of brackets (not the decimal comma)
    /// `gaps`: with those that are empty (else there are none at all then)
    static std::vector<std::string> valuesIn(const std::string& s, const std::string& decimal, bool gaps = false) {
        std::vector<std::string> out(1);
        int depth = 0;
        const auto digit = [&](size_t i) { return i < s.size() && std::isdigit(static_cast<unsigned char>(s[i])); };
        for (size_t i = 0; i < s.size(); ++i) {
            const char c = s[i];
            depth += c == '(' || c == '[' ? 1 : c == ')' || c == ']' ? -1 : 0;
            if (depth == 0 && (c == ';' || (c == ',' && !(decimal == "," && i > 0 && digit(i - 1) && digit(i + 1))))) {
                out.emplace_back();
            } else {
                out.back() += c;
            }
        }
        for (std::string& one: out) {
            one = trimmed(one);
        }
        return !gaps && std::any_of(out.begin(), out.end(), [](const std::string& one) { return one.empty(); }) ? std::vector<std::string>() : out;
    }
    static bool isWord(const std::string& s) { return !s.empty() && s.size() <= 24 && std::isalpha(static_cast<unsigned char>(s[0])) && wordEnd(s, 0) == s.size(); }
    /// "" or why a function cannot have this name
    static std::string canBeFunction(const std::string& name) {
        if (!isWord(name) || name.starts_with("xqt")) {
            return "assign";
        }
        const bool taken = blocked().contains(lower(name)) || lower(name) == "ans" || name == "e" || name == "i" || name == "x" || CALCULATOR->getActiveFunction(name) ||
                           (name.size() > 1 && !letterNode(name) && (CALCULATOR->getActiveVariable(name) || CALCULATOR->getActiveUnit(name)));
        return taken ? "taken:" + name : "";
    }
    MathFunction* drawn(const std::string& name, size_t values) {
        MathFunction*& f = ownDrawn[name + "/" + std::to_string(values)];
        if (!f) {
            f = CALCULATOR->addFunction(new UserFunction("", "xqtfun" + std::to_string(1000 + ownDrawn.size()), "0", false, static_cast<int>(values)));
        }
        return f;
    }
    /// Rows and columns; 0 × 0: a number
    using Shape = std::pair<size_t, size_t>;
    /// That of a formula, as far as it can be told without calculating (nullopt: it cannot). `wrong`: a sum of different ones, which the
    /// engine would make by repeating the smaller, A⁰, which is only the number 1 for it, or a power of one that is not
    /// square.
    static std::optional<Shape> shapeOf(const MathStructure& m, bool& wrong) {
        constexpr Shape NUMBER{0, 0};
        if (m.isVariable() && m.variable()->isKnown()) {
            return shapeOf(static_cast<KnownVariable*>(m.variable())->get(), wrong);
        }
        if (m.isVector()) {
            return m.isMatrix() ? Shape{m.rows(), m.columns()} : Shape{1, m.size()};
        }
        if (m.isNumber() || m.isUnit()) {
            return NUMBER;
        }
        if (m.isFunction()) {
            if (!hasMatrix(m) || m.containsUnknowns()) {
                return std::nullopt;
            }
            for (size_t i = 0; i < m.size(); ++i) {
                shapeOf(m[i], wrong);
            }
            EvaluationOptions eval;  // (cross(a; b) + c: a column and a row)
            eval.approximation = APPROXIMATION_APPROXIMATE;
            eval.parse_options.angle_unit = ANGLE_UNIT_RADIANS;
            MathStructure value(m);
            CALCULATOR->startControl(LOOK_LIMIT_MS);
            value.eval(eval);
            CALCULATOR->stopControl();
            messages();
            return value.isVector() || value.isNumber() ? shapeOf(value, wrong) : std::nullopt;
        }
        std::vector<std::optional<Shape>> parts;
        for (size_t i = 0; i < m.size(); ++i) {
            parts.push_back(shapeOf(m[i], wrong));
        }
        if (parts.empty()) {
            return std::nullopt;
        }
        std::optional<Shape> all = parts[0];
        if (m.isPower()) {
            const MathStructure& e = m[1].isVariable() && m[1].variable()->isKnown() ? static_cast<KnownVariable*>(m[1].variable())->get() : m[1];
            wrong = wrong || (all && *all != NUMBER && *all != Shape{1, 1} && (e.isZero() || all->first != all->second));
            return all;
        }
        if (m.isInverse() || m.isDivision()) {  // (a vector has no inverse, but the engine cancels v/v)
            const std::optional<Shape> by = parts.back();
            wrong = wrong || (by && *by != NUMBER && by->first != by->second);
            return m.isInverse() || (by && *by == NUMBER) ? all : by && all && *all == NUMBER ? by : all;
        }
        if (!m.isAddition() && !m.isMultiplication() && m.type() != STRUCT_NEGATE) {
            return std::nullopt;
        }
        for (size_t i = 1; i < parts.size(); ++i) {
            if (!all || !parts[i]) {
                all = m.isAddition() && all ? all : m.isAddition() ? parts[i] : std::nullopt;
            } else if (*all == NUMBER) {
                all = parts[i];
            } else if (*parts[i] != NUMBER) {
                if (m.isAddition()) {
                    wrong = wrong || *all != *parts[i];
                } else {
                    all = Shape{all->first, parts[i]->second};
                    all = *all == Shape{1, 1} ? NUMBER : *all;
                }
            }
        }
        return all;
    }

    /// °C and °F among other units are differences: W/(m² °C), °C/min. The engine would take them from absolute zero on, 274.15 K.
    std::string withDifferences(std::string s) {
        const auto unitAt = [&](size_t i) {  // (a word that is a unit)
            const size_t end = i < s.size() ? wordEnd(s, i) : i;
            const std::string word = i < s.size() ? s.substr(i, end - i) : "";
            return !word.empty() && word != "to" && !(end < s.size() && s[end] == '(') && isUnit(word);
        };
        for (const auto& [sign, kelvin]: {std::pair<std::string, std::string>{"°C", "K"}, {"°F", "(5/9*K)"}}) {
            for (size_t at = 0; (at = s.find(sign, at)) != std::string::npos;) {
                const size_t end = at + sign.size();
                // What is before it: J/°C, J/(kg °C), K °C
                size_t before = s.find_last_not_of(" *", at == 0 ? std::string::npos : at - 1);
                before = at == 0 ? std::string::npos : before;
                bool among = false;
                if (before != std::string::npos) {
                    size_t open = before;
                    while (open > 0 && (s[open] == '(' || s[open] == ' ')) {
                        --open;
                    }
                    among = s[open] == '/';
                    size_t from = before;
                    while (from > 0 && std::isalpha(static_cast<unsigned char>(s[from - 1]))) {
                        --from;
                    }
                    // (behind an exponent: m^2 °C)
                    size_t digits = before;
                    while (digits > 0 && (std::isdigit(static_cast<unsigned char>(s[digits])) || s[digits] == '-')) {
                        --digits;
                    }
                    among = among || (std::isalpha(static_cast<unsigned char>(s[from])) && wordEnd(s, from) == before + 1 && unitAt(from)) || (digits < before && s[digits] == '^');
                }
                size_t after = s.find_first_not_of(' ', end);
                if (after != std::string::npos && !among) {
                    among = s[after] == '^';
                    if (s[after] == '/' || s[after] == '*') {
                        after = s.find_first_not_of(" (", after + 1);
                    }
                    among = among || (after != std::string::npos && unitAt(after));
                }
                if (among) {
                    s.replace(at, sign.size(), kelvin);
                    at += kelvin.size();
                } else {
                    at = end;
                }
            }
        }
        return s;
    }
    static bool isDegree(const MathStructure& m) {
        const ::Unit* kelvin = CALCULATOR->getUnitById(UNIT_ID_KELVIN);
        return m.isUnit() && m.unit() != kelvin && m.unit()->baseUnit() == kelvin;
    }
    static bool hasDegrees(const MathStructure& m) {
        return contains(m, [](const MathStructure& s) {
            return isDegree(s) || (s.isVariable() && s.variable()->isKnown() && hasDegrees(static_cast<KnownVariable*>(s.variable())->get()));
        });
    }
    /// 20 °C as 293.15 K (or, as a difference, as 20 K)
    static void inKelvin(MathStructure& m, bool difference) {
        if (m.isVariable() && m.variable()->isKnown() && hasDegrees(m)) {
            m = MathStructure(static_cast<KnownVariable*>(m.variable())->get());
        }
        const auto kelvin = [difference](const MathStructure& unit, const MathStructure& number) {
            const bool celsius = unit.unit() == CALCULATOR->getActiveUnit("°C");
            MathStructure t(number);
            if (!difference) {
                t.add(celsius ? MathStructure(27315, 100, 0) : MathStructure(45967, 100, 0));
            }
            if (!celsius) {
                t.multiply(MathStructure(5, 9, 0));
            }
            t.multiply(MathStructure(CALCULATOR->getUnitById(UNIT_ID_KELVIN)));
            return t;
        };
        if (isDegree(m)) {
            m = kelvin(m, MathStructure(1, 1, 0));
            return;
        }
        // −5 °C, but not the second of 20 °C − 5 °C
        const auto below = [](MathStructure& s) {
            const bool minus = (s.type() == STRUCT_NEGATE && s.size() == 1) || (s.isMultiplication() && s.size() == 2 && s[0].isMinusOne());
            if (!minus) {
                return;
            }
            const MathStructure of(s[s.size() - 1]);
            if (of.isMultiplication() && of.size() == 2 && of[0].isNumber() && isDegree(of[1])) {
                s = of;
                s[0].number().negate();
            }
        };
        if (!m.isAddition()) {
            below(m);
        }
        if (m.isMultiplication()) {
            for (size_t i = 0; i < m.size(); ++i) {
                if (isDegree(m[i])) {
                    MathStructure number(1, 1, 0);
                    for (size_t j = 0; j < m.size(); ++j) {
                        if (m[j].isNumber()) {
                            number.multiply(m[j]);
                            m[j] = MathStructure(1, 1, 0);
                        }
                    }
                    m[i] = kelvin(m[i], number);
                }
            }
        }
        for (size_t i = 0; i < m.size(); ++i) {
            MathStructure& part = m[i];
            const bool minus = part.type() == STRUCT_NEGATE || (part.isMultiplication() && part.size() == 2 && part[0].isMinusOne());
            if (m.isAddition() && minus) {
                i == 0 ? below(part) : below(part[part.size() - 1]);
            }
            inKelvin(m.isAddition() && minus && i > 0 ? part[part.size() - 1] : part, difference);
        }
    }
    /// 80 °C − 20 °C are 60 K: the engine calls them 60 °C, and with these it would go on as with 333 K. What it calculates of the bare
    /// numbers, though only the temperatures from absolute zero on have a meaning (20 °C / 80 °C = 0.25), is none.
    enum class Degrees { Right, Difference, Wrong };
    static Degrees temperatureIs(const MathStructure& formula, const MathStructure& result, EvaluationOptions eval) {
        eval.approximation = APPROXIMATION_APPROXIMATE;
        const auto in = [&](bool difference) {
            MathStructure m(formula);
            inKelvin(m, difference);
            CALCULATOR->startControl(LIMIT_MS);
            m.eval(eval);
            CALCULATOR->stopControl();
            const auto numbers = plainNumbers(m);
            messages();
            return numbers;
        };
        const auto same = [](const std::vector<std::vector<double>>& a, const std::vector<std::vector<double>>& b) {
            bool all = a.size() == b.size() && !a.empty();
            for (size_t i = 0; all && i < a.size(); ++i) {
                all = a[i].size() == b[i].size();
                for (size_t j = 0; all && j < a[i].size(); ++j) {
                    all = std::abs(a[i][j] - b[i][j]) <= 1e-9 * (std::abs(a[i][j]) + std::abs(b[i][j])) + 1e-9 * (std::abs(a[i][j]) < 1e-9);
                }
            }
            return all;
        };
        const auto absolute = in(false), here = plainNumbers(result);
        if (absolute.empty() || here.empty() || same(absolute, here)) {
            return Degrees::Right;
        }
        if (same(absolute, in(true))) {
            return Degrees::Difference;
        }
        const MathStructure& unit = result.isMultiplication() && result.size() == 2 ? result[1] : result;
        return isDegree(unit) || result.isVector() ? Degrees::Right : Degrees::Wrong;  // (2 · 20 °C are 40 °C, as one means it)
    }

    /// What to calculate instead when it is a difference (temperatureIs); `wrong`: there is no meaning in it
    static std::optional<MathStructure> differenceInKelvin(const std::string& expression, const MathStructure& result, const EvaluationOptions& eval, bool& wrong) {
        const size_t to = expression.find(" to ");
        MathStructure formula;
        CALCULATOR->parse(&formula, CALCULATOR->unlocalizeExpression(expression.substr(0, to), eval.parse_options), eval.parse_options);
        const Degrees degrees = temperatureIs(formula, result, eval);
        wrong = degrees == Degrees::Wrong;
        if (degrees != Degrees::Difference) {
            return std::nullopt;
        }
        inKelvin(formula, false);
        if (to != std::string::npos && expression.find("°", to) == std::string::npos) {  // (60 K to mK, but they are not −213 °C)
            CALCULATOR->startControl(LIMIT_MS);
            formula.eval(eval);
            formula = CALCULATOR->convert(formula, expression.substr(to + 4), eval);
            CALCULATOR->stopControl();
        }
        messages();
        return formula;
    }

    MathFunction* matrixPower = nullptr;
    MathFunction* matrixProduct = nullptr;
    /// A⁻¹·r and B·A are drawn as such: for matrices side and order count, and the engine would make the fraction r/A of the one, as of
    /// r·A⁻¹, and sort the other. `unknowns`: a parameter may be one too; `among`: this is in a formula with matrices.
    void keepMatrices(MathStructure& m, bool unknowns, bool among) {
        for (size_t i = 0; i < m.size(); ++i) {
            keepMatrices(m[i], unknowns, among);
        }
        const size_t at = m.isDivision() ? 1 : 0;
        const auto isNegative = [](const MathStructure& s) { return s.isPower() && ((s[1].isNumber() && s[1].number().isNegative()) || s[1].isNegate()); };
        const bool negative = isNegative(m);
        if ((m.isInverse() || m.isDivision() || negative) &&
            ((hasMatrix(m[at]) && !m[at].representsScalar()) || (unknowns && among && m[at].containsUnknowns()))) {
            if (!matrixPower) {
                matrixPower = CALCULATOR->addFunction(new UserFunction("", MATRIX_POWER, "0", false, 2));
            }
            const MathStructure base(m[at]), exponent = negative ? MathStructure(m[1]) : MathStructure(-1, 1, 0);
            MathStructure power;
            power.set(matrixPower, &base, &exponent, NULL);
            if (m.isDivision()) {
                MathStructure product(m[0]);
                product.multiply(power);
                m.set(product);
            } else {
                m.set(power);
            }
        }
        if (!m.isMultiplication()) {
            return;
        }
        const auto maybe = [&](const MathStructure& s) {
            const bool isDefined = s.isFunction() && std::any_of(ownDrawn.begin(), ownDrawn.end(), [&](const auto& f) { return f.second == s.function(); });
            return !s.isInverse() && !s.isDivision() && !isNegative(s) && (hasMatrix(s) || isDefined || (unknowns && s.containsUnknowns()));
        };
        std::vector<size_t> places;
        for (size_t i = 0; i < m.size(); ++i) {
            if (maybe(m[i])) {
                places.push_back(i);
            }
        }
        if (places.size() < 2) {
            return;
        }
        if (!matrixProduct) {
            matrixProduct = CALCULATOR->addFunction(new UserFunction("", MATRIX_PRODUCT, "0", false, -1));
        }
        MathStructure product;
        product.setType(STRUCT_FUNCTION);
        product.setFunction(matrixProduct);
        for (const size_t i: places) {
            const bool first = product.size() == 0 && m[i].isFunction() && m[i].function() == matrixProduct;
            for (size_t j = 0; j < (first ? m[i].size() : 1); ++j) {
                product.addChild(first ? m[i][j] : m[i]);
            }
        }
        if (places.size() == m.size()) {
            m.set(product);
            return;
        }
        for (size_t k = places.size(); --k > 0;) {
            m.delChild(places[k] + 1);
        }
        m[places[0]].set(product);
    }
    /// The definition of `name` needs `what` ("g("), itself or through another
    [[nodiscard]] bool reaches(const std::vector<std::string>& uses, const std::string& what, int depth = 0) const {
        return depth > MAX_DEPTH || std::any_of(uses.begin(), uses.end(), [&](const std::string& u) {
                   const auto f = u.ends_with("(") ? own.find(u.substr(0, u.size() - 1)) : own.end();
                   return u == what || (f != own.end() && reaches(f->second.uses, what, depth + 1));
               });
    }

    /// The names of what is drawn: the letters, the last answer, parameters, functions
    struct DrawnNames {
        std::map<const Variable*, std::string> letters;
        std::map<const MathFunction*, std::string> functions;
    };
    [[nodiscard]] DrawnNames drawnNames() const {
        DrawnNames out;
        for (const auto& [n, v]: variables) {
            out.letters[v] = n;
        }
        for (const auto& [n, f]: ownDrawn) {
            out.functions[f] = n.substr(0, n.find('/'));
        }
        return out;
    }
    static Style proStyle(const DrawnNames& names, const std::string& decimal, bool plusMinus) {
        Style style;
        style.pro = true;
        style.letters = &names.letters;
        style.functions = &names.functions;
        style.decimal = decimal;
        style.print.interval_display = plusMinus ? INTERVAL_DISPLAY_PLUSMINUS : INTERVAL_DISPLAY_SIGNIFICANT_DIGITS;
        style.print.min_exp = SHOWN_DIGITS;
        style.print.use_unicode_signs = UNICODE_SIGNS_ON;
        style.print.use_denominator_prefix = false;
        style.print.division_sign = DIVISION_SIGN_SLASH;
        return style;
    }
    /// What there is now: every value and function
    void tellState(Result& out, Style style) {
        style.pro = false;
        out.told = true;
        out.memories = memories(style);
        out.functions = own;
    }

    /// A parameter in the engine while a definition is looked at: x, y and z are themselves (the unknowns of an integral)
    std::string parameterName(const std::string& p, size_t at) {
        if (p == "x" || p == "y" || p == "z") {
            return p;
        }
        while (at >= parameterDrawn.size()) {
            parameterDrawn.push_back(static_cast<UnknownVariable*>(
                    CALCULATOR->addVariable(new UnknownVariable("", "xqtpar" + std::to_string(1000 + parameterDrawn.size())))));
        }
        return parameterDrawn[at]->referenceName();
    }
    /// A(x) = integrate(x), diff(x^2), dsolve(…): calculations with the parameter as their unknown. Their formula has to be found
    /// before a value is put in (A(3) is no integral over 3). Where they are in the definition: from, to
    static std::vector<std::pair<size_t, size_t>> openCalls(const OwnFunction& f) {
        const std::string& s = f.marked.empty() ? f.body : f.marked;
        std::vector<std::pair<size_t, size_t>> out;
        for (size_t i = 0; i < s.size();) {
            const size_t end = wordEnd(s, i);
            if (end == i || end >= s.size() || s[end] != '(') {
                i = std::max(end, i + 1);
                continue;
            }
            const std::string word = s.substr(i, end - i);
            const auto bound = boundBy(word, s, end, f.decimal);
            if (!bound) {
                i = end + 1;
                continue;
            }
            const size_t close = closing(s, end);
            const std::vector<std::string> values = valuesIn(s.substr(end + 1, close - end - 2), f.decimal);
            const bool integral = word == "integrate" || word == "integral";
            const bool open = word == "diff" || word == "dsolve" || (integral && (values.size() < 3 || (values[1] == "undefined" && values[2] == "undefined")));
            if (open && std::any_of(f.parameters.begin(), f.parameters.end(), [&](const std::string& p) { return bound->names.contains(p); })) {
                out.emplace_back(i, close);
            }
            i = close;  // (what is in another one has an unknown that is not the parameter)
        }
        return out;
    }
    bool constantLeftOut = false;  ///< a constant of integration was taken as 0 (solvedBody)
    /// The definition with each of its open calls as a word, whose value (the formula found, with the values of the
    /// parameters in it) is added to `given`. Found anew with every call: the values of the document may be others.
    std::string solvedBody(const OwnFunction& f, std::map<std::string, std::string>& given, std::string& wrong, int depth) {
        const std::string& s = f.marked.empty() ? f.body : f.marked;
        const auto calls = openCalls(f);
        if (calls.empty() || !wrong.empty()) {
            return s;
        }
        std::map<std::string, std::string> names, values;  // (parameter → in the engine → what is given)
        for (size_t i = 0; i < f.parameters.size(); ++i) {
            const std::string name = parameterName(f.parameters[i], i);
            names[f.parameters[i]] = name;
            values[name] = given[f.parameters[i]];
        }
        std::string out;
        size_t from = 0;
        for (size_t c = 0; c < calls.size() && wrong.empty(); ++c) {
            const std::string typed = s.substr(calls[c].first, calls[c].second - calls[c].first);
            const std::string found = solved(proExpression(typed, f.decimal, wrong, {.values = &names, .of = &f, .depth = depth + 1}), names, wrong);
            std::string with;
            for (size_t i = 0; i < found.size();) {
                const size_t end = wordEnd(found, i);
                const auto v = end > i ? values.find(found.substr(i, end - i)) : values.end();
                const size_t next = std::max(end, i + 1);
                with += v != values.end() ? "(" + v->second + ")" : found.substr(i, next - i);
                i = next;
            }
            const std::string word = "xqtsolved" + std::to_string(c);
            given[word] = with;
            out += s.substr(from, calls[c].first - from) + word;
            from = calls[c].second;
        }
        return out + s.substr(from);
    }
    /// The formula of integrate(…), diff(…) or dsolve(…), written for the engine
    std::string solved(const std::string& call, const std::map<std::string, std::string>& parameters, std::string& wrong) {
        if (!wrong.empty()) {
            return "";
        }
        EvaluationOptions eval;
        eval.approximation = APPROXIMATION_EXACT;
        eval.keep_zero_units = false;  // (0 kN is nothing left)
        eval.parse_options.unknowns_enabled = true;
        eval.parse_options.angle_unit = ANGLE_UNIT_RADIANS;
        CALCULATOR->clearMessages();
        CALCULATOR->startControl(LIMIT_MS);
        const auto end = [&](const std::string& why) {
            const bool late = CALCULATOR->aborted();
            CALCULATOR->stopControl();
            CALCULATOR->clearMessages();
            wrong = late ? "long" : why;
            return std::string();
        };
        MathStructure found = CALCULATOR->calculate(call, eval);
        if (const std::string said = messages(); !said.empty()) {
            return end("engine:" + said);
        }
        if (CALCULATOR->aborted() || found.isUndefined() || leftOver(found) || found.isComparison() || found.isLogicalOr() || found.isLogicalAnd() || found.isVector()) {
            return end("unsolved");
        }
        for (const auto& [name, id]: {std::pair("x", VARIABLE_ID_X), std::pair("y", VARIABLE_ID_Y), std::pair("z", VARIABLE_ID_Z)}) {
            if (!parameters.contains(name) && found.contains(MathStructure(CALCULATOR->getVariableById(id)), true) > 0) {
                return end("unsolved");
            }
        }
        if (hasConstantOfIntegration(found)) {
            const MathStructure constant(CALCULATOR->getVariableById(VARIABLE_ID_C));
            MathStructure without(found);
            without.replace(constant, MathStructure(0, 1, 0));
            without.eval(eval);
            // (y' = -2y: with 0 there would be nothing left of it)
            MathStructure rest(found);
            rest.subtract(without);
            rest.subtract(constant);
            rest.eval(eval);
            if (call.starts_with("dsolve") && !rest.isZero()) {
                return end("constant");
            }
            found = without;
            constantLeftOut = true;
        }
        PrintOptions print;
        print.number_fraction_format = FRACTION_FRACTIONAL;
        print.use_unicode_signs = UNICODE_SIGNS_OFF;
        print.multiplication_sign = MULTIPLICATION_SIGN_ASTERISK;
        print.division_sign = DIVISION_SIGN_SLASH;
        print.short_multiplication = false;
        print.limit_implicit_multiplication = true;
        print.min_exp = EXP_NONE;
        print.use_unit_prefixes = false;
        MathStructure shown(found);
        format(shown, print);
        // (the parameters in brackets, as their values will be)
        const std::string bare = shown.print(print);
        std::string text;
        for (size_t i = 0; i < bare.size();) {
            const size_t next = std::max(wordEnd(bare, i), i + 1);
            const std::string word = bare.substr(i, next - i);
            const bool parameter = std::any_of(parameters.begin(), parameters.end(), [&](const auto& one) { return one.second == word; });
            text += parameter ? "(" + word + ")" : word;
            i = next;
        }
        // It is read again: it has to be the same
        MathStructure same = CALCULATOR->calculate(text, eval);
        same.subtract(found);
        same.eval(eval);
        if (!same.isZero() || !messages().empty() || CALCULATOR->aborted()) {
            return end("unsolved");
        }
        CALCULATOR->stopControl();
        return text;
    }

    /// f(x; y) := body. "" or what is wrong
    std::string define(const std::string& left, const std::string& body, const std::string& decimal, Result& out, bool cell = false, int decimals = -1) {
        const size_t bracket = left.find('(');
        const std::string name = withGreekName(trimmed(left.substr(0, bracket)));
        if (closing(left, bracket) != left.size() || body.empty()) {
            return "assign";
        }
        if (const std::string why = canBeFunction(name); !why.empty()) {
            return why;
        }
        OwnFunction f;
        f.body = body;
        f.decimal = decimal;
        f.parameters = valuesIn(left.substr(bracket + 1, left.size() - bracket - 2), "");
        if (f.parameters.empty() || f.parameters.size() > MAX_PARAMETERS) {
            return "assign";
        }
        std::map<std::string, std::string> parameters;
        DrawnNames names;
        std::map<const Variable*, std::string> parameterNames;
        for (std::string& p: f.parameters) {
            p = withGreekName(p);
            if (!isWord(p) || p == "e" || p == "i" || lower(p) == "ans" || parameters.contains(p)) {
                return "assign";
            }
            if (p == "x" || p == "y" || p == "z") {
                parameters[p] = p;
                continue;
            }
            const size_t at = parameterNames.size();
            if (at == parameterDrawn.size()) {
                parameterDrawn.push_back(static_cast<UnknownVariable*>(CALCULATOR->addVariable(new UnknownVariable("", "xqtpar" + std::to_string(1000 + at)))));
            }
            parameters[p] = parameterDrawn[at]->referenceName();
            parameterNames[parameterDrawn[at]] = p;
        }
        if (cell) {
            f.marked = body;
            if (const std::string why = body.find(name + "(") == std::string::npos ? checkWords(f.marked, out.unitsNotValues, f.parameters) : ""; !why.empty()) {
                return why;  // (one that uses itself is said below)
            }
        }
        std::string wrong;
        std::set<std::string> uses;
        const std::string drawnBody = proExpression(f.marked.empty() ? body : f.marked, decimal, wrong, {.values = &parameters, .of = nullptr, .uses = &uses, .defining = name, .draw = true});
        f.uses.assign(uses.begin(), uses.end());
        if (!wrong.empty()) {
            return wrong;
        }
        if (reaches(f.uses, name + "(") || uses.contains(name)) {
            return "itself";
        }
        EvaluationOptions eval;
        eval.parse_options.unknowns_enabled = true;
        eval.parse_options.angle_unit = ANGLE_UNIT_RADIANS;
        MathStructure parsed;
        CALCULATOR->clearMessages();
        CALCULATOR->startControl(LIMIT_MS);
        CALCULATOR->parse(&parsed, CALCULATOR->unlocalizeExpression(drawnBody, eval.parse_options), eval.parse_options);
        const bool late = CALCULATOR->aborted();
        const std::string said = messages();
        if (late || !said.empty()) {
            CALCULATOR->stopControl();
            return late ? "long" : "engine:" + said;
        }
        names = drawnNames();
        names.letters.insert(parameterNames.begin(), parameterNames.end());
        CALCULATOR->setPrecision(digitsIn(body));
        Style style = proStyle(names, decimal, false);
        style.print.min_exp = digitsIn(body);
        style.print.number_fraction_format = FRACTION_DECIMAL;
        style.print.place_units_separately = false;
        style.print.use_unit_prefixes = !cell;
        style.print.improve_division_multipliers = false;
        keepMatrices(parsed, true, hasMatrix(parsed));
        parsed.format(style.print);
        for (const bool typst: {false, true}) {
            style.typst = typst;
            std::string values;
            for (size_t i = 0; i < f.parameters.size(); ++i) {
                const auto letter = letterNode(f.parameters[i]);
                values += (i == 0 ? "" : typst ? "; " : ";\\,") +
                          (letter ? typst ? letter->typst : letter->tex : f.parameters[i] == "x" ? std::string("x") : style.name(f.parameters[i]));
            }
            const auto letter = letterNode(name);
            (typst ? f.shown.typst : f.shown.tex) = (letter ? typst ? letter->typst + " " : letter->tex : style.name(name)) + style.brackets(values) +
                                                    (typst ? " = " : "=") + texOf(parsed, style);
        }
        f.shown.text = signature(name, f) + " := " + body;
        CALCULATOR->setPrecision(WORKING_DIGITS);
        CALCULATOR->stopControl();
        CALCULATOR->clearMessages();
        forgetValue(name);  // (one name, one meaning)
        out.understood = f.shown;
        if (const auto calls = openCalls(f); !calls.empty()) {
            std::map<std::string, std::string> same = parameters;
            constantLeftOut = false;
            const std::string with = solvedBody(f, same, wrong, 0);
            const std::string whole = proExpression(with, decimal, wrong, {.values = &same, .of = &f, .depth = 1});
            if (!wrong.empty()) {
                return wrong;
            }
            eval.approximation = APPROXIMATION_EXACT;
            CALCULATOR->startControl(LIMIT_MS);
            MathStructure formula = CALCULATOR->calculate(whole, eval);
            const bool slow = CALCULATOR->aborted();
            if (const std::string trouble = messages(); slow || !trouble.empty()) {
                CALCULATOR->stopControl();
                return slow ? "long" : "engine:" + trouble;
            }
            CALCULATOR->setPrecision(SHOWN_DIGITS);
            Style found = proStyle(names, decimal, false);
            found.print.number_fraction_format = FRACTION_FRACTIONAL;
            found.print.place_units_separately = true;
            found.decimals = decimals;
            format(formula, found.print);
            out.exact.tex = texOf(formula, found);
            found.typst = true;
            out.exact.typst = texOf(formula, found);
            PrintOptions plain = found.print;
            plain.decimalpoint_sign = decimal;
            plain.use_unicode_signs = UNICODE_SIGNS_OFF;
            out.exact.text = withoutPadding(formula.print(plain), decimal);
            CALCULATOR->setPrecision(WORKING_DIGITS);
            CALCULATOR->stopControl();
            CALCULATOR->clearMessages();
            if (isDsolve(parsed)) {  // A(x) = y, y' = x, y(2) = 5 ⇒ A(x) = …
                out.statement = true;
                const size_t sign = out.understood.tex.find('='), typstSign = out.understood.typst.find(" = ");
                const auto [y, yTypst] = unknownOfDsolve(parsed, style);
                out.exact.tex.insert(0, out.understood.tex.substr(0, sign) + "=");
                out.exact.typst.insert(0, out.understood.typst.substr(0, typstSign) + " = ");
                out.understood.tex.insert(sign + 1, y + ",\\quad ");
                out.understood.typst.insert(typstSign + 3, yTypst + ", quad ");
            }
            if (constantLeftOut) {
                out.constantIsZero = true;
                out.exact.tex += "\\quad\\left(C=0\\right)";
                out.exact.typst += " quad (C = 0)";
                out.exact.text += " (C = 0)";
            }
        }
        own[name] = std::move(f);
        return {};
    }
    /// So many digits show every number of a text as it was typed
    static int digitsIn(const std::string& typed) {
        int most = SHOWN_DIGITS, now = 0;
        for (const char c: typed) {
            now = std::isdigit(static_cast<unsigned char>(c)) ? now + 1 : c == '.' || c == ',' ? now : 0;
            most = std::max(most, now);
        }
        return std::min(most, 100);
    }
    void forgetValue(const std::string& name) {
        if (assigned.erase(name) > 0) {
            variable(name)->set(MathStructure(0, 1, 0));
            uncertain.erase(name);
        }
    }

    /// The variables of a call as integrate(…), whose bracket opens at `at`
    static std::optional<Bound> boundBy(const std::string& function, const std::string& s, size_t at, const std::string& decimal) {
        static const std::map<std::string, size_t> PLACES{{"integrate", 3}, {"integral", 3}, {"diff", 1}, {"solve", 1}, {"sum", 3}, {"product", 3}, {"limit", 2}, {"extremum", 1}, {"romberg", 4}, {"montecarlo", 4}, {"solve2", 2}, {"multisolve", 1}, {"dsolve", 9}};
        const auto place = PLACES.find(function);
        const size_t end = closing(s, at);
        if (place == PLACES.end() || end == std::string::npos) {
            return std::nullopt;
        }
        const std::vector<std::string> values = valuesIn(s.substr(at + 1, end - at - 2), decimal);
        if (values.empty()) {
            return std::nullopt;
        }
        Bound out{.names = {}, .place = place->second};
        const bool given = place->second < values.size();
        for (const char* n: {"x", "y", "z"}) {
            // (that of a call without one is x, else y, else z. An equation of y(x) has both)
            if (given ? mentions(values[place->second], n) || (function == "solve2" && mentions(values.back(), n)) : mentions(values[0], n) && (out.names.empty() || function == "dsolve")) {
                out.names.insert(n);
            }
        }
        return out;
    }

    /// Integrals without limits as the engine wants them: integrate(x^2; ), integrate(y^2;;;y) and integrate(y^2; y), which would
    /// have y as its lower limit
    /// `oneLimit`: there is one without the other (the engine would take infinity for it).
    static std::string withOpenIntegrals(const std::string& typed, const std::string& decimal, bool& oneLimit) {
        std::string out;
        for (size_t i = 0; i < typed.size();) {
            const size_t end = wordEnd(typed, i);
            const std::string word = typed.substr(i, end - i);
            const size_t close = (word == "integrate" || word == "integral") && end < typed.size() && typed[end] == '(' ? closing(typed, end) : std::string::npos;
            if (close == std::string::npos) {
                const size_t next = std::max(end, i + 1);
                out += typed.substr(i, next - i);
                i = next;
                continue;
            }
            const std::string inside = typed.substr(end + 1, close - end - 2);
            std::vector<std::string> values = valuesIn(inside, decimal, true);
            const size_t all = values.size();
            while (values.size() > 1 && values.back().empty()) {
                values.pop_back();
            }
            bool changed = values.size() != all;
            if (values.size() == 2 && (values[1] == "x" || values[1] == "y" || values[1] == "z")) {
                values.insert(values.begin() + 1, 2, "");
            }
            for (size_t k = 1; k < values.size(); ++k) {
                if (values[k].empty()) {
                    values[k] = "undefined";
                    changed = true;
                }
            }
            const auto limit = [&](size_t k) { return k < values.size() && values[k] != "undefined"; };
            oneLimit = oneLimit || limit(1) != limit(2);
            if (!changed) {
                values = {inside};
            }
            out += word + '(';
            for (size_t k = 0; k < values.size(); ++k) {
                out += (k > 0 ? "; " : "") + (k == 0 || !changed ? withOpenIntegrals(values[k], decimal, oneLimit) : values[k]);
            }
            out += ')';
            i = close;
        }
        return out;
    }

    /// As typed → for the engine: the decimal comma, ; between the values of a function, the letters with a value (which win
    /// over a unit of that name) and ans. A call of a function of the user's becomes its definition with the values in it, or
    /// (`in.draw`) what is drawn as that call. `wrong`: what cannot be meant.
    std::string proExpression(const std::string& typed, const std::string& decimal, std::string& wrong, const Inside& in = {}) {
        std::string out;
        if (in.depth > MAX_DEPTH) {
            wrong = "long";
            return out;
        }
        std::vector<char> open;
        std::vector<Bound> bounds;
        const auto boundHere = [&] {
            std::set<std::string> names = in.bound;
            for (const Bound& b: bounds) {
                if (b.at == 0 || b.at == b.place) {
                    names.insert(b.names.begin(), b.names.end());
                }
            }
            return names;
        };
        const auto digit = [&](size_t i) { return i < typed.size() && std::isdigit(static_cast<unsigned char>(typed[i])); };
        for (size_t i = 0; i < typed.size() && wrong.empty();) {
            if (out.size() > 20000) {
                wrong = "long";
                break;
            }
            const char c = typed[i];
            if (c == UNIT_BEGINS) {
                const size_t end = std::min(typed.find(UNIT_ENDS, i), typed.size());
                out += typed.substr(i + 1, end - i - 1);
                i = std::min(end + 1, typed.size());
                continue;
            }
            if (digit(i) || (c == '.' && digit(i + 1))) {
                if (c == '0' && i + 1 < typed.size() && std::string("xXbBoO").find(typed[i + 1]) != std::string::npos) {
                    const size_t end = wordEnd(typed, i);
                    out += typed.substr(i, end - i);
                    i = end;
                    continue;
                }
                const size_t begin = out.size();
                while (digit(i) || (i < typed.size() && typed[i] == '.') || (decimal == "," && i < typed.size() && typed[i] == ',' && digit(i + 1))) {
                    out += typed[i] == ',' ? '.' : typed[i];
                    ++i;
                }
                if (out.back() == '.') {
                    out.pop_back();  // (3.*(a - b) is no .* of two lists)
                }
                if (i < typed.size() && (typed[i] == 'E' || typed[i] == 'e') &&
                    (digit(i + 1) || (i + 1 < typed.size() && (typed[i + 1] == '-' || typed[i + 1] == '+') && digit(i + 2)))) {
                    out += "E";
                    out += typed[i + 1];
                    for (i += 2; digit(i); ++i) {
                        out += typed[i];
                    }
                    const size_t behind = typed.find_first_not_of(' ', i);
                    if (behind != std::string::npos && (typed[behind] == '!' || typed.compare(behind, 2, "²") == 0 || typed.compare(behind, 2, "³") == 0)) {
                        out.insert(begin, "(");  // (2e-3² would be 2 · 10^(-3²), 2e-3! would be 2e - 3!)
                        out += ")";
                    }
                }
                continue;
            }
            std::string word;
            size_t end = i;
            for (const size_t length: {2, 3}) {
                if (word.empty() && static_cast<unsigned char>(c) >= 0x80 && i + length <= typed.size()) {
                    word = greekFromSign(typed.substr(i, length));
                    end = word.empty() ? i : i + length;
                }
            }
            const size_t to = wordEnd(typed, end);
            if (word.empty() || (to > end && typed[end] == '_')) {
                word += typed.substr(end, to - end);
                end = to;
            }
            if (!word.empty()) {
                const bool call = end < typed.size() && typed[end] == '(';
                const auto needs = [&](const std::string& what) { return in.of && std::find(in.of->uses.begin(), in.of->uses.end(), what) != in.of->uses.end(); };
                if (call && !own.contains(word)) {
                    if (auto one = boundBy(word, typed, end, decimal)) {
                        one->level = open.size() + 1;
                        bounds.push_back(std::move(*one));
                    }
                }
                if (in.values && in.values->contains(word)) {
                    // d(x) = diff(x^2): d(3) is not the derivative of 3^2. Nor is an x that comes along the x of an integral
                    const std::string& value = in.values->at(word);
                    for (const std::string& n: boundHere()) {
                        if (word == n ? value != n : mentions(value, n)) {
                            wrong = "unknown:" + n;
                        }
                    }
                    out += "(" + value + ")";
                } else if ((call && needs(word + "(") && !own.contains(word)) || (needs(word) && !assigned.contains(word))) {
                    wrong = "gone:" + word;  // (else it would be read as a unit)
                } else if (call && !in.defining.empty() && word == in.defining) {
                    wrong = "itself";
                } else if (call && own.contains(word)) {
                    if (in.uses) {
                        in.uses->insert(word + "(");
                    }
                    const OwnFunction& f = own.at(word);
                    const size_t behind = closing(typed, end);
                    std::vector<std::string> values = valuesIn(typed.substr(end + 1, behind - end - 2), decimal);
                    if (behind == std::string::npos || values.size() != f.parameters.size()) {
                        wrong = "values:" + signature(word, f);
                        break;
                    }
                    std::map<std::string, std::string> given;
                    std::string list;
                    for (size_t v = 0; v < values.size(); ++v) {
                        Inside value = in;
                        ++value.depth;
                        value.bound = boundHere();
                        values[v] = proExpression(values[v], decimal, wrong, value);
                        given[f.parameters[v]] = values[v];
                        list += (v == 0 ? "" : ";") + values[v];
                    }
                    if (!in.draw && !in.uses) {
                        given = eachOneValue(std::move(given), f);
                    }
                    if (in.draw) {
                        out += drawn(word, values.size())->referenceName() + "(" + list + ")";
                    } else if (wrong.empty()) {
                        const std::string body = solvedBody(f, given, wrong, in.depth + 1);
                        out += "(" + proExpression(body, f.decimal, wrong, {.values = &given, .of = &f, .depth = in.depth + 1}) + ")";
                    }
                    end = behind;
                } else if (!call && assigned.contains(word)) {
                    if (in.uses) {
                        in.uses->insert(word);
                    }
                    out += "(" + variable(word)->referenceName() + ")";
                } else if (blocked().contains(lower(word))) {
                    wrong = "blocked:" + word;
                } else if (word.size() > 1 && end < typed.size() && typed[end] == '(' && word != "Ans" && word != "ans" && !assigned.contains(word) &&
                           !CALCULATOR->getActiveFunction(word) && !CALCULATOR->getActiveVariable(word) && !CALCULATOR->getActiveUnit(word)) {
                    wrong = "function:" + word;  // (else it would be read as units: foo(3) as f·B·B)
                } else if (word == "ans" || word == "Ans") {
                    if (in.uses) {
                        wrong = "ansInside";
                    } else if (!hasAnswer) {
                        wrong = "ans";
                    } else {
                        out += "(" + variables["Ans"]->referenceName() + ")";
                    }
                } else if (word == "PreAns" && !in.uses) {
                    out += "(" + variables["PreAns"]->referenceName() + ")";
                } else if (assigned.contains(word)) {
                    if (in.uses) {
                        in.uses->insert(word);
                    }
                    out += "(" + variable(word)->referenceName() + ")";
                } else if (lower(word) == "inf") {
                    out += "infinity";  // (the engine does not know the short one: it would read units, as in·f)
                } else {
                    out += typed.substr(i, end - i);
                }
                i = end;
                continue;
            }
            if (typed.compare(i, 3, "∞") == 0) {
                out += "infinity";
                i += 3;
                continue;
            }
            if (c == '(' || c == '[') {
                open.push_back(c);
            } else if ((c == ')' || c == ']') && !open.empty()) {
                open.pop_back();
                while (!bounds.empty() && bounds.back().level > open.size()) {
                    bounds.pop_back();
                }
            } else if ((c == ';' || c == ',') && !bounds.empty() && bounds.back().level == open.size()) {
                ++bounds.back().at;
            }
            out += c == ',' && !open.empty() && open.back() == '(' ? ';' : c;
            ++i;
        }
        if (wrong.empty() && out.find(":=") != std::string::npos) {
            wrong = "assign";
        }
        return out;
    }

    /// 0.5000000 m as 0.5 m
    static std::string withoutPadding(const std::string& s, const std::string& decimal) {
        std::string out;
        const auto digit = [&](size_t i) { return i < s.size() && std::isdigit(static_cast<unsigned char>(s[i])); };
        for (size_t i = 0; i < s.size();) {
            if (s.compare(i, decimal.size(), decimal) != 0 || out.empty() || !digit(i - 1) || !digit(i + decimal.size())) {
                out += s[i++];
                continue;
            }
            size_t end = i + decimal.size();
            size_t last = i;  // (behind the last digit that is no 0)
            for (; digit(end); ++end) {
                last = s[end] != '0' ? end + 1 : last;
            }
            out += s.substr(i, last - i);
            i = end;
        }
        return out;
    }

    /// Something in it has more digits than are shown
    static bool losesDigits(const MathStructure& m, const PrintOptions& print, int decimals = -1) {
        return contains(m, [&](const MathStructure& s) {
            if (!s.isNumber()) {
                return false;
            }
            const Number& n = s.number();
            if (n.hasImaginaryPart()) {
                return losesDigits(MathStructure(n.realPart()), print, decimals) || losesDigits(MathStructure(n.imaginaryPart()), print, decimals);
            }
            if (!n.isRational() || n.isApproximate()) {
                return !n.includesInfinity();
            }
            PrintOptions plain = print;
            plain.use_unicode_signs = UNICODE_SIGNS_OFF;
            plain.decimalpoint_sign = ".";
            plain.number_fraction_format = FRACTION_DECIMAL;
            plain.base = 10;
            Number shown;
            shown.set(shownNumber(n, plain, decimals));
            return !shown.equals(n);
        });
    }

    /// As m.format(), without the prefixes that make another unit of one: 74 PS (petasiemens) would be horsepower, and
    /// 74 Pa (petaare) a pressure
    static void format(MathStructure& m, PrintOptions print) {
        const MathStructure before(m);
        m.format(print);
        if (print.use_unit_prefixes && contains(m, [](const MathStructure& s) {
                if (!s.isUnit() || !s.prefix() || s.prefix()->value().isOne()) {
                    return false;
                }
                const std::string name = s.prefix()->preferredDisplayName(true, true).name + s.unit()->preferredDisplayName(true, true).name;
                const ::Unit* other = CALCULATOR->getActiveUnit(name);
                return other && other != s.unit();
            })) {
            m = before;
            print.use_unit_prefixes = false;
            m.format(print);
        }
    }
    static bool contains(const MathStructure& m, const std::function<bool(const MathStructure&)>& what) {
        if (what(m)) {
            return true;
        }
        for (size_t i = 0; i < m.size(); ++i) {
            if (contains(m[i], what)) {
                return true;
            }
        }
        return false;
    }
    /// The engine gave back what it could not do
    static bool leftOver(const MathStructure& m) {
        return contains(m, [](const MathStructure& s) {
            if (!s.isFunction()) {
                return false;
            }
            static const std::set<std::string> DOING{"integrate", "solve", "solve2", "multisolve", "dsolve", "limit", "factor", "diff"};
            return DOING.contains(s.function()->referenceName());
        });
    }
    /// …but angles, which are only numbers
    static bool hasUnits(const MathStructure& m) {
        return contains(m, [](const MathStructure& s) { return s.isUnit() && s.unit()->baseUnit() != CALCULATOR->getRadUnit(); });
    }
    static bool hasConstantOfIntegration(const MathStructure& m) {
        return contains(m, [](const MathStructure& s) { return s.isVariable() && s.variable() == CALCULATOR->getVariableById(VARIABLE_ID_C); });
    }

    // --- plot(…) in a cell

    /// A value as a number in SI units, and these units by their names ("": none)
    struct Quantity {
        double number = std::numeric_limits<double>::quiet_NaN();
        std::string units;
        MathStructure unit{1, 1, 0};  ///< …with prefixes and grams as the engine has them
        double unitSize = 1;          ///< …how many SI units that is
    };
    static Quantity quantityOf(const MathStructure& m, EvaluationOptions eval) {
        Quantity out;
        eval.auto_post_conversion = POST_CONVERSION_BASE;
        eval.mixed_units_conversion = MIXED_UNITS_CONVERSION_NONE;
        const MathStructure base = CALCULATOR->convertToBaseUnits(m, eval);
        double value = 1;
        std::map<std::string, double> units;
        for (size_t i = 0; i < (base.isMultiplication() ? base.size() : 1); ++i) {
            const MathStructure& part = base.isMultiplication() ? base[i] : base;
            const MathStructure& unit = part.isPower() ? part[0] : part;
            if (part.isNumber() && part.number().isReal() && !part.number().includesInfinity()) {
                value *= part.number().floatValue();
            } else if (unit.isUnit() && (!part.isPower() || part[1].isNumber())) {
                const double power = part.isPower() ? part[1].number().floatValue() : 1;
                out.unitSize *= std::pow((unit.prefix() ? unit.prefix()->value().floatValue() : 1) * (unit.unit()->referenceName() == "g" ? 0.001 : 1), power);
                out.unit.multiply(part);
                if (unit.unit()->baseUnit() != CALCULATOR->getRadUnit()) {
                    units[unit.unit()->referenceName()] += power;
                }
            } else {
                return out;
            }
        }
        for (const auto& [name, power]: units) {
            out.units += power != 0 ? name + "^" + std::to_string(power) + " " : "";
        }
        out.number = value * out.unitSize;
        return out;
    }
    /// The units a result would be shown in: their text, and how many of them an SI unit is
    std::pair<std::string, double> shownUnits(MathStructure m, const EvaluationOptions& eval) {
        const Quantity q = quantityOf(m, eval);
        if (!std::isfinite(q.number) || q.number == 0 || q.units.empty()) {
            return {"", 1};
        }
        const DrawnNames names = drawnNames();
        Style style = proStyle(names, ".", false);
        style.print.number_fraction_format = FRACTION_DECIMAL;
        style.print.use_unicode_signs = UNICODE_SIGNS_OFF;
        style.print.min_exp = 0;  // (no exponents: the number is only read again)
        CALCULATOR->setPrecision(17);
        format(m, style.print);
        const std::string text = m.print(style.print);
        CALCULATOR->setPrecision(WORKING_DIGITS);
        const size_t end = std::min(text.find_first_not_of("-0123456789.E"), text.size());
        Number shown;
        shown.set(text.substr(0, end));
        const double size = shown.floatValue();
        if (end == 0 || !std::isfinite(size) || size == 0) {
            return {"", 1};
        }
        // kN m^2 → kN·m²
        std::string units = trimmed(text.substr(end)), out;
        // us → µs (a u alone is the unit of masses)
        for (size_t i = 0; i + 1 < units.size(); ++i) {
            const bool begins = i == 0 || !std::isalpha(static_cast<unsigned char>(units[i - 1]));
            if (units[i] == 'u' && begins && std::isalpha(static_cast<unsigned char>(units[i + 1]))) {
                units.replace(i, 1, "µ");
            }
        }
        bool raised = false;
        for (const char c: units) {
            static const std::map<char, std::string> RAISED{{'-', "⁻"}, {'0', "⁰"}, {'1', "¹"}, {'2', "²"}, {'3', "³"}, {'4', "⁴"}, {'5', "⁵"}, {'6', "⁶"}, {'7', "⁷"}, {'8', "⁸"}, {'9', "⁹"}};
            if (c == '^') {
                raised = true;
            } else if (const auto up = RAISED.find(c); raised && up != RAISED.end()) {
                out += up->second;
            } else if (raised && c == '(') {
                // (m^(-1))
            } else {
                out += c == ' ' || c == '*' ? (out.ends_with("·") || out.ends_with("/") ? "" : "·") : raised && c == ')' ? "" : std::string(1, c);
                raised = false;
            }
        }
        return {out, size / q.number};
    }

    static Plotter& plotter() {
        static Plotter one;
        return one;
    }
    /// What is in the brackets of a line that is only plot(…)
    static std::optional<std::string> plotted(const std::string& typed) {
        if (!typed.starts_with("plot")) {
            return std::nullopt;
        }
        const size_t open = typed.find_first_not_of(' ', 4);
        if (open == std::string::npos || typed[open] != '(' || closing(typed, open) != typed.size()) {
            return std::nullopt;
        }
        return typed.substr(open + 1, typed.size() - open - 2);
    }

    /// plot(f(x)) · plot(f(x); from; to) · plot(f(s); s; from; to) · plot([f(x); g(x)]; …) · plot(y) · plot(x; y)
    std::string plot(const std::string& inside, const std::string& decimal, Result& out) {
        std::vector<std::string> given = valuesIn(inside, decimal);
        if (!plotter()) {
            return "blocked:plot";
        }
        if (given.empty() || given.size() > 4 || std::any_of(given.begin(), given.end(), [](const std::string& s) { return s.empty(); })) {
            return "plot:arguments";
        }
        const auto isLetter = [&](const std::string& s) { return isWord(s) && !assigned.contains(withGreekName(s)); };
        std::string letter = "x";
        if (given.size() == 4 || (given.size() == 2 && isLetter(given[1]))) {
            if (!isWord(given[1])) {
                return "plot:arguments";
            }
            letter = given[1];
            given.erase(given.begin() + 1);
        } else if (given.size() == 2 || !mentions(given[0], "x")) {
            if (given.size() == 3) {
                return "plot:arguments";
            }
            letter.clear();  // (lists of numbers)
        }

        EvaluationOptions eval;
        eval.approximation = APPROXIMATION_APPROXIMATE;
        eval.parse_options.unknowns_enabled = true;
        eval.parse_options.angle_unit = ANGLE_UNIT_RADIANS;
        std::string why;
        const auto valueOf = [&](std::string typed) {
            MathStructure m;
            why = checkWords(typed, out.unitsNotValues);
            const std::string expression = why.empty() ? withDifferences(proExpression(typed, decimal, why)) : "";
            if (why.empty()) {
                CALCULATOR->startControl(LIMIT_MS);
                m = CALCULATOR->calculate(expression, eval);
                why = CALCULATOR->aborted() ? "long" : "";
                CALCULATOR->stopControl();
                const std::string said = messages();
                why = !why.empty() ? why : !said.empty() ? "engine:" + said : "";
            }
            return m;
        };
        PlotAsk ask;
        const auto named = [](const std::string& what, const std::string& units) { return units.empty() ? what : what.empty() ? "in " + units : what + " in " + units; };

        if (letter.empty()) {
            std::vector<std::vector<double>> lists;
            std::vector<std::string> units;
            for (const std::string& one: given) {
                const MathStructure m = valueOf(one);
                if (!why.empty()) {
                    return why;
                }
                std::vector<const MathStructure*> parts;
                for (size_t i = 0; m.isVector() && i < m.size(); ++i) {
                    for (size_t j = 0; m[i].isVector() && j < m[i].size(); ++j) {
                        parts.push_back(&m[i][j]);
                    }
                    if (!m[i].isVector()) {
                        parts.push_back(&m[i]);
                    }
                }
                if (parts.empty()) {
                    return "plot:arguments";
                }
                std::vector<Quantity> all;
                const MathStructure* most = nullptr;
                double size = 0;
                std::string unit;
                for (const MathStructure* p: parts) {
                    all.push_back(quantityOf(*p, eval));
                    if (std::abs(all.back().number) > size) {
                        size = std::abs(all.back().number);
                        most = p;
                        unit = all.back().units;
                    }
                }
                if (std::any_of(all.begin(), all.end(), [&](const Quantity& q) { return q.number != 0 && std::isfinite(q.number) && q.units != unit; })) {
                    return "plot:units";
                }
                const auto [text, scale] = most ? shownUnits(*most, eval) : std::pair<std::string, double>("", 1);
                units.push_back(text);
                lists.emplace_back();
                for (const Quantity& q: all) {
                    lists.back().push_back(q.number * scale);
                }
            }
            PlotAsk::Curve curve;
            curve.y = lists.back();
            if (lists.size() == 2) {
                curve.x = lists.front();
                if (curve.x.size() != curve.y.size()) {
                    return "plot:sizes";
                }
                ask.xName = named(given[0].starts_with("[") ? "" : given[0], units[0]);
            }
            ask.yName = named(given.back().starts_with("[") ? "" : given.back(), units.back());
            ask.curves.push_back(std::move(curve));
            std::string error;
            out.plot = plotter()(ask, error);
            return out.plot.empty() ? "plot:nothing" : "";
        }

        // From where to where
        Quantity from, to;
        double xScale = 1;
        std::string xUnits;
        if (given.size() == 3) {
            const MathStructure a = valueOf(given[1]);
            if (!why.empty()) {
                return why;
            }
            const MathStructure b = valueOf(given[2]);
            if (!why.empty()) {
                return why;
            }
            from = quantityOf(a, eval);
            to = quantityOf(b, eval);
            if (from.number == 0 && from.units.empty()) {
                from.units = to.units;
            } else if (to.number == 0 && to.units.empty()) {
                to.units = from.units;
                to.unit = from.unit;
                to.unitSize = from.unitSize;
            }
            if (!(to.number > from.number) || from.units != to.units) {
                return "plot:limits";
            }
            std::tie(xUnits, xScale) = shownUnits(std::abs(to.number) >= std::abs(from.number) ? b : a, eval);
        } else {
            from.number = -10;
            to.number = 10;
        }
        ask.from = from.number * xScale;
        ask.to = to.number * xScale;
        ask.xName = named(letter, xUnits);

        // Each curve is a function for this moment, by the rules of all functions; its value is taken at one point after the other
        std::vector<std::string> parts{given[0]};
        if (given[0].starts_with("[") && closing(given[0], 0) == given[0].size()) {
            parts = valuesIn(given[0].substr(1, given[0].size() - 2), decimal);
        }
        if (parts.size() > 12) {
            return "plot:arguments";
        }
        static const std::string POINT = "plottedpoint", CURVE = "plottedcurve";
        KnownVariable* point = variable(POINT);
        if (!point || own.contains(CURVE) || assigned.contains(POINT)) {
            return "plot:arguments";
        }
        struct Cleaned {
            Private& of;
            ~Cleaned() {
                of.own.erase(CURVE);
                of.assigned.erase(POINT);
            }
        } cleaned{*this};
        std::vector<MathStructure> formulas;
        std::vector<std::string> asked;
        for (std::string part: parts) {
            const size_t in = part.rfind(" to ");
            asked.push_back(in == std::string::npos ? "" : trimmed(part.substr(in + 4)));
            part = trimmed(part.substr(0, in));
            Result scratch;
            assigned.erase(POINT);
            if (why = define(CURVE + "(" + letter + ")", part, decimal, scratch, true); !why.empty()) {
                return why;
            }
            out.unitsNotValues.insert(out.unitsNotValues.end(), scratch.unitsNotValues.begin(), scratch.unitsNotValues.end());
            assigned.insert(POINT);
            const std::string expression = withDifferences(proExpression(CURVE + "(" + POINT + ")", decimal, why));
            if (!why.empty()) {
                return why;
            }
            formulas.push_back(CALCULATOR->parse(CALCULATOR->unlocalizeExpression(expression, eval.parse_options), eval.parse_options));
            if (const std::string said = messages(); !said.empty()) {
                return "engine:" + said;
            }
            ask.curves.push_back({.f = {}, .x = {}, .y = {}, .label = parts.size() > 1 ? part : ""});
            ask.yName = parts.size() == 1 ? part : "";
        }

        const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(LIMIT_MS);
        bool late = false;
        const auto at = [&](const MathStructure& formula, double x) {
            late = late || CALCULATOR->aborted() || std::chrono::steady_clock::now() > until;
            if (late) {
                return MathStructure(0, 1, 0);
            }
            Number n;
            n.setFloat(x / to.unitSize);
            MathStructure place(n);
            if (!to.units.empty()) {
                place.multiply(to.unit);
            }
            point->set(place);
            MathStructure m(formula);
            m.eval(eval);
            return m;
        };
        CALCULATOR->startControl(LIMIT_MS);
        // What is typical of it says the units: not the pole of a tangent
        std::vector<std::pair<double, MathStructure>> some;
        std::string units;
        bool mixed = false;
        for (size_t c = 0; c < formulas.size(); ++c) {
            std::vector<std::pair<double, MathStructure>> mine;
            for (int i = 0; i <= 40; ++i) {
                const MathStructure m = at(formulas[c], from.number + (to.number - from.number) * (i + 0.013) / 40.05);
                const Quantity q = quantityOf(m, eval);
                if (std::isfinite(q.number) && q.number != 0) {
                    mixed = mixed || (!(some.empty() && mine.empty()) && q.units != units);
                    units = q.units;
                    mine.emplace_back(std::abs(q.number), m);
                }
            }
            std::sort(mine.begin(), mine.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
            if (!mine.empty()) {
                some.push_back(mine[mine.size() * 9 / 10]);
            }
        }
        std::string yUnits;
        double yScale = 1;
        if (!mixed && !some.empty() && !late) {
            MathStructure m = std::max_element(some.begin(), some.end(), [](const auto& a, const auto& b) { return a.first < b.first; })->second;
            m = CALCULATOR->convertToOptimalUnit(m, eval, true);  // (as for every result)
            if (const auto wish = std::find_if(asked.begin(), asked.end(), [](const std::string& s) { return !s.empty(); }); wish != asked.end()) {
                m = CALCULATOR->convert(m, *wish, eval);
            }
            std::tie(yUnits, yScale) = shownUnits(m, eval);
            for (size_t c = 0; c < formulas.size(); ++c) {
                ask.curves[c].f = [&, c](double x) { return quantityOf(at(formulas[c], x / xScale), eval).number * yScale; };
            }
            ask.yName = named(ask.yName, yUnits);
            std::string error;
            out.plot = plotter()(ask, error);
        }
        late = late || CALCULATOR->aborted();
        CALCULATOR->stopControl();
        messages();
        hearAgain();
        if (late) {
            out.plot.clear();
            return "long";
        }
        return mixed ? "plot:units" : out.plot.empty() ? "plot:nothing" : "";
    }

    Result calculatePro(const Request& r) {
        Result out;
        const auto fail = [&](Result::Problem problem, const std::string& error) {
            CALCULATOR->setPrecision(WORKING_DIGITS);
            CALCULATOR->clearMessages();
            out.ok = false;
            out.problem = problem;
            out.error = error;
            return out;
        };
        if (!r.forget.empty()) {
            for (const std::string& name: r.forget) {
                forgetValue(name);
                own.erase(name);
            }
            const DrawnNames names = drawnNames();
            tellState(out, proStyle(names, r.decimal, false));
            out.ok = true;
            return out;
        }
        // name := value, f(x) := …
        std::string typed = r.expression;
        std::string name;
        bool oneLimit = false;
        if (const size_t at = typed.find(":="); at != std::string::npos) {
            name = withGreekName(trimmed(typed.substr(0, at)));
            typed = withOpenIntegrals(trimmed(typed.substr(at + 2)), r.decimal, oneLimit);
            if (oneLimit) {
                return fail(Result::Problem::NoResult, "onelimit");
            }
            if (name.find('(') != std::string::npos) {
                if (const std::string why = define(name, typed, r.decimal, out, r.cell, r.decimals); !why.empty()) {
                    return fail(why == "long" ? Result::Problem::Timeout : Result::Problem::NoResult, why);
                }
                const DrawnNames names = drawnNames();
                tellState(out, proStyle(names, r.decimal, false));
                out.ok = true;
                return out;
            }
            const std::string why = r.cell ? checkCellName(name) : "";
            if (why == "taken") {
                return fail(Result::Problem::NoResult, "taken:" + name);
            }
            if ((!letterNode(name) && !r.cell) || !why.empty() || typed.empty()) {
                return fail(Result::Problem::NoResult, "assign");
            }
        }
        typed = withOpenIntegrals(typed, r.decimal, oneLimit);
        if (oneLimit) {
            return fail(Result::Problem::NoResult, "onelimit");
        }
        if (const auto inside = r.cell && name.empty() ? plotted(typed) : std::nullopt) {
            if (const std::string why = plot(*inside, r.decimal, out); !why.empty()) {
                return fail(why == "long" ? Result::Problem::Timeout : Result::Problem::NoResult, why);
            }
            const DrawnNames names = drawnNames();
            tellState(out, proStyle(names, r.decimal, false));
            out.ok = true;
            return out;
        }
        if (r.cell) {
            if (mentions(typed, "plot")) {
                return fail(Result::Problem::NoResult, "blocked:plot");
            }
            if (const std::string why = checkWords(typed, out.unitsNotValues); !why.empty()) {
                return fail(Result::Problem::NoResult, why);
            }
        }
        // … to hex: how the number is written
        int base = 10;
        bool factors = false;
        if (const size_t at = typed.rfind(" to "); at != std::string::npos) {
            std::string to = lower(typed.substr(at + 4));
            to.erase(std::remove(to.begin(), to.end(), ' '), to.end());
            static const std::map<std::string, int> BASES{{"hex", 16}, {"hexadecimal", 16}, {"bin", 2}, {"binary", 2}, {"oct", 8}, {"octal", 8}, {"dec", 10}, {"decimal", 10}};
            if (const auto b = BASES.find(to); b != BASES.end()) {
                base = b->second;
                typed.resize(at);
            } else if (to == "factors") {
                factors = true;
                typed.resize(at);
            }
        }
        std::string wrong;
        passed = 0;
        std::string expression = withDifferences(proExpression(typed, r.decimal, wrong));
        const std::string toDraw = wrong.empty() ? proExpression(typed, r.decimal, wrong, {.draw = true}) : "";
        if (!wrong.empty()) {
            return fail(wrong == "long" ? Result::Problem::Timeout : Result::Problem::NoResult, wrong);
        }
        const bool plusMinus = passed > 0 || isUncertain(expression) || expression.find("±") != std::string::npos || expression.find("+/-") != std::string::npos ||
                               usesUncertain(expression);
        EvaluationOptions eval;
        eval.parse_options.unknowns_enabled = true;
        eval.parse_options.angle_unit = ANGLE_UNIT_RADIANS;
        CALCULATOR->clearMessages();

        // What is calculated, before integrals are replaced below
        MathStructure parsed;
        CALCULATOR->startControl(LIMIT_MS);
        CALCULATOR->parse(&parsed, CALCULATOR->unlocalizeExpression(toDraw.substr(0, toDraw.find(" to ")), eval.parse_options), eval.parse_options);
        CALCULATOR->stopControl();
        CALCULATOR->clearMessages();
        keepMatrices(parsed, false, hasMatrix(parsed));
        if (contains(parsed, [](const MathStructure& m) { return m.isVector() || m.isFunction() || (m.isVariable() && m.variable()->isKnown() && static_cast<KnownVariable*>(m.variable())->get().isVector()); })) {
            MathStructure whole;
            CALCULATOR->parse(&whole, CALCULATOR->unlocalizeExpression(expression.substr(0, expression.find(" to ")), eval.parse_options), eval.parse_options);
            CALCULATOR->clearMessages();
            bool wrongShapes = false;
            shapeOf(whole, wrongShapes);
            if (wrongShapes) {
                return fail(Result::Problem::NoResult, "undefined");
            }
        }

        // An integral with limits has to have a value of its own (libqalculate gives the antiderivative of one that is not finite)
        bool byNumbers = false;
        for (const std::string& one: callsIn(expression, "integrate")) {
            if (std::count(one.begin(), one.end(), ';') < 2 || one.find(";undefined;undefined") != std::string::npos ||
                one.find("; undefined; undefined") != std::string::npos) {
                continue;
            }
            eval.approximation = APPROXIMATION_APPROXIMATE;
            CALCULATOR->startControl(LIMIT_MS);
            const MathStructure value = CALCULATOR->calculate(one, eval);
            const bool aborted = CALCULATOR->aborted();
            CALCULATOR->stopControl();
            const std::string said = messages();
            if (!aborted && said.empty() && !value.isUndefined() && !hasConstantOfIntegration(value) && !leftOver(value) &&
                !contains(value, [](const MathStructure& s) { return s.isNumber() && s.number().includesInfinity(); })) {
                continue;
            }
            bool late = false;
            const auto number = aborted || !(mentions(one, "infinity") || mentions(one, "inf")) ? std::nullopt : integralByNumbers(one, eval, LIMIT_MS, late);
            if (!number) {
                return fail(aborted || late ? Result::Problem::Timeout : Result::Problem::NoResult, "integral");
            }
            for (size_t at = 0; (at = expression.find(one, at)) != std::string::npos; at += number->size()) {
                expression.replace(at, one.size(), *number);
            }
            byNumbers = true;
        }

        eval.approximation = plusMinus || byNumbers ? APPROXIMATION_APPROXIMATE : APPROXIMATION_EXACT;
        CALCULATOR->startControl(LIMIT_MS);
        MathStructure exact = CALCULATOR->calculate(expression, eval);
        const bool late = CALCULATOR->aborted();
        CALCULATOR->stopControl();
        const std::string error = messages();
        hearAgain();
        if (late) {
            return fail(Result::Problem::Timeout, {});
        }
        if (!error.empty() || exact.isUndefined() || dividesByZero(exact) || leftOver(exact)) {
            return fail(Result::Problem::NoResult, error.empty() ? "undefined" : "engine:" + error);
        }
        if (const size_t to = expression.find(" to "); to != std::string::npos && hasUnits(exact)) {
            // 5 to m: the engine would give it the unit
            eval.approximation = APPROXIMATION_APPROXIMATE;
            CALCULATOR->startControl(LIMIT_MS);
            const MathStructure before = CALCULATOR->calculate(expression.substr(0, to), eval);
            const bool plain = !CALCULATOR->aborted() && !hasUnits(before);
            CALCULATOR->stopControl();
            messages();
            if (plain) {
                return fail(Result::Problem::NoResult, "undefined");
            }
        }
        std::optional<MathStructure> kelvin;
        if (hasDegrees(parsed)) {
            bool wrong = false;
            kelvin = differenceInKelvin(expression, exact, eval, wrong);
            if (wrong) {
                return fail(Result::Problem::NoResult, "undefined");
            }
            if (kelvin) {
                exact = *kelvin;
                CALCULATOR->startControl(LIMIT_MS);
                exact.eval(eval);
                CALCULATOR->stopControl();
                messages();
            }
        }
        for (const std::string& one: callsIn(expression, "solve")) {
            if (losesSolution(one, eval)) {
                return fail(Result::Problem::NoResult, "engine:Not all solutions were found.");
            }
        }
        // As typed once more, so that the unit asked for stays; what is thrown by chance only once
        MathStructure decimal(exact);
        eval.approximation = APPROXIMATION_APPROXIMATE;
        CALCULATOR->startControl(LIMIT_MS);
        if (exact.isNumber() && exact.number().isRational() && !exact.isApproximate()) {
            // (it is that number)
        } else if (kelvin) {
            decimal = *kelvin;
            decimal.eval(eval);
        } else if (lower(expression).find("rand") == std::string::npos) {
            decimal = CALCULATOR->calculate(expression, eval);
        } else {
            decimal.eval(eval);
        }
        if (CALCULATOR->aborted()) {
            decimal = exact;
        }
        CALCULATOR->stopControl();
        CALCULATOR->clearMessages();
        if (!name.empty() && (!finished(decimal) || decimal.containsUnknowns())) {
            for (const auto& [n, id]: {std::pair("x", VARIABLE_ID_X), std::pair("y", VARIABLE_ID_Y), std::pair("z", VARIABLE_ID_Z)}) {
                if (decimal.contains(MathStructure(CALCULATOR->getVariableById(id)), true) > 0) {
                    return fail(Result::Problem::NoResult, std::string("notValue:") + n + ":" + name);
                }
            }
            return fail(Result::Problem::NoResult, "notValue");
        }

        const DrawnNames names = drawnNames();
        CALCULATOR->startControl(LIMIT_MS);
        CALCULATOR->setPrecision(SHOWN_DIGITS);
        Style style = proStyle(names, r.decimal, plusMinus);
        const auto written = [&](MathStructure m, bool asTyped = false) {
            std::optional<Places> places;
            if (asTyped) {
                places.emplace(m);
            }
            style.typed = places ? &*places : nullptr;
            format(m, style.print);
            Form f;
            style.typst = false;
            f.tex = texOf(m, style);
            style.typed = nullptr;
            style.typst = true;
            f.typst = texOf(m, style);
            PrintOptions plain = style.print;
            plain.decimalpoint_sign = r.decimal;
            plain.use_unicode_signs = UNICODE_SIGNS_OFF;
            f.text = plusMinus ? m.print(plain) : withoutPadding(m.print(plain), r.decimal);
            return f;
        };
        style.print.number_fraction_format = FRACTION_DECIMAL;
        style.print.place_units_separately = false;  // (F/(20 mm²) as typed)
        style.print.use_unit_prefixes = !r.cell;  // (12e-6/K as typed, not 12/MK)
        style.print.improve_division_multipliers = false;  // (1.4 / 3 as typed, not 7/15)
        const int digits = digitsIn(typed);
        CALCULATOR->setPrecision(digits);  // (a number as it was typed, not rounded as a result)
        style.print.min_exp = digits;
        out.understood = written(parsed, r.cell);
        CALCULATOR->setPrecision(SHOWN_DIGITS);
        style.print.min_exp = SHOWN_DIGITS;
        style.print.use_unit_prefixes = true;
        style.print.improve_division_multipliers = true;
        style.print.place_units_separately = true;
        style.decimals = plusMinus ? -1 : r.decimals;  // (12.00 ± 0.10 has the digits that say how exact it is)
        // (a number, or a list of them, as typed: nothing to add either)
        const std::function<bool(const MathStructure&)> isNumbers = [&](const MathStructure& m) {
            if (m.isVector() || m.isMultiplication()) {  // (-1 · 2.3)
                for (size_t i = 0; i < m.size(); ++i) {
                    if (!isNumbers(m[i])) {
                        return false;
                    }
                }
                return m.size() > 0;
            }
            return m.isNumber() || (m.isNegate() && m[0].isNumber());
        };
        const bool numbers = r.cell && typed.find_first_not_of("0123456789.;[]- ") == std::string::npos && isNumbers(parsed);
        out.given = numbers || (typed.find(" to ") == std::string::npos && isQuantity(parsed));
        out.statement = exact.isComparison() || exact.isLogicalOr() || exact.isLogicalAnd();
        const bool equation = name.empty() && isDsolve(parsed) && !out.statement;
        if (!name.empty()) {
            const auto letter = letterNode(name);
            out.understood.tex.insert(0, cellNameTex(name) + "=");
            out.understood.typst.insert(0, (!letter ? style.name(name) : letter->typst.empty() ? letter->tex : letter->typst) + " = ");
        }
        const bool whole = exact.isNumber() && exact.number().isInteger();
        const bool unknown = !finished(decimal) || decimal.containsUnknowns();
        int parts = 0;
        if (base != 10 && decimal.isNumber()) {
            PrintOptions digits = style.print;
            digits.base = base;
            digits.use_unicode_signs = UNICODE_SIGNS_OFF;
            digits.base_display = BASE_DISPLAY_NONE;
            digits.twos_complement = false;
            digits.hexadecimal_twos_complement = false;
            std::string s = decimal.number().print(digits);
            s.insert(s.starts_with("-") ? 1 : 0, base == 16 ? "0x" : base == 8 ? "0o" : "0b");
            out.decimal = {style.name(s), style.name(s), s, false};
            style.typst = false;
            out.decimal.tex = style.name(s);
            ParseOptions back;
            back.base = base;
            Number shown;
            std::string digitsOnly = s;
            digitsOnly.erase(s.starts_with("-") ? 1 : 0, 2);
            shown.set(digitsOnly, back);
            out.decimal.rounded = decimal.isApproximate() || !shown.equals(decimal.number());
        } else if (factors && whole && exact.number().isGreaterThan(Number(1, 1)) && exact.number().isLessThan(Number(1, 1, 12))) {
            out.decimal = factorsOf(std::stoll(exact.number().print()));
        } else if (unknown || (!plusMinus && !byNumbers && worthShowing(exact, parts) && !whole)) {
            MathStructure m(exact);
            if (!unknown) {
                rootsOutOfDenominators(m);
            }
            style.print.number_fraction_format = FRACTION_FRACTIONAL;
            out.exact = written(m);
            style.print.number_fraction_format = FRACTION_DECIMAL;
        }
        if (out.decimal.empty() && !unknown && !(exact.isVector() && !out.exact.empty())) {
            out.decimal = written(decimal);
            out.decimal.rounded = byNumbers || (!plusMinus && (decimal.isApproximate() || losesDigits(decimal, style.print, style.decimals)));
            if (out.exact.tex == out.decimal.tex) {
                out.exact = {};
            }
        }
        if (equation) {  // y' = x, y(2) = 5 ⇒ y = …
            out.statement = true;
            const auto [y, yTypst] = unknownOfDsolve(parsed, style);
            for (Form* f: {&out.exact, &out.decimal}) {
                if (!f->empty()) {
                    f->tex.insert(0, y + "=");
                    f->typst.insert(0, yTypst + " = ");
                }
            }
        }
        const bool slow = CALCULATOR->aborted();
        CALCULATOR->stopControl();
        CALCULATOR->setPrecision(WORKING_DIGITS);
        CALCULATOR->clearMessages();
        if (slow) {
            return fail(Result::Problem::Timeout, {});
        }
        out.ok = true;
        if (base == 10 && !factors && !r.cell) {
            asOnKeys(r, decimal, unknown, out);  // (while Ans is what it was)
        }
        const MathStructure result = plusMinus || byNumbers ? decimal : exact;
        answer(result, plusMinus);
        if (KnownVariable* v = name.empty() ? nullptr : variable(name)) {
            v->set(result);
            assigned.insert(name);
            noteUncertain(name, plusMinus);
            own.erase(name);  // (one name, one meaning)
        }
        tellState(out, style);
        return out;
    }

    /// Pro, but what a line that failed was to define has no value from before either: the lines below would go on with it
    Result calculateCellLine(const Request& r) {
        Result out = calculatePro(r);
        if (out.ok && r.forget.empty()) {
            return out;
        }
        const size_t sign = r.expression.find(":=");
        std::vector<std::string> gone = r.forget;
        if (sign != std::string::npos) {
            gone.push_back(r.expression.substr(0, std::min(sign, r.expression.find('('))));
        }
        for (const std::string& typed: gone) {
            const std::string name = withGreekName(trimmed(typed));
            forgetValue(name);
            own.erase(name);
        }
        hasAnswer = false;
        const DrawnNames names = drawnNames();
        tellState(out, proStyle(names, r.decimal, false));
        return out;
    }

    /// A line of Pro as a formula of the keys: only when they understand all of it and come to the same result.
    void asOnKeys(const Request& r, const MathStructure& result, bool unknown, Result& out) {
        std::set<std::string> functions;
        for (const auto& [name, f]: own) {
            functions.insert(name);
        }
        const auto look = [&](const std::string& expression, bool solve, Angle angle) {
            Request k;
            k.expression = expression;
            k.angle = angle;
            k.decimal = r.decimal;
            k.keep = false;
            k.solve = solve;
            return calculate(k).ok;
        };
        const Reading reading = readFormulas(replaced(r.expression, ":=", "="), Known([&](const std::string& unit) {
            return CALCULATOR->getActiveUnit(unit) != nullptr;
        }, functions));
        if (!reading.issues.empty() || reading.formulas.size() != 1) {
            return;
        }
        const Formula& f = reading.formulas.front();
        const Angle angle = reading.degreesInAngle ? Angle::Degrees : Angle::Radians;
        const std::vector<std::string> letters = f.letters();
        const bool open = std::any_of(letters.begin(), letters.end(), [&](const std::string& l) { return l != "M" && !assigned.contains(l); });
        bool same = false;
        if (f.equation()) {
            same = look(f.expression(), true, angle);
        } else if (unknown || open) {
            same = unknown && open;  // (x + 1: the keys ask for x)
        } else if (look(f.expression(), false, angle)) {
            EvaluationOptions eval;
            eval.approximation = APPROXIMATION_APPROXIMATE;
            CALCULATOR->startControl(LOOK_LIMIT_MS);
            MathStructure difference(looked);
            difference.calculateSubtract(result, eval);
            MathStructure part(difference);
            if (!result.isZero()) {
                part.calculateDivide(result, eval);
            }
            same = !CALCULATOR->aborted() && (difference.isZero() || (part.isNumber() && std::abs(part.number().floatValue()) < 1e-9));
            CALCULATOR->stopControl();
        }
        CALCULATOR->clearMessages();
        if (same) {
            out.keys = f;
            out.keysInDegrees = reading.degreesInAngle;
        }
    }

    /// What the memories hold: expressions that give it back, and TeX.
    std::map<std::string, Memory> memories(Style style) {
        PrintOptions all;
        all.number_fraction_format = FRACTION_FRACTIONAL;
        all.use_unicode_signs = UNICODE_SIGNS_OFF;
        all.short_multiplication = false;
        all.interval_display = INTERVAL_DISPLAY_SIGNIFICANT_DIGITS;
        all.use_unit_prefixes = false;
        std::map<std::string, Memory> out;
        for (const auto& [name, v]: variables) {
            if (name == "Ans" || name == "PreAns" ? !hasAnswer : !assigned.contains(name)) {
                continue;
            }
            const bool plusMinus = uncertain.contains(name);
            all.interval_display = plusMinus ? INTERVAL_DISPLAY_PLUSMINUS : INTERVAL_DISPLAY_SIGNIFICANT_DIGITS;
            style.print.interval_display = all.interval_display;
            MathStructure m(v->get());
            m.format(all);
            Memory memory{m.print(all), {}, {}};
            MathStructure shown(v->get());
            CALCULATOR->setPrecision(SHOWN_DIGITS);
            PrintOptions& print = style.print;
            int parts = 0;
            print.number_fraction_format = worthShowing(shown, parts) ? FRACTION_FRACTIONAL : FRACTION_DECIMAL;
            if (print.number_fraction_format == FRACTION_FRACTIONAL) {
                rootsOutOfDenominators(shown);
            }
            shown.format(print);
            style.typst = false;
            memory.tex = texOf(shown, style);
            style.typst = true;
            memory.typst = texOf(shown, style);
            PrintOptions typed = print;
            typed.use_unicode_signs = UNICODE_SIGNS_OFF;
            typed.decimalpoint_sign = ".";
            typed.comma_sign = ";";
            typed.number_fraction_format = print.number_fraction_format;
            memory.plain = withoutPadding(shown.print(typed), ".");
            CALCULATOR->setPrecision(WORKING_DIGITS);
            out[name] = memory;
        }
        return out;
    }
};

void Engine::setPlotter(Plotter plotter) { Private::plotter() = std::move(plotter); }

Engine& Engine::instance() {
    static Engine engine;
    return engine;
}

Engine::Engine(): d(std::make_unique<Private>()) {
    d->thread = std::thread([this] { d->run(); });
}

Engine::~Engine() { stop(); }

void Engine::stop() {
    {
        const std::lock_guard lock(d->mutex);
        d->stopping = true;
    }
    d->wake.notify_all();
    if (d->thread.joinable()) {
        d->thread.join();
    }
}

void Engine::names(std::function<void(const std::vector<NameInfo>&)> done) {
    {
        const std::lock_guard lock(d->mutex);
        d->jobs.push_back({.request = {}, .done = nullptr, .reset = false, .restore = {}, .list = std::move(done)});
    }
    d->wake.notify_all();
}

void Engine::calculate(Request request, Done done) {
    {
        const std::lock_guard lock(d->mutex);
        std::erase_if(d->jobs, [&](const Private::Job& j) { return j.done && !j.request.keep && j.session == request.session; });
        d->jobs.push_back({.session = request.session, .request = std::move(request), .done = std::move(done), .reset = false, .restore = {}});
    }
    d->wake.notify_all();
}

Result Engine::calculateNow(const Request& request) {
    std::promise<Result> promise;
    auto result = promise.get_future();
    Request kept = request;
    calculate(std::move(kept), [&promise](const Result& r) { promise.set_value(r); });
    return result.get();
}

std::optional<Result> Engine::calculateWithin(const Request& request, int ms) {
    const auto promise = std::make_shared<std::promise<Result>>();  // (it may come when nobody waits any more)
    auto result = promise->get_future();
    calculate(request, [promise](const Result& r) { promise->set_value(r); });
    return result.wait_for(std::chrono::milliseconds(std::max(0, ms))) == std::future_status::ready ? std::optional(result.get()) : std::nullopt;
}

int Engine::newSession() {
    const std::lock_guard lock(d->mutex);
    return ++d->sessions;
}

void Engine::close(int session) {
    {
        const std::lock_guard lock(d->mutex);
        std::erase_if(d->jobs, [&](const Private::Job& j) { return j.done && !j.request.keep && j.session == session; });
        d->jobs.push_back({.session = session, .request = {}, .done = {}, .restore = {}, .close = session != 0});
    }
    d->wake.notify_all();
}

void Engine::mark(int session, int number) {
    {
        const std::lock_guard lock(d->mutex);
        d->jobs.push_back({.session = session, .request = {}, .done = {}, .restore = {}, .other = [session, number](Private& p) { p.marks[session].insert_or_assign(number, p.keptNow()); }});
    }
    d->wake.notify_all();
}

void Engine::goBack(int session, int number) {
    {
        const std::lock_guard lock(d->mutex);
        d->jobs.push_back({.session = session, .request = {}, .done = {}, .restore = {}, .other = [session, number](Private& p) { p.become(p.marks[session][number]); }});
    }
    d->wake.notify_all();
}

void Engine::copy(int from, int number, int to, Done done) {
    {
        const std::lock_guard lock(d->mutex);
        d->jobs.push_back({.session = to, .request = {}, .done = {}, .restore = {}, .other = [from, number, done = std::move(done)](Private& p) {
            p.become(p.marks[from][number]);
            Result out;
            const Private::DrawnNames names = p.drawnNames();
            p.tellState(out, Private::proStyle(names, ".", false));
            out.ok = true;
            done(out);
        }});
    }
    d->wake.notify_all();
}

std::map<std::string, std::vector<std::vector<double>>> Engine::numbers(int session, int number) {
    using Numbers = std::map<std::string, std::vector<std::vector<double>>>;
    std::promise<Numbers> promise;
    auto result = promise.get_future();
    {
        const std::lock_guard lock(d->mutex);
        d->jobs.push_back({.session = session, .request = {}, .done = {}, .restore = {}, .other = [&promise, session, number](Private& p) {
            Numbers out;
            for (const auto& [name, value]: p.marks[session][number].values) {
                if (auto n = Private::plainNumbers(value); !n.empty()) {
                    out[name] = std::move(n);
                }
            }
            promise.set_value(std::move(out));
        }});
    }
    d->wake.notify_all();
    return result.get();
}

void Engine::reset(int session) {
    {
        const std::lock_guard lock(d->mutex);
        d->jobs.push_back({.session = session, .request = {}, .done = {}, .reset = true, .restore = {}});  // (after what was asked for before)
    }
    d->wake.notify_all();
}

void Engine::restore(std::map<std::string, std::string> memories, std::map<std::string, OwnFunction> functions, int session) {
    {
        const std::lock_guard lock(d->mutex);
        d->jobs.push_back({.session = session, .request = {}, .done = {}, .reset = false, .restore = std::move(memories), .functions = std::move(functions)});
    }
    d->wake.notify_all();
}

}  // namespace xqt::calc
