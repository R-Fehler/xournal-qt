// A trial: calculates a few things with libqalculate and compares; exit code 1 when one is wrong.
#include <chrono>
#include <cstdio>
#include <string>

#include <libqalculate/qalculate.h>

int main() {
    using Clock = std::chrono::steady_clock;
    const auto ms = [](Clock::time_point from) {
        return std::chrono::duration<double, std::milli>(Clock::now() - from).count();
    };
    auto t = Clock::now();
    new Calculator();
    CALCULATOR->loadGlobalDefinitions();
    CALCULATOR->useDecimalPoint();  // (0.5, whatever the system's language)
    std::printf("loaded in %.0f ms: %zu units, %zu functions, %zu variables\n", ms(t), CALCULATOR->units.size(),
                CALCULATOR->functions.size(), CALCULATOR->variables.size());
    PrintOptions print;
    print.number_fraction_format = FRACTION_DECIMAL;
    EvaluationOptions eval;
    eval.parse_options.angle_unit = ANGLE_UNIT_DEGREES;
    const struct {
        const char* in;
        const char* out;
    } cases[] = {{"1/3+1/6", "0.5"},
                 {"sin(30)", "0.5"},
                 {"12 kN / (20 mm^2) to MPa", "600 MPa"},
                 {"integrate(x^2; 0; 3)", "9"},
                 {"diff(x^3; x; 1; 2)", "12"},
                 {"5!", "120"},
                 {"sqrt(2)^2", "2"},
                 {"0.1+0.2", "0.3"},
                 {"100!/98!", "9900"},
                 {"command(\"echo\"; \"1\")", nullptr}};
    int wrong = 0;
    for (const auto& c: cases) {
        t = Clock::now();
        const std::string r = CALCULATOR->calculateAndPrint(c.in, 2000, eval, print);
        const bool ok = !c.out || r == c.out;
        wrong += !ok;
        std::printf("%s %-28s = %-12s %.1f ms\n", c.out ? (ok ? "ok   " : "WRONG") : "     ", c.in, r.c_str(), ms(t));
    }
    return wrong != 0;
}
