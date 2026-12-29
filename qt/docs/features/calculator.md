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
- **The result** shows small while typing, as a decimal, and large after `=`: as a fraction, with roots or multiples of π when
  that is short. **S⇌D** changes to the decimal and back, SHIFT S⇌D to a mixed fraction, **° ′ ″** to degrees, minutes and
  seconds, SHIFT ° ′ ″ (FACT) to prime factors, **ENG** to exponents in steps of three.
- **Real numbers**: `√−4` or `sin⁻¹ 2` has no real result and says so; with an `i` in the formula it is calculated with complex
  numbers. What libqalculate leaves standing (`tan 90°`, `0⁰`) has no result either.
- **Going on** after `=`: a sign continues with Ans, a digit starts anew, an arrow goes back into the formula. A tap on an
  earlier calculation brings it back.
- **Memory**: Ans, PreAns, STO / RCL with A-F, X, Y, M, and M+ / M−. SHIFT AC forgets all of it and the history.
- **CALC** (SHIFT =) asks for the value of each letter in the formula and calculates it; `=` alone keeps the old value, and CALC
  again starts over with others.
- **x** is the variable of ∫, d/dx, Σ and Π. A formula with a `=` of its own (ALPHA x) is an **equation** and `=` solves it for x;
  SHIFT x solves the expression = 0. Only real solutions.
- **Pol / Rec** (SHIFT + and −): `Pol(x; y)` gives r and θ, `Rec(r; θ)` x and y; Ans is the first of them.
- **UNIT** lists units (`12 kN ÷ 20 mm²` is `600 MPa`), SHIFT UNIT or SHIFT 7 constants; SHIFT 8 converts (`3.5 bar ▸ psi`).
- **DEG** changes to RAD and GRA.
- **Keyboard**: digits, `+ - * : ^ ( ) ! % ; x`, `/` for a fraction, Enter, Backspace, Delete (AC), the arrows, Escape closes.

**Copying.** The copy button asks for the form: LaTeX (for Markdown), Typst, a Qalculate expression, or the result only
(SHIFT 0 too). The formula with its result goes into the line of a text (`$…$`). Ans and the letters are written as the value they
had, a rounded result with ≈, a conversion without its target.

**The history** (its button at the top, or holding a calculation in the display) takes the place of the display and the keys. A tap
chooses calculations; copied, they are one block below each other, lined up at their `=` (`aligned` in LaTeX), in the order they
were calculated. The bin removes them, "Use again" puts one back into the display.

The memories, the last 100 calculations and the angle's unit are kept over a restart (`calculator.json` in the app's config folder).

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
- Missing: matrices, vectors, statistics, tables, distributions, complex numbers beyond `i` (no angle form), its texts in German.
- A copied Qalculate expression has no angle unit: `sin(30)` depends on what Qalculate is set to.

## On the device

- [ ] Two thumbs, fast: is every tap a key, and is holding for SHIFT not hit by accident?
- [ ] The sheet on a phone: are the keys big enough, and is enough of the page left?
- [ ] The pen: a tap into a small exponent puts the cursor there.
