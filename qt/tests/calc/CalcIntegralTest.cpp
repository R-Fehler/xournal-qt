// xournal-qt: integrals to infinity by numbers, against known values, and what must not get a value
#include "CalcIntegral.h"

#include <cmath>
#include <limits>

#include <gtest/gtest.h>

using xqt::calc::integrateToInfinity;
namespace {
const double PI = std::acos(-1.0);
constexpr double INF = std::numeric_limits<double>::infinity();
struct Case {
    const char* name;
    std::function<double(double)> f;
    double from;
    double to;
    double value;
};
}  // namespace

TEST(CalcIntegral, knownValues) {
    const Case cases[] = {
            {"e^-x4", [](double x) { return std::exp(-x * x * x * x); }, 0, INF, std::tgamma(1.25)},
            {"x3/(e^x-1)", [](double x) { return x * x * x / (std::exp(x) - 1); }, 0, INF, std::pow(PI, 4) / 15},
            {"e^-x2 cos x", [](double x) { return std::exp(-x * x) * std::cos(x); }, 0, INF, std::sqrt(PI) / 2 * std::exp(-0.25)},
            {"e^-x/sqrt x", [](double x) { return std::exp(-x) / std::sqrt(x); }, 0, INF, std::sqrt(PI)},
            {"ln x e^-x", [](double x) { return std::log(x) * std::exp(-x); }, 0, INF, -0.57721566490153286},
            {"1/(1+x4)", [](double x) { return 1 / (1 + x * x * x * x); }, -INF, INF, PI / std::sqrt(2)},
            {"x^-1.5", [](double x) { return std::pow(x, -1.5); }, 1, INF, 2},
            {"1/cosh", [](double x) { return 1 / std::cosh(x); }, -INF, INF, PI},
            {"e^-x/1000", [](double x) { return std::exp(-x / 1000); }, 0, INF, 1000},
            {"wide", [](double x) { return std::exp(-x * x / 1e12); }, 0, INF, std::sqrt(PI) / 2 * 1e6},
            {"sin x e^-x/10", [](double x) { return std::sin(x) * std::exp(-x / 10); }, 0, INF, 1 / 1.01},
            {"peak at 30", [](double x) { return std::exp(-(x - 30) * (x - 30)); }, 0, INF, std::sqrt(PI)},
            {"from below", [](double x) { return std::exp(x) / (1 + std::exp(x)); }, -INF, 0, std::log(2)},
            {"turned", [](double x) { return std::exp(-x * x * x * x); }, INF, 0, -std::tgamma(1.25)},
            {"odd", [](double x) { return x * std::exp(-x * x * x * x); }, -INF, INF, 0}};
    for (const Case& c: cases) {
        const auto v = integrateToInfinity(c.f, c.from, c.to);
        ASSERT_TRUE(v) << c.name;
        EXPECT_NEAR(*v, c.value, 1e-9 * std::max(1.0, std::abs(c.value))) << c.name;
    }
}

TEST(CalcIntegral, noneWhereItIsNotCertain) {
    const Case cases[] = {
            {"1/(1+x)", [](double x) { return 1 / (1 + x); }, 0, INF, 0},
            {"1/((x+2) ln(x+2))", [](double x) { return 1 / ((x + 2) * std::log(x + 2)); }, 0, INF, 0},
            {"1/x2 from 0", [](double x) { return 1 / x / x; }, 0, INF, 0},
            {"1/(x-2)", [](double x) { return 1 / (x - 2); }, 0, INF, 0},
            {"1/(x-2)2", [](double x) { return 1 / (x - 2) / (x - 2); }, 0, INF, 0},
            {"1", [](double) { return 1.0; }, 0, INF, 0},
            {"x", [](double x) { return x; }, -INF, INF, 0},
            {"e^x", [](double x) { return std::exp(x); }, 0, INF, 0},
            {"cos", [](double x) { return std::cos(x); }, 0, INF, 0},
            {"cos x2", [](double x) { return std::cos(x * x); }, 0, INF, 0},
            {"sin2 x/x", [](double x) { return std::sin(x) * std::sin(x) / x; }, 0, INF, 0},
            {"sin x/x (finite, but too hard)", [](double x) { return std::sin(x) / x; }, 0, INF, 0},
            {"1/((x+2) ln2(x+2)) (finite, but too slow)", [](double x) { return 1 / ((x + 2) * std::log(x + 2) * std::log(x + 2)); }, 0, INF, 0},
            {"a peak it does not see", [](double x) { return std::exp(-(x - 1000) * (x - 1000)); }, 0, INF, 0},
            {"no value", [](double) { return std::nan(""); }, 0, INF, 0},
            {"not to infinity", [](double x) { return x; }, 0, 1, 0}};
    for (const Case& c: cases) {
        const auto v = integrateToInfinity(c.f, c.from, c.to);
        EXPECT_FALSE(v) << c.name << " gave " << v.value_or(0);
    }
}
