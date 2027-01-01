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
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "CalcFormula.h"

namespace xqt::calc {

enum class Angle { Degrees, Radians, Gradians };

struct Request {
    int session = 0;         ///< whose letters, functions and Ans (Engine::newSession)
    std::string expression;  ///< Formula::expression()
    Angle angle = Angle::Degrees;
    bool engineering = false;    ///< decimals with exponents in steps of three
    std::string decimal = ".";   ///< the decimal sign of the result
    std::string store;           ///< also keep the result in this memory (a letter's name; in expressions xqtNAME)
    bool onlyStore = false;      ///< …and not as Ans (a value asked for by CALC)
    int addToMemory = 0;         ///< 1: M+, -1: M−
    bool keep = true;            ///< it becomes Ans (false: a look at the result while typing)
    bool pro = false;            ///< the engine's own syntax, as typed (Pro): in radians, unknowns stay letters, `name := value`
    bool cell = false;           ///< with `pro`: a line of a cell in a document (CalcCell.h): names may be words, one without a value is an error
    int decimals = -1;           ///< the result is shown with so many decimals, below 1 with as many digits that count (-1: ten digits); what is kept is exact
    std::vector<std::string> forget;  ///< no calculation (Pro): these values and functions of the user's are gone
    bool solve = false;          ///< the values of x for which the equation (or the expression = 0) holds
};

/// A result written one way: as TeX, for Typst's math and as plain text.
struct Form {
    std::string tex;
    std::string typst;
    std::string text;
    bool rounded = false;  ///< not the exact value
    [[nodiscard]] bool empty() const { return tex.empty(); }
};

/// What a memory holds, as an expression (to keep it over a restart) and to be shown.
struct Memory {
    std::string expression;
    std::string tex;
    std::string typst;
    std::string plain;  ///< to be read and typed: 12 kN
};

/// A function of the user's: f(x) := x^2 + a (Pro). The definition as typed; a call puts it in its place.
struct OwnFunction {
    std::vector<std::string> parameters;
    std::string body;
    std::string decimal = ".";      ///< the decimal sign it was typed with
    std::vector<std::string> uses;  ///< the letters ("a") and own functions ("g(") it needs
    Form shown;                     ///< f(x) = x² + a
    std::string marked = {};        ///< of a cell: the body with its units marked (withUnitMarks; "": it has no marks)
};

struct Result {
    enum class Problem { None, NoResult, Complex, Timeout };
    bool ok = false;
    Problem problem = Problem::None;
    std::string error;  ///< the engine's words (for a developer: the panel says it in its own)
    Form exact;         ///< a fraction, roots, multiples of π; empty when there is none worth showing
    Form decimal;
    Form mixed;    ///< 1 3/4 (a fraction beyond 1)
    Form degrees;  ///< 2° 30′ 15″ (a real number)
    Form factors;  ///< 2² × 3 (a whole number from 2)
    Form understood;  ///< what was calculated (Pro)
    bool constantIsZero = false;  ///< of an integral in a function: it was taken as 0, as nothing says what it is
    std::vector<std::string> unitsNotValues;  ///< names in a cell's line that were read as units, though there are values of that name
    bool given = false;      ///< it is only a number with its unit: there was nothing to calculate (Pro)
    bool statement = false;  ///< the result says something by itself: x = 3 (Pro)
    std::optional<Formula> keys;  ///< a line of Pro as a formula of the keys, when it is one and gives the same there
    bool keysInDegrees = false;   ///< …with its angles in degrees (else in radians)
    std::string plot;             ///< plot(…) in a cell: the picture (what the plotter made), and nothing else of the above
    bool told = false;            ///< the two below are filled (not for a look)
    std::map<std::string, Memory> memories;        ///< every one with a value after this calculation: Ans, PreAns, A…
    std::map<std::string, OwnFunction> functions;  ///< …and every function of the user's
};

/// A function, constant or unit of the engine, for the lists and suggestions of Pro.
struct NameInfo {
    enum class Kind { Function, Constant, Unit };
    Kind kind = Kind::Function;
    bool common = true;   ///< not one of the many rare units and constants
    std::string name;     ///< as it is written
    std::vector<std::string> others;  ///< its other names
    std::string title;
    std::string category;
    struct Argument {
        std::string name;
        std::string what;    ///< "an integer >= 1" ("": anything)
        std::string preset;  ///< what it is when it is left out ("": not said)
        bool optional = false;
    };
    std::string arguments;  ///< "Function; [Lower limit]; [Upper limit]"; what a constant or unit is worth ("0.3048 m")
    std::string about;
    std::vector<Argument> list = {};  ///< of a function
    bool more = false;           ///< …and more of the last one
};

/// What plot(…) in a cell draws, in the units that are shown: functions or lists of numbers
struct PlotAsk {
    struct Curve {
        std::function<double(double)> f;  ///< not a number where it has no value (null: it is x and y)
        std::vector<double> x, y;
        std::string label;
    };
    std::vector<Curve> curves;
    double from = -10, to = 10;  ///< of the functions
    std::string xName, yName;
};
/// Draws it ("": it cannot be, `error` says why). Called on the engine's thread.
using Plotter = std::function<std::string(const PlotAsk& ask, std::string& error)>;

class Engine {
public:
    static Engine& instance();
    /// Who draws; before anything is calculated. Without one, plot(…) is an error.
    static void setPlotter(Plotter plotter);
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    using Done = std::function<void(const Result&)>;
    /// Calculates on the engine's thread; `done` is called there. A look (`keep` false) that still waits is dropped
    /// (its `done` never called) when anything newer is asked in its session.
    void calculate(Request request, Done done);
    /// The same, waiting for it.
    Result calculateNow(const Request& request);
    /// …but no longer than this (nullopt: it goes on, and its result is dropped)
    std::optional<Result> calculateWithin(const Request& request, int ms);
    /// All functions, constants and units Pro offers, by their names; `done` is called on the engine's thread.
    void names(std::function<void(const std::vector<NameInfo>&)> done);
    /// Ends the thread, after what it is calculating; nothing is calculated from then on. For the end of the app: tables its thread made
    /// on first use are gone before a static engine is.
    void stop();
    /// Letters, functions and Ans of their own, beside those of every other session. 0 is always there.
    int newSession();
    /// Keeps what a session has now under this number (of its own; one that is there is replaced). For what is calculated from top to
    /// bottom and again from somewhere in it.
    void mark(int session, int number);
    /// …and makes it so again. A number that was never kept: nothing in it.
    void goBack(int session, int number);
    /// What session `from` had at a mark, for `to`: all it had before is gone; `done` (on the engine's thread) has it as its memories
    /// and functions
    void copy(int from, int number, int to, Done done);
    /// The values a session had at a mark as plain numbers in SI units: rows of a matrix or vector (a number: one row with one). What has
    /// no such number is left out. Waits for it.
    std::map<std::string, std::vector<std::vector<double>>> numbers(int session, int number);
    /// Forgets a session.
    void close(int session);
    /// Ans, PreAns and the variables back to 0, no functions of the user's.
    void reset(int session = 0);
    /// Sets them from the expressions a Result had (after a restart).
    void restore(std::map<std::string, std::string> memories, std::map<std::string, OwnFunction> functions = {}, int session = 0);

    static constexpr int LIMIT_MS = 4000;
    static constexpr int LOOK_LIMIT_MS = 400;

private:
    Engine();
    struct Private;
    std::unique_ptr<Private> d;
};

}  // namespace xqt::calc
