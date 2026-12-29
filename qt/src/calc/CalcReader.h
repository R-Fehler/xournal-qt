/*
 * xournal-qt: reads formulas pasted into the calculator (qt/docs/features/calculator.md, "Pasting"): LaTeX, Typst, and
 * expressions as Qalculate, a spreadsheet or a web page has them. All that the calculator writes for these it can read
 * again. What it does not know it names, and leaves that line out: nothing is guessed.
 *
 * Qt-free.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <functional>
#include <set>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "CalcFormula.h"

namespace xqt::calc {

struct Reading {
    enum class Problem {
        Unknown,      ///< a word or sign that is none of the calculator's
        Unsupported,  ///< known, but it cannot be calculated here (a matrix)
        Incomplete,   ///< a bracket, a limit or a value is missing
        Number,       ///< which is the decimal sign? (1.234,5), or two numbers beside each other
        TooLong,
    };
    struct Issue {
        Problem problem;
        std::string what;  ///< the piece of the text
    };
    /// The formulas, in their order: with a = when it is for a letter (`F = …`) or an equation, without results.
    std::vector<Formula> formulas;
    std::vector<Issue> issues;
    bool degreesInAngle = false;  ///< sin 30°: meant in degrees
    bool piInAngle = false;       ///< sin(π/4): likely meant in radians
};

/// What a text may use besides the calculator's own names.
struct Known {
    Known() = default;
    template<class F, class = std::enable_if_t<std::is_invocable_r_v<bool, F, const std::string&>>>
    Known(F unit, std::set<std::string> functions = {}): unit(std::move(unit)), functions(std::move(functions)) {}
    std::function<bool(const std::string&)> unit;  ///< whether the engine knows a unit that is none of the calculator's own
    std::set<std::string> functions;               ///< the names of the user's functions
};
Reading readFormulas(std::string_view text, const Known& known);

}  // namespace xqt::calc
