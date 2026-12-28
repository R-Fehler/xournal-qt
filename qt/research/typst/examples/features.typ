#set heading(numbering: "1.")
#set page(margin: 2cm)
#set text(size: 11pt)
= Results <results>
Some *bold* and _italic_ text, `code`, and a #link("https://typst.app")[link].
- a list
+ numbered
$ x = (a + b) / sqrt(2) $
#figure(rect[plot], caption: [Drag against speed]) <drag>
As @drag and @results show.#footnote[A note.]
#table(columns: 2, [Speed], [Drag], [10], [0.3])
#let note(body) = block(fill: yellow, inset: 8pt, body)
#note[Check this again.]
