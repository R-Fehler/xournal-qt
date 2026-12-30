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

