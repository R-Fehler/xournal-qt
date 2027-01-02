/*
 * xournal-qt: the links of a Markdown text that goes into another document (session/MarkdownLinks.h).
 *
 * @license GNU GPLv2 or later
 */
#include <fstream>

#include <QMimeData>
#include <QTemporaryDir>
#include <gtest/gtest.h>

#include "model/Layer.h"
#include "model/Text.h"
#include "session/MarkdownLinks.h"

using namespace xqt;

namespace {
const fs::path FROM = "/lib/Collections/Collection 1.pdf";

TEST(MarkdownLinksTest, relativeLinksReadFromTheNewPlace) {
    const std::string text = "See [Kalman](../Lectures/Kalman%20filter.pdf#page=12&rect=1,2,3,4) and [B](b.xopp).";
    EXPECT_EQ(links::carried(text, FROM, "/lib/Notes/2027/january.pdf"),
              "See [Kalman](../../Lectures/Kalman%20filter.pdf#page=12&rect=1,2,3,4) and "
              "[B](../../Collections/b.xopp).");
    EXPECT_EQ(links::carried(text, FROM, "/lib/Collections/Other.pdf"), text) << "the same folder";
    EXPECT_EQ(links::carried(text, FROM, FROM), text);
}

TEST(MarkdownLinksTest, aDocumentWithoutAFileGetsAbsolutePaths) {
    EXPECT_EQ(links::carried("[K](../Lectures/k.pdf#page=2)", FROM, {}), "[K](/lib/Lectures/k.pdf#page=2)");
    EXPECT_EQ(links::carried("[K](../Lectures/k.pdf#page=2)", {}, FROM), "[K](../Lectures/k.pdf#page=2)")
            << "from nowhere known: as it is";
}

TEST(MarkdownLinksTest, aPlaceInTheDocumentItselfBecomesALinkToIt) {
    EXPECT_EQ(links::carried("[above](#page=3)", FROM, "/lib/Notes/n.pdf"),
              "[above](../Collections/Collection%201.pdf#page=3)");
}

TEST(MarkdownLinksTest, whatIsNoRelativeLinkStays) {
    const std::string text = "[w](https://example.org/a.pdf) [[turbines]] [a](/abs/a.pdf) `[c](../c.pdf)x` plain ../d.pdf";
    EXPECT_EQ(links::carried(text, FROM, "/lib/n.pdf"), text);
}

TEST(MarkdownLinksTest, aPictureFollowsOnlyWhereItIs) {
    QTemporaryDir tmp;
    const fs::path root(tmp.path().toStdString());
    fs::create_directories(root / "a");
    std::ofstream(root / "a" / "fig.png") << "x";
    EXPECT_EQ(links::carried("![f](fig.png) ![g](doc.assets/g.png)", root / "a" / "doc.pdf", root / "n.pdf"),
              "![f](a/fig.png) ![g](doc.assets/g.png)")
            << "a picture carried inside the document is found by its name";
}

TEST(MarkdownLinksTest, aLayersTextsAndTheClipboardsHolder) {
    Layer layer;
    auto text = std::make_unique<Text>();
    text->setText("[K](k.pdf)");
    layer.addElement(std::move(text));
    EXPECT_TRUE(links::carry(layer, FROM, "/lib/n.pdf"));
    EXPECT_EQ(static_cast<const Text*>(layer.getElementsView().front())->getText(), "[K](Collections/k.pdf)");
    EXPECT_FALSE(links::carry(layer, FROM, FROM));

    QMimeData mime;
    links::setHolder(mime, {});
    EXPECT_TRUE(links::holderOf(&mime).empty());
    links::setHolder(mime, FROM);
    EXPECT_EQ(links::holderOf(&mime), FROM);
}
}  // namespace
