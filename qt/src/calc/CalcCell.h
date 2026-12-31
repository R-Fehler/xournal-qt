/*
 * xournal-qt: the language of a `calc` cell in Markdown (qt/docs/features/calc-cells.md): the engine's own (as in Pro), one
 * calculation a line, `name = value`. A file has to give the same everywhere and must not calculate with what was not meant, so
 * it is stricter than Pro: a decimal point and `;` in every language, and a name without a value is an error, not a unit.
 *
 * Qt-free, and without libqalculate.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <functional>
#include <set>
#include <string>
#include <vector>

namespace xqt::calc {

struct Result;

/// One calculation of a cell
struct CellLine {
    int line = 0;   ///< its first line in the cell (from 0)
    int lines = 1;  ///< more while a bracket is open
    std::string name;        ///< "sigma", "f(x; y)" ("": it is only calculated)
    std::string expression;  ///< …of what is behind the =
    std::string error;       ///< it cannot be read so: "assign" (a = in the wrong place), "empty" (nothing behind it), "places" (digits(…) without 0 to 10)
};
/// Those of a cell; empty lines and what is behind a # are left out.
std::vector<CellLine> readCell(const std::string& code);
/// The decimals of results, unless a line digits(4) says otherwise
constexpr int DECIMALS = 2;
constexpr int MOST_DECIMALS = 10;
/// digits(4): how many decimals the results below have. -1: not such a line; a wrong number: MOST_DECIMALS + 1
int digitsLine(const CellLine& line);

/// What the words in a line may stand for (utf8 as typed; `name`: with Greek letters by their names)
struct CellNames {
    std::function<bool(const std::string& name)> value;     ///< the document has defined it
    std::function<bool(const std::string& name)> function;  ///< …as a function
    std::function<bool(const std::string& typed)> unit;     ///< "kN", "µm", "°C"
    std::function<bool(const std::string& typed)> engineFunction;
    std::function<bool(const std::string& typed)> constant;  ///< of the engine
};
/// A word of a line that is read as a unit, as it stands where one belongs
struct CellUnit {
    size_t begin = 0, end = 0;  ///< its place in the line
    std::string name;
    bool hides = false;  ///< the document has a value (or the function a parameter) of that name: it is not meant here
};
/// "" when each word in the line has one meaning, else what is wrong: "missing:F" (no value; that includes a unit without a number
/// before it), "unknown:x" (a value, and the unknown of
/// solve(x^2 = 4; x)), "product:load" (a value before a bracket, which
/// is a function too), "chance:rand" (another result each time), "sign:'", "comma", "digits:3" (a number behind another), "bracket"
/// (one without the other), "unfinished". `parameters`: of the function it defines. `units`: gets the words that are units; behind a number
/// or a unit (3 m, m/s^2) that is what a word is, also when the document has a value of that name.
std::string checkCell(const std::string& expression, const CellNames& names, const std::vector<std::string>& parameters = {}, std::vector<CellUnit>* units = nullptr);
/// The line with marks around its units, which the engine reads as they are (`withoutUnitMarks`: as it was)
std::string withUnitMarks(const std::string& expression, const std::vector<CellUnit>& units);
std::string withoutUnitMarks(std::string expression);
constexpr char UNIT_BEGINS = '\x01', UNIT_ENDS = '\x02';

/// Why a value cannot have this name ("": it can): "name" (it is no word), "taken" (to, pi, ans…)
std::string checkCellName(const std::string& name);

/// \sigma_{max}, \mathrm{load}
std::string cellNameTex(const std::string& name);

/// A line with its result, for the lines of an `aligned` block: "\sigma &= \frac{F}{A} = 600\,\mathrm{MPa}". One that failed has the
/// letter that is missing, or a question mark.
std::string cellRow(const CellLine& line, const Result& result);
/// The rows of a cell as Markdown ("": none). Many are several blocks, which pages can be divided between.
std::string cellOutput(const std::vector<std::string>& rows);

/// A line of Pro as one of a cell: "F = 12.5 kN" for "F:=12,5 kN" with a decimal comma, "solve(x^2=4; x)" for an equation. `values`:
/// the names that are values in it. Where a cell would read a unit they get their sign: "3 * m" for "3 m".
std::string cellSource(const std::string& line, const std::string& decimal, const std::set<std::string>& values = {});
/// Whether a formula (as TeX) shows this letter as a value: "3m", not "3\\,\\mathrm{m}"
bool showsValue(const std::string& tex, const std::string& name);
/// The names in a line, in order (not those of its own parameters, nor the one it defines)
std::vector<std::string> namesIn(const std::string& line);

/// Calculations put into a cell
struct CellLines {
    std::vector<std::string> lines;
    std::vector<std::string> along;  ///< what they need and the document has not, as lines: "F = 12 kN"
};

}  // namespace xqt::calc
