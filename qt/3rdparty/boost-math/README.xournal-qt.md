# Boost.Math (vendored, a part)

Integrates numerically to infinity for the calculator (`qt/src/calc/CalcIntegral.cpp`).

- Upstream: https://github.com/boostorg/math, tag `boost-1.90.0`.
- Files: of `include/` only what `boost/math/quadrature/exp_sinh.hpp` and `gauss_kronrod.hpp` include, directly or not (also
  behind `#if`, so it is the same for every compiler), and `LICENSE`. Unchanged.
- License: Boost Software License 1.0 (`LICENSE`).
- Header only, used with `BOOST_MATH_STANDALONE`: nothing else of Boost is needed, nothing is linked.

To update it: unpack a release's `include/`, collect the includes of the two headers again, replace `include/`, run
`xqt-calc-tests`.
