/*
 * xournal-qt: Obsidian's Markdown (qt/docs/features/obsidian.md): embeds, callouts, highlights, comments, block ids.
 *
 * @license GNU GPLv2 or later
 */
#include <filesystem>
#include <string>

#include <cairo.h>
#include <gtest/gtest.h>

#include "MdDocument.h"
#include "MdImages.h"
#include "MdLayout.h"
#include "MdObsidian.h"
#include "MdPaginate.h"
#include "MdPassages.h"
#include "MdReferences.h"

using namespace xqt::md;

namespace {
std::string textOf(const Block& b) {
    std::string out = plainText(b);
    for (const Block& c: b.children) {
        const std::string t = textOf(c);
        out += out.empty() || t.empty() ? t : "|" + t;
    }
    return out;
}
Document inVault(const std::string& src) {
    refs::Numbers n;
    n.vault = true;
    return parse(src, &n);
}
const Run& runOf(const Document& d, const std::string& text, const Block* b = nullptr) {
    static const Run none;
    b = b ? b : &d.root;
    for (const Run& r: b->runs) {
        if (r.text == text) {
            return r;
        }
    }
    for (const Block& c: b->children) {
        if (const Run& r = runOf(d, text, &c); &r != &none) {
            return r;
        }
    }
    return none;
}
}  // namespace

TEST(MdObsidian, anEmbeddedPictureIsAPictureWithItsSize) {
    const std::string src = "![[my figure.png]]\n\nText ![[a_b_c.JPG|200]] and ![[x.svg|A plan|300x100]] here.\n\n"
                            "![plan|120](p.png)\n\n| a |\n|---|\n| ![[t.png\\|50]] |\n";
    const Document d = parse(src);
    ASSERT_EQ(d.links, (std::vector<std::string>{"p.png", "my figure.png", "a_b_c.JPG", "x.svg", "t.png"}));
    EXPECT_EQ(d.wikiLinks, (std::vector<bool>{false, true, true, true, true}));
    const xqt::md::Run& alone = d.root.children[0].runs.at(0);
    EXPECT_EQ(alone.flags, Image);
    EXPECT_EQ(src.substr(alone.source, alone.sourceLength), "![[my figure.png]]");
    EXPECT_EQ(alone.imageWidth, 0);
    const Block& p = d.root.children[1];
    EXPECT_EQ(plainText(p), "Text  and A plan here.");
    ASSERT_EQ(p.runs.size(), 5u);
    EXPECT_EQ(p.runs[1].imageWidth, 200);
    EXPECT_EQ(p.runs[1].imageHeight, 0);
    EXPECT_EQ(p.runs[3].imageWidth, 300);
    EXPECT_EQ(p.runs[3].imageHeight, 100);
    EXPECT_EQ(p.runs[4].source, src.find(" here."));
    EXPECT_EQ(d.root.children[2].runs.at(0).text, "plan");
    EXPECT_EQ(d.root.children[2].runs.at(0).imageWidth, 120);
    EXPECT_EQ(d.root.children[3].children[1].children[0].children[0].runs.at(0).imageWidth, 50);
    // (not in code, not escaped, not over a line break)
    EXPECT_TRUE(parse("`![[a.png]]`\n\n    ![[a.png]]\n\n![[a\nb.png]]\n\n\\![a.png]\n").links.empty());
}

// As vaults have it: no empty line between the text and the picture
TEST(MdObsidian, aPictureOnItsOwnLineIsAsBigAsItIs) {
    const Document d = parse("Text\n![[a.png]]\nmore ![[b.png]]\n![[c.png|50]]\n\n> Quote\n> ![[d.png]]\n\nx\n![](e.png)\n");
    const Block& p = d.root.children[0];
    EXPECT_EQ(plainText(p), "Text\xe2\x80\xa8\xe2\x80\xa8more \xe2\x80\xa8");
    std::vector<int> widths;
    for (const auto* b: {&p, &d.root.children[1].children[0], &d.root.children[2]}) {
        for (const auto& r: b->runs) {
            if (r.flags & Image) {
                widths.push_back(r.imageWidth);
            }
        }
    }
    EXPECT_EQ(widths, (std::vector<int>{-1, 0, 50, -1, 0})) << "a Markdown picture stays as it was";
}

// A picture with a size of its own takes its room also when it is not on the first line of its paragraph
TEST(MdObsidian, aTallPictureLiesOverNoOtherLine) {
    std::string tmp = ::testing::TempDir() + "xqt-obsidian-tall";
    std::filesystem::create_directories(tmp);
    cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 200, 100);
    cairo_surface_write_to_png(s, (tmp + "/p.png").c_str());
    cairo_surface_destroy(s);
    {
        const images::RootHandle root({tmp, "", ""});
        for (const char* src: {"Above\n![[p.png]]\nbelow\n", "Above  \n![[p.png|200]] beside  \nbelow\n"}) {
            const Layout l = layout(parse(src), Style{});
            const auto pictures = imageRects(l);
            ASSERT_EQ(pictures.size(), 1u);
            EXPECT_NEAR(pictures[0].rect.width, 150, 0.5);
            const auto above = findText(l, "Above"), below = findText(l, "below");
            ASSERT_EQ(above.size(), 1u);
            ASSERT_EQ(below.size(), 1u);
            EXPECT_GE(pictures[0].rect.y + 0.5, above[0].y + above[0].height) << src;
            EXPECT_GE(below[0].y + 0.5, pictures[0].rect.y + pictures[0].rect.height) << src;
        }
    }
    std::filesystem::remove_all(tmp);
}

TEST(MdObsidian, anEmbeddedNoteIsALinkAloneACard) {
    const std::string src = "![[Plan#Goals]]\n\nSee ![[Lectures/x.pdf|the lecture]].\n";
    const Document d = parse(src);
    ASSERT_EQ(d.links, (std::vector<std::string>{"Plan#Goals", "Lectures/x.pdf"}));
    const Block& card = d.root.children[0];
    EXPECT_EQ(card.kind, BlockKind::Quote);
    EXPECT_EQ(card.callout, "embed");
    EXPECT_EQ(textOf(card), "Plan \xe2\x80\xba Goals");
    EXPECT_EQ(textOf(d.root.children[1]), "See the lecture.");
    EXPECT_EQ(linksOf(d), (std::vector<LinkTarget>{{"Plan#Goals", true}, {"Lectures/x.pdf", true}}));
    const auto boxes = linkBoxes(layout(d, Style{}));
    ASSERT_EQ(boxes.size(), 2u);
    EXPECT_TRUE(boxes[0].wiki);
    EXPECT_EQ(boxes[0].target, "Plan#Goals");
}

TEST(MdObsidian, aCalloutHasItsTitleAndItsColour) {
    const std::string src = "> [!Warning]- Mind the **gap**\n> Text one\n> two\n>\n> - item\n\n> [!note]\n> Body\n\n"
                            "> [!tip] Only a title\n\n> [not one]\n> x\n\n> outer\n> > [!bug]\n> > inner\n";
    const Document d = parse(src);
    ASSERT_EQ(d.root.children.size(), 5u);
    const Block& warning = d.root.children[0];
    EXPECT_EQ(warning.callout, "warning");
    ASSERT_EQ(warning.children.size(), 3u);
    EXPECT_EQ(warning.children[0].kind, BlockKind::Summary);
    EXPECT_EQ(plainText(warning.children[0]), "Mind the gap");
    EXPECT_EQ(runOf(d, "gap").flags, Strong);
    EXPECT_EQ(plainText(warning.children[1]), "Text one two");
    EXPECT_EQ(warning.children[1].textBegin, src.find("Text one"));
    EXPECT_EQ(textOf(d.root.children[1]), "Note|Body");
    EXPECT_EQ(textOf(d.root.children[2]), "Only a title");
    EXPECT_TRUE(d.root.children[3].callout.empty());
    EXPECT_EQ(d.root.children[4].children.at(1).callout, "bug");
    // Its blocks are where they were: the pages are split the same
    EXPECT_EQ(topLevelSpans(src, d)[1].begin, src.find("> [!note]"));
    EXPECT_NE(obsidian::calloutColor("warning"), obsidian::calloutColor("note"));
}

TEST(MdObsidian, highlights) {
    const Document d = parse("A ==marked *and* more== word, a == b and c == d, 1==2\n\n`==code==` \\==no==\n\n==one\n");
    const Block& p = d.root.children[0];
    EXPECT_EQ(plainText(p), "A marked and more word, a == b and c == d, 1==2");
    EXPECT_EQ(plainText(d.root.children[1]), "==code== ==no==");
    EXPECT_EQ(plainText(d.root.children[2]), "==one");
    EXPECT_EQ(runOf(d, "marked ").flags, Highlight);
    EXPECT_EQ(runOf(d, "and").flags, Emphasis | Highlight);
    EXPECT_EQ(runOf(d, " more").flags, Highlight);
    EXPECT_EQ(runOf(d, "==code==").flags, Code);
}

TEST(MdObsidian, commentsAndBlockIdsAreHiddenInAVaultOnly) {
    const std::string src = "One %%hidden%% two. ^id-1\n\n%%\n\nAll *this*\n\n- and this\n\n```\ncode\n```\n\n%%\n\n"
                            "Shown, 100%% sure and x^2 \n\n- item ^i2\n\n^i3\n\nEnd\n";
    EXPECT_EQ(plainText(parse(src).root.children[0]), "One %%hidden%% two. ^id-1");
    const Document d = inVault(src);
    EXPECT_EQ(plainText(d.root.children[0]), "One  two.");
    std::string rest;
    for (size_t i = 1; i < d.root.children.size(); ++i) {
        rest += textOf(d.root.children[i]) + "/";
    }
    EXPECT_EQ(rest, "/////Shown, 100%% sure and x^2/item//End/");
    EXPECT_EQ(d.root.children[1].kind, BlockKind::FrontMatter) << "not drawn";
    // Hidden blocks take no room
    EXPECT_NEAR(layout(inVault("a\n\n%%\n\nx\n\ny\n\n%%\n\nb\n"), Style{}).height, layout(parse("a\n\nb\n"), Style{}).height, 0.01);
    // The text is found in its source as before
    const xqt::md::Run& r = runOf(d, " two.");
    EXPECT_EQ(r.source, src.find(" two."));
}

TEST(MdObsidian, aPageKnowsThatItIsInAVault) {
    std::string src = "# Start\n\nplain\n\n";
    for (int i = 0; i < 60; ++i) {
        src += "Paragraph " + std::to_string(i) + (i % 20 == 0 ? " %%secret%% text ^b" + std::to_string(i) : "") + "\n\n";
    }
    Style s;
    s.vault = true;
    const auto frame = [](size_t) { return Frame{400, 300}; };
    const Pagination pages = paginate(src, s, frame);
    ASSERT_GT(pages.slices.size(), 3u);
    EXPECT_EQ(join(pages.slices), src);
    int marked = 0;
    for (const std::string& slice: pages.slices) {
        const std::string shown = textOf(parse(slice).root);
        EXPECT_EQ(shown.find("secret"), std::string::npos) << slice;
        EXPECT_EQ(shown.find("^b"), std::string::npos);
        marked += slice.substr(0, slice.find('\n')).find(" vault") != std::string::npos;
    }
    EXPECT_GE(marked, 3);
    EXPECT_LT(marked, static_cast<int>(pages.slices.size())) << "only where it is needed";
    // Typing goes on from the pages before
    const std::string changed = src + "More %%x%%\n";
    EXPECT_EQ(paginate(changed, s, frame, &pages, &src).slices, paginate(changed, s, frame).slices);
    EXPECT_EQ(join(onePage(src, s).slices), src);
    EXPECT_EQ(textOf(parse(onePage(src, s).slices[0]).root).find("secret"), std::string::npos);
    s.vault = false;
    EXPECT_EQ(onePage(src, s).slices[0], src);
}

// Obsidian's default: what is on a line of its own in the text is so on the page
TEST(MdObsidian, aSingleLineBreakIsOneInAVault) {
    const std::string br = "\xe2\x80\xa8";
    refs::Numbers n;
    n.vault = n.lineBreaks = true;
    const auto shown = [&](const std::string& src) { return textOf(parse(src, &n).root); };
    EXPECT_EQ(shown("Buy milk\nCall Anna  \nBook train\n"), "Buy milk" + br + "Call Anna" + br + "Book train");
    EXPECT_EQ(textOf(inVault("Buy milk\nCall Anna\n").root), "Buy milk Call Anna") << "set to strict line breaks";
    EXPECT_EQ(textOf(parse("Buy milk\nCall Anna\n").root), "Buy milk Call Anna") << "outside";
    EXPECT_EQ(shown("- a\n  b\n- c\n\n> d\n> e\n"), "a" + br + "b|c|d" + br + "e");
    EXPECT_EQ(shown("> [!note] Title\n> one\n> two\n"), "Title|one" + br + "two");
    EXPECT_EQ(shown("a\n%%gone%%\nb\n"), "a" + br + "b") << "a comment leaves no empty line";
    EXPECT_EQ(shown("a\n%%gone\ntoo%%\nb ^id\n"), "a" + br + "b");
    EXPECT_EQ(shown("`a\nb` c\n"), "a b c") << "not in code";
    EXPECT_EQ(shown("| a |\n|---|\n| b |\n"), textOf(parse("| a |\n|---|\n| b |\n").root));
    EXPECT_EQ(shown("Text[^1] and[^2]\n\n[^1]: one\n[^2]: two\n"), textOf(parse("Text[^1] and[^2]\n\n[^1]: one\n[^2]: two\n").root));
    EXPECT_FALSE(obsidian::hasSingleLineBreak("# a\n\nb\n  \nc\n"));
    EXPECT_TRUE(obsidian::hasSingleLineBreak("a\n\nb\nc"));
}

TEST(MdObsidian, aPageKnowsThatItsLineBreaksAreThem) {
    std::string src = "---\ntags: x\n---\n\n";
    for (int i = 0; i < 60; ++i) {
        src += "Paragraph " + std::to_string(i) + "\n\n";
    }
    for (int i = 0; i < 60; ++i) {  // (one paragraph over several pages)
        src += "Line " + std::to_string(i) + "\n";
    }
    Style s;
    s.vault = s.lineBreaks = true;
    const auto frame = [](size_t) { return Frame{400, 300}; };
    const Pagination pages = paginate(src, s, frame);
    EXPECT_EQ(join(pages.slices), src);
    size_t marked = 0;
    for (const std::string& slice: pages.slices) {
        const std::string shown = textOf(parse(slice).root);
        for (int i = 0; i + 1 < 60; ++i) {
            EXPECT_EQ(shown.find("Line " + std::to_string(i) + " Line"), std::string::npos) << slice;
        }
        marked += slice.substr(0, slice.find('\n')).find(" lines") != std::string::npos;
        EXPECT_LE(layout(parse(slice), s).height, 300.5);
    }
    EXPECT_GE(marked, 3u);
    EXPECT_LT(marked, pages.slices.size()) << "only where it is needed";
    const std::string changed = src + "More\nlines\n";
    EXPECT_EQ(paginate(changed, s, frame, &pages, &src).slices, paginate(changed, s, frame).slices);
    EXPECT_EQ(join(onePage(src, s).slices), src);
    s.lineBreaks = false;
    EXPECT_EQ(onePage(src, s).slices[0], src);
}

TEST(MdObsidian, whatIsNotShownIsNamed) {
    const Document d = parse("```dataview\nTABLE x\n```\n\n```cpp\nx\n```\n\n![[talk.mp4]] ![[a.png]] ![[Note]]\n\n```Mermaid\na\n```\n\n"
                             "```dataview\ny\n```\n");
    EXPECT_EQ(obsidian::notShown(d), (std::vector<std::string>{"dataview", "mp4", "mermaid"}));
    EXPECT_TRUE(obsidian::notShown(parse("> [!note]\n> ==x== [[a]] ![[b]]\n")).empty());
}

TEST(MdObsidian, aLinkBeingTyped) {
    using obsidian::typedLink;
    ASSERT_TRUE(typedLink("See [["));
    EXPECT_EQ(typedLink("a\nSee [[Kalman fi")->text, "Kalman fi");
    EXPECT_FALSE(typedLink("See [[a")->embed);
    EXPECT_TRUE(typedLink("![[a")->embed);
    EXPECT_TRUE(typedLink("| x | [[a")->inTable);
    EXPECT_TRUE(typedLink("```\nx\n```\n[[a")) << "after code";
    for (const char* none: {"", "[a", "[[a]]", "[[a]] b", "[[a|b", "[[a#b", "[[a\n", "`[[a", "\\[[a", "```bash\nif [[ -f", "x\n~~~\n```\n[[a"}) {
        EXPECT_FALSE(typedLink(none)) << none;
    }
}
