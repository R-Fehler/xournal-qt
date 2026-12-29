/*
 * xournal-qt: the calculator's formula: typing, the cursor, deleting, and its two ways of being written.
 *
 * @license GNU GPLv2 or later
 */
#include <set>
#include <string>

#include <gtest/gtest.h>

#include "CalcFormula.h"
#include "MdMath.h"

using namespace xqt::calc;
using Move = Formula::Move;

namespace {
Node digit(char c) { return symbol(Role::Digit, std::string(1, c), std::string(1, c)); }
Node op(const char* tex, const char* expr) { return symbol(Role::Operator, tex, expr); }
Node open() { return symbol(Role::Open, "(", "("); }
Node close() { return symbol(Role::Close, ")", ")"); }
/// Types digits, + - * / ( ) and x.
void type(Formula& f, const std::string& keys) {
    for (const char c: keys) {
        f.insert(c == '+' ? op("+", "+") :
                 c == '-' ? op("-", "-") :
                 c == '*' ? op("\\times ", "*") :
                 c == '/' ? op("\\div ", "/") :
                 c == '(' ? open() :
                 c == ')' ? close() :
                 c == 'x' ? symbol(Role::Value, "x", "x") :
                            digit(c));
    }
}
/// The marks in a formula laid out: how many different places, in which order.
std::set<uint32_t> marksOf(const Formula& f) {
    const auto laid = xqt::md::math::formula(f.tex({.decimal = ".", .marks = true}), true);
    EXPECT_TRUE(laid->ok) << laid->error << "\n" << f.tex({.decimal = ".", .marks = true});
    std::set<uint32_t> out;
    for (const auto& s: laid->shapes) {
        const uint32_t c = s.color & 0xffffff & ~Formula::EMPTY_BOX;
        if (s.color != 0 && c >= Formula::MARK_COLOR) {
            out.insert(c - Formula::MARK_COLOR);
        }
    }
    return out;
}
}  // namespace

TEST(CalcFormula, aFractionTakesTheValueBeforeIt) {
    Formula f;
    type(f, "2+34");
    f.insertPart(Part::Fraction, true);
    type(f, "5");
    EXPECT_EQ(f.expression(), "2+((34)/(5))");
    EXPECT_EQ(f.tex({}), "2{}+{}\\frac{34}{5}");
    // A bracket with everything in it
    f.clear();
    type(f, "(1+2)");
    f.insertPart(Part::Fraction, true);
    type(f, "3");
    EXPECT_EQ(f.expression(), "(((1+2))/(3))");
    // Nothing before it: the numerator first
    f.clear();
    f.insertPart(Part::Fraction, true);
    type(f, "1");
    EXPECT_TRUE(f.hasEmptyBox(true));
    type(f, "2");
    EXPECT_EQ(f.expression(), "((1)/(2))");
}

TEST(CalcFormula, aMultiplicationWithoutItsSignComesBeforeTimesAndDivided) {
    Formula f;
    type(f, "6/2(1+2)");
    EXPECT_EQ(f.expression(), "6/(2*(1+2))") << "1, as on the school calculators";
    f.clear();
    type(f, "2x+3");
    EXPECT_EQ(f.expression(), "(2*xqtX)+3");
    f.clear();
    type(f, "2(3");
    EXPECT_EQ(f.expression(), "(2*(3))") << "a bracket left open is closed";
}

TEST(CalcFormula, powersBelongToWhatStandsBeforeThem) {
    Formula f;
    type(f, "12");
    f.insertPower("2");
    EXPECT_EQ(f.expression(), "(12^(2))");
    EXPECT_FALSE(f.broken());
    f.clear();
    type(f, "-3");
    f.insertPower("2");
    EXPECT_EQ(f.expression(), "-(3^(2))");
    f.clear();
    f.insertPower("2");
    EXPECT_TRUE(f.broken()) << "a power of nothing";
}

TEST(CalcFormula, xIsTheVariableInsideAnIntegralAndTheMemoryOutside) {
    Formula f;
    f.insertPart(Part::Integral);
    type(f, "x");
    f.insertPower("2");
    f.move(Move::Right);
    type(f, "0");
    f.move(Move::Right);
    type(f, "x");
    EXPECT_EQ(f.expression(), "integrate(((x^(2)));(0);(xqtX);x)");
}

TEST(CalcFormula, powersOfTenAndDegreesBelongToTheirNumber) {
    Formula f;
    type(f, "1/2");
    f.insert(symbol(Role::Exponent, "{\\times}10", "E"));
    type(f, "-3+4");
    EXPECT_EQ(f.expression(), "1/2E-3+4");
    EXPECT_EQ(marksOf(f).size(), static_cast<size_t>(f.places()));
    f.clear();
    const Node degree = symbol(Role::Sexagesimal, "^{\\circ}", "");
    type(f, "2");
    f.insert(degree);
    type(f, "30");
    f.insert(degree);
    EXPECT_EQ(f.expression(), "(2+30/60)");
}

TEST(CalcFormula, whatCannotBeCalculated) {
    const auto broken = [](const std::string& keys) {
        Formula f;
        type(f, keys);
        return f.broken();
    };
    for (const char* bad: {"2+", "*3", "2*/3", "(2+)", "2)", "("}) {
        EXPECT_TRUE(broken(bad)) << bad;
    }
    for (const char* good: {"2", "-2", "2*-3", "2--3", "(2", "2(3)"}) {
        EXPECT_FALSE(broken(good)) << good;
    }
}

TEST(CalcFormula, theCursorGoesThroughTheBoxes) {
    Formula f;
    type(f, "1");
    f.insertPart(Part::Fraction, true);
    type(f, "2");
    EXPECT_TRUE(f.move(Move::Up));
    type(f, "3");
    EXPECT_EQ(f.expression(), "((13)/(2))");
    EXPECT_FALSE(f.move(Move::Up)) << "nothing above the numerator";
    EXPECT_TRUE(f.move(Move::Down));
    EXPECT_TRUE(f.move(Move::End));
    EXPECT_FALSE(f.move(Move::Right));
    EXPECT_EQ(f.place(), f.places() - 1);
    int steps = 0;
    while (f.move(Move::Left)) {
        ++steps;
    }
    EXPECT_EQ(steps, f.places() - 1);
    // Down, out of an exponent
    f.clear();
    type(f, "2");
    f.insertPart(Part::Power);
    type(f, "3");
    EXPECT_TRUE(f.move(Move::Down));
    type(f, "+1");
    EXPECT_EQ(f.expression(), "(2^(3))+1");
}

TEST(CalcFormula, deletingGoesIntoAPartAndThenKeepsWhatWasInIt) {
    Formula f;
    type(f, "12");
    f.insertPart(Part::Fraction, true);
    type(f, "3");
    f.move(Move::End);
    f.backspace();  // (into the denominator)
    f.backspace();
    EXPECT_TRUE(f.hasEmptyBox());
    f.backspace();  // (to the numerator's end)
    f.backspace();
    EXPECT_EQ(f.tex({}), "\\frac{1}{{\\square}}");
    f.move(Move::Left);
    f.backspace();  // (at its start: the fraction goes, the 1 stays)
    EXPECT_EQ(f.expression(), "1");
    EXPECT_EQ(f.place(), 0);
    f.backspace();
    EXPECT_EQ(f.expression(), "1");
}

TEST(CalcFormula, everyPlaceOfTheCursorHasItsMark) {
    for (const Part part: {Part::Fraction, Part::Mixed, Part::Root, Part::NthRoot, Part::Power, Part::LogBase, Part::Abs,
                           Part::Integral, Part::Derivative, Part::Sum, Part::Product}) {
        Formula f;
        type(f, "(4)");
        f.insertPart(part);
        type(f, "1+(2)");
        f.move(Move::End);
        type(f, "*3");
        const auto marks = marksOf(f);
        EXPECT_EQ(marks.size(), static_cast<size_t>(f.places())) << "part " << static_cast<int>(part);
        EXPECT_EQ(*marks.rbegin(), static_cast<uint32_t>(f.places() - 1));
        for (int i = 0; i < f.places(); ++i) {
            f.setPlace(i);
            EXPECT_EQ(f.place(), i);
        }
    }
    EXPECT_EQ(marksOf(Formula()).size(), 1u);
}

TEST(CalcFormula, aVeryDeepOrLongOneStopsGrowing) {
    Formula f;
    for (int i = 0; i < 1000; ++i) {
        f.insertPart(Part::Root);
    }
    EXPECT_LT(f.places(), 60);
    EXPECT_EQ(marksOf(f).size(), static_cast<size_t>(f.places()));
    f.clear();
    type(f, std::string(3000, '7'));
    EXPECT_LE(f.places(), 401);
}
