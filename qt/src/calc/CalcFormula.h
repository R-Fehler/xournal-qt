/*
 * xournal-qt: the formula being entered in the calculator (qt/docs/features/calculator.md): a row of symbols and of
 * parts with boxes of their own (a fraction, a root, a power, an integral…), and a cursor in it, as on a school
 * calculator with "natural" input.
 *
 * Keys change it here and nowhere else. It is written out twice: as TeX to be shown (MicroTeX, markdown/MdMath) and as
 * an expression to be calculated (libqalculate, CalcEngine). For the cursor the TeX has an invisible mark at each of
 * its places: a rule without width in a colour that says which place it is (MARK_COLOR + place). The laid out formula
 * so tells where every place is, for drawing the cursor and for a tap.
 *
 * Qt-free; one thread.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace xqt::calc {

/// A part of a formula with boxes to fill.
enum class Part {
    Symbol,      ///< none: one sign, digit, name or function
    Fraction,    ///< over, under
    Mixed,       ///< whole, over, under
    Root,        ///< √ of
    NthRoot,     ///< degree, of
    Power,       ///< of what stands before it: the exponent
    LogBase,     ///< base, of
    Abs,         ///< of
    Integral,    ///< of (in x), from, to
    Derivative,  ///< of (in x), at x =
    Sum,         ///< of (in x), from, to
    Product,     ///< of (in x), from, to
};

/// What a symbol is to the ones beside it (where a multiplication is meant without its sign, what a minus is).
enum class Role {
    Digit,     ///< 0-9 and the decimal sign
    Value,     ///< π, Ans, A, x: stands for a number
    Unit,      ///< kN: a value too, bound to the number before it
    Operator,  ///< + − × ÷: between two values
    Open,      ///< ( and functions with their bracket: sin(
    Close,     ///< )
    Postfix,   ///< ! %: belongs to what stands before it
    Exponent,  ///< ×10ˣ
    Separator, ///< ; between a function's arguments
    Sexagesimal,  ///< °: 2°30°15° is 2 + 30/60 + 15/3600
};

struct Node;
using Row = std::vector<Node>;

struct Node {
    Part part = Part::Symbol;
    // A symbol
    Role role = Role::Digit;
    std::string tex;   ///< how it is shown
    std::string expr;  ///< what the engine reads
    std::string typst;  ///< for Typst's math ("": as `tex`)
    // A part: its boxes, in the order the cursor goes through them
    std::vector<Row> boxes;
};

Node symbol(Role role, std::string tex, std::string expr, std::string typst = {});
inline bool is(const Node& n, Role role) { return n.part == Part::Symbol && n.role == role; }
/// Where the value that ends before `index` starts: a number, a bracket with its function, a part, with the powers and
/// signs behind it (`index`: none does).
size_t valueStart(const Row& row, size_t index);
/// The bracket that closes the one opened at `open` (row.size(): it is left open).
size_t closeOf(const Row& row, size_t open);

class Formula {
public:
    /// The number of boxes of a part.
    static size_t boxesOf(Part part);

    Formula() = default;
    explicit Formula(Row row): root(std::move(row)) { cursor.index = root.size(); }

    [[nodiscard]] bool empty() const { return root.empty(); }
    [[nodiscard]] const Row& nodes() const { return root; }
    void clear();

    // --- Typing: at the cursor ---
    void insert(Node symbol);
    void insert(const Row& row);
    /// The symbol before the cursor (nullptr: none), and another in its place
    [[nodiscard]] const Node* before();
    void replaceBefore(size_t count, Node symbol);
    /// A part with empty boxes. `takeBefore`: a fraction takes the value before the cursor as its numerator, and the
    /// cursor goes on in the denominator.
    void insertPart(Part part, bool takeBefore = false);
    /// A power with its exponent filled in (x², x⁻¹); the cursor stays behind it.
    void insertPower(std::string_view digits);
    /// Deletes what stands before the cursor. Behind a part the cursor first goes into it; at the start of a part's
    /// first box the part goes and what was in its boxes stays.
    void backspace();

    // --- The cursor ---
    enum class Move { Left, Right, Up, Down, Start, End };
    /// False when there is nowhere to go.
    bool move(Move where);
    /// The place the cursor is at (0…places()-1, in the order of the text) and going to one (a tap).
    [[nodiscard]] int place() const;
    [[nodiscard]] int places() const;
    void setPlace(int place);

    // --- Written out ---
    struct TexOptions {
        std::string decimal = ".";  ///< how the decimal sign is shown
        bool marks = false;         ///< with a mark at each place of the cursor
    };
    /// What Ans and the memories stand for in a formula that leaves the calculator: by expression ("xqtAns").
    using Values = std::map<std::string, std::string>;
    [[nodiscard]] std::string tex(const TexOptions& options) const;
    /// To be pasted elsewhere: without marks and the braces the display needs, without the unit it is converted to
    /// (the result says it), and with what a memory held instead of its name.
    /// `rightSide`: of `F = …` only what is on the right.
    [[nodiscard]] std::string latex(const std::string& decimal, const Values& values, bool rightSide = false) const;
    [[nodiscard]] std::string typst(const std::string& decimal, const Values& values, bool rightSide = false) const;
    /// expression() for Qalculate itself, with fewer brackets.
    [[nodiscard]] std::string qalculate(const Values& values) const;
    /// As a line of Pro (CalcPro.h), which means the same there: angles with their unit, F := … for a letter. `angle`: "deg",
    /// "gra" or "" for radians; `letters`: those with a value, which Pro takes before a unit of that name.
    [[nodiscard]] std::string pro(const std::string& angle, const std::set<std::string>& letters, bool solved) const;
    /// It has a function that takes or gives an angle
    [[nodiscard]] bool hasAngles() const;

    /// The letter this formula is for, in `F = …` ("": there is none). Its value is that of the right side; x is one too
    /// (as "X") unless it is on the right side as well.
    [[nodiscard]] std::string target() const;
    /// The letters in it whose values are needed, in their order ("X" for x), without the target.
    [[nodiscard]] std::vector<std::string> letters() const;
    /// It has a = and is not for a letter: an equation.
    [[nodiscard]] bool equation() const;

    /// The formula as text and back (kept over a restart); false: that is none (and the formula is empty).
    [[nodiscard]] std::string saved() const;
    bool load(std::string_view text);

    /// For libqalculate, with every multiplication written; brackets left open are closed. Multiplications without
    /// their sign bind more than × and ÷, as on the school calculators: 6÷2(1+2) is 6/(2*(1+2)).
    [[nodiscard]] std::string expression() const;
    /// It cannot be calculated as it stands: a sign without a value beside it, a power of nothing (the engine would
    /// guess what is meant).
    [[nodiscard]] bool broken() const;
    /// A box that is still empty (nothing can be calculated); the cursor goes there with `goThere`.
    bool hasEmptyBox(bool goThere = false);

    /// The colour of the mark of place 0 (0xRRGGBB); that of place n is n more.
    static constexpr uint32_t MARK_COLOR = 0xe00000;
    static constexpr int MAX_PLACES = 4000;
    /// Added to the colour of the mark in an empty box (it is drawn there: fonts have no box for every size)
    static constexpr uint32_t EMPTY_BOX = 0x010000;
    /// The height of a mark, in em of the size at its place (smaller in an exponent): from the baseline up.
    static constexpr double MARK_HEIGHT = 0.4;

private:
    /// Where the cursor is: the steps from the root into boxes, then the index in the row there.
    struct Step {
        size_t node;
        size_t box;
        bool operator==(const Step&) const = default;
    };
    struct Cursor {
        std::vector<Step> path;
        size_t index = 0;
        bool operator==(const Cursor&) const = default;
    };
    [[nodiscard]] Row& rowOf(const std::vector<Step>& path);
    [[nodiscard]] Row& row() { return rowOf(cursor.path); }
    void collect(const Row& row, std::vector<Step>& path, std::vector<Cursor>& to) const;
    [[nodiscard]] std::vector<Cursor> allPlaces() const;
    [[nodiscard]] bool full() const;

    Row root;
    Cursor cursor;
};

}  // namespace xqt::calc
