/*
 * xournal-qt: numbered headings, figures, equations and tables, the references to them and footnotes (MdReferences.h):
 * read as Pandoc and pandoc-crossref read them, and the same numbers on every page of a text.
 *
 * @license GNU GPLv2 or later
 */
#include <algorithm>
#include <cstdlib>
#include <string>

#include <cairo.h>
#include <gtest/gtest.h>

#include "MdBox.h"
#include "MdLayout.h"
#include "MdPaginate.h"
#include "MdPassages.h"
#include "MdReferences.h"

using namespace xqt::md;

namespace {
/// A no-break space as "~"; no word joiners.
std::string readable(std::string t) {
    for (size_t at; (at = t.find("\xe2\x81\xa0")) != std::string::npos;) {
        t.erase(at, 3);
    }
    for (size_t at; (at = t.find("\xc2\xa0")) != std::string::npos;) {
        t.replace(at, 2, "~");
    }
    return t;
}
/// The text of a block and all in it as it is shown, the numbers put before it ("1.2|Heading").
std::string shown(const Block& b) {
    std::string out = b.number.empty() ? "" : readable(b.number) + "|";
    for (const xqt::md::Run& r: b.runs) {
        out += readable(r.text) + r.number;
    }
    for (const Block& c: b.children) {
        out += (out.empty() ? "" : "\n") + shown(c);
    }
    return out;
}
std::string shown(const std::string& source) { return shown(parse(source).root); }
/// The text of a layout.
std::string allTextOf(const Layout& l) {
    std::string out;
    for (const auto& item: l.items) {
        out += item.layout ? readable(pango_layout_get_text(item.layout.get())) + "\n" : "";
    }
    return out;
}
/// What the pages show, one after the other.
std::string shown(const Pagination& p) {
    std::string out;
    for (const std::string& s: p.slices) {
        Document d = parse(s);
        for (const Block& b: d.root.children) {
            if (b.kind != BlockKind::Html) {
                out += shown(b) + "\n";
            }
        }
    }
    return out;
}
Style style() {
    Style s;
    s.size = 10;
    return s;
}
Frame small(size_t) { return {300, 160}; }
Layout lay(const std::string& src, size_t active = NO_SOURCE, double width = 300) {
    Style s = style();
    s.width = width;
    return layout(parse(src), s, src, active);
}
std::string filler(int n) {
    std::string s;
    for (int i = 0; i < n; ++i) {
        s += "Paragraph " + std::to_string(i) +
             " has a few words, enough to wrap onto a second line in a box as narrow as this one is.\n\n";
    }
    return s;
}
/// A paper: everything there is, over several pages.
std::string paper() {
    return "---\ntitle: A paper\nnumbersections: true\n---\n\n# Intro {#sec:intro}\n\nSee @sec:end, [@fig:gear] and @tbl:data. A "
           "claim[^b].\n\n" + filler(3) +
           "## Model\n\n$$E = mc^2$$ {#eq:energy}\n\nAnd [-@eq:late], @eq:energy.\n\n" + filler(3) +
           "![A *red* gear](gear.png){#fig:gear}\n\n" + filler(2) + "## Data\n\n| a | b |\n|---|---|\n| 1 | 2 |\n\n: The data "
           "{#tbl:data}\n\nAnother[^a] and again[^b].\n\n" + filler(3) + "# End {#sec:end}\n\n$$x$$ {#eq:late}\n\n"
           "As @sec:intro said.\n\n[^a]: First note.\n[^b]: Second *note*, see @fig:gear.\n";
}
}  // namespace

TEST(MdReferences, theFrontMatterIsNotDrawnAndNumbersTheHeadings) {
    const std::string src = "---\ntitle: x\nnumbersections: true\n---\n# One\n\n## Two\n\n## Three\n\n# Four {-}\n\n# Five\n";
    const Document d = parse(src);
    ASSERT_EQ(d.root.children.size(), 6u);
    EXPECT_EQ(d.root.children[0].kind, BlockKind::FrontMatter);
    EXPECT_EQ(shown(d.root.children[1]), "1|One");
    EXPECT_EQ(shown(d.root.children[2]), "1.1|Two");
    EXPECT_EQ(shown(d.root.children[3]), "1.2|Three");
    EXPECT_EQ(shown(d.root.children[4]), "Four");
    EXPECT_EQ(shown(d.root.children[5]), "2|Five");
    // Drawn: nothing of it, except with the cursor in it (then its source)
    const Layout l = lay(src);
    EXPECT_EQ(l.blocks[0].bottom, 0);
    EXPECT_STREQ(pango_layout_get_text(l.items[0].layout.get()), "1\xe2\x80\x82One");
    const Layout writing = lay(src, 3);
    ASSERT_GE(writing.rawItem, 0);
    EXPECT_EQ(std::string(pango_layout_get_text(writing.items[static_cast<size_t>(writing.rawItem)].layout.get())).substr(0, 12),
              "---\ntitle: x");
    // Without it (or with "false") the headings have no number; a rule at the start is a rule
    EXPECT_EQ(shown("# One\n"), "One");
    EXPECT_EQ(shown("---\nnumbersections: false\n---\n# One\n").find("1|"), std::string::npos);
    EXPECT_EQ(parse("---\n\ntext\n").root.children[0].kind, BlockKind::Rule);
    EXPECT_EQ(parse("---\ntitle: x\n").root.children[0].kind, BlockKind::Rule) << "not closed";
    EXPECT_EQ(refs::frontMatterEnd("---\r\ntitle: x\r\n---\r\nText"), 20u);
}

TEST(MdReferences, figures) {
    const std::string src = "![A *red* gear](gear.png){#fig:gear}\n\n![b](b.png){#fig:b width=50%}\n\nSee @fig:b, @Fig:gear and "
                            "[-@fig:gear].\n";
    const Document d = parse(src);
    const Block& figure = d.root.children[0];
    ASSERT_EQ(figure.runs.size(), 1u);
    EXPECT_TRUE(figure.runs[0].flags & Image);
    ASSERT_EQ(figure.children.size(), 1u);
    EXPECT_EQ(shown(figure.children[0]), "Figure~1|A red gear");
    EXPECT_TRUE(std::any_of(figure.children[0].runs.begin(), figure.children[0].runs.end(),
                            [](const xqt::md::Run& r) { return r.text == "red" && r.flags == Emphasis && r.link < 0; }));
    EXPECT_EQ(shown(d.root.children[2]), "See fig.~2, Fig.~1 and 1.");
    // A place in the caption is a place in the text; found by the search once
    const auto passages = xqt::md::passages(d);
    ASSERT_GE(passages.size(), 1u);
    EXPECT_EQ(passages[0].text, "A red gear");
}

// The names of Settings → Markdown.
TEST(MdReferences, namesOfOnesOwn) {
    struct Defaults {
        ~Defaults() { refs::setNames({}); }
    } defaults;
    const std::string src = "![A gear](a.png){#fig:a}\n\n![b](b.png){#fig:b}\n\nSee @fig:a, [@fig:a; @fig:b], @Eq:e and [-@fig:b].\n\n"
                            "$$E$$ {#eq:e}\n\n: Loads {#tbl:l}\n";
    Style s = style();
    const std::string before = allTextOf(xqt::md::cachedLayout(src, s));
    EXPECT_NE(before.find("fig.~1"), std::string::npos) << before;
    EXPECT_EQ(refs::namesIn(src), "") << "the defaults";
    refs::Names names;
    names.figure = {"Abb.", "Abb."};
    names.equation.one = "\xc3\xa9q.";
    names.figureTitle = "Abbildung";
    names.tableTitle = "Tabelle";
    refs::setNames(names);
    const std::string after = shown(src);
    for (const char* part: {"Abbildung~1|A gear", "See Abb.~1, Abb.~1, 2, \xc3\x89q.~1 and 2.", "Tabelle~1|Loads"}) {
        EXPECT_NE(after.find(part), std::string::npos) << part << " in\n" << after;
    }
    EXPECT_NE(allTextOf(xqt::md::cachedLayout(src, s)).find("Abb.~1"), std::string::npos) << "not the layout from before";
    EXPECT_EQ(refs::complete(src, "@fig:a").size(), 0u);
    EXPECT_EQ(readable(refs::complete(src, "@fig")[0].shown), "Abb.~1");
    EXPECT_NE(refs::namesIn(src), "");
    EXPECT_EQ(refs::namesIn("# No references\n\n![A gear](a.png)\n"), "");
}

// Pandoc's implicit_figures: a picture alone in its paragraph has its alt text as a caption, without a number.
TEST(MdReferences, aPictureWithoutALabelHasItsCaption) {
    const auto caption = [](const std::string& src) {
        const Document d = parse(src);
        const Block* b = &d.root.children[0];
        while (b->kind != BlockKind::Paragraph && !b->children.empty()) {
            b = &b->children[0];
        }
        return b->children.empty() ? std::string("none") : shown(b->children[0]);
    };
    EXPECT_EQ(caption("![A *red* gear](gear.png)\n"), "A red gear");
    EXPECT_EQ(caption("![A gear](gear.png){width=50%}\n"), "A gear") << "its attributes are not shown";
    EXPECT_EQ(caption("> ![A gear](gear.png)\n"), "A gear");
    EXPECT_EQ(caption("- ![A gear](gear.png)\n\n- b\n"), "A gear") << "a list with paragraphs";
    // What Pandoc makes no figure of
    EXPECT_EQ(caption("![](gear.png)\n"), "none");
    EXPECT_EQ(caption("![A gear](gear.png)\\\n"), "none") << "a \\ after it: a picture without a caption";
    EXPECT_EQ(shown("![A gear](gear.png)\\\n"), "A gear") << "(the \\ is not shown)";
    EXPECT_EQ(caption("![A gear](gear.png) and text\n"), "none");
    EXPECT_EQ(caption("- ![A gear](gear.png)\n- b\n"), "none") << "a tight list";
    EXPECT_EQ(caption("[![A gear](gear.png)](https://example.org)\n"), "none") << "a link";
    // Numbers count the labelled ones only
    EXPECT_EQ(shown("![a](a.png)\n\n![b](b.png){#fig:b}\n\nSee @fig:b.\n"), "a\na\nb\nFigure~1|b\nSee fig.~1.");
    // A <figure> has its <figcaption>
    EXPECT_EQ(shown("<figure>\n\n![a](a.png)\n\n<figcaption>The caption</figcaption>\n</figure>\n"), "a\nThe caption");
}

TEST(MdReferences, equations) {
    const std::string src = "$$\nE = mc^2\n$$ {#eq:energy}\n\nText $$a$$ {#eq:a} and more.\n\nBy [@eq:energy; @eq:a] and @eq:a.\n";
    const Document d = parse(src);
    EXPECT_EQ(shown(d.root.children[1]), "Text a(2) and more.");
    EXPECT_EQ(shown(d.root.children[2]), "By eqs.~1, 2 and eq.~2.");
    // The number: at the right end of the formula's line
    const Layout l = lay(src);
    ASSERT_GE(l.items.size(), 2u);
    const Item& number = l.items[1];
    EXPECT_STREQ(pango_layout_get_text(number.layout.get()), "(1)");
    EXPECT_NEAR(number.x + number.width, 300, 0.5);
    EXPECT_GT(number.y, l.items[0].y - 0.01);
    EXPECT_LT(number.y + number.height, l.items[0].y + l.items[0].height + 0.01);
    // A formula as wide as the page leaves room for it
    const Layout wide = lay("$$a+b+c+d+e+f+g+h+i+j+k+l+m+n+o+p+q+r+s+t+u+v+w+x+y+z+a+b+c+d+e+f+g+h$$ {#eq:w}\n");
    const MathSpan& m = wide.items[0].maths.at(0);
    EXPECT_LT(m.inkX + m.inkWidth, wide.items[1].x);
}

TEST(MdReferences, tables) {
    const std::string table = "| a |\n|---|\n| 1 |\n";
    EXPECT_EQ(shown(parse(table + "\n: The *data* {#tbl:d}\n\nSee @tbl:d.\n").root.children[1]), "Table~1|The data");
    const Document before = parse("Table: Above {#tbl:d}\n\n" + table);
    EXPECT_EQ(before.root.children[0].kind, BlockKind::Caption);
    EXPECT_EQ(shown(before.root.children[0]), "Table~1|Above");
    // Without a label: a caption without a number, as Pandoc's; not beside a table: a text
    EXPECT_EQ(shown(parse(table + "\n: Only a caption\n").root.children[1]), "Only a caption");
    EXPECT_EQ(shown(": not one\n"), ": not one");
}

TEST(MdReferences, referencesInAText) {
    const std::string src = "# Intro {#sec:intro}\n\n## In it {#sec:in}\n\n[@sec:intro; @sec:in], (@sec:in), [@sec:none] and me@sec:in.org "
                            "`@sec:in` \\@sec:in @smith2020 [@smith2020, p. 3] [text](#sec:in).\n";
    const Document d = parse(src);
    EXPECT_EQ(shown(d.root.children[2]), "secs.~1, 1.1, (sec.~1.1), [@sec:none] and me@sec:in.org @sec:in @sec:in @smith2020 "
                                         "[@smith2020, p. 3] text.");
    std::vector<std::string> targets;
    bool bad = false;
    for (const xqt::md::Run& r: d.root.children[2].runs) {
        if (r.flags & Link) {
            targets.push_back(d.links.at(static_cast<size_t>(r.link)));
        }
        if (r.flags & BadReference) {
            bad = true;
            EXPECT_EQ(r.text, "[@sec:none]");
        }
        // Every run knows its source
        if (r.flags & Reference) {
            EXPECT_EQ(src.substr(r.source, r.sourceLength).find_first_of("@;"), src[r.source] == '[' ? 1u : 0u);
            EXPECT_NE(r.sourceLength, r.text.size());
        }
    }
    EXPECT_TRUE(bad);
    EXPECT_EQ(targets, (std::vector<std::string>{"#sec:intro", "#sec:in", "#sec:in", "#sec:in"}));
}

TEST(MdReferences, whereALinkLeads) {
    const std::string src = "# The Intro (v2) {#sec:intro}\n\n## Größe: 1. Teil\n\n$$a$$ {#eq:a}\n\nNote[^x].\n\n[^x]: Text.\n";
    const Document d = parse(src);
    const auto at = [&](const char* anchor) {
        const Label* l = refs::find(d.labels, anchor);
        return l ? src.substr(l->offset, 5) : std::string();
    };
    EXPECT_EQ(at("#sec:intro"), "The I");
    EXPECT_EQ(at("the-intro-v2"), "The I");
    EXPECT_EQ(at("#größe-1.-teil"), src.substr(src.find("Gr"), 5));
    EXPECT_EQ(at("#gr%C3%B6%C3%9Fe-1.-teil"), src.substr(src.find("Gr"), 5));
    EXPECT_EQ(at("#größe-1-teil"), src.substr(src.find("Gr"), 5)) << "as GitHub writes it";
    EXPECT_EQ(at("#eq:a"), "a$$ {");
    EXPECT_EQ(at("#fn:x"), "[^x]:");
    EXPECT_EQ(at("#fnref:x"), "[^x].");
    EXPECT_EQ(at("#nothing"), "");
}

TEST(MdReferences, footnotes) {
    const std::string src = "One[^b], two[^a], again[^b], none[^c].\n\n[^a]: Note *a*.\n[^b]: Note b,\nmore.\n\n[^z]: not used\n";
    const Document d = parse(src);
    EXPECT_EQ(shown(d.root.children[0]), "One1, two2, again1, none[^c].");
    const Block& notes = d.root.children[1];
    ASSERT_EQ(notes.kind, BlockKind::Footnotes);
    ASSERT_EQ(notes.children.size(), 2u);
    EXPECT_EQ(shown(notes.children[0]), "2|2~Note a.");
    EXPECT_EQ(shown(notes.children[1]), "1|1~Note b, more.");
    EXPECT_EQ(shown(d.root.children[2]), "[^z]: not used");
    // The mark is raised and leads to the note, the note's number back
    const xqt::md::Run& mark = d.root.children[0].runs.at(1);
    EXPECT_TRUE(mark.flags & Superscript);
    EXPECT_EQ(d.links.at(static_cast<size_t>(mark.link)), "#fn:b");
    EXPECT_EQ(d.links.at(static_cast<size_t>(notes.children[1].runs[0].link)), "#fnref:b");
    // In code it is code; a link with that text stays one
    EXPECT_EQ(shown("`[^a]` and [x^2](u)\n\n[^a]: note\n").substr(0, 13), "[^a] and x^2\n");
}

TEST(MdReferences, theBlockBeingWrittenShowsItsSource) {
    const std::string src = "See @fig:a and[^1].\n\n![Cap](a.png){#fig:a}\n\n[^1]: Note.\n";
    for (const char* in: {"See", "Cap", "Note"}) {
        const Layout l = lay(src, src.find(in));
        ASSERT_GE(l.rawItem, 0);
        const std::string text = pango_layout_get_text(l.items[static_cast<size_t>(l.rawItem)].layout.get());
        EXPECT_EQ(text, src.substr(l.rawBegin, l.rawEnd - l.rawBegin));
        EXPECT_NE(text.find(in), std::string::npos);
    }
}

TEST(MdReferences, theSameNumbersOnEveryPage) {
    const std::string src = paper();
    const Pagination p = paginate(src, style(), small);
    ASSERT_GE(p.slices.size(), 5u);
    EXPECT_EQ(join(p.slices), src) << "byte for byte";
    // Page by page, each from its slice alone: what the whole text shows
    std::string whole;
    for (const Block& b: parse(src).root.children) {
        whole += shown(b) + "\n";
    }
    const std::string pages = shown(p);
    for (const char* part: {"1|Intro", "See sec.~2, fig.~1 and tbl.~1. A claim1.", "1.1|Model", "And 2, eq.~1.", "Figure~1|A red gear",
                            "1.2|Data", "Table~1|The data", "Another2 and again1.", "2|End", "As sec.~1 said.",
                            "2|2~First note.", "1|1~Second note, see fig.~1."}) {
        EXPECT_NE(whole.find(part), std::string::npos) << part << " in\n" << whole;
        EXPECT_NE(pages.find(part), std::string::npos) << part << " in\n" << pages;
    }
    EXPECT_EQ(pages.find("[@"), std::string::npos);
    // The parts say how long the added lines are
    std::vector<Part> parts;
    join(p.slices, &parts);
    ASSERT_EQ(parts.size(), p.parts.size());
    for (size_t i = 0; i < parts.size(); ++i) {
        EXPECT_EQ(parts[i].begin, p.parts[i].begin) << i;
        EXPECT_EQ(parts[i].prefix, p.parts[i].prefix) << i;
        const std::string slice = p.slices[i];
        EXPECT_EQ(slice.substr(parts[i].prefix, 20), src.substr(parts[i].begin, 20)) << i;
    }
    // A page that needs nothing of it has nothing added
    const Pagination longer = paginate(paper() + "\n" + filler(12), style(), small);
    EXPECT_TRUE(std::any_of(longer.slices.begin(), longer.slices.end(), [](const std::string& s) {
        return s.find("-->\nParagraph") != std::string::npos && s.find(" num=") == std::string::npos;
    }));
    const Pagination plain = paginate("# A\n\n" + filler(12), style(), small);
    EXPECT_EQ(plain.slices[0].substr(0, 3), "# A");
}

TEST(MdReferences, typingKeepsThePagesRight) {
    // After every change the pages split from the ones before are those of the whole text split anew
    std::string text = paper();
    Pagination p = paginate(text, style(), small);
    const auto change = [&](const std::string& what, const std::string& with, const char* why) {
        std::string next = text;
        const size_t at = next.find(what);
        ASSERT_NE(at, std::string::npos) << why;
        next.replace(at, what.size(), with);
        const Pagination q = paginate(next, style(), small, &p, &text);
        const Pagination anew = paginate(next, style(), small);
        EXPECT_EQ(q.slices, anew.slices) << why;
        EXPECT_EQ(join(q.slices), next) << why;
        p = q;
        text = next;
    };
    change("## Model", "$$q$$ {#eq:first}\n\n## Model", "an equation before the others: all their numbers move");
    change("# End", "# Between\n\n# End", "a heading late in the text, referred to on the first page");
    change("claim[^b]", "claim", "the first use of a footnote gone");
    change("numbersections: true", "numbersections: false", "no numbers");
    change("Paragraph 1 ", "Paragraph one ", "a word");
    change("{#fig:gear}", "", "a label gone: its references are marked");
}

TEST(MdReferences, aTableStaysWithItsCaption) {
    const std::string table = "| a | b |\n|---|---|\n| 1 | 2 |\n";
    for (int n = 2; n < 5; ++n) {
        for (const std::string& src: {filler(n) + table + "\n: The caption\n\nAfter.\n", filler(n) + ": The caption\n\n" + table + "\nAfter.\n"}) {
            const Pagination p = paginate(src, style(), small);
            EXPECT_EQ(join(p.slices), src);
            for (const std::string& s: p.slices) {
                EXPECT_EQ(s.find(": The caption") != std::string::npos, s.find("| 1 |") != std::string::npos) << s;
            }
        }
    }
}

TEST(MdReferences, textsWithoutAnyOfItAreAsBefore) {
    EXPECT_FALSE(refs::mayUse("# A heading\n\nme@example.org, a {brace} and @someone.\n"));
    EXPECT_EQ(shown("A {brace} and [x] and @someone, [@smith; @lee].\n"), "A {brace} and [x] and @someone, [@smith; @lee].");
    EXPECT_EQ(shown("# Set {a, b}\n"), "Set {a, b}");
}

// The paper as PNGs, to look at: XQT_MD_REFERENCES_SHOTS=<folder>
TEST(MdReferences, Shots) {
    const char* dir = std::getenv("XQT_MD_REFERENCES_SHOTS");
    if (!dir) {
        GTEST_SKIP() << "XQT_MD_REFERENCES_SHOTS not set";
    }
    const auto draw = [&](const std::string& src, const std::string& name, size_t active = NO_SOURCE) {
        const Layout l = lay(src, active, 400);
        cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 880, static_cast<int>((l.height + 40) * 2));
        cairo_t* cr = cairo_create(s);
        cairo_set_source_rgb(cr, 1, 1, 1);
        cairo_paint(cr);
        cairo_scale(cr, 2, 2);
        cairo_translate(cr, 20, 20);
        xqt::md::draw(cr, l);
        cairo_destroy(cr);
        cairo_surface_write_to_png(s, (std::string(dir) + "/" + name).c_str());
        cairo_surface_destroy(s);
    };
    draw(paper(), "references.png");
    draw(paper(), "references-writing.png", paper().find("Another"));
}
