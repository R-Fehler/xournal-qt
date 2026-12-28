#set document(title: "Drag of a sphere")
#set page(paper: "a4", margin: 2.5cm, numbering: "1")
#set heading(numbering: "1.1")
#set text(lang: "en")
#set math.equation(numbering: "(1)")

#align(center, text(20pt)[*Drag of a sphere*])

#outline()

= Introduction <introduction>
A sphere in a stream feels a *force*. The measurements of @stokes1851 are the oldest.
Two spaces of words: naïve, Größe, 測定.

$ F_D = 1/2 rho v^2 C_D A $ <drag>

== Setup
#figure(
  image("pictures/tunnel.png", width: 40%),
  caption: [The tunnel],
) <tunnel>

As @tunnel shows, @drag needs the area of the sphere.

#figure(
  table(
    columns: 3,
    table.header[Speed][Force][Coefficient],
    [10], [0.30], [0.47],
    [20], [1.18], [0.46],
  ),
  caption: [Measured values],
) <values>

#include "chapter.typ"

#pagebreak()

= Evaluation
The program that made @values:

```python
def force(speed):
    return 0.5 * 1.2 * speed ** 2 * 0.47
```

- first point
- second point
  + numbered

Read from a file: #csv("values.csv").at(1).at(0).

#bibliography("sources.bib")
