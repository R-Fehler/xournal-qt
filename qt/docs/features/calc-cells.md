# Calculating cells in Markdown

A code block with the language `calc` in a Markdown text is calculated, and its results stand below it, in the file:

````md
```calc
F = 12 kN
A = 20 mm^2
sigma = F / A
```

<!-- xqt:result 5b0c1f9e7a42 -->

$$
\begin{aligned}
F &= 12\,\mathrm{kN} \\
A &= 20\,{\mathrm{mm}}^{2} \\
\sigma  &= \frac{F}{A} = 600\,\mathrm{MPa}
\end{aligned}
$$

<!-- /xqt:result -->
````

It is an ordinary `.md`: another app (GitHub, Obsidian) shows the code and the formulas, and not the comments. The calculating is the
calculator's engine ([calculator.md](calculator.md)); Markdown itself knows nothing of it.

## The form in the file

- A **cell** is a fenced code block (three or more back ticks or tildes) whose first word is `calc` or `js` (below). It is a block of the text itself:
  one in a list, in a quote or in a longer fence (an example) is a code block like any other. One without its last fence is still
  being typed, and not a cell yet.
- Its **output** is what stands between `<!-- xqt:result SUM -->` and `<!-- /xqt:result -->` below it, before the next cell. `SUM`
  is a checksum of what is between them (12 hexadecimal digits of FNV-1a; line breaks of either kind, spaces at the ends of lines
  and empty lines around it do not count, as git and editors change those). It tells whether the text is as the app wrote it.
- Code: `md::cells` (`qt/src/markdown/MdCells.h`), Qt-free, which finds cells and says which change of the text writes an output.

### Only what the app wrote is replaced

An output is replaced or removed only if both comments are there to the letter and the checksum fits. Everything else stays as it is:

| What happened | What the app does |
|---|---|
| Something was changed or written between the comments | The cell's output is left alone from then on |
| The last comment is missing or damaged (the next cell begins, or another output, or the text ends) | The same; nothing after it is touched |
| The checksum is damaged | The same |
| The first comment is gone | What is left is ordinary text; a new output is written above it |
| Text was written between the cell and its output | The output stays where it is, and is still the cell's |
| The cell was deleted, its output not | The output is ordinary text; nothing removes it |

## What is written in a cell

One calculation a line, in the engine's own language as in the calculator's Pro ([calculator.md](calculator.md)):

| Line | Means |
|---|---|
| `F = 12 kN` | a value (`:=` too) |
| `f(x; y) = x^2 + y` | a function |
| `F / A to MPa` | only calculated |
| `# the load` | a remark, also behind a calculation |
| `M = [1 2;` … `3 4]` | an open bracket goes on in the next line |

- **A decimal point, and `;` between values, in every language**, so that a file gives the same everywhere. A comma is an error, not
  guessed at. So is a number behind a number (`1 000`): the engine would read one number.
- **A sign the engine reads as something else is an error** too: `1:3` (a time for it), `~`, `^^`, `5 */ 3`, `1e5.2`, `0x1G`, empty brackets, money.
- **Names** have letters, digits and `_`, up to 32, or are a Greek letter: `F`, `sigma_max`, `load`, `σ_1`. The part behind the first
  `_` is written below. `to`, `pi`, `ans` and the like are taken.
- **A name without a value is an error** at its line, with the name: `F / A` is never one farad by one ampere. A word is a unit only
  where a unit belongs: behind a number, a bracket or another unit, in a chain of units (`5 kg m / s^2`), after `to`. A single
  capital letter behind a sign with spaces around it (`12 kN / A`) is a value. A constant has its long name (`speed_of_light`):
  a letter with or without an index (`rho`, `c_1`, `m_p`) is a value that was not given, but for `mu_0`, `epsilon_0`, `k_B` and `N_A`.
- **A name of the document wins** over a unit, function or constant of that name: after `min = 4`, `min + 1` is 5.
  `load(3)` after `load = 3 kN` is an error, as it could be a product.
- **Behind a number or another unit it is the unit**, also when there is a value of that name: after `m = 5 kg`, `9.81 m/s^2`, `12 kN/m`,
  `3 m` and `5000 mm to m` are of metres, and `3 * m`, `m * g` and `12 kN / m` (with spaces) of the 5 kg. The parameter of a function
  is no exception (`f(m) = 3 m`). Behind `^` it is always the value (`2^m`). In the formula a unit is upright and a value italic. As `3 m g` could be meant as a product, the pill
  says so whenever a word with a value was read as a unit ("m is read as the unit here. For your value write 3 * m"); it is no error.
- `x`, `y` and `z` are unknowns inside `solve`, `integrate`, `diff`, `sum` and the like, elsewhere names like others. Angles without
  a unit are radians, `log(x)` is the natural logarithm, as in Pro.
- `inf` or `infinity` is infinity, also when the document has an `f`. The inverse of a matrix stays on its side in the formula (`A^-1 * r`, not a
  fraction, which would not tell it from `r * A^-1`).
- **Temperatures**: `20 °C` is the temperature, `T2 - T1` of two of them a difference in K, and °C among other units (`W/(m^2 °C)`,
  `1 °C/min`) a difference too. What has a meaning only from absolute zero on, as `T1/T2`, is an error for values in °C; `T1 to K` first.
  (libqalculate would go on with a difference of 60 °C as with 333 K.) `15 °C` typed for a difference is a temperature: type `15 K`.
- Not available: what gives something else each time (`rand`, `now`), currencies (their rates change), and what Pro has not either
  (files, commands).
- After a line that failed its name has no value, also when it had one before: the lines below say so too, instead of going on
  with the old one.

What is written: each line as it was read, in the order typed, then its result, exact and, where that differs, as a decimal
(`= \frac{1}{3} \approx 0.33`). What is typed keeps all its digits; `=` stands only before what is equal, `\approx` before what is
rounded. A number with its unit has nothing to add. More than 15 lines are several blocks, so
that they can be divided between pages. An error is in the file as `\textcolor{red}{A=\,?}` (a missing value) or a red question mark,
without words, as a file has no language; what is wrong is said in the app.

**Decimals**: results have two. One below 1 has two digits that count instead (`0.017`, `0.00042`), so that nothing becomes 0.00; zeros at the
end are left out, and a value with `±` has the digits that say how exact it is. Only what is written is rounded: the next line, a plot
and the `js` cells go on with the exact value. A line **`digits(4)`** (0 to 10) sets it for all results below it, in this cell and the next ones.
It is a line of the document and no setting of the app, so that a file gives the same everywhere. The pill's `− 0.00 +` writes it: into the last such
line up to the cell of the cursor, or a new one at the top of the text's first `calc` cell. It makes no output of a `js` cell old.
`digits` is taken as a name.

`to hex`, `to bin`, `to oct` and `to factors` work as in Pro.

Code: `CalcCell` (the language, without the engine), `Engine` with `Request::cell`, `Sheet` (the cells of a document) in `qt/src/calc/`.

## When it is calculated

**While the text is being written**, a moment (350 ms) after a change, from the first cell that changed on. A mistake in the line of
the cursor waits a little longer, as the line may not be finished. The results are also brought up to date before the file is saved,
when the writing ends and before the window becomes read only (at most 1.5 s, else the file keeps the older ones).

**A text that is only opened, read or shown is never calculated or changed.** Its results stand in the file. When writing in it
begins, results that are not right are put right (somebody changed the file elsewhere). A result that is right is not touched, so
the file does not count as changed.

A calculation that takes too long is an error; if there is a result from before, that stays: a slow computer takes nothing
away from what a fast one found.

### Undo, the cursor, the view

- **Results belong to the step that caused them.** A digit typed and its new results are one step back and one step forward, and the
  cursor goes to the digit, not to the results.
- The cursor and the selection stay with their words, and the line of the cursor stays where it is on the screen when results above
  it become longer.
- In the source ([source-editor.md](source-editor.md)) results wait while steps can still be done again, as a change would take
  them away; they come with the next change or when the file is saved.

### Plots in a `calc` cell

`integrate(f)` is the antiderivative, `integrate(f; from; to)` the integral. The variable is `x` if it is not said: `integrate(y^2; y)`,
`integrate(y^2; 0; 3; y)`. What is left empty is left out (`integrate(f; )`), one limit without the other is an error.

**A function of an integral or a derivative**: `A(x) = integrate(x)`, `A(x) = diff(x^2)`. Its formula is found before a value is put in, with the
values the document has at the call, and the row shows it. The constant `C` is taken as 0 then, which the row (`(C = 0)`) and a note at the cell say.
One condition gives it: `A(x) = dsolve(diff(y; x) = x; 5; 2)` is the function with y' = x and y(2) = 5 (the value first, then where). When the
constant is not only added (`y' = -2y`) a condition is needed. `A = integrate(x)` is an error that says to write `A(x)`. All of the mathematics
is Qalculate's; each formula is read again and compared before it is used. Code: `openCalls`, `solvedBody`, `solved` in `CalcEngine.cpp`.
Tests: `CalcSheetTest.aFunctionOfAnIntegral`, `aDifferentialEquation`, `aFormulaIsNoValue`.

A line that is only `plot(…)` draws a picture between the results, and draws it again when a value changes:

````md
```calc
q = 5 kN/m
L = 4 m
M(x) = q*x*(L-x)/2
plot(M(x) to kN*m; x; 0 m; L)
```
````

| | |
|---|---|
| `plot(sin(x))` | from −10 to 10 |
| `plot(M(x); 0 m; L)`, `plot(h(t); t; 0 s; 3 s)` | from where to where; the letter is `x` unless another is given |
| `plot([sin(x); cos(x)]; 0; 6)` | several, with their formulas as names; they need the same unit |
| `plot(v)`, `plot(t; v)` | lists of numbers |

- **Units**: the axes say theirs ("x in m", "M(x) in kN·m"), chosen as for results: a moment would be in kJ, and `plot(M(x) to kN*m; …)` asks for
  another. With units a plot needs
  its limits.
- A curve follows the rules of a function of the document, and its letter is its own, also when the document has a value `x`.
- For colours, titles and other kinds of plot there are `js` cells; the picture is drawn by the same code.
- **The file** is one like that of a `js` cell (below): `beam.assets/plot.svg`. The first comment of the output and the last line of the file have the
  checksum of the pictures (`ran=…`), so the file is only written when a curve changes, and after an undo it is drawn again. A document that was
  never saved has no place for it: the pill says so, and the plot comes with the next change after it was saved. Closed without saving, the
  file beside a `.md` may show the newer curve until something is written.
- **In a PDF or a `.xopp`** (a text document, a page's text, a box) the pictures are inside the file, and any PDF viewer shows them on the
  page. A plot drawn again is replaced there on the next save; closed without saving, that of the file is back (`PlotsInsideTest`).
- The engine calculates the points on its own thread, at most 4 seconds.

Code: `plot` in `CalcEngine.cpp`, `Engine::setPlotter`, `plugins::plotOf`, `CellsControl::written`.

## `js` cells: only on Run

A code block with the language `js` is JavaScript whose output is written below it, in the same form. It **never runs by itself**: not
when a file is opened, not while typing, only when **Run** is pressed, on the pill of the cell the cursor is in. A file from somebody else
does nothing by being opened. A code block that is only an example is an ordinary one until somebody runs it; ` ```javascript ` is
never a cell.

````md
```js
const rows = [1, 2, 3].map(t => ({t: t, work: F * t}))
print(rows)
plot(t => F * t, 0, 3, {title: 'Work', x: 's in m', y: 'W in J'})
```
````

| In a cell | Gives |
|---|---|
| `print(a, b, …)` (`console.log` too) | text, in a block of code, so that nothing in it is read as Markdown |
| `print(list of objects)`, `print(list of rows)` | a table; a first row of names is its head |
| `plot(y)`, `plot(x, y)`, `plot([[x, y], …])` | a plot of numbers; what is no number is a gap |
| `plot(f)`, `plot(f, from, to)`, `plot([f, g], from, to)` | functions; without limits over what else is in the plot, else from −10 to 10 |
| `plot([{x, y, label, …}, …])` | several curves, each with options of its own |
| `scatter`, `bar`, `hist`, `errorbar`, `fill_between`, `semilogx`, `semilogy`, `loglog` | the other kinds of plot, see below |

- **Run runs the cells before it too**, from the top, in a fresh engine: `let n` in one cell is known in the next. Of the ones before, only
  those get a new output that have none or an old one. A name can be declared once in a document, and a
  function is there from its cell on, not in the cells before it.
- **The values of the `calc` cells above** are there by their names, as plain numbers in SI units (`F = 12 kN` is 12000), vectors as lists,
  matrices as lists of rows. They hide nothing of JavaScript.
- **An output older than its code stays, and is marked**: "Older than the code" at its upper right corner, wherever the cursor is, while the
  document can be written, and on the pill. A tap on the mark puts the cursor into the cell, where Run is. The marks are drawn over the
  pages: no file, print or export has them. The first comment has a second checksum for that (`ran=…`): of this cell's code, of the
  `js` cells before it, and of the `calc` cells above if they define a name that is used (then any change in them counts).
- **Run all**, beside Run when the document has more than one `js` cell, runs all of them, in all texts, and writes all their outputs, as one step to
  undo. Outputs changed by hand stay. If a cell fails, no output is written.
- **An error**, or anything else that is thrown, is said on the pill, with its line. Nothing is written then, and the output from before stays.
- A run is one step to undo.
- **A plot** is an SVG in the document's folder of pictures (`beam.assets/plot.svg`, `plot-2.svg`; [md-images.md](md-images.md)) and
  an ordinary image line. Run again, it is written over if the file is as the app wrote it (a checksum in its last line) and
  nothing else in the text shows it; else the new one gets another name. Undo takes back the text and not the file: after an undo a
  plot written over shows the newer curve. The last line of the file says which run it is of (`ran=…`, as in the text), so such a plot
  is marked as well, until the cell is run again. A plot without it (made before there was one) is only marked by its code. A document that was never saved has no place for pictures.

What `print` shows: numbers with ten digits (from 10⁹ on with 15), what a file cannot hold (a NUL, an escape sequence) as `�`. The ticks
of a plot have as many digits as tell one from the next.

### Plots, with Matplotlib's words

Options are the last argument, in `{…}`, as JavaScript has no `color='red'`. Each call is a finished plot: there is no `show()`, and
several curves are one list. An option that does not exist is an error that names those that do.

```js
plot(x => Math.exp(-x) * Math.cos(5 * x), 0, 4, {label: 'model', color: 'red', linestyle: '--', xlabel: 't in s', ylim: [-1, 1]})
plot([{x: t, y: v, label: 'measured', kind: 'errorbar', yerr: 0.2}, {y: x => 9.81 * x, label: 'model'}], {title: 'Fall'})
```

| | |
|---|---|
| Of a curve | `label`, `color` (a name, `#rrggbb`, `C0` to `C9`, a letter), `linestyle` (`-`, `--`, `:`, `-.`, `none`), `linewidth`, `marker` (`. o s ^ v D x + *`), `markersize`, `alpha`, `fmt` (`'r--o'`, also in front of the options); short: `c`, `ls`, `lw`, `ms`. Said in the options of the plot they are for all curves |
| Of the plot | `title`, `xlabel`, `ylabel`, `xlim`, `ylim`, `xscale: 'log'`, `yscale: 'log'`, `grid: false`, `legend: false`, `figsize` (inches, `[5, 3.125]`), `aspect: 'equal'`, `axhline`, `axvline` (a number or a list) |
| `scatter(x, y)` | dots |
| `bar(x, y)` | bars, `width` for theirs; `x` may be names (`['Mon', 'Tue']`), as in `plot` too |
| `hist(data)` | how often: `bins` (a number, or the edges), `range`, `density: true` |
| `errorbar(x, y, {yerr, xerr})` | ± a number, a list, or `[below, above]` |
| `fill_between(x, y, y2)` | the area between them (`y2` is 0 when it is left out) |
| `semilogx`, `semilogy`, `loglog` | `plot` with logarithmic axes; what is not above 0 is a gap |
| `kind` | in a list of curves: `'plot'`, `'scatter'`, `'bar'`, `'errorbar'`, `'fill_between'` |

- The older names `x`, `y` (of the axes), `name` and `points: true` still work.
- A function is sampled where it bends, with gaps at jumps and poles (the function plotter's `sample.mjs`), and a pole does not say how high
  the plot is: `plot(Math.tan)` can be read. On a logarithmic axis it is sampled in the logarithm.
- Bins, the ticks of logarithmic axes and the names of colours are D3's (`qt/3rdparty/d3`); the SVG is our own (`svgOf`), without
  clip paths or styles, so that every program shows it.
- These names are the user's too: `const bar = 5` or a value `bar` of a `calc` cell hides the function.
- There are no 3D plots, heat maps, `subplots` or animations.

**What it cannot do**: files, network, anything of the app; `import` does not work. It stops after 2 seconds, and gives at most 20,000
characters, tables of 500 rows and 30 columns, 10 plots of 20,000 points. It works on a thread of its own, so the app goes on meanwhile. A single
long call inside the engine (sorting a huge list) is only stopped when it comes back; there is no limit for memory. Both are so for plugins too.

**Before the document is saved**, also with Save as, when closing or quitting, and before it is exported, printed or shared, a dialog asks if
outputs are older than their code: "2 plots are older than their code (pages 1 and 3)". Nothing is written before the answer.
- **Run all and save** (Enter) runs the cells from the top down to the last old one, writes all old outputs as one step, and goes on. A cell that was
  never run is not an old output and gets none. If a cell fails or takes too long, nothing is saved: the dialog says the page, the line
  and why, and has **Go to the cell**.
- **Save as it is** is remembered for exactly this state while the document is open: it asks again after a code, a value that is used or a
  plot changed. The marks stay.
- **Cancel** (Esc) leaves the document unsaved, and the window open.

Autosaves and the copies for a crash never ask and never run anything. Nor does a file from somebody else run anything: it asks when it is saved.

Code: `CellScript`, `cell.mjs` and `plot.mjs` (`qt/src/plugins/`), `MarkdownImages::savePlot` and `plotRun`, `CellsControl::run`, `CellsStale.cpp` and
`CellStaleMarks.qml` (the marks), `CellsControl::runAll` and `staleToAsk` with `StaleCellsDialog.qml` (`win.withFreshCells`, the question).

## A document has values of its own

The cells of a text have a session of their own (`calc::Session`, [calculator.md](calculator.md)) and never see what the calculator
has: the same file gives the same results on every computer.

**All Markdown texts of a document of pages are one sheet**, as in a notebook: the texts of the pages, the boxes and the texts of sticky
notes, in the order they are read. That is by page, then from top to bottom, and those beside each other (their tops within 8 points) from
left to right. A page's text that flows over several pages is one text, at its first page. A cell sees the values of all cells before
it; a later definition replaces an earlier one from there on. A value that is only defined further down is missing, and the pill says that
it is further down. Texts on hidden layers do not count. A `.md` file is one text and has no others.

- **While a text is being written**, its results are calculated with the values of the texts before it, and right after them those of the
  other texts, which change on the page at once. All rules for outputs hold for them too: only what the app wrote is replaced, and
  what is right is not touched.
- **They are one step with the edit that caused them**: one undo on the page takes all of them back. In a text being written Ctrl+Z goes
  back in that text, and the others follow. Cancel (the panel beside the page) leaves the others as they were.
- **Nothing happens unless something was written** in a text with `calc` cells (or one that had some): not by opening, reading, or
  putting the cursor somewhere.
- `js` cells use the `calc` values of the whole document above them, and run after the `js` cells of the texts before. The outputs of those
  in other texts are left as they are.
- "Open in calculator" has the values up to the cell, counted through the document, and "Insert into cell" knows what the texts
  before define.

Cost: looking for cells takes 3.5 ms in a document of 300 pages with 3000 boxes (measured on a desktop), once in each pause of the
typing, and only when the text being written has cells. A text without cells costs nothing more.

Code: `cellTexts` (`qt/src/canvas/CellTexts.h`), `md::cells::readingOrder`, `MarkdownSession::changeOther` (a text that changes in the step
of another), `CellsControl::writeOthers`.

## On the screen

- **Calculation**, the calculator's sign among the blocks of the formatting bar ([md-editor.md](md-editor.md)), makes an empty cell.
  ` ```calc ` typed does the same.
- With the cursor in a cell or its results a **pill** is at the lower edge of the text (at the upper one when the cursor is low). It
  says what is wrong in the cursor's line (else the first thing that is), and has:
  - **Open in calculator**: the calculator opens with the values of the document up to this cell ("Values from beam.md"), to try
    things out. It is a copy, made again each time: what is changed there does not come back into the document.
  - **Write new ones**, when results were changed by hand: they become ordinary text, and new ones are written above them. One step
    to undo.
- **Insert into cell** in the calculator, while a Markdown text is being written: below its history, for the calculations selected,
  and in the menu of a result of Pro. They become lines of the cell at the cursor (`sigma = F / A`), else a new cell below the
  paragraph. In the calculator a value wins over the unit everywhere, so a value behind a number gets its sign: `3 m` becomes
  `3 * m`. Ans becomes the calculation it stood for. Values and functions they use and the document does not have are offered along
  (`A = 20 mm^2`); each can be left out.

There is no typing from the calculator straight into a cell, on purpose.

Code: `CellsControl` (`app.cells`), `CellPill.qml`, `CellAlongDialog.qml`; `changeBeside` of `MarkdownEditor` and `SourceDocument`
writes results into the last step. A build without GMP/MPFR has no calculator: cells are code blocks there, and what stands below
them stays.

Tests: `MdCells*`, `MdEditSet*` (`-L markdown`), `CalcCell*`, `CalcSheet*`, `CellLines*` (`-L calc`), `CellScript*`, `CellPlots*` (`-L plugins`; `XQT_PLOT_SHOTS=<folder>` keeps their pictures), `CalcCells*`,
`CellTexts*`, `JsCells*`, `StaleCells*`, `StaleSave*` (`-L ui`).

## Limits

- Moving, deleting, pasting or hiding a box or a page, find and replace, and undoing such a step do not calculate anything: the results are
  brought up to date the next time something is written in a text with `calc` cells.
- The text of a reference document beside the page is not watched while it is being written.
- Old outputs are looked for when a document is shown, when writing begins or ends, and after changes in a document that has `js` cells. A box
  with one that is pasted into a document that had none is marked once something is written.
- Not asked about old outputs: a reference document that is saved, folders shared as a zip, and saves the app makes by itself.
- A plot's file is written before the text: if the second of two plots cannot be written (a full disk), the first one is new already. It is
  marked then.
- On the device: not tried on a phone or tablet yet.

## Suggestions

While a word is typed in a cell, on the page and in the source, a list shows what may be meant: the names defined above it (in a `js` cell
also those of the `calc` cells above), in a `calc` cell the calculator's functions, constants and common units, in a `js` cell
JavaScript's words, `Math.`, the methods of lists, the plots and the options in a plot's `{…}`, and snippets (`for`, `table`, `range` …).
**Tab** takes the first, Up and Down choose, Escape closes the list for this word, Ctrl+Space asks for it. **Enter stays a new line** until
one is chosen, as a unit or a name is often complete as it is. A snippet's first place to fill in is selected. In comments and texts in quotes there are none.
A function is listed with its arguments, those in `[…]` may be left out.

**In a function's brackets** its arguments are shown above the line, the one being written marked, with what it is and what it is when it is left
out. The calculator's come from Qalculate itself, those of the user's own functions from their definition, those of JavaScript and the plots
from a list here (`ofScript`). Code: `cellsuggest::signatureAt`, `SignatureHint.qml`. Tests: `CellSignatures`, `CalcCellsUiTest.theSignature*`.

Settings → Editor switches all of this off. In a Markdown box the names of other boxes are not listed.
Code: `qt/src/app/CellSuggestions.*`, `calc::namesFor`; shown by `EmojiCompletion` on the page. Tests: `CalcCellsUiTest.suggestions*`, `CellSnippets.run`.
