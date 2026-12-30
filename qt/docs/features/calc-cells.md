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

Code: `CalcCell` (the language, without the engine), `Engine` with `Request::cell`, `Sheet` (the cells of a document) in `qt/src/calc/`.

