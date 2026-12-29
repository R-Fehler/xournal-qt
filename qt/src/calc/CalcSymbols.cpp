#include "CalcSymbols.h"

#include <algorithm>
#include <cctype>
#include <map>

// (Qt's name, which lupdate looks for; the Calculator translates)
#define QT_TRANSLATE_NOOP(context, text) text

namespace xqt::calc {

namespace {
struct Name {
    const char* tex;
    const char* expr;
    const char* typst = "";  // ("": as the engine's)
};

std::string replacedAll(std::string s, std::string_view from, std::string_view to) {
    for (size_t at = 0; (at = s.find(from, at)) != std::string::npos; at += to.size()) {
        s.replace(at, from.size(), to);
    }
    return s;
}

/// \\mu m as µm
std::string unitText(const std::string& tex) {
    return replacedAll(replacedAll(replacedAll(tex, "\\mu ", "µ"), "\\Omega", "Ω"), "^\\circ ", "°");
}

struct Greek {
    const char* name;
    const char* tex;
    const char* sign;
};
constexpr Greek GREEK[] = {
        {"alpha", "\\alpha", "α"},   {"beta", "\\beta", "β"},       {"gamma", "\\gamma", "γ"},   {"delta", "\\delta", "δ"},
        {"epsilon", "\\varepsilon", "ε"}, {"zeta", "\\zeta", "ζ"},  {"eta", "\\eta", "η"},       {"theta", "\\theta", "θ"},
        {"kappa", "\\kappa", "κ"},   {"lambda", "\\lambda", "λ"},   {"mu", "\\mu", "μ"},         {"nu", "\\nu", "ν"},
        {"xi", "\\xi", "ξ"},         {"rho", "\\rho", "ρ"},         {"sigma", "\\sigma", "σ"},   {"tau", "\\tau", "τ"},
        {"phi", "\\varphi", "φ"},    {"chi", "\\chi", "χ"},         {"psi", "\\psi", "ψ"},       {"omega", "\\omega", "ω"},
        {"Gamma", "\\Gamma", "Γ"},   {"Delta", "\\Delta", "Δ"},     {"Theta", "\\Theta", "Θ"},   {"Lambda", "\\Lambda", "Λ"},
        {"Sigma", "\\Sigma", "Σ"},   {"Phi", "\\Phi", "Φ"},         {"Psi", "\\Psi", "Ψ"},       {"Omega", "\\Omega", "Ω"},
};
const Greek* greek(std::string_view name) {
    const auto* it = std::find_if(std::begin(GREEK), std::end(GREEK), [&](const Greek& g) { return name == g.name; });
    return it == std::end(GREEK) ? nullptr : it;
}
}  // namespace

Node operatorNode(std::string_view sign) {
    return sign == "*"  ? symbol(Role::Operator, "\\times ", "*", "times") :
           sign == "/"  ? symbol(Role::Operator, "\\div ", "/", "div") :
           sign == "±" || sign == "pm" ? symbol(Role::Operator, "\\pm ", "+/-", "plus.minus") :
           sign == "to" ? symbol(Role::Operator, "\\blacktriangleright ", " to ") :
                          symbol(Role::Operator, std::string(sign), std::string(sign));
}

std::optional<Node> functionNode(std::string_view name) {
    static const std::map<std::string, Name, std::less<>> all{
            {"sin", {"\\sin(", "sin("}},          {"cos", {"\\cos(", "cos("}},
            {"tan", {"\\tan(", "tan("}},          {"asin", {"\\sin^{-1}(", "asin(", "sin^(-1)("}},
            {"acos", {"\\cos^{-1}(", "acos(", "cos^(-1)("}},   {"atan", {"\\tan^{-1}(", "atan(", "tan^(-1)("}},
            {"sinh", {"\\sinh(", "sinh("}},       {"cosh", {"\\cosh(", "cosh("}},
            {"tanh", {"\\tanh(", "tanh("}},       {"asinh", {"\\sinh^{-1}(", "asinh(", "sinh^(-1)("}},
            {"acosh", {"\\cosh^{-1}(", "acosh(", "cosh^(-1)("}}, {"atanh", {"\\tanh^{-1}(", "atanh(", "tanh^(-1)("}},
            {"log", {"\\log(", "log10(", "log("}},        {"ln", {"\\ln(", "ln("}},
            {"perm", {"\\mathrm{nPr}(", "perm(", "\"nPr\"("}}, {"comb", {"\\mathrm{nCr}(", "comb(", "\"nCr\"("}},
            {"gcd", {"\\mathrm{GCD}(", "gcd(", "\"GCD\"("}},  {"lcm", {"\\mathrm{LCM}(", "lcm(", "\"LCM\"("}},
            {"pol", {"\\mathrm{Pol}(", "pol(", "\"Pol\"("}},  {"rec", {"\\mathrm{Rec}(", "rec(", "\"Rec\"("}}};
    const auto it = all.find(name);
    return it == all.end() ? std::nullopt :
                             std::optional(symbol(Role::Open, it->second.tex, it->second.expr, *it->second.typst ? it->second.typst : it->second.expr));
}

std::optional<Node> valueNode(std::string_view name) {
    static const std::map<std::string, Name, std::less<>> all{
            {"pi", {"\\pi ", "pi", "pi"}},
            {"e", {"e", "e", "e"}},
            {"infinity", {"\\infty ", "infinity", "infinity"}},
            {"i", {"i", "i", "i"}},
            {"x", {"x", "x", "x"}},
            {"Ans", {"\\mathrm{Ans}", "xqtAns", "\"Ans\""}},
            {"PreAns", {"\\mathrm{PreAns}", "xqtPreAns", "\"PreAns\""}},
            {"rand", {"\\mathrm{Ran\\#}", "rand()", "\"Ran#\""}}};
    const auto it = all.find(name);
    return it == all.end() ? std::nullopt : std::optional(symbol(Role::Value, it->second.tex, it->second.expr, it->second.typst));
}

const std::vector<UnitGroup>& unitGroups() {
    static const std::vector<UnitGroup> all{
            {QT_TRANSLATE_NOOP("Calculator", "Length"),
             {{"mm", "mm"}, {"cm", "cm"}, {"m", "m"}, {"km", "km"}, {"\\mu m", "um"}, {"in", "in"}, {"ft", "ft"}, {"mi", "mi"}}},
            {QT_TRANSLATE_NOOP("Calculator", "Mass"),
             {{"mg", "mg"}, {"g", "g"}, {"kg", "kg"}, {"t", "tonne"}, {"lb", "lb"}, {"oz", "oz"}}},
            {QT_TRANSLATE_NOOP("Calculator", "Time"),
             {{"ms", "ms"}, {"s", "s"}, {"min", "min"}, {"h", "h"}, {"d", "day"}, {"Hz", "Hz"}, {"kHz", "kHz"}}},
            {QT_TRANSLATE_NOOP("Calculator", "Force and pressure"),
             {{"N", "N"}, {"kN", "kN"}, {"Pa", "Pa"}, {"kPa", "kPa"}, {"MPa", "MPa"}, {"GPa", "GPa"}, {"bar", "bar"}, {"psi", "psi"}}},
            {QT_TRANSLATE_NOOP("Calculator", "Energy and power"),
             {{"J", "J"}, {"kJ", "kJ"}, {"kWh", "kWh"}, {"eV", "eV"}, {"cal", "cal"}, {"W", "W"}, {"kW", "kW"}, {"MW", "MW"}}},
            {QT_TRANSLATE_NOOP("Calculator", "Electricity"),
             {{"V", "V"}, {"A", "A"}, {"mA", "mA"}, {"\\Omega", "ohm"}, {"k\\Omega", "kohm"}, {"\\mu F", "uF"}, {"H", "H"}, {"T", "T"}, {"C", "C"}}},
            {QT_TRANSLATE_NOOP("Calculator", "Temperature, amount, volume"),
             {{"K", "K"}, {"^\\circ C", "°C"}, {"^\\circ F", "°F"}, {"mol", "mol"}, {"l", "L"}, {"ml", "mL"}}},
    };
    return all;
}

std::optional<Node> unitNode(std::string_view name) {
    const std::string plain = replacedAll(std::string(name), "μ", "µ");  // (two signs look the same)
    for (const UnitGroup& g: unitGroups()) {
        for (const Unit& u: g.units) {
            if (plain == u.expr || plain == unitText(u.tex)) {
                return symbol(Role::Unit, std::string("\\mathrm{") + u.tex + "}", u.expr, "\"" + unitText(u.tex) + "\"");
            }
        }
    }
    return std::nullopt;
}

Node ownFunctionNode(const std::string& name) {
    const auto letter = letterNode(name);
    return symbol(Role::Open, (letter ? letter->tex : "\\mathrm{" + replacedAll(name, "_", "\\_") + "}") + "(", "xqt" + name + "(",
                  (letter ? letter->typst.empty() ? letter->tex : letter->typst : "\"" + name + "\"") + " (");
}

Node otherUnitNode(const std::string& name) { return symbol(Role::Unit, "\\mathrm{" + name + "}", name, "\"" + name + "\""); }

const std::vector<Constant>& constants() {
    static const std::vector<Constant> all{
        {"c", "speed_of_light", QT_TRANSLATE_NOOP("Calculator", "Speed of light"), "c"},
        {"g", "standard_gravity", QT_TRANSLATE_NOOP("Calculator", "Gravity of Earth"), "g"},
        {"G", "newtonian_constant", QT_TRANSLATE_NOOP("Calculator", "Constant of gravitation"), "G"},
        {"h", "planck", QT_TRANSLATE_NOOP("Calculator", "Planck constant"), "h"},
        {"k_B", "boltzmann", QT_TRANSLATE_NOOP("Calculator", "Boltzmann constant"), "k_B"},
        {"N_A", "avogadro", QT_TRANSLATE_NOOP("Calculator", "Avogadro constant"), "N_A"},
        {"R", "gas_constant", QT_TRANSLATE_NOOP("Calculator", "Gas constant"), "R"},
        {"q_e", "elementary_charge", QT_TRANSLATE_NOOP("Calculator", "Elementary charge"), "q_e"},
        {"m_e", "electron_mass", QT_TRANSLATE_NOOP("Calculator", "Mass of the electron"), "m_e"},
        {"m_p", "proton_mass", QT_TRANSLATE_NOOP("Calculator", "Mass of the proton"), "m_p"},
        {"\\varepsilon_0", "electric_constant", QT_TRANSLATE_NOOP("Calculator", "Electric constant"), "epsilon_0"},
        {"\\mu_0", "magnetic_constant", QT_TRANSLATE_NOOP("Calculator", "Magnetic constant"), "mu_0"},
        {"\\sigma", "stefan", QT_TRANSLATE_NOOP("Calculator", "Stefan-Boltzmann constant"), "sigma"},
    };
    return all;
}

std::optional<Node> constantNode(std::string_view expr) {
    for (const Constant& c: constants()) {
        if (expr == c.expr) {
            return symbol(Role::Value, std::string("{") + c.tex + "}", c.expr, replacedAll(replacedAll(c.tex, "\\var", ""), "\\", ""));
        }
    }
    return std::nullopt;
}

std::string letterTex(std::string_view name) {
    const size_t line = name.find('_');
    const std::string_view base = name.substr(0, line);
    const Greek* g = greek(base);
    std::string out = g ? std::string(g->tex) : std::string(base);
    if (line == std::string_view::npos) {
        return g ? out + " " : out;
    }
    const std::string below(name.substr(line + 1));
    return out + "_{" + (below.size() > 1 && std::isalpha(static_cast<unsigned char>(below[0])) ? "\\mathrm{" + below + "}" : below) + "}";
}

std::optional<Node> letterNode(std::string_view name) {
    const size_t line = name.find('_');
    const std::string base(name.substr(0, line));
    const std::string below(line == std::string_view::npos ? std::string_view() : name.substr(line + 1));
    const bool latin = base.size() == 1 && std::isalpha(static_cast<unsigned char>(base[0]));
    const auto alnum = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0; };
    if ((!latin && !greek(base)) || name.size() > 24 || (line != std::string_view::npos && below.empty()) ||
        !std::all_of(below.begin(), below.end(), alnum) || (below.empty() && (base == "e" || base == "i" || base == "x"))) {
        return std::nullopt;
    }
    std::string typst = base;
    if (!below.empty()) {
        const bool number = std::all_of(below.begin(), below.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)); });
        typst += number || below.size() == 1 ? "_" + below : "_\"" + below + "\"";
    }
    return symbol(Role::Value, letterTex(name), "xqt" + std::string(name), typst);
}

const std::vector<std::string>& greekLetters() {
    static const std::vector<std::string> all = [] {
        std::vector<std::string> names;
        for (const Greek& g: GREEK) {
            names.emplace_back(g.name);
        }
        return names;
    }();
    return all;
}

std::string greekFromSign(std::string_view utf8) {
    for (const Greek& g: GREEK) {
        if (utf8 == g.sign) {
            return g.name;
        }
    }
    return utf8 == "µ" ? "mu" : utf8 == "ϕ" ? "phi" : utf8 == "ϵ" ? "epsilon" : "";
}

}  // namespace xqt::calc
