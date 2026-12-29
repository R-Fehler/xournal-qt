#include "CalcEngine.h"

#include <algorithm>
#include <condition_variable>
#include <deque>
#include <future>
#include <map>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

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
    if (style.decimal == ",") {
        s = replaced(std::move(s), ".", "{,}");
    }
    if (exponent.empty()) {
        return s;
    }
    return (s == "1" ? "" : s == "-1" ? "-" : s + "\\times ") + "10^{" + exponent + "}";
}

std::string texOf(const MathStructure& m, const Style& style);

bool isHalf(const MathStructure& m) {
    return m.isNumber() ? m.number().equals(Number(1, 2)) :
                          m.type() == STRUCT_DIVISION && m[0].isOne() && m[1].isNumber() && m[1].number().equals(Number(2, 1));
}

std::string inBrackets(const MathStructure& m, const Style& style) {
    const std::string t = texOf(m, style);
    return m.isAddition() || m.type() == STRUCT_NEGATE || (m.isNumber() && m.number().isNegative()) ?
                   "\\left(" + t + "\\right)" :
                   t;
}

std::string escaped(const std::string& name) {
    std::string out;
    for (const char c: name) {
        out += c == '_' || c == '%' || c == '#' || c == '&' || c == '$' ? std::string("\\") + c : std::string(1, c);
    }
    return out;
}

/// A result, formatted for display (MathStructure::format), as TeX.
std::string texOf(const MathStructure& m, const Style& style) {
    switch (m.type()) {
        case STRUCT_NUMBER: {
            const Number& n = m.number();
            if (n.isRational() && !n.isInteger() && style.print.number_fraction_format == FRACTION_FRACTIONAL) {
                Number top = n.numerator();
                const bool negative = top.isNegative();
                if (negative) {
                    top.negate();
                }
                return (negative ? "-" : "") + ("\\frac{" + top.print(style.print) + "}{") +
                       n.denominator().print(style.print) + "}";
            }
            if (n.hasImaginaryPart()) {
                std::string out = n.hasRealPart() ? numberTex(n.realPart().print(style.print), style) : "";
                Number im = n.imaginaryPart();
                const bool negative = im.isNegative();
                if (negative) {
                    im.negate();
                }
                out += negative ? "-" : out.empty() ? "" : "+";
                return out + (im.isOne() ? "" : numberTex(im.print(style.print), style)) + "\\mathrm{i}";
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
                const bool number = m[i].isNumber();
                out += i == 0 ? "" : unit ? "\\," : number ? "\\times " : "";
                out += inBrackets(m[i], style);
            }
            return out;
        }
        case STRUCT_DIVISION: return "\\frac{" + texOf(m[0], style) + "}{" + texOf(m[1], style) + "}";
        case STRUCT_INVERSE: return "\\frac{1}{" + texOf(m[0], style) + "}";
        case STRUCT_POWER:
            if (isHalf(m[1])) {
                return "\\sqrt{" + texOf(m[0], style) + "}";
            }
            return "{" + inBrackets(m[0], style) + "}^{" + texOf(m[1], style) + "}";
        case STRUCT_UNIT: {
            const std::string prefix = m.prefix() ? m.prefix()->preferredDisplayName(true, true).name : "";
            const std::string name = m.unit()->preferredDisplayName(true, true, m.isPlural()).name;
            return "\\mathrm{" + escaped(prefix + name) + "}";
        }
        case STRUCT_VARIABLE:
            if (m.variable() == CALCULATOR->getVariableById(VARIABLE_ID_PI)) {
                return "\\pi ";
            }
            if (m.variable() == CALCULATOR->getVariableById(VARIABLE_ID_E)) {
                return "e";
            }
            return "\\mathrm{" + escaped(m.variable()->preferredDisplayName(true, true).name) + "}";
        case STRUCT_SYMBOLIC: return "\\mathrm{" + escaped(m.symbol()) + "}";
        case STRUCT_FUNCTION: {
            if (m.function()->id() == FUNCTION_ID_SQRT && m.size() == 1) {
                return "\\sqrt{" + texOf(m[0], style) + "}";
            }
            if ((m.function()->id() == FUNCTION_ID_CBRT && m.size() == 1) ||
                (m.function()->id() == FUNCTION_ID_ROOT && m.size() == 2)) {
                return "\\sqrt[" + (m.size() == 2 ? texOf(m[1], style) : std::string("3")) + "]{" + texOf(m[0], style) + "}";
            }
            std::string out = "\\operatorname{" + escaped(m.function()->preferredDisplayName(true, true).name) + "}\\left(";
            for (size_t i = 0; i < m.size(); ++i) {
                out += (i ? ";\\," : "") + texOf(m[i], style);
            }
            return out + "\\right)";
        }
        case STRUCT_COMPARISON: {
            const char* sign = m.comparisonType() == COMPARISON_EQUALS         ? "=" :
                               m.comparisonType() == COMPARISON_NOT_EQUALS     ? "\\neq " :
                               m.comparisonType() == COMPARISON_LESS           ? "<" :
                               m.comparisonType() == COMPARISON_GREATER        ? ">" :
                               m.comparisonType() == COMPARISON_EQUALS_LESS    ? "\\leq " :
                                                                                 "\\geq ";
            return texOf(m[0], style) + sign + texOf(m[1], style);
        }
        case STRUCT_VECTOR:
        case STRUCT_LOGICAL_OR: {
            std::string out;
            for (size_t i = 0; i < m.size(); ++i) {
                out += (i ? ";\\;" : "") + texOf(m[i], style);
            }
            return out;
        }
        default: return "\\text{" + escaped(m.print(style.print)) + "}";
    }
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
    };
    std::mutex mutex;
    std::condition_variable wake;
    std::deque<Job> jobs;
    bool stopping = false;
    bool resetting = false;
    std::thread thread;

    // The engine's thread only
    std::map<std::string, KnownVariable*> variables;

    void run() {
        std::unique_lock lock(mutex);
        while (true) {
            wake.wait(lock, [this] { return stopping || resetting || !jobs.empty(); });
            if (stopping) {
                return;
            }
            const bool reset = std::exchange(resetting, false);
            std::optional<Job> job;
            if (!jobs.empty()) {
                job = std::move(jobs.front());
                jobs.pop_front();
            }
            lock.unlock();
            start();
            if (reset) {
                for (auto& [name, v]: variables) {
                    v->set(MathStructure(0, 1, 0));
                }
            }
            if (job) {
                job->done(calculate(job->request));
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
        for (const char* name: {"Ans", "PreAns", "A", "B", "C", "D", "E", "F", "X", "Y", "M"}) {
            auto* v = new KnownVariable("", std::string("xqt") + name, MathStructure(0, 1, 0));
            variables[name] = static_cast<KnownVariable*>(CALCULATOR->addVariable(v));
        }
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

    Result calculate(const Request& r) {
        Result out;
        const int limit = r.keep ? LIMIT_MS : LOOK_LIMIT_MS;
        EvaluationOptions eval;
        eval.parse_options.unknowns_enabled = false;
        eval.parse_options.angle_unit = r.angle == Angle::Degrees ? ANGLE_UNIT_DEGREES :
                                        r.angle == Angle::Radians ? ANGLE_UNIT_RADIANS :
                                                                    ANGLE_UNIT_GRADIANS;
        std::string expression = r.expression;
        if (r.solve) {
            // (`x` is the variable of an equation as of an integral, not the memory X)
            expression = replaced(std::move(expression), "xqtX", "x");
            if (expression.find('=') == std::string::npos) {
                expression += "=0";
            }
            expression = "solve(" + expression + ";x)";
        }
        CALCULATOR->clearMessages();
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
        if (!within(exact)) {
            exact.setUndefined();  // (then only the decimal is shown)
        }
        messages();
        MathStructure decimal;
        eval.approximation = APPROXIMATION_APPROXIMATE;
        const bool inTime = within(decimal);
        const std::string error = messages();
        if (!inTime) {
            out.timeout = true;
            return out;
        }
        if (!error.empty() || decimal.isUndefined() || decimal.containsFunctionId(FUNCTION_ID_SOLVE) ||
            dividesByZero(decimal) || (decimal.isNumber() && decimal.number().isInfinite())) {
            out.error = error.empty() ? "undefined" : error;
            return out;
        }
        out.error.clear();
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
        const auto text = [&](const MathStructure& m) {
            PrintOptions plain = style.print;
            plain.decimalpoint_sign = r.decimal;
            return withoutZeros(replaced(m.print(plain), "−", "-"));
        };
        int parts = 0;
        if (worthShowing(exact, parts) && !(exact.isNumber() && exact.number().isInteger())) {
            MathStructure shown(exact);
            style.print.number_fraction_format = FRACTION_FRACTIONAL;
            shown.format(style.print);
            out.exactTex = texOf(shown, style);
            out.exactText = text(shown);
        }
        style.print.number_fraction_format = FRACTION_DECIMAL;
        MathStructure shown(decimal);
        shown.format(style.print);
        out.decimalTex = texOf(shown, style);
        out.decimalText = text(shown);
        if (out.exactTex == out.decimalTex) {
            out.exactTex.clear();
            out.exactText.clear();
        }
        if (r.solve) {
            (out.exactTex.empty() ? out.decimalTex : out.exactTex).insert(0, "x=");
            if (!out.exactTex.empty()) {
                out.decimalTex.insert(0, "x=");
            }
        }
        CALCULATOR->setPrecision(WORKING_DIGITS);
        CALCULATOR->stopControl();
        CALCULATOR->clearMessages();

        if (r.keep && !r.solve) {
            parts = 0;
            const MathStructure& kept = worthShowing(exact, parts) || (exact.isNumber() && !exact.isApproximate()) ? exact : decimal;
            if (r.addToMemory != 0) {
                MathStructure sum(variables["M"]->get());
                MathStructure more(kept);
                if (r.addToMemory < 0) {
                    more.calculateNegate(eval);
                }
                sum.calculateAdd(more, eval);
                variables["M"]->set(sum);
            }
            variables["PreAns"]->set(MathStructure(variables["Ans"]->get()));
            variables["Ans"]->set(kept);
            if (const auto v = variables.find(r.store); v != variables.end()) {
                v->second->set(kept);
            }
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
        std::erase_if(d->jobs, [](const Private::Job& j) { return !j.request.keep; });
        d->jobs.push_back({std::move(request), std::move(done)});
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
        d->resetting = true;
    }
    d->wake.notify_all();
}

}  // namespace xqt::calc
