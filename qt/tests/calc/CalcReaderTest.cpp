/*
 * xournal-qt: formulas pasted into the calculator: LaTeX, Typst, Qalculate and plain text.
 *
 * @license GNU GPLv2 or later
 */
#include <algorithm>

#include <gtest/gtest.h>

#include "CalcEngine.h"
#include "CalcReader.h"

using namespace xqt::calc;

namespace {
bool engineKnows(const std::string& unit) {
    Request r;
    r.expression = "1*" + unit;
    r.keep = false;
    const Result result = Engine::instance().calculateNow(r);
    const std::string& t = result.decimal.typst;
    return result.ok && std::count(t.begin(), t.end(), '"') == 2;
}
Reading read(const std::string& text) { return readFormulas(text, engineKnows); }
/// The formulas as Qalculate would have them, "F:=" before one for a letter; the issues as "!what"
std::string of(const std::string& text) {
    std::string out;
    const Reading r = read(text);
    for (const Formula& f: r.formulas) {
        const std::string target = f.target();
        out += (out.empty() ? "" : " | ") + (target.empty() ? "" : target + ":=") + f.qalculate({});
    }
    for (const Reading::Issue& i: r.issues) {
        out += (out.empty() ? "!" : " | !") + i.what;
    }
    return out;
}
/// What it comes to
std::string value(const std::string& text) {
    const Reading r = read(text);
    if (r.formulas.size() != 1 || !r.issues.empty()) {
        return of(text);
    }
    Request q;
    q.expression = r.formulas[0].expression();
    q.keep = false;
    const Result result = Engine::instance().calculateNow(q);
    return result.ok ? result.decimal.text : "? " + q.expression;
}
}  // namespace

TEST(CalcReader, latexAsItIsWrittenInNotes) {
    EXPECT_EQ(of("$\\sigma = \\frac{F}{A}$"), "sigma:=((\"F\")/(\"A\"))");
    EXPECT_EQ(value("3\\,\\mathrm{Nm}"), "3 J");
    EXPECT_EQ(value("\\frac{1}{2} + \\frac12"), "1");
    EXPECT_EQ(value("2 \\cdot 3^2"), "18");
    EXPECT_EQ(value("\\sqrt{2^4} + \\sqrt[3]{27}"), "7");
    EXPECT_EQ(value("\\left(1+2\\right)\\cdot 3"), "9");
    EXPECT_EQ(value("\\sin 30^\\circ + \\cos(60^{\\circ})"), "1");
    EXPECT_EQ(value("\\sin^2(30) + \\cos^2 30"), "1");
    EXPECT_EQ(value("\\sin^{-1}(0.5)"), "30");
    EXPECT_EQ(value("\\arcsin 0{,}5"), "30");
    EXPECT_EQ(value("\\log_2 8 + \\log_{10}(100) + \\ln(\\mathrm{e})"), "6");
    EXPECT_EQ(value("\\int_0^3 x^2\\,dx"), "9");
    EXPECT_EQ(value("\\int_{0}^{3} t^2 \\, \\mathrm{d}t"), "9");
    EXPECT_EQ(value("\\sum_{i=1}^{10} i"), "55");
    EXPECT_EQ(value("\\sum_{k=1}^{3} k^2 + 1"), "15");
    EXPECT_EQ(value("\\prod_{x=1}^{5} x"), "120");
    EXPECT_EQ(value("|-3| + \\left|-4\\right|"), "7");
    EXPECT_EQ(value("\\binom{5}{2}"), "10");
    EXPECT_EQ(value("12\\,\\mathrm{kN} / 20\\,\\mathrm{mm}^2"), "600 MPa");
    EXPECT_EQ(value("\\frac{12 \\text{ kN}}{20 \\text{ mm}^2}"), "600 MPa");
    EXPECT_EQ(value("3\\,\\mathrm{N/mm^2}"), "3 MPa");
    EXPECT_EQ(value("12\\,000 + 1"), "12001");
    EXPECT_EQ(value("1,5 + 1"), "2.5");
    EXPECT_EQ(value("5!"), "120");
    EXPECT_EQ(value("50\\%"), "0.5");
    EXPECT_EQ(value("6 \\cdot 10^{-3}"), "0.006");
    EXPECT_EQ(value("2\\pi - 2\\pi"), "0");
}

TEST(CalcReader, letters) {
    EXPECT_EQ(of("F_{max}"), "\"F_max\"");
    EXPECT_EQ(of("F_\\mathrm{max} + F_1"), "\"F_max\"+\"F_1\"");
    EXPECT_EQ(of("\\sigma_{zul} \\varphi"), "(\"sigma_zul\"*\"phi\")");
    EXPECT_EQ(of("$sigma_\"zul\"$"), "\"sigma_zul\"");
    EXPECT_EQ(of("a b"), "(\"a\"*\"b\")");
    EXPECT_EQ(of("σ_1 = F_1"), "sigma_1:=\"F_1\"");
    EXPECT_EQ(of("\\varepsilon_0"), "electric_constant");
}

TEST(CalcReader, degreesBelowTheLineAsOtherUnits) {
    EXPECT_EQ(of("600 J / 2 K"), "(((600*J))/((2*K)))");
    EXPECT_EQ(of("600 J / 2 °C"), "(((600*J))/((2*°C)))");
    EXPECT_EQ(of("600 J / 2 °F + 1"), "(((600*J))/((2*°F)))+1");
}

TEST(CalcReader, typst) {
    EXPECT_EQ(value("$ frac(1, 2) + 1/2 $"), "1");
    EXPECT_EQ(value("$sqrt(16) + root(3, 27)$"), "7");
    EXPECT_EQ(value("$integral_0^3 x^2 dif x$"), "9");
    EXPECT_EQ(value("$sum_(i=1)^10 i$"), "55");
    EXPECT_EQ(value("$12 \"kN\" / (20 \"mm\"^2)$"), "600 MPa");
    EXPECT_EQ(value("$\"1,5\" dot 2$"), "3");
    EXPECT_EQ(value("$sin(30 degree)$"), "0.5");
    EXPECT_EQ(value("$abs(-3)$"), "3");
}

TEST(CalcReader, plainText) {
    EXPECT_EQ(value("3.5*(2+1)/4"), "2.625");
    EXPECT_EQ(value("3,5 * 2"), "7");
    EXPECT_EQ(value("sqrt(2)^2"), "2");
    EXPECT_EQ(value("12 kN / 20 mm^2"), "600 MPa");
    EXPECT_EQ(value("100 km/h * 2 h"), "200 km");
    EXPECT_EQ(value("1 3/4"), "1.75");
    EXPECT_EQ(value("4 × √(2)^2"), "8");
    EXPECT_EQ(value("5°0'30\""), "5.008333333");
    EXPECT_EQ(value("1.5E-3 * 1e3"), "1.5");
    EXPECT_EQ(value("log(8; 2) + log10(100)"), "5");
    EXPECT_EQ(value("2**3"), "8");
    EXPECT_EQ(value("3.5 bar to psi").substr(0, 6), "50.763");
}

TEST(CalcReader, resultsAreNotTakenAndLinesAreKept) {
    EXPECT_EQ(of("$\\frac{1}{3} + 1 \\approx 1.333$"), of("\\frac{1}{3} + 1"));
    EXPECT_EQ(of("$F = 12\\,\\mathrm{kN} = 12000\\,\\mathrm{N}$"), "F:=(12*kN)");
    EXPECT_EQ(of("$x^{2}-4=0 \\Rightarrow x=2;\\;-2$"), "(xqtX^2)-4=0");
    EXPECT_EQ(of("2x + 1 = 7"), "(2*xqtX)+1=7");
    EXPECT_EQ(of("3.5 bar = 50.76 psi"), "(3.5*bar) to psi");
    EXPECT_EQ(of("$$\\begin{aligned} F &= 12 \\\\ A &= 3 \\\\[2pt] \\sigma &= F/A \\\\ &= 4 \\end{aligned}$$"), "F:=12 | A:=3 | sigma:=" + of("F/A"));
    EXPECT_EQ(of("$ F &= 12 \\\n A &= 3 $"), "F:=12 | A:=3");
    EXPECT_EQ(of("1+1\n2+2\n"), "1+1 | 2+2");
    EXPECT_EQ(of("The force $F$ is $F = 12$ and the area $A = 3$."), "F:=12 | A:=3");
    EXPECT_EQ(of("\\[ 1+1 \\]"), "1+1");
}

TEST(CalcReader, whatItDoesNotKnowIsNamed) {
    EXPECT_EQ(of("\\foo{3}"), "!\\foo");
    EXPECT_EQ(of("\\nabla 2"), "!\\nabla");
    for (const char* pm: {"5 \\pm 0.2", "5 ± 0.2", "5+/-0.2", "$5 plus.minus 0.2$"}) {
        EXPECT_EQ(of(pm), "(5+/-0.2)") << pm;
    }
    EXPECT_EQ(of("\\begin{pmatrix} 1 & 2 \\end{pmatrix}"), "!\\begin");
    EXPECT_EQ(of("3 furlongings"), "!furlongings");
    EXPECT_EQ(of("1.234,56 + 1"), "!1.234,56");
    EXPECT_EQ(of("\\frac{1}{"), "!{");
    EXPECT_EQ(of("(1+2"), "!(");
    EXPECT_EQ(of("1+"), "!1+");
    EXPECT_EQ(of("a < 3"), "!<");
    EXPECT_EQ(of("$1+1$ and $\\foo$ and $2+2$"), "1+1 | 2+2 | !\\foo");
    EXPECT_EQ(of("hello world"), "!hello");
    EXPECT_EQ(of(""), "");
}

TEST(CalcReader, anglesAsTheyAreMeant) {
    EXPECT_TRUE(read("\\sin(30^\\circ)").degreesInAngle);
    EXPECT_TRUE(read("\\sin\\frac{\\pi}{4}").piInAngle);
    EXPECT_FALSE(read("2\\pi \\sin(3)").piInAngle);
}

TEST(CalcReader, brokenTextOnlySaysSo) {
    const std::string pieces[] = {"\\frac", "{", "}", "(", ")", "^", "_", "\\sin", "x", "1", ",", "|", "=", "&", "\\\\", "$", "\\int_0^1", "/", "\"", "[", "]",
                                  "sum_(", "frac(", "\\left", "\\mathrm{", "\xc3", "π", " ", ";", "."};
    unsigned seed = 1;
    for (int i = 0; i < 20000; ++i) {
        std::string t;
        for (int n = 0; n < 9; ++n) {
            seed = seed * 1103515245U + 12345U;
            t += pieces[(seed >> 16U) % std::size(pieces)];
        }
        const Reading r = readFormulas(t, [](const std::string&) { return false; });
        for (const Formula& f: r.formulas) {
            EXPECT_FALSE(f.broken()) << t;
        }
    }
    EXPECT_FALSE(readFormulas(std::string(5000, '('), [](const std::string&) { return false; }).issues.empty());
    EXPECT_FALSE(readFormulas(std::string(5000, '{'), [](const std::string&) { return false; }).issues.empty());
}
