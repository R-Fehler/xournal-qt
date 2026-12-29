#include "CalcEngine.h"
#include "CalcIntegral.h"

#include <algorithm>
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

/// How a result is written.
struct Style {
    PrintOptions print;
    std::string decimal;
    bool typst = false;  ///< Typst's math, else TeX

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
};

std::string replaced(std::string s, const std::string& what, const std::string& with) {
    for (size_t at = 0; (at = s.find(what, at)) != std::string::npos; at += with.size()) {
        s.replace(at, what.size(), with);
    }
    return s;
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
    s = withoutZeros(replaced(std::move(s), "−", "-"));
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

bool isHalf(const MathStructure& m) {
    return m.isNumber() ? m.number().equals(Number(1, 2)) :
                          m.type() == STRUCT_DIVISION && m[0].isOne() && m[1].isNumber() && m[1].number().equals(Number(2, 1));
}

std::string inBrackets(const MathStructure& m, const Style& style) {
    const std::string t = texOf(m, style);
    return m.isAddition() || m.type() == STRUCT_NEGATE || (m.isNumber() && m.number().isNegative()) ? style.brackets(t) : t;
}

std::string Style::name(const std::string& n) const {
    std::string out;
    for (const char c: n) {
        const bool special = typst ? c == '"' || c == '\\' : c == '_' || c == '%' || c == '#' || c == '&' || c == '$';
        out += special ? std::string("\\") + c : std::string(1, c);
    }
    return typst ? "\"" + out + "\"" : "\\mathrm{" + out + "}";
}

/// A result, formatted for display (MathStructure::format), as TeX or for Typst.
std::string texOf(const MathStructure& m, const Style& style) {
    const std::string space = style.typst ? " " : "";
    switch (m.type()) {
        case STRUCT_NUMBER: {
            const Number& n = m.number();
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
            return numberTex(n.print(style.print), style);
        }
        case STRUCT_NEGATE: return "-" + inBrackets(m[0], style);
        case STRUCT_ADDITION: {
            std::string out;
            for (size_t i = 0; i < m.size(); ++i) {
                const std::string t = texOf(m[i], style);
                out += (i > 0 && !t.starts_with("-") ? "+" : "") + t;
            }
            return out;
        }
        case STRUCT_MULTIPLICATION: {
            std::string out;
            for (size_t i = 0; i < m.size(); ++i) {
                const bool unit = m[i].containsType(STRUCT_UNIT, true) == 1;
                out += i == 0 ? "" : unit ? style.thin() : m[i].isNumber() ? style.times() : space;
                out += inBrackets(m[i], style);
            }
            return out;
        }
        case STRUCT_DIVISION: return style.fraction(texOf(m[0], style), texOf(m[1], style));
        case STRUCT_INVERSE: return style.fraction("1", texOf(m[0], style));
        case STRUCT_POWER:
            return isHalf(m[1]) ? style.root(texOf(m[0], style)) : style.power(inBrackets(m[0], style), texOf(m[1], style));
        case STRUCT_UNIT:
            return style.name((m.prefix() ? m.prefix()->preferredDisplayName(true, true).name : "") +
                              m.unit()->preferredDisplayName(true, true, m.isPlural()).name);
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
            return style.name(m.variable()->preferredDisplayName(true, true).name);
        case STRUCT_SYMBOLIC: return style.name(m.symbol());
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
            return style.name(m.print(style.print));
        case STRUCT_VECTOR:
        case STRUCT_LOGICAL_OR: {
            std::string out;
            for (size_t i = 0; i < m.size(); ++i) {
                out += (i ? style.typst ? "; " : ";\\;" : "") + texOf(m[i], style);
            }
            return out;
        }
        case STRUCT_COMPARISON:
            if (m.comparisonType() == COMPARISON_EQUALS) {
                return texOf(m[0], style) + "=" + texOf(m[1], style);
            }
            [[fallthrough]];
        default: return style.name(m.print(style.print));
    }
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
            out += takes ? word + "(" + in + "*pi/" + half + ")" : "(" + word + in + "*" + half + "/pi)";
            i = close;
        } else {
            out += word;
            i = end;
        }
    }
    return out;
}

/// The integrals in an expression that stand for a value of their own (not those inside another function of x)
std::vector<std::string> integralsIn(const std::string& s) {
    std::vector<std::string> found;
    for (size_t i = 0; i < s.size();) {
        const size_t end = wordEnd(s, i);
        const std::string word = s.substr(i, end - i);
        if (end < s.size() && s[end] == '(' && (word == "integrate" || word == "sum" || word == "product" || word == "diff")) {
            const size_t close = bracketEnd(s, end);
            if (word == "integrate") {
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

}  // namespace

struct Engine::Private {
    struct Job {
        Request request;
        Done done;
        bool reset = false;                          ///< no calculation: clears the memories
        std::map<std::string, std::string> restore;  ///< none either: fills them
    };
    std::mutex mutex;
    std::condition_variable wake;
    std::deque<Job> jobs;
    bool stopping = false;
    std::thread thread;

    // The engine's thread only
    std::map<std::string, KnownVariable*> variables;
    std::set<std::string> assigned;  ///< those with a value of the user's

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
            if (job.reset) {
                for (auto& [name, v]: variables) {
                    v->set(MathStructure(0, 1, 0));
                }
                assigned.clear();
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
                    }
                }
            }
            if (job.done) {
                job.done(calculate(job.request));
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
        for (const char* name: {"Ans", "PreAns", "M"}) {
            variable(name);
        }
    }

    /// The memory of this name, made when it is new (nullptr: that is none). For the engine they have numbers: its names
    /// do not tell a from A.
    KnownVariable* variable(const std::string& name) {
        if (const auto v = variables.find(name); v != variables.end()) {
            return v->second;
        }
        if (name.empty() || name.size() > 32 || variables.size() >= 1000 || !std::isalpha(static_cast<unsigned char>(name[0]))) {
            return nullptr;
        }
        auto* v = new KnownVariable("", "xqtvar" + std::to_string(1000 + variables.size()), MathStructure(0, 1, 0));
        return variables[name] = static_cast<KnownVariable*>(CALCULATOR->addVariable(v));
    }

    /// The words xqtNAME as what the engine calls them (`solve`: xqtX as the unknown x).
    std::string named(const std::string& in, bool solve) {
        std::string out;
        const auto letter = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; };
        for (size_t i = 0; i < in.size();) {
            if (!letter(in[i])) {
                out += in[i++];
                continue;
            }
            size_t end = i;
            while (end < in.size() && letter(in[end])) {
                ++end;
            }
            const std::string word = in.substr(i, end - i);
            KnownVariable* v = word.starts_with("xqt") && !(solve && word == "xqtX") ? variable(word.substr(3)) : nullptr;
            out += v ? v->referenceName() : solve && word == "xqtX" ? "x" : word;
            i = end;
        }
        return out;
    }

    static std::string messages() {
        std::string out;
        for (; CALCULATOR->message(); CALCULATOR->nextMessage()) {
            if (CALCULATOR->message()->type() == MESSAGE_ERROR) {
                out += (out.empty() ? "" : "\n") + CALCULATOR->message()->message();
            }
        }
        return out;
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
                if (const auto far = wide(m); far && std::isfinite(far->value())) {
                    return far->value();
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
        std::string expression = named(r.expression, r.solve);
        if (r.solve) {
            if (expression.find('=') == std::string::npos) {
                expression += "=0";
            }
            expression = "solve(" + expression + ";x)";
        }
        if (r.angle != Angle::Radians && mentions(expression, "integrate")) {
            expression = inRadians(expression, r.angle == Angle::Degrees ? "180" : "200");
            eval.parse_options.angle_unit = ANGLE_UNIT_RADIANS;
        }
        CALCULATOR->clearMessages();
        // Each integral has to have a value: two that have none could cancel out
        bool byNumbers = false;
        for (const std::string& one: integralsIn(expression)) {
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
        if (byNumbers || !within(exact)) {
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
        out.ok = true;

        CALCULATOR->startControl(limit);
        CALCULATOR->setPrecision(SHOWN_DIGITS);
        Style style;
        style.decimal = r.decimal;
        style.print.interval_display = INTERVAL_DISPLAY_SIGNIFICANT_DIGITS;
        style.print.min_exp = r.engineering ? -3 : SHOWN_DIGITS;
        style.print.use_unicode_signs = UNICODE_SIGNS_ON;
        style.print.use_denominator_prefix = false;
        style.print.division_sign = DIVISION_SIGN_SLASH;
        style.print.multiplication_sign = MULTIPLICATION_SIGN_X;
        const auto written = [&](MathStructure m) {
            m.format(style.print);
            Form f;
            style.typst = false;
            f.tex = texOf(m, style);
            style.typst = true;
            f.typst = texOf(m, style);
            PrintOptions plain = style.print;
            plain.decimalpoint_sign = r.decimal;
            for (size_t i = 0; i < (m.isVector() ? m.size() : 1); ++i) {
                const std::string one = (m.isVector() ? m[i] : m).print(plain);
                f.text += (i ? "; " : "") + withoutZeros(replaced(one, "−", "-"));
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
            PrintOptions plain;
            plain.interval_display = INTERVAL_DISPLAY_SIGNIFICANT_DIGITS;
            Number shown;
            shown.set(replaced(exact.number().print(plain), "−", "-"));
            out.decimal.rounded = !shown.equals(exact.number());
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
            out.decimal.rounded = byNumbers || (!(exact.isNumber() && exact.number().isInteger()) && decimal.isApproximate());
        }
        if (!r.solve && decimal.isNumber() && decimal.number().isReal() && std::abs(decimal.number().floatValue()) < 1e9) {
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
            }
            if (!r.onlyStore) {
                variables["PreAns"]->set(MathStructure(variables["Ans"]->get()));
                variables["Ans"]->set(kept);
            }
            if (KnownVariable* v = r.store.empty() ? nullptr : variable(r.store)) {
                v->set(kept);
                assigned.insert(r.store);
            }
        }
        if (r.keep) {
            out.memories = memories(style);
        }
        return out;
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
            if (name != "Ans" && name != "PreAns" && !assigned.contains(name)) {
                continue;
            }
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
            CALCULATOR->setPrecision(WORKING_DIGITS);
            out[name] = memory;
        }
        return out;
    }
};

Engine& Engine::instance() {
    static Engine engine;
    return engine;
}

Engine::Engine(): d(std::make_unique<Private>()) {
    d->thread = std::thread([this] { d->run(); });
}

Engine::~Engine() {
    {
        const std::lock_guard lock(d->mutex);
        d->stopping = true;
    }
    d->wake.notify_all();
    d->thread.join();
}

void Engine::calculate(Request request, Done done) {
    {
        const std::lock_guard lock(d->mutex);
        std::erase_if(d->jobs, [](const Private::Job& j) { return j.done && !j.request.keep; });
        d->jobs.push_back({.request = std::move(request), .done = std::move(done), .reset = false, .restore = {}});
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

void Engine::reset() {
    {
        const std::lock_guard lock(d->mutex);
        d->jobs.push_back({.request = {}, .done = {}, .reset = true, .restore = {}});  // (after what was asked for before)
    }
    d->wake.notify_all();
}

void Engine::restore(std::map<std::string, std::string> memories) {
    {
        const std::lock_guard lock(d->mutex);
        d->jobs.push_back({.request = {}, .done = {}, .reset = false, .restore = std::move(memories)});
    }
    d->wake.notify_all();
}

}  // namespace xqt::calc
