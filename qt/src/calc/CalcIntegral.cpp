#include "CalcIntegral.h"

#include <cmath>
#include <stdexcept>

#define BOOST_MATH_STANDALONE
#include <boost/math/quadrature/exp_sinh.hpp>
#include <boost/math/quadrature/gauss_kronrod.hpp>

namespace xqt::calc {
namespace {
constexpr double TOLERANCE = 1e-10;  // (of the integral of |f|; ten digits are shown)

struct Part {
    double value = 0;
    double size = 0;  ///< the integral of |f|
};

/// ∫ f from 0 to ∞. An integral that is not finite also gives a number, which depends on how far out it was looked at: so one
/// method has to be sure of its result twice, with x stretched differently, and find the same.
std::optional<Part> fromZero(const std::function<double(double)>& f) {
    using namespace boost::math::quadrature;
    static const exp_sinh<double> doubleExponential;
    const auto twice = [&](auto&& method) -> std::optional<Part> {
        std::optional<Part> first;
        for (const double stretch: {1.0, 7.3}) {
            double error = 0;
            Part p;
            try {
                p.value = method([&](double x) { return stretch * f(stretch * x); }, &error, &p.size);
            } catch (const std::domain_error&) {
                return std::nullopt;
            } catch (const boost::math::evaluation_error&) {
                return std::nullopt;  // (f has no value somewhere)
            }
            if (!std::isfinite(p.value) || !std::isfinite(p.size) || !(p.size > 0) || !(error <= TOLERANCE * p.size) ||
                (first && !(std::abs(first->value - p.value) <= TOLERANCE * p.size))) {
                return std::nullopt;
            }
            first = p;
        }
        return first;
    };
    // The first is right with a singularity at 0 (e⁻ˣ/√x) and a slow end; the second does not go as near to 0, where a
    // function like x³/(eˣ−1) has no digits left
    if (const auto p = twice([](auto g, double* error, double* size) { return doubleExponential.integrate(g, 1e-11, error, size); })) {
        return p;
    }
    return twice([](auto g, double* error, double* size) {
        return gauss_kronrod<double, 31>::integrate(g, 0.0, std::numeric_limits<double>::infinity(), 10, 1e-11, error, size);
    });
}
}  // namespace

std::optional<double> integrateToInfinity(const std::function<double(double)>& f, double from, double to) {
    if (std::isnan(from) || std::isnan(to) || (std::isfinite(from) && std::isfinite(to)) || from == to) {
        return std::nullopt;
    }
    if (from > to) {
        const auto turned = integrateToInfinity(f, to, from);
        return turned ? std::optional(-*turned) : std::nullopt;
    }
    // From both ends: each half has to be finite by itself (∫ x from −∞ to ∞ is not 0)
    const double middle = std::isfinite(from) ? from : std::isfinite(to) ? to : 0;
    Part sum;
    if (std::isinf(to)) {
        const auto p = fromZero([&](double x) { return f(middle + x); });
        if (!p) {
            return std::nullopt;
        }
        sum = *p;
    }
    if (std::isinf(from)) {
        const auto p = fromZero([&](double x) { return f(middle - x); });
        if (!p) {
            return std::nullopt;
        }
        sum = {sum.value + p->value, sum.size + p->size};
    }
    return std::abs(sum.value) < TOLERANCE * sum.size ? 0 : sum.value;
}

}  // namespace xqt::calc
