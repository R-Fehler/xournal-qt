/*
 * xournal-qt: the calculator's engine: libqalculate behind a plain interface (the only files that include it).
 *
 * libqalculate has one calculator per process with global state, so there is one engine, with one thread of its own that
 * alone touches it; it is made with the first calculation. A calculation has a time limit.
 *
 * Qt-free.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <functional>
#include <memory>
#include <string>

namespace xqt::calc {

enum class Angle { Degrees, Radians, Gradians };

struct Request {
    std::string expression;  ///< Formula::expression()
    Angle angle = Angle::Degrees;
    bool engineering = false;    ///< decimals with exponents in steps of three
    std::string decimal = ".";   ///< the decimal sign of the result
    std::string store;           ///< also keep the result in this variable ("A"…"F", "X", "Y", "M")
    int addToMemory = 0;         ///< 1: M+, -1: M−
    bool keep = true;            ///< it becomes Ans (false: a look at the result while typing)
    bool solve = false;          ///< the values of x for which the equation (or the expression = 0) holds
};

struct Result {
    bool ok = false;
    std::string error;        ///< why not (for a developer: the panel says it in its own words)
    bool timeout = false;
    std::string exactTex;     ///< a fraction, roots, multiples of π; empty when there is none worth showing
    std::string decimalTex;
    std::string exactText;    ///< as plain text (to be copied)
    std::string decimalText;
};

class Engine {
public:
    static Engine& instance();
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    using Done = std::function<void(const Result&)>;
    /// Calculates on the engine's thread; `done` is called there. A look (`keep` false) that still waits is dropped
    /// (its `done` never called) when anything newer is asked.
    void calculate(Request request, Done done);
    /// The same, waiting for it.
    Result calculateNow(const Request& request);
    /// Ans, PreAns and the variables back to 0.
    void reset();

    static constexpr int LIMIT_MS = 4000;
    static constexpr int LOOK_LIMIT_MS = 400;

private:
    Engine();
    struct Private;
    std::unique_ptr<Private> d;
};

}  // namespace xqt::calc
