/*
 * xournal-qt: a picture of a Markdown text changed in the app (qt/docs/features/md-images.md, "The menu of a picture"):
 * the copy beside the old file, the link in the text, undo.
 *
 * @license GNU GPLv2 or later
 */
#include <memory>
#include <string>

#include <QColor>
#include <QImage>
#include <QMimeData>
#include <QTemporaryDir>
#include <gtest/gtest.h>

#include "model/Document.h"
#include "session/AppContext.h"
#include "session/DocumentSession.h"
#include "session/TextFile.h"
#include "undo/UndoRedoHandler.h"

#include "CanvasTime.h"
#include "CanvasView.h"
#include "MarkdownEditor.h"
#include "MarkdownFile.h"
#include "MarkdownImages.h"
#include "MarkdownPictures.h"
#include "MdBox.h"
#include "model/Text.h"
#include "support/TestSupport.h"

using namespace xqt;
using MarkdownPictures::Change;
using xqt::test::readFile;
using xqt::test::writeFile;

namespace {
/// 40 x 20 pixels: red left, blue right
QImage redAndBlue() {
    QImage img(40, 20, QImage::Format_RGB32);
    img.fill(Qt::blue);
    for (int y = 0; y < 20; ++y) {
        for (int x = 0; x < 20; ++x) {
            img.setPixelColor(x, y, Qt::red);
        }
    }
    return img;
}

class MarkdownPicturesTest: public ::testing::Test {
protected:
    void SetUp() override {
        ASSERT_TRUE(tmp.isValid());
        root = fs::path(tmp.path().toStdString());
        app = std::make_unique<AppContext>(fs::path(XQT_BUILD_RESOURCE_DIR), root / "settings.xml", 2);
        fs::create_directories(root / "notes.assets");
        ASSERT_TRUE(redAndBlue().save(QString::fromStdString((root / "notes.assets" / "a gear.png").string())));
    }
    void TearDown() override {
        view.reset();
        session.reset();
        app.reset();
    }
    void open(const std::string& markdown) {
        writeFile(root / "notes.md", markdown);
        auto text = std::make_unique<TextFile>();
        std::string error;
        ASSERT_TRUE(text->load(root / "notes.md", TextFile::Kind::Markdown, error)) << error;
        session = std::make_unique<DocumentSession>(*app, MarkdownFile::textDocument(*text, false));
        session->setTextFile(std::move(text), false);
        view = std::make_unique<CanvasView>(*session);
        view->setClock(clock);
        view->getViewController().setViewSize(QSizeF(900, 1400));
        test::passTime(clock, *app, 20);
    }
    /// The picture on a page, found at its middle.
    std::optional<MarkdownPictures::Picture> pictureOn(size_t page) {
        const Text* box = md::boxesOf(*session->getDocument()->getPage(page)).at(0);
        const auto r = md::boxRect(*box);
        for (double y = 0; y < 842; y += 4) {
            if (const auto hit = md::imageAt(*box, r.x + r.width / 2, y)) {  // (a figure with a label is centered)
                return MarkdownPictures::at(*session, page, hit->rect.x + hit->rect.width / 2,
                                            hit->rect.y + hit->rect.height / 2);
            }
        }
        return std::nullopt;
    }
    std::string withPicture(const MarkdownPictures::Picture& p, const std::string& name) {
        return MarkdownPictures::withFile(p.source, p.link, name);
    }

    ManualClock clock;
    QTemporaryDir tmp;
    fs::path root;
    std::unique_ptr<AppContext> app;
    std::unique_ptr<DocumentSession> session;
    std::unique_ptr<CanvasView> view;
};
}  // namespace

TEST(MarkdownPictureChange, turnedThenCroppedThenResized) {
    const QImage img = redAndBlue();
    // A quarter turn clockwise: red (left) is on top
    const QImage turned = MarkdownPictures::changed(img, {.turns = 1});
    EXPECT_EQ(turned.size(), QSize(20, 40));
    EXPECT_EQ(turned.pixelColor(10, 5), QColor(Qt::red));
    EXPECT_EQ(turned.pixelColor(10, 35), QColor(Qt::blue));
    // The lower half of that is blue, twice as wide
    const Change change{1, QRectF(0, 0.5, 1, 0.5), 40};
    EXPECT_EQ(MarkdownPictures::sizeAfter(img.size(), change), QSize(40, 40));
    const QImage part = MarkdownPictures::changed(img, change);
    EXPECT_EQ(part.size(), QSize(40, 40));
    EXPECT_EQ(part.pixelColor(20, 20), QColor(Qt::blue));
    // Nothing smaller than a pixel, nothing outside
    EXPECT_EQ(MarkdownPictures::sizeAfter(img.size(), {0, QRectF(0.999, 0.5, 0, 0), 0}), QSize(1, 1));
    EXPECT_EQ(MarkdownPictures::sizeAfter(img.size(), {0, QRectF(-1, -1, 5, 5), 0}), QSize(40, 20));
    EXPECT_TRUE((Change{4, QRectF(0, 0, 1, 1), 0}).isNone());
}

TEST(MarkdownPictureChange, theLinkInWhatIsWritten) {
    using MarkdownPictures::withFile;
    EXPECT_EQ(withFile("![A gear](n.assets/a.png)", "n.assets/a.png", "a (2).png"), "![A gear](n.assets/a%20%282%29.png)");
    EXPECT_EQ(withFile("![a.png](a.png \"The gear\")", "a.png", "b.png"), "![a.png](b.png \"The gear\")");
    EXPECT_EQ(withFile("![x](<my notes/a b.png>)", "my notes/a b.png", "c.png"), "![x](my%20notes/c.png)");
    EXPECT_EQ(withFile("<img src=\"p/a.png\" alt=\"x\">", "p/a.png", "b.png"), "<img src=\"p/b.png\" alt=\"x\">");
    EXPECT_EQ(withFile("![[Files/a b.png|200]]", "Files/a b.png", "a b (2).png"), "![[Files/a b (2).png|200]]");
    EXPECT_EQ(withFile("![A gear][g]", "p/a.png", "b.png"), "![A gear](p/b.png)") << "by reference: its own address";
}

TEST_F(MarkdownPicturesTest, aCopyIsWrittenBesideTheOldFile) {
    const fs::path old = root / "notes.assets" / "a gear.png";
    const std::string before = readFile(old);
    QString error;
    const auto name = MarkdownPictures::writeChanged(QString::fromStdString(old.string()), {.turns = 3}, error);
    ASSERT_TRUE(name) << error.toStdString();
    EXPECT_EQ(*name, "a gear (2).png");
    EXPECT_EQ(readFile(old), before) << "the old one stays";
    const QImage img(QString::fromStdString((root / "notes.assets" / *name).string()));
    EXPECT_EQ(img.size(), QSize(20, 40));
    EXPECT_EQ(img.pixelColor(10, 35), QColor(Qt::red)) << "turned left: red is below";
    // A JPEG stays one; what is no picture is refused
    const QString jpg = QString::fromStdString((root / "photo.JPG").string());
    ASSERT_TRUE(redAndBlue().save(jpg, "JPG"));
    const auto photo = MarkdownPictures::writeChanged(jpg, {.width = 20}, error);
    ASSERT_TRUE(photo);
    EXPECT_EQ(*photo, "photo (2).JPG");
    EXPECT_EQ(readFile(root / *photo).substr(0, 2), "\xff\xd8");
    writeFile(root / "no.png", "text");
    EXPECT_FALSE(MarkdownPictures::writeChanged(QString::fromStdString((root / "no.png").string()), {.turns = 1}, error));
    EXPECT_FALSE(error.isEmpty());
}

/// The picture on the second page of a text, its link changed: one undo step; also while the text is written.
TEST_F(MarkdownPicturesTest, theLinkIsChangedAsOneUndoStep) {
    std::string text = "# Notes\n\n";
    for (int i = 0; i < 50; ++i) {
        text += "Line " + std::to_string(i) + "\n\n";
    }
    const std::string after = "\n\nThe end.\n";
    open(text + "![A gear](notes.assets/a%20gear.png){#fig:gear}" + after);
    ASSERT_GE(session->getDocument()->getPageCount(), 2u);
    const size_t page = session->getDocument()->getPageCount() - 1;
    auto picture = pictureOn(page);
    ASSERT_TRUE(picture);
    EXPECT_EQ(picture->source, "![A gear](notes.assets/a%20gear.png)");
    EXPECT_EQ(picture->file.toStdString(), (root / "notes.assets" / "a gear.png").string());
    EXPECT_EQ(picture->size, QSize(40, 20));
    EXPECT_TRUE(MarkdownPictures::canChange(*picture));
    EXPECT_FALSE(MarkdownPictures::at(*session, 0, 100, 100)) << "text";

    const std::string changed = text + "![A gear](notes.assets/a%20gear%20%282%29.png){#fig:gear}" + after;
    const std::string was = session->currentText();
    ASSERT_TRUE(MarkdownPictures::relink(*session, view.get(), *picture, withPicture(*picture, "a gear (2).png")));
    EXPECT_EQ(session->currentText(), changed);
    EXPECT_TRUE(session->isModified());
    session->getUndoRedoHandler()->undo();
    EXPECT_EQ(session->currentText(), was);
    EXPECT_FALSE(MarkdownPictures::relink(*session, view.get(), {.page = 99}, "x")) << "no such page";

    // While the text is written: a step of it, the cursor stays at its place in the text
    view->ensureTextEditor();
    ASSERT_NE(view->getMarkdownEditor(), nullptr);
    view->getMarkdownEditor()->setCursorPosition(was.find("The end"));
    picture = pictureOn(page);
    ASSERT_TRUE(picture);
    ASSERT_TRUE(MarkdownPictures::relink(*session, view.get(), *picture, withPicture(*picture, "a gear (2).png")));
    ASSERT_NE(view->getMarkdownEditor(), nullptr) << "still written";
    EXPECT_EQ(view->getMarkdownEditor()->text(), changed);
    EXPECT_EQ(view->getMarkdownEditor()->cursorPosition(), changed.find("The end"));
    view->getMarkdownEditor()->undo();
    EXPECT_EQ(view->getMarkdownEditor()->text(), was);
}

// In an Obsidian vault (qt/docs/features/obsidian.md): pictures by their name, new ones where its settings say
TEST_F(MarkdownPicturesTest, inAVaultAPictureGoesIntoItsAttachmentFolder) {
    writeFile(root / ".obsidian" / "app.json", R"({"attachmentFolderPath": "Files"})");
    fs::create_directories(root / "Files");
    ASSERT_TRUE(redAndBlue().save(QString::fromStdString((root / "Files" / "plan.png").string())));
    open("![[plan.png|600]]\n\nText %%not shown%% ^id\n");
    const auto picture = pictureOn(0);
    ASSERT_TRUE(picture);
    EXPECT_EQ(picture->file.toStdString(), (root / "Files" / "plan.png").string());
    EXPECT_EQ(picture->source, "![[plan.png|600]]");
    EXPECT_EQ(session->currentText(), "![[plan.png|600]]\n\nText %%not shown%% ^id\n") << "the file's text stays as it is";

    QMimeData mime;
    mime.setImageData(redAndBlue());
    QString error;
    const auto pasted = MarkdownImages::pastedPictures(*session, &mime, error);
    ASSERT_TRUE(pasted) << error.toStdString();
    EXPECT_EQ(pasted->rfind("![[image-", 0), 0u) << *pasted;
    EXPECT_TRUE(fs::exists(root / "Files" / pasted->substr(3, pasted->size() - 5)));
    EXPECT_FALSE(MarkdownImages::markdownIn(*session, "https://a.b/c.png") == "![[c.png]]");

    // Written as Markdown links if Obsidian does
    writeFile(root / ".obsidian" / "app.json", R"({"attachmentFolderPath": "Files", "useMarkdownLinks": true})");
    EXPECT_EQ(MarkdownImages::markdownIn(*session, "Files/plan.png", "Plan"), "![Plan](Files/plan.png)");
}

// A page drawn from the text being written knows that it is in a vault, also after an edit
TEST_F(MarkdownPicturesTest, inAVaultCommentsStayHiddenWhileTheTextIsWritten) {
    writeFile(root / ".obsidian" / "app.json", "{}");
    open("One\n\nTwo\n");
    MarkdownFile::setText(*session, "One\n\nTwo %%not shown%%\n");
    EXPECT_EQ(session->currentText(), "One\n\nTwo %%not shown%%\n");
    const Text* box = md::boxesOf(*session->getDocument()->getPage(0)).at(0);
    EXPECT_EQ(box->getText().substr(0, box->getText().find('\n')), "<!-- xqt:doc vault -->");
}

// Single line breaks are shown as such while the text is written too, and the file keeps them as they are
TEST_F(MarkdownPicturesTest, inAVaultSingleLineBreaksAreShown) {
    writeFile(root / ".obsidian" / "app.json", "{}");
    open("One\n");
    const auto firstLine = [&] {
        const Text* box = md::boxesOf(*session->getDocument()->getPage(0)).at(0);
        return box->getText().substr(0, box->getText().find('\n'));
    };
    EXPECT_EQ(firstLine(), "One");
    MarkdownFile::setText(*session, "One\nTwo\n");
    EXPECT_EQ(session->currentText(), "One\nTwo\n");
    EXPECT_EQ(firstLine(), "<!-- xqt:doc lines -->");
    writeFile(root / ".obsidian" / "app.json", R"({"strictLineBreaks": true})");
    MarkdownFile::setText(*session, "One\nTwo\nThree\n");
    EXPECT_EQ(firstLine(), "One");
}
