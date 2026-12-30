# The calculator

A calculator beside the page, with the keys where a school calculator has them, real fractions, roots, powers and integrals
to fill in, and units.

Its button is at the end of the tools beside the page, in every mode of a document; a text file, which has no tools there while it
is written, has it in the top bar. It can be moved or taken off as every item (toolbox.md); then it is in ⋮ → Tools. Also
Ctrl+Alt+C. An arrangement saved before there was a calculator gets the button once. On a desktop and a tablet it is a panel at the right that its title moves; on a phone a
sheet from the bottom. It is not modal: the page stays usable, and a click on it gives the keyboard back to the page.

## Its size

The left, right and lower edge and the two lower corners size the panel (a finger takes the corners). At first it is as big as a
hand-held calculator on that screen, as far as there is room. Letters and formulas grow with it. Small enough it has fewer keys;
the button in its title goes through the same three stages:

| Stage | What it has |
|---|---|
| full | all keys |
| simple | the numbers and signs where the full one has them, fraction, square, brackets, S⇌D |
| only the display | for the keyboard, which can enter everything; not on a phone |

A stage sized by hand has a button in its title that brings its first size back; the other stages keep theirs.
The stage and each stage's size are remembered per window size class (`layout/<class>/calculator…`).

**Sharp**: the panel, its rows and keys lie on whole pixels. A formula with too little room is laid out smaller
(`FormulaItem::maxWidth`, `maxHeight`), not scaled as a picture; its picture has the screen's pixels and is not smoothed; small
letters get a little more weight, as TeX's thin lines fade on a screen at 100 %.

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
- **Memory**: Ans, PreAns, STO / RCL, and M+ / M−. SHIFT AC forgets all of it and the history.
- **Letters**: all Latin and Greek ones, small and capital are different, also with something below (`F_max`, `σ_1`). On the keyboard
  they are typed (`_` starts what is below; `pi` is π, `sin(` the function); without one they are in a list (ALPHA UNIT), and A-F, X,
  Y, M on their keys. `x`, `e` and `i` stay the variable, Euler's number and the imaginary unit.
- `F = 12 kN` (`=` typed after a letter alone) gives the letter its value, `σ = F/A` the result of the formula.
- `=` **asks** for letters that have no value. **CALC** (SHIFT =) asks for all of them; `=` alone keeps the old value, and CALC
  again starts over with others. M is 0 until something is in it.
- **Integrals** are calculated in radians, whatever the angle's unit: an arc tangent by which ∫ 1/(1+x²) is found is no angle.
  Angles in sin, cos, tan and from their inverses keep the unit chosen (`inRadians` in `CalcEngine.cpp`).
- **∞** is SHIFT 9, or `inf` typed. An integral to ∞ is exact where libqalculate finds its antiderivative (∫ e^(−x²) = √π).
  Otherwise it is a decimal by the methods of Boost.Math (`CalcIntegral`; double exponential, then Gauss-Kronrod): only what one of
  them is sure of to 10 digits twice, with x stretched differently, is a result. So `∫ 1/x` has none, but neither have some that
  are finite: those that swing and fade slowly (∫ sin(x)/x) or fade very slowly. As with every numerical method a narrow
  peak far out can be missed (1 wide at 1000). For an integral that is not finite it may give the antiderivative instead of an error, and
  two of them cancel out: each integral is checked by itself, and nothing with ∞, x or a constant of integration left in it is
  a result. Sums to ∞ have none.
- **±** (SHIFT (−), typed as `±` or `+/-`) gives a value its uncertainty: `(5 ± 0.2) · 3` is 15.00 ± 0.60. It belongs to the value beside it,
  before × and +, and counts for a unit behind both (`5 ± 0.2 mm`, also `5 mm ± 0.2 mm`, `5 ± 2%`). Uncertainties of different values are
  independent (they add as squares); a letter is one value wherever it stands: F − F is 0. The result keeps the digits that say how
  exact it is. Copied and pasted as `\pm`, `plus.minus` and `+/-`.
- **x** is the variable of ∫, d/dx, Σ and Π. A formula with a `=` of its own (ALPHA x) is an **equation** and `=` solves it for x;
  SHIFT x solves the expression = 0. Only real solutions.
- **Pol / Rec** (SHIFT + and −): `Pol(x; y)` gives r and θ, `Rec(r; θ)` x and y; Ans is the first of them.
- **UNIT** lists units (`12 kN ÷ 20 mm²` is `600 MPa`), SHIFT UNIT or SHIFT 7 constants; SHIFT 8 converts (`3.5 bar ▸ psi`).
- **DEG** changes to RAD and GRA.
- **Keyboard**: digits, `+ - * : ^ ( ) ! % ; x`, `/` for a fraction, Enter, Backspace, Delete (AC), the arrows, Escape closes.

**Copying.** The copy button asks for the form: LaTeX (for Markdown), Typst, a Qalculate expression, or the result only
(SHIFT 0 too). The formula with its result goes into the line of a text (`$…$`), a rounded result with ≈, a conversion without its
target. A formula with letters is written with them, then with their values, then the result: `σ = F/A = 12 kN / 20 mm² = 600 MPa`.
Ans is written as the value it had, and for Qalculate all letters are.

**Pasting** (its button, or Ctrl+V): LaTeX, Typst, Qalculate expressions and plain text (`3,5*(2+1)/4`, `12 kN / 20 mm^2`).

- **All that can be copied can be pasted**, and comes to the same. Of `… = 600 MPa` only the formula is taken; an equation with an x
  stays one.
- Of a text only what is between `$…$`, `$$…$$`, `\(…\)` or `\[…\]` is read, when there is any.
- **With other values**: the first `=` after pasting asks for each letter and shows the value it has, `=` alone keeps it. Letters that
  mostly are constants (c, g, G, h, R, σ) are proposed with the constant's value when they have none.
- **Several lines** (`aligned`, or one below the other) are calculated one after the other. `F = 12 kN` waits for its `=`: here
  another value can be entered. The ones after it use the new values. AC stops and drops the rest.
- A single formula without a `=` goes to the cursor when something is being entered.
- **What is not understood is said** above the display, by its name, and that formula is left out: a command it does not know, one that
  cannot be calculated (matrices, <), a missing bracket or limit, a number with two decimal signs (`1.234,5`). Nothing is guessed.
- Degrees in an angle (`sin 30°`) change the calculator to DEG and it says so; a π in an angle while it is set to something else than
  RAD is only pointed out.

**The history** (its button at the top, or holding a calculation in the display) takes the place of the display and the keys. A tap
chooses calculations; copied, they are one block below each other, lined up at their `=` (`aligned` in LaTeX), in the order they
were calculated. The bin removes them, "Use again" puts one back into the display.

## One session, two ways in

The keys and Pro are two views of the same (`Session`): one history, one Ans, one set of values and functions. What one calculates the
other goes on with.

- **In Pro** a calculation of the keys is a line that means the same there: `sin(30 deg)` for sin 30 in DEG, `G := F/A` for G = F/A
  (`Formula::pro`).
- **On the keys** a line of Pro is a formula when they understand all of it and come to the same result; the engine tries that with each
  line (`asOnKeys`). It brings its angle's unit along, and the calculator says so when it changes. Of any other line
  (`mean(1; 2; 6)`) they take the result; of one without a value (`dsolve(…)`) nothing. Lines that failed are only in Pro.
- **Ans** is the newest result. One with unknowns left in it (Pro) cannot be gone on with on the keys, which say so.
- **Your own functions** are on the keys in the list of letters (ALPHA UNIT), below "Defined", with the letters that have a value. They keep
  their radians inside; what is given to them has the keys' unit.
- **Defined** and **Clear results** (below) are in the history of the keys too.

**Several sessions.** Each `Session` has letters, functions, an Ans and a history of its own; the engine keeps them apart by
`Request::session`. The calculator has its own one, kept in the file and the same in every window. Others, a document's, are offered to it with
`Calculator::offer` as long as they live: then "Own values" and "Values from notes.md" are above the display, and the keys and Pro work with the
one chosen. What has been typed stays when it is changed. A Markdown text with calculating cells
does that ([calc-cells.md](calc-cells.md)): "Open in calculator" on a cell, and "Insert into cell" here, below the history and in the menu of a
result of Pro, while such a text is being written.

The values, the functions, the last 200 calculations and the angle's unit are kept over a restart (`calculator.json` in the app's config folder).

`6÷2(1+2)` is 1: a multiplication without its sign comes before × and ÷, as on most school calculators.

## Pro: a line of text

The button `< >` at the top changes the keys for a line in **libqalculate's own language**, with its results above it: derivatives,
antiderivatives, equations with several unknowns, matrices, statistics, some 400 functions. It is one more stage of the panel, with a size of
its own. The header says "with Qalculate"; that opens Qalculate's manual in the browser.

- **While typing** the words it may become are above the line (Tab takes the first), and inside a function's brackets the values it
  takes. Functions, constants and units are offered, by name or by a word of the title: `inch` finds `in`, `speed` finds `speed_of_light`.
- The magnifier lists all **functions, constants and units**, searched by name, title and category, with what each is worth in SI units. Some
  80 common units and 80 constants are shown; **Also rare ones** adds the rest, for the suggestions too (remembered). Rare units can always
  be typed. Prefixes (`mm`, `kPa`) and compound units (`km/h`) are written, not listed; currencies are left out.
- A long expression **wraps** and the field grows with it, up to six lines. **Shift+Enter** starts another line; each is calculated by itself, in
  their order. The panel is wider than the keys, and sized wider it has room for more, not larger letters.
- **Up and Down** (at the first and last line) bring back the lines before; a tap on a result does it too. Held or right-clicked, it is copied as LaTeX, Typst or text.
- Above each result is **how the line was understood**, as a formula. That matters: `ab` may be a unit.
- **Always in radians**: `sin(30 deg)` for degrees. (The limit of sin(x)/x would be π/180 otherwise.)
- **Your own functions**: `f(x) := x^2 + 1`, with up to eight values (`f(a; b) := …`), then `f(3)`, `diff(f(x))`, `integrate(f(x); 0; 3)`. A
  call is calculated as if the definition stood there. A letter in it has the value of now, and one that was forgotten is an error, never a unit of
  that name. A function cannot use itself or take a name Qalculate has.
- **Defined: F, k, f()** above the results names what there is. A tap lists all with their meaning (also the list's fourth part): a tap on
  one writes it into the line, the bin forgets it, **Forget all** (twice) all of them. A name is a value or a function, the newest wins.
- **Clear results** empties the results and keeps what is defined; **Undo clearing** brings them back until the next result. (`CLR ALL` on the keys
  clears both, for good.)
- `F := 12 kN` keeps a value; the letters are the calculator's (a letter with a value comes before a unit of its name). `ans` is
  the last result, also with unknowns.
- `… to MPa` converts, `… to hex` (bin, oct) writes a whole number in that base, `… to factors` takes it apart.
- `;` or `,` between values. Where the language has a decimal comma, a comma between two digits is one: write `;` there.
- `[1 2; 3 4]` is a matrix, `[1; 2]` or `[[1]; [2]]` a column.
- An integral with limits that has no value says so (libqalculate would give the antiderivative); one to ∞ without an antiderivative is
  calculated by Boost.Math as with the keys.
- Not there: what reaches files or programs (`load`, `export`, `plot`, `command`) and `save` or a `:=` inside a formula, which would change
  libqalculate's own names for the calculator too (`ProLine`, `Engine::Private::blocked`).

## How it works

| Part | What |
| --- | --- |
| `calc/CalcFormula` | the formula as a tree of rows and boxes, with the cursor; written out as TeX and as an expression. No Qt |
| `calc/CalcSymbols` | the pieces formulas are made of: signs, functions, units, constants, letters. For the keys and for what is pasted |
| `calc/CalcReader` | reads LaTeX, Typst and plain expressions into formulas, and says what it could not read. No Qt |
| `calc/CalcEngine` | libqalculate, the only file that includes it: one calculator per process, on a thread of its own, with a time limit |
| `calc/CalcSession` | the values, the functions and the calculations done, for the keys and Pro; the file they are kept in |
| `calc/CalcPro` | the line of Pro: suggestions, the lists of functions, constants, units and what is defined |
| `calc/Calculator` | the keys (one table), SHIFT and the others: `app.calculator` |
| `quick/FormulaItem` | a TeX formula in the scene (MicroTeX), with a cursor |
| `CalculatorPanel.qml`, `CalculatorKey.qml`, `CalculatorPro.qml`, `CalculatorDefined.qml`, `CalculatorState.qml` | the panel |

**The cursor in a formula.** MicroTeX does not say where a part of a formula ends up. So at every place the cursor can be, the TeX
has a rule without width in a colour of its own (`#e00000` + the place's number). The laid out formula is a list of shapes with their
colours: the marks give each place's position and the size of the text there. Drawing the cursor, letting it blink and
finding the place under a tap need no new layout.

**Letters** are words of our own in an expression (`xqtF_max`), and numbered variables for libqalculate: its names do not tell `a` from `A`,
and it would take F for a farad.

**libqalculate** is compiled with the app from a pinned release (`qt/cmake/XqtQalculate.cmake`), static, with its units and
constants compiled in, and without what reaches outside: no exchange rates from the web, no gnuplot, no functions that run a
command. It needs GMP, MPFR and libxml2 (`linux-deps.sh`, the CI's MSYS2 and Homebrew lists, `vcpkg.json`); a build without them has no
calculator. Calculations run on the engine's thread with
libqalculate's own time check: its other way starts a thread and kills it, which Android cannot and nobody should.

**Tests**: label `calc` (the formula, the keys with the real engine), `CalculatorUiTest` in the UI tests.

## Limits

- A multiplication without a sign ends at a function, as in books: `\sin 2x \cos x` is sin(2x) · cos(x). `ab` is a · b.
- Missing: integrals to ∞ that swing and fade slowly (∫ sin(x)/x; Boost.Math has Ooura's method, but it also gives numbers for
  some that are not finite), infinite sums.
- With the keys there are no matrices, vectors, statistics, tables and distributions (Pro has them, except tables); no complex numbers beyond `i` (no angle form).
- A copied Qalculate expression has no angle unit: `sin(30)` depends on what Qalculate is set to.

## On the device

- [ ] Pasting formulas from real notes: which are not understood?
- [ ] On a 13 inch screen at 100 %: is the first size right, is every label sharp, do the corners size it with a finger?
- [ ] Pro on a phone: does the sheet stay above the keyboard, and are the suggestions reachable?
- [ ] Two thumbs, fast: is every tap a key, and is holding for SHIFT not hit by accident?
- [ ] The sheet on a phone: are the keys big enough, and is enough of the page left?
- [ ] The pen: a tap into a small exponent puts the cursor there.
