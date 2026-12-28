/*
 * xournal-qt: the small set of HTML a Markdown text may use (MdHtml.h): read, drawn, kept in the text, and nothing
 * else of HTML.
 *
 * @license GNU GPLv2 or later
 */
#include <algorithm>
#include <cstdlib>
#include <string>

#include <cairo.h>
#include <gtest/gtest.h>

#include "MdHtml.h"
#include "MdLayout.h"
#include "MdPaginate.h"
#include "MdPassages.h"

using namespace xqt::md;

namespace {
Layout lay(const std::string& src, size_t active = NO_SOURCE, double width = 300) {
    Style s;
    s.width = width;
    return layout(parse(src), s, src, active);
}
const xqt::md::Run* runOf(const Block& b, const std::string& text) {
    for (const xqt::md::Run& r: b.runs) {
        if (r.text == text) {
            return &r;
        }
    }
    for (const Block& c: b.children) {
        if (const auto* r = runOf(c, text)) {
            return r;
        }
    }
    return nullptr;
}
std::string shown(const Layout& l) {
    std::string out;
    for (const Item& it: l.items) {
        if (it.kind == Item::Kind::Text) {
            out += std::string(pango_layout_get_text(it.layout.get())) + "\n";
        }
    }
    return out;
}
const Item* itemOf(const Layout& l, const std::string& text) {
    for (const Item& it: l.items) {
        if (it.kind == Item::Kind::Text && pango_layout_get_text(it.layout.get()) == text) {
            return &it;
        }
    }
    return nullptr;
}
}  // namespace

TEST(MdHtml, tags) {
    const auto t = html::parseTag("<SPAN Style=\"color: #c00; a: 'b>c'\" class=x hidden>");
    ASSERT_TRUE(t);
    EXPECT_EQ(t->name, "span");
    EXPECT_FALSE(t->closing);
    ASSERT_EQ(t->attributes.size(), 3u);
    EXPECT_EQ(*t->attribute("style"), "color: #c00; a: 'b>c'");
    EXPECT_EQ(*t->attribute("class"), "x");
    EXPECT_EQ(*t->attribute("hidden"), "");
    EXPECT_TRUE(html::parseTag("</sub>")->closing);
    EXPECT_EQ(html::parseTag("<br/>")->name, "br");
    EXPECT_EQ(html::parseTag("<br />")->attributes.size(), 0u);
    for (const char* none: {"", "<", "<>", "< b>", "<1>", "<b", "b>", "<!-- x -->", "<b>x", "<a b=\">", "</>"}) {
        EXPECT_FALSE(html::parseTag(none)) << none;
    }
    EXPECT_TRUE(html::parseTag("<b =x = y=>"));  // (odd ones end)
}

TEST(MdHtml, styles) {
    EXPECT_EQ(html::parseStyle("color:#c00").color, 0xcc0000u);
    EXPECT_EQ(html::parseStyle(" COLOR : #1a5FD8 ; ").color, 0x1a5fd8u);
    EXPECT_EQ(html::parseStyle("color: rgb(1, 2,3)").color, 0x010203u);
    EXPECT_EQ(html::parseStyle("color:red").color, 0xff0000u);
    for (const char* none: {"color:", "color:#12", "color:#ggg", "color:rgb(1,2)", "color:rgb(1,2,300)", "color:url(x)",
                            "color", "background:red", "color:javascript:alert(1)"}) {
        EXPECT_FALSE(html::parseStyle(none).color) << none;
    }
    EXPECT_EQ(html::parseStyle("font-size:14pt").size, (TextSize{14, 1}));
    EXPECT_EQ(html::parseStyle("font-size: 16px").size, (TextSize{12, 1}));
    EXPECT_EQ(html::parseStyle("font-size:1.5em").size, (TextSize{0, 1.5}));
    EXPECT_EQ(html::parseStyle("font-size:80%;color:blue").size, (TextSize{0, 0.8}));
    EXPECT_EQ(html::parseStyle("font-size:99999pt").size, (TextSize{400, 1}));
    for (const char* none: {"font-size:", "font-size:big", "font-size:-3pt", "font-size:0", "font-size:12", "font-size:nan"}) {
        EXPECT_FALSE(html::parseStyle(none).size) << none;
    }
}

TEST(MdHtml, formattingInAText) {
    const std::string src = "H<sub>2</sub>O, x<sup>2</sup>, <mark>marked **bold**</mark>, <u>under</u> and "
                            "<span style=\"color:#c00;font-size:20pt\">big <span style=\"font-size:50%\">half</span></span>.";
    const Document d = parse(src);
    ASSERT_EQ(d.root.children.size(), 1u);
    const Block& p = d.root.children[0];
    EXPECT_EQ(plainText(p), "H2O, x2, marked bold, under and big half.");
    EXPECT_EQ(p.runs[1].flags, Subscript);
    EXPECT_EQ(runOf(p, "marked ")->flags, Highlight);
    EXPECT_EQ(runOf(p, "bold")->flags, Highlight | Strong);
    EXPECT_EQ(runOf(p, "under")->flags, Underline);
    EXPECT_EQ(runOf(p, "big ")->flags, Styled);
    EXPECT_EQ(runOf(p, "big ")->color, 0xcc0000);
    EXPECT_EQ(runOf(p, "big ")->size, (TextSize{20, 1}));
    EXPECT_EQ(runOf(p, "half")->color, 0xcc0000);
    EXPECT_EQ(runOf(p, "half")->size, (TextSize{20, 0.5}));
    EXPECT_EQ(runOf(p, ".")->flags, 0u);
    EXPECT_EQ(p.textBegin, 0u);
    EXPECT_EQ(p.textEnd, src.size());
    for (const xqt::md::Run& r: p.runs) {
        EXPECT_EQ(src.substr(r.source, r.sourceLength), r.text);
    }
}

// Tags without their other half, tags outside the set and spans without a colour or a size: text, as written
TEST(MdHtml, everythingElseIsText) {
    for (const std::string src: {
                 "a <b>b</b> c",
                 "a <sub>b",
                 "a b</sub> c",
                 "a <span class=\"x\">b</span> c",
                 "a <script>alert(1)</script> c",
                 "a <span onclick=\"x()\">b</span> c",
                 "a <img src=\"x.png\"> c",
                 "a <iframe src=\"https://x.org\"></iframe> c",
                 "a <font color=red>b</font> c",
         }) {
        EXPECT_EQ(plainText(parse(src).root.children[0]), src) << src;
    }
    // An element that is not closed does not take the one around it with it
    EXPECT_EQ(plainText(parse("a <mark>b <sub>c</mark> d").root.children[0]), "a b <sub>c d");
    // The closing tag of a span that is text is text too
    EXPECT_EQ(plainText(parse("<span style=\"color:red\">a <span id=\"i\">b</span> c</span>").root.children[0]),
              "a <span id=\"i\">b</span> c");
    // Code shows what is typed
    EXPECT_EQ(plainText(parse("`<sub>x</sub>`").root.children[0]), "<sub>x</sub>");
}

TEST(MdHtml, lineBreaks) {
    EXPECT_EQ(plainText(parse("one<br>two<br/>\nthree").root.children[0]), "one\xe2\x80\xa8two\xe2\x80\xa8three");
    const Document t = parse("| a |\n|---|\n| 1<br>2 |\n");
    EXPECT_EQ(t.root.children[0].children[1].children[0].children[0].runs.size(), 3u);
    EXPECT_GT(lay("| a |\n|---|\n| 1<br>2 |\n").height, lay("| a |\n|---|\n| 1 2 |\n").height + 10);
    // On a line of its own: an empty line, not "<br>"
    EXPECT_EQ(shown(lay("a\n\n<br>\n\nb")).find('<'), std::string::npos);
}

TEST(MdHtml, figureInOneBlock) {
    const std::string src = "<figure>\n![A gear](gear.png)\n<figcaption>The *first* gear</figcaption>\n</figure>\n\nafter";
    const Document d = parse(src);
    ASSERT_EQ(d.root.children.size(), 2u);
    const Block& f = d.root.children[0];
    EXPECT_TRUE(f.known);
    EXPECT_EQ(f.figure, 0);
    ASSERT_EQ(f.children.size(), 2u);
    EXPECT_EQ(f.children[0].kind, BlockKind::Paragraph);
    EXPECT_TRUE(f.children[0].inFigure);
    ASSERT_EQ(d.links.size(), 1u);
    EXPECT_EQ(d.links[0], "gear.png");
    const xqt::md::Run& picture = f.children[0].runs.at(0);
    EXPECT_TRUE(picture.flags & Image);
    EXPECT_EQ(src.substr(picture.source, picture.sourceLength), "![A gear](gear.png)");
    EXPECT_EQ(f.children[1].kind, BlockKind::Caption);
    EXPECT_EQ(plainText(f.children[1]), "The first gear");
    const auto* first = runOf(f, "first");
    ASSERT_TRUE(first);
    EXPECT_EQ(first->flags, Emphasis);
    EXPECT_EQ(first->source, src.find("first"));
    // The block is all its lines
    const auto spans = topLevelSpans(src, d);
    EXPECT_EQ(spans[0].begin, 0u);
    EXPECT_EQ(spans[0].end, src.find("\nafter"));
}

TEST(MdHtml, figureOfAnHtmlPicture) {
    const std::string src = "<figure>\n<img src=\"a&amp;b.png\" alt=\"A gear\" onerror=\"x()\">\n"
                            "<figcaption>Gear</figcaption></figure>";
    const Document d = parse(src);
    const Block& f = d.root.children[0];
    ASSERT_TRUE(f.known);
    ASSERT_EQ(d.links.size(), 1u);
    EXPECT_EQ(d.links[0], "a&b.png");
    const auto* picture = runOf(f, "A gear");
    ASSERT_TRUE(picture);
    EXPECT_TRUE(picture->flags & Image);
    EXPECT_EQ(src.substr(picture->source, 4), "<img");
    // A picture of the web is not loaded: its button is there (MdImages.h)
    const Layout l = lay("<figure>\n<img src=\"https://x.org/a.png\" alt=\"A\">\n</figure>");
    EXPECT_NE(shown(l).find("Load"), std::string::npos);
}

TEST(MdHtml, figureWithBlankLines) {
    const std::string src = "<figure>\n\n![A gear](gear.png)\n\n<figcaption>\n\nGear\n\n</figcaption>\n</figure>\n\nafter";
    const Document d = parse(src);
    ASSERT_EQ(d.root.children.size(), 6u);
    EXPECT_EQ(d.root.children[0].figure, 1);
    EXPECT_EQ(d.root.children[4].figure, -1);
    EXPECT_EQ(shown(lay(src)).find('<'), std::string::npos);
    EXPECT_EQ(lay(src).blocks.size(), 6u);
}

TEST(MdHtml, details) {
    const std::string src = "<details>\n<summary>More <b></summary>\n\nHidden **text**\n\n</details>\n";
    EXPECT_FALSE(parse(src).root.children[0].known);  // (a tag outside the set: all of the block is text)
    const std::string good = "<details open>\n<summary>More</summary>\n\nHidden **text**\n\n</details>\n";
    const Document d = parse(good);
    ASSERT_EQ(d.root.children.size(), 3u);
    ASSERT_EQ(d.root.children[0].children.size(), 1u);
    EXPECT_EQ(d.root.children[0].children[0].kind, BlockKind::Summary);
    const Layout l = lay(good);
    EXPECT_EQ(shown(l), "\xe2\x96\xbe\nMore\nHidden text\n");
}

TEST(MdHtml, blocksOutsideTheSetAreText) {
    for (const std::string src: {"<div>x</div>", "<script>alert(1)</script>", "<figure><video src=\"a\"></video></figure>",
                                 "<figure><figcaption>a <b>b</b></figcaption></figure>", "<img src=\"x.png\">",
                                 "<details><!-- x --></details>", "<style>figure {}</style>"}) {
        const Document d = parse(src);
        EXPECT_FALSE(d.root.children[0].known) << src;
        EXPECT_EQ(shown(lay(src)), src + "\n");
        EXPECT_TRUE(d.links.empty()) << src;
    }
}

// In a quote the lines of a block are not one piece of the source
TEST(MdHtml, inAQuote) {
    const std::string src = "> <figure>\n> ![A](a.png)\n> <figcaption>One\n> two</figcaption>\n> </figure>\n";
    const Document d = parse(src);
    const auto* two = runOf(d.root, "two");
    ASSERT_TRUE(two);
    EXPECT_EQ(two->source, src.find("two"));
    const auto* a = runOf(d.root, "A");
    ASSERT_TRUE(a);
    EXPECT_EQ(src.substr(a->source, a->sourceLength), "![A](a.png)");
}

TEST(MdHtml, drawnSizesAndColours) {
    const Layout plain = lay("big");
    const Layout big = lay("<span style=\"font-size:36pt\">big</span>");
    EXPECT_GT(big.height, 2.5 * plain.height);
    EXPECT_NEAR(lay("<span style=\"font-size:300%\">big</span>").height, big.height, 0.5);  // (12 pt text)
    // A subscript is smaller than the text
    EXPECT_LT(itemOf(lay("a<sub>mmmm</sub>"), "ammmm")->width, itemOf(lay("ammmm"), "ammmm")->width - 5);
    // The same words in another colour are not taken from the cache. Drawn on white: red ink leaves the red channel
    // full, also at the edges of letters drawn with sub-pixels (a desktop's font settings), black ink takes it away
    const auto ink = [](const Layout& l) {
        cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 100, 40);
        cairo_t* cr = cairo_create(s);
        cairo_set_source_rgb(cr, 1, 1, 1);
        cairo_paint(cr);
        draw(cr, l);
        cairo_destroy(cr);
        cairo_surface_flush(s);
        const unsigned char* d = cairo_image_surface_get_data(s);
        const int stride = cairo_image_surface_get_stride(s);
        int red = 0;
        int dark = 0;
        for (int y = 0; y < 40; ++y) {
            for (int x = 0; x < 100; ++x) {
                const unsigned char* p = d + y * stride + 4 * x;  // (blue, green, red)
                if (p[2] < 200) {
                    ++dark;
                } else if (p[1] < 100) {
                    ++red;
                }
            }
        }
        cairo_surface_destroy(s);
        return std::pair{red, dark};
    };
    const auto red = ink(lay("<span style=\"color:#f00\">word</span>"));
    EXPECT_GT(red.first, 10);
    EXPECT_EQ(red.second, 0);
    EXPECT_GT(ink(lay("<span style=\"color:#000\">word</span>")).second, 10);
}

// The block with the cursor shows its source exactly, the text in it formatted
TEST(MdHtml, whileItIsWritten) {
    for (const std::string src: {
                 "a <mark>b</mark> <span style=\"color:red\">c</span><br>d",
                 "<figure>\n![A gear](gear.png)\n<figcaption>The *first* gear</figcaption>\n</figure>",
                 "<details>\n<summary>More</summary>\n\nx",
         }) {
        const Layout l = lay(src, 1);
        ASSERT_GE(l.rawItem, 0);
        const std::string raw = pango_layout_get_text(l.items[static_cast<size_t>(l.rawItem)].layout.get());
        EXPECT_EQ(raw, src.substr(l.rawBegin, l.rawEnd - l.rawBegin)) << src;
    }
}

TEST(MdHtml, foundWithoutItsTags) {
    const Document d = parse("<figure>\n![A](a.png)\n<figcaption>Gear</figcaption>\n</figure>\n\n<mark>word</mark>");
    std::string all;
    for (const Passage& p: passages(d)) {
        all += p.text + "|";
    }
    EXPECT_EQ(all, "A\nGear|word|");
}

namespace {
Frame small(size_t) { return {300, 160}; }
int count(const std::string& s, const std::string& what) {
    int n = 0;
    for (size_t at = s.find(what); at != std::string::npos; at = s.find(what, at + what.size())) {
        ++n;
    }
    return n;
}
}  // namespace

// A page never begins inside an element: its opening tag (or "**") would be on the page before
TEST(MdPaginate, aPageDoesNotBeginInsideInlineFormatting) {
    for (const auto& [open, close]: {std::pair<std::string, std::string>{"**", "**"},
                                     {"<mark>", "</mark>"},
                                     {"<span style=\"color:red\">", "</span>"}}) {
        for (int lead = 0; lead < 24; ++lead) {
            std::string text(static_cast<size_t>(lead), 'x');
            for (int i = 0; i < 60; ++i) {
                text += " some plain words " + open + "strong" + std::to_string(i) + " ones" + close;
            }
            Style s;
            s.size = 10;
            const Pagination p = paginate(text, s, small);
            ASSERT_GE(p.slices.size(), 2u);
            EXPECT_EQ(join(p.slices), text);
            for (const std::string& slice: p.slices) {
                if (open == close) {
                    EXPECT_EQ(count(slice, open) % 2, 0) << lead << ": " << slice;
                } else {
                    EXPECT_EQ(count(slice, open), count(slice, close)) << lead << ": " << slice;
                }
            }
        }
    }
}

// A picture and its caption stay on one page
TEST(MdPaginate, aFigureIsNotSplit) {
    for (int lines = 1; lines < 12; ++lines) {
        std::string text;
        for (int i = 0; i < lines; ++i) {
            text += "Line " + std::to_string(i) + "\n\n";
        }
        text += "<figure>\n\nA picture\n\n<figcaption>Its caption</figcaption>\n</figure>\n\nafter\n";
        Style s;
        s.size = 10;
        const Pagination p = paginate(text, s, small);
        EXPECT_EQ(join(p.slices), text);
        for (const std::string& slice: p.slices) {
            EXPECT_EQ(slice.find("A picture") == std::string::npos, slice.find("Its caption") == std::string::npos)
                    << lines << ": " << slice;
        }
    }
}

// Pictures to look at: XQT_MD_HTML_SHOTS=<folder>
TEST(MdHtml, Shots) {
    const char* dir = std::getenv("XQT_MD_HTML_SHOTS");
    if (!dir) {
        GTEST_SKIP() << "XQT_MD_HTML_SHOTS not set";
    }
    const std::string src =
            "# HTML in a text\n\nWater is H<sub>2</sub>O and E = mc<sup>2</sup>; <mark>marked words</mark>, <u>underlined"
            "</u>, <span style=\"color:#c62828\">red</span>, <span style=\"font-size:18pt\">big</span> and "
            "<span style=\"color:#1a5fd8;font-size:8pt\">small and blue</span>.<br>After a break.\n\n"
            "<figure>\n![A gear](gear.png)\n<figcaption>A *gear* that is not there</figcaption>\n</figure>\n\n"
            "<details>\n<summary>More about gears</summary>\n\nThe text of the details, always shown.\n\n</details>\n\n"
            "| a | b |\n|---|---|\n| one<br>two | x<sup>2</sup> |\n\n<b>not in the set</b>\n";
    for (const size_t active: {NO_SOURCE, src.find("marked")}) {
        const Layout l = lay(src, active, 400);
        cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 880, static_cast<int>((l.height + 40) * 2));
        cairo_t* cr = cairo_create(s);
        cairo_set_source_rgb(cr, 1, 1, 1);
        cairo_paint(cr);
        cairo_scale(cr, 2, 2);
        cairo_translate(cr, 20, 20);
        draw(cr, l);
        cairo_destroy(cr);
        const std::string name = active == NO_SOURCE ? "/md-html.png" : "/md-html-writing.png";
        cairo_surface_write_to_png(s, (std::string(dir) + name).c_str());
        cairo_surface_destroy(s);
    }
}
