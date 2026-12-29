# The calculator

A calculator beside the page, with the keys where a school calculator has them, real fractions, roots, powers and integrals
to fill in, and units. **A prototype** (branch `qt/calculator`): what is missing is at the end.

⋮ → Tools → Calculator, or Ctrl+Alt+C. On a desktop and a tablet it is a panel at the right that its title moves; on a phone a
sheet from the bottom. It is not modal: the page stays usable, and a click on it gives the keyboard back to the page.

## Using it

- **Keys**: a tap presses a key. What SHIFT and ALPHA make of it stands above it in their colours; **holding** a key is SHIFT
  with it. `hyp` before sin, cos, tan.
- **The formula** is entered as it looks. The fraction key takes the value before it as its numerator; the arrows go through
  the boxes, up and down between numerator and denominator or a sum's limits; a tap puts the cursor anywhere. DEL behind a
  fraction goes into it; at the start of its first box it takes the fraction away and keeps what was in it.
- **The result** shows small while typing, large after `=`. A fraction, roots and multiples of π are shown as such when they are
  short; **S⇌D** changes to the decimal and back, **ENG** to exponents in steps of three.
- **Going on** after `=`: a sign continues with Ans, a digit starts anew, an arrow goes back into the formula. A tap on an
  earlier calculation brings it back.
- **Memory**: Ans, PreAns, STO / RCL with A-F, X, Y, M, and M+ / M−. SHIFT AC forgets all of it and the history.
- **x** is the variable of ∫, d/dx, Σ and Π; SHIFT x **solves** the equation (`=` is ALPHA x) or the expression = 0 for it.
- **UNIT** lists units (`12 kN ÷ 20 mm²` is `600 MPa`), SHIFT UNIT or SHIFT 7 constants; SHIFT 8 converts (`3.5 bar ▸ psi`).
- **DEG** changes to RAD and GRA.
- **Keyboard**: digits, `+ - * : ^ ( ) ! % ; x`, `/` for a fraction, Enter, Backspace, Delete (AC), the arrows, Escape closes.

`6÷2(1+2)` is 1: a multiplication without its sign comes before × and ÷, as on most school calculators.

## How it works

| Part | What |
| --- | --- |
| `calc/CalcFormula` | the formula as a tree of rows and boxes, with the cursor; written out as TeX and as an expression. No Qt |
| `calc/CalcEngine` | libqalculate, the only file that includes it: one calculator per process, on a thread of its own, with a time limit |
| `calc/Calculator` | the keys (one table), SHIFT and the others, the history: `app.calculator` |
| `quick/FormulaItem` | a TeX formula in the scene (MicroTeX), with a cursor |
| `CalculatorPanel.qml`, `CalculatorKey.qml` | the panel |

**The cursor in a formula.** MicroTeX does not say where a part of a formula ends up. So at every place the cursor can be, the TeX
has a rule without width in a colour of its own (`#e00000` + the place's number). The laid out formula is a list of shapes with their
colours: the marks give each place's position and the size of the text there. Drawing the cursor, letting it blink and
finding the place under a tap need no new layout.

**libqalculate** is compiled with the app from a pinned release (`qt/cmake/XqtQalculate.cmake`), static, with its units and
constants compiled in, and without what reaches outside: no exchange rates from the web, no gnuplot, no functions that run a
command. It needs GMP, MPFR and libxml2; a build without them has no calculator. Calculations run on the engine's thread with
libqalculate's own time check: its other way starts a thread and kills it, which Android cannot and nobody should.

**Tests**: label `calc` (the formula, the keys with the real engine), `CalculatorUiTest` in the UI tests.

## Before it is merged

- GMP and MPFR in the builds: `libmpfr-dev` in `linux-deps.sh` and the .deb's dependencies, MSYS2's `gmp` and `mpfr`, Homebrew's, and
  `gmp` and `mpfr` in `vcpkg.json` (tried on Windows, macOS and Android: `.github/workflows/xqt-calc-trial.yml`, which then goes, with
  `qt/spikes/qalculate`).
- libqalculate (GPL 2 or later), GMP and MPFR (LGPL) in the list of licences.
- Kept over a restart: the angle's unit, the memories, the history.
- Missing: CALC (asking for the variables), matrices, statistics, tables, distributions, Pol / Rec, complex numbers beyond `i`,
  its texts in German.

## On the device

- [ ] Two thumbs, fast: is every tap a key, and is holding for SHIFT not hit by accident?
- [ ] The sheet on a phone: are the keys big enough, and is enough of the page left?
- [ ] The pen: a tap into a small exponent puts the cursor there.
