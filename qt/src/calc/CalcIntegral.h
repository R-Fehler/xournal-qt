/*
 * xournal-qt: integrals to infinity by numbers, with the methods of Boost.Math, for those libqalculate finds no
 * antiderivative of (qt/docs/features/calculator.md). Knows no libqalculate.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <functional>
#include <optional>

namespace xqt::calc {

/// ∫ f from `from` to `to`, of which at least one is infinite. Nothing where the result is not certain: not finite, swinging
/// without fading (sin x / x, though that one is), or a peak so narrow that nothing of it was seen. What `f` throws goes through.
std::optional<double> integrateToInfinity(const std::function<double(double)>& f, double from, double to);

}  // namespace xqt::calc
