# calc: the calculator without its window

Target `xqt-calc` (`qt/cmake/XqtCalc.cmake`; not there without GMP, MPFR and libxml2).

| Class | Job |
| --- | --- |
| `Formula` | the formula being entered: rows, parts with boxes, the cursor; as TeX (with a mark at each place of the cursor), as an expression, and as LaTeX, Typst or for Qalculate to paste elsewhere |
| `CalcSymbols` | what a key or a word stands for: signs, functions, units, constants, letters |
| `readFormulas` | what is pasted: LaTeX, Typst, Qalculate or plain text to `Formula`s, with the pieces it did not understand |
| `integrateToInfinity` | integrals to ∞ by numbers, with Boost.Math (`qt/3rdparty/boost-math`) |
| `Engine` | libqalculate behind a plain interface: one thread, a time limit, exact and decimal results as TeX and text |
| `ProLine` | the line of the engine's own language: results, suggestions, the functions |
| `Calculator` | the keys, SHIFT / ALPHA / STO / RCL, the units and constants, CALC, the history and what is copied of it, the file it is kept in: `app.calculator` |

**May depend on**: Qt Gui (the clipboard) and libqalculate (`Engine` only). Not on the session, the canvas or the app.

**Threads**: `Engine` has one, the only one that touches libqalculate (global state); its answers come back to the GUI thread.

**Tests**: `qt/tests/calc` (label `calc`). **Docs**: [the calculator](../../docs/features/calculator.md).
