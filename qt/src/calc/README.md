# calc: the calculator without its window

Target `xqt-calc` (`qt/cmake/XqtCalc.cmake`; not there without GMP, MPFR and libxml2).

| Class | Job |
| --- | --- |
| `Formula` | the formula being entered: rows, parts with boxes, the cursor; as TeX (with a mark at each place of the cursor), as an expression, and as LaTeX, Typst or for Qalculate to paste elsewhere |
| `CalcSymbols` | what a key or a word stands for: signs, functions, units, constants, letters |
| `readFormulas` | what is pasted: LaTeX, Typst, Qalculate or plain text to `Formula`s, with the pieces it did not understand |
| `integrateToInfinity` | integrals to ∞ by numbers, with Boost.Math (`qt/3rdparty/boost-math`) |
| `Engine` | libqalculate behind a plain interface: one thread, a time limit, exact and decimal results as TeX and text |
| `CalcCell` | the language of a `calc` cell in Markdown: its lines, what its words may mean, a line as a row of TeX |
| `Sheet` | the `calc` cells of one document from top to bottom, with a session of the engine of their own |
| `Session` | what both ways in share: the values, the functions, the calculations done, the file they are kept in |
| `ProLine` | the line of the engine's own language: suggestions, the lists of names |
| `Calculator` | the keys, SHIFT / ALPHA / STO / RCL, the units and constants, CALC, what is copied and pasted: `app.calculator` |

**May depend on**: Qt Gui (the clipboard) and libqalculate (`Engine` only). Not on the session, the canvas or the app.

**Threads**: `Engine` has one, the only one that touches libqalculate (global state); its answers come back to the GUI thread.

**Tests**: `qt/tests/calc` (label `calc`). **Docs**: [the calculator](../../docs/features/calculator.md), [cells in Markdown](../../docs/features/calc-cells.md).
