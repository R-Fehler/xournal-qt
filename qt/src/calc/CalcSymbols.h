/*
 * xournal-qt: what the calculator knows by name (qt/docs/features/calculator.md): operators, functions, units, constants
 * and letters, each as the symbol of a formula. The keys and the reader of pasted formulas take them from here.
 *
 * Qt-free.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "CalcFormula.h"

namespace xqt::calc {

/// + - * / = ± and "to" (what follows is what it is converted to)
Node operatorNode(std::string_view sign);
/// A function with its bracket, by the engine's name: "sin", "asinh", "perm", "pol"… ("log": to the base of 10)
std::optional<Node> functionNode(std::string_view name);
/// π, e, i, infinity, x (the variable), Ans, PreAns, rand
std::optional<Node> valueNode(std::string_view name);

struct Unit {
    const char* tex;
    const char* expr;
};
struct UnitGroup {
    const char* title;  ///< to be translated ("Calculator")
    std::vector<Unit> units;
};
const std::vector<UnitGroup>& unitGroups();
/// One of the units above, by the engine's name or as it is written (µm, Ω, °C)
std::optional<Node> unitNode(std::string_view name);
/// Any other the engine knows
Node otherUnitNode(const std::string& name);

struct Constant {
    const char* tex;
    const char* expr;
    const char* name;    ///< to be translated ("Calculator")
    const char* letter;  ///< the letter's name it is usually written with
};
const std::vector<Constant>& constants();
std::optional<Node> constantNode(std::string_view expr);

/// Letters are the user's variables. Their name: one Latin letter or a Greek one's name, and what stands below it
/// ("F", "sigma", "F_max"). Not e, i and x, which are values above.
std::optional<Node> letterNode(std::string_view name);
std::string letterTex(std::string_view name);
/// A function of the user's with its opening bracket: f( (in expressions xqtf()
Node ownFunctionNode(const std::string& name);
/// The Greek letters' names, small ones first (without pi)
const std::vector<std::string>& greekLetters();
/// The name of a Greek letter from its sign ("" for others): σ
std::string greekFromSign(std::string_view utf8);

}  // namespace xqt::calc
