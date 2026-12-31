/*
 * xournal-qt: cells in a Markdown text (qt/docs/features/calc-cells.md): code blocks whose language is `calc` or `js`, and the
 * output the app wrote below them. Finds them and says which change of the text puts an output there; what a cell gives is
 * calculated elsewhere.
 *
 * An output is ordinary Markdown between two comments:
 *
 *     <!-- xqt:result 3f2a9c1b07de -->
 *
 *     $$ … $$
 *
 *     <!-- /xqt:result -->
 *
 * The number is a checksum of what is between them. Only when it fits is that the app's own and may be replaced. A user
 * who changed something there, or lost one of the comments, keeps the text as it is.
 *
 * Qt-free.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "MdEditSet.h"
#include "MdFormat.h"

namespace xqt::md::cells {

struct Cell {
    std::string language;  ///< "calc", "js"
    size_t begin = 0;      ///< the start of its first fence's line
    size_t end = 0;        ///< the end of its last fence's line (before its line break)
    size_t codeBegin = 0;  ///< where its lines are: [codeBegin, codeEnd)
    size_t codeEnd = 0;
    std::string code;      ///< its lines as they count (LF; without the indentation of its fence)

    enum class Output {
        None,
        Ours,    ///< as the app wrote it
        Changed  ///< there is one, but not as the app wrote it: never touched
    };
    Output output = Output::None;
    size_t outputBegin = 0;  ///< of an output: the start of its first comment
    size_t outputEnd = 0;    ///< …the end of its last one (before its line break; of a changed one without it: of the first)
    std::string body;        ///< …what is between them (LF)
    std::string ranAs;       ///< …the checksum of the code it is of ("": not said)
    bool ended = false;      ///< …it has both comments
};

/// The cells of a text, in order. Only blocks of the text itself, with both fences: one in a list or a quote is a code block
/// like any other.
std::vector<Cell> find(std::string_view text);
/// Whether find() can find anything (without parsing the text).
bool mayContain(std::string_view text);

/// The line digits(4) of a `calc` cell (calc::digitsLine): how results are written, not what they are
bool isDigitsLine(std::string_view line);
/// The number of the last such line of the `calc` cells up to this one (nullopt: there is none)
std::optional<int> digitsOf(const std::vector<Cell>& cells, size_t index);
/// The change that gives the results from the cell at `place` on so many decimals: another number in the last such line of the
/// `calc` cells up to it, or a new one at the top of the first
std::optional<Replacement> setDigits(std::string_view text, size_t place, int decimals);

/// 12 hexadecimal digits of a text; line breaks of any kind, spaces at the ends of lines and empty lines around it do not count.
std::string checksum(std::string_view text);

/// The change that makes `body` the cell's output ("": it has none). `ranAs`: the checksum of the code it is of, where that is to
/// be known later. Nothing to do, or an output that was changed: no change.
std::optional<Replacement> write(std::string_view text, const Cell& cell, const std::string& body, const std::string& ranAs = {});
/// What the output of a `js` cell is of: the checksum of its code, of the `js` cells before it, and of the `calc` cells above that
/// define a name used in them (write()'s `ranAs`)
std::string sourceSum(const std::vector<Cell>& cells, size_t index);
/// It has an output of the app's that is of other code than it has now
bool outdated(const std::vector<Cell>& cells, size_t index);
/// The links of the pictures an output shows on lines of their own, in order
std::vector<std::string> pictures(const Cell& cell);
/// A changed output becomes ordinary text: the changes that take its comments away. (write() puts a new output above it.)
EditSet release(std::string_view text, const Cell& cell);

/// Where a text begins in a document of pages
struct Spot {
    size_t page = 0;
    double x = 0, y = 0;
};
/// The order in which texts are read: by page, from top to bottom, and those beside each other (their tops within ROW points) from left
/// to right. Gives their places in `spots`.
std::vector<size_t> readingOrder(const std::vector<Spot>& spots);
constexpr double ROW = 8;

/// Which cell this place is in, or in the output of ("" and the lines between them too): its index in `cells`
std::optional<size_t> at(const std::vector<Cell>& cells, size_t place);
/// The line of a cell a place is in (from 0; one of its fences: its first or last)
int lineOf(std::string_view text, const Cell& cell, size_t place);
/// Lines written in the `calc` cell at this place, below the line there; else in a new cell below the block there (never inside an
/// output). The cursor is behind them.
format::Edit insertLines(std::string_view text, size_t place, const std::vector<std::string>& lines);

}  // namespace xqt::md::cells
