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

- A **cell** is a fenced code block (three or more back ticks or tildes) whose first word is `calc`. It is a block of the text itself:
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
- **Names** have letters, digits and `_`, up to 32, or are a Greek letter: `F`, `sigma_max`, `load`, `σ_1`. The part behind the first
  `_` is written below. `to`, `pi`, `ans` and the like are taken.
- **A name without a value is an error** at its line, with the name: `F / A` is never one farad by one ampere. A word is a unit only
  where a unit belongs: behind a number, a bracket or another unit, in a chain of units (`5 kg m / s^2`), after `to`. A single
  capital letter behind a sign with spaces around it (`12 kN / A`) is a value. A constant has its long name (`speed_of_light`).
- **A name of the document wins** over a unit, function or constant of that name: after `min = 4`, `min + 1` is 5. Where both could be
  meant it is an error that says so: `9.81 m/s^2` or `3 m` after `m = 5 kg` (write `3 * m` for the value, `9.81 N/kg`, or call it
  `m_1`), and `load(3)` after `load = 3 kN`.
- `x`, `y` and `z` are unknowns inside `solve`, `integrate`, `diff`, `sum` and the like, elsewhere names like others. Angles without
  a unit are radians, `log(x)` is the natural logarithm, as in Pro.
- Not available: what gives something else each time (`rand`, `now`), currencies (their rates change), and what Pro has not either
  (files, commands).
- After a line that failed its name has no value, also when it had one before: the lines below say so too, instead of going on
  with the old one.

What is written: each line as it was read, in the order typed, then its result, exact and, where that differs, as a decimal
(`= \frac{1}{3} \approx 0.3333333333`, ten digits). A number with its unit has nothing to add. More than 15 lines are several blocks, so
that they can be divided between pages. An error is in the file as `\textcolor{red}{A=\,?}` (a missing value) or a red question mark,
without words, as a file has no language; what is wrong is said in the app.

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

## A document has values of its own

The cells of a text have a session of their own (`calc::Session`, [calculator.md](calculator.md)) and never see what the calculator
has: the same file gives the same results on every computer. A Markdown box on a page and the text of a page are each a text of their
own, so two boxes do not share values.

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
  paragraph. Ans becomes the calculation it stood for. Values and functions they use and the document does not have are offered along
  (`A = 20 mm^2`); each can be left out.

There is no typing from the calculator straight into a cell, on purpose.

Code: `CellsControl` (`app.cells`), `CellPill.qml`, `CellAlongDialog.qml`; `changeBeside` of `MarkdownEditor` and `SourceDocument`
writes results into the last step. A build without GMP/MPFR has no calculator: cells are code blocks there, and what stands below
them stays.

Tests: `MdCells*`, `MdEditSet*` (`-L markdown`), `CalcCell*`, `CalcSheet*`, `CellLines*` (`-L calc`), `CalcCells*` (`-L ui`).

## Limits

- The text of a reference document beside the page is not watched while it is being written.
- `9.81 m/s^2` is an error in a document with a value `m`: `N/kg`, or another name for the value.
- On the device: not tried on a phone or tablet yet.
