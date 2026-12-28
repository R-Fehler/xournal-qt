// The adapter to the real compiler (src/typst/RustTypesetter.h). Skipped without the Rust library.
#include <QElapsedTimer>
#include <QTemporaryDir>

#include <gtest/gtest.h>

#include "support/TestSupport.h"
#include "typst/RustTypesetter.h"
#include "typst/TypesetQueue.h"
#include "typst/TypstLibrary.h"

using namespace xqt;
using namespace xqt::typst;
using test::waitFor;

namespace {
struct RustTypesetterTest: ::testing::Test {
    QTemporaryDir dir;
    std::unique_ptr<Typesetter> typesetter;

    void SetUp() override {
        QString why;
        typesetter = makeRustTypesetter(&why);
        if (!typesetter) {
            GTEST_SKIP() << "The Rust library is not here (qt/scripts/rust-build.sh builds it): " << why.toStdString();
        }
    }
    fs::path file(const QString& name) const { return dir.filePath(name).toStdString(); }
    Result typeset(const QString& text, int limitMs = 30000) {
        return typesetter->typeset({text, file("main.typ"), limitMs});
    }
    static std::string said(const Result& r) {
        std::string all;
        for (const Diagnostic& d: r.diagnostics) {
            all += d.message.toStdString() + " (" + d.hints.toStdString() + ")\n";
        }
        return all;
    }
};
}  // namespace

TEST_F(RustTypesetterTest, pagesAndAPdf) {
    const Result r = typeset("#set page(width: 300pt, height: 200pt)\nOne\n#pagebreak()\nTwo");
    ASSERT_EQ(r.status, Status::Ok) << said(r);
    EXPECT_TRUE(r.pdf.starts_with("%PDF"));
    ASSERT_EQ(r.pages.size(), 2u);
    EXPECT_NEAR(r.pages[0].width, 300, 0.01);
    EXPECT_NEAR(r.pages[0].height, 200, 0.01);
    std::string pdf;
    QString error;
    EXPECT_TRUE(r.document->exportPdf(pdf, error)) << error.toStdString();
    EXPECT_TRUE(pdf.starts_with("%PDF"));
}

TEST_F(RustTypesetterTest, anErrorIsWhereItIsInTheText) {
    // (characters of one, two, three and four bytes before it: positions are the editor's)
    const QString text = QStringLiteral("ä € \U0001F600 text\n#wrong()\n");
    const Result r = typeset(text);
    ASSERT_EQ(r.status, Status::Errors);
    ASSERT_EQ(r.diagnostics.size(), 1u);
    const Diagnostic& d = r.diagnostics[0];
    EXPECT_TRUE(d.error);
    EXPECT_TRUE(d.message.contains("unknown variable")) << d.message.toStdString();
    EXPECT_EQ(d.line, 2);
    EXPECT_EQ(d.column, 2);
    EXPECT_EQ(text.mid(d.start, d.end - d.start), QStringLiteral("wrong"));
}

TEST_F(RustTypesetterTest, placesGoBothWays) {
    const QString text =
            QStringLiteral("= Überschrift 😀 Ziel\n\nEin Absatz mit Wörtern.\n\n#pagebreak()\n\nWeiter hinten.");
    const Result r = typeset(text);
    ASSERT_EQ(r.status, Status::Ok) << said(r);
    for (const QString& word: {QStringLiteral("Ziel"), QStringLiteral("Wörtern"), QStringLiteral("hinten")}) {
        const qsizetype at = text.indexOf(word);
        const auto spot = r.document->pageOf(at);
        ASSERT_TRUE(spot) << word.toStdString();
        EXPECT_TRUE(spot->exact);
        EXPECT_EQ(spot->page, word == QStringLiteral("hinten") ? 1 : 0);
        const auto back =
                r.document->sourceAt(spot->page, QPointF(spot->box.x() + spot->caret + 1, spot->box.center().y()));
        ASSERT_TRUE(back) << word.toStdString();
        EXPECT_NEAR(back->position, at, 1) << word.toStdString();
        EXPECT_TRUE(back->file.isEmpty());
    }
}

TEST_F(RustTypesetterTest, onlyFilesOfTheFolderAreRead) {
    QTemporaryDir outside;
    test::writeFile(outside.filePath("secret.txt").toStdString(), "secret");
    test::writeFile(file("below/chapter.typ"), "From below");
    std::error_code ec;
    fs::create_symlink(outside.filePath("secret.txt").toStdString(), file("link.txt"), ec);
    ASSERT_FALSE(ec);
    EXPECT_EQ(typeset("#include \"below/chapter.typ\"").status, Status::Ok);
    for (const QString& path:
         {QStringLiteral("link.txt"), QStringLiteral("../secret.txt"), outside.filePath("secret.txt"),
          QStringLiteral("/etc/hostname"), QStringLiteral("missing.txt")}) {
        const Result r = typeset(QStringLiteral("#read(\"%1\")").arg(path));
        EXPECT_EQ(r.status, Status::Errors) << path.toStdString();
        EXPECT_FALSE(r.diagnostics.empty());
    }
}

TEST_F(RustTypesetterTest, aMissingPackageIsNamed) {
    // (one that is in no package folder of this machine)
    const Result r = typeset("#import \"@preview/xqt-no-such-package:0.0.1\"");
    ASSERT_EQ(r.status, Status::Errors);
    EXPECT_NE(said(r).find("xqt-no-such-package"), std::string::npos) << said(r);
    EXPECT_EQ(r.missingPackages, std::vector<QString>{"@preview/xqt-no-such-package:0.0.1"});
}

TEST_F(RustTypesetterTest, aDocumentWithoutAnEndIsGivenUp) {
    QElapsedTimer time;
    time.start();
    const Result r = typeset(
            "#let f(n) = { let i = 0; for a in range(100000) { for b in range(100000) { i += 1 } } }\n#f(1)", 500);
    EXPECT_EQ(r.status, Status::TimedOut);
    EXPECT_LT(time.elapsed(), 5000);
    QString why;
    EXPECT_NE(makeRustTypesetter(&why), nullptr) << why.toStdString();
}

TEST_F(RustTypesetterTest, theExampleOfTheResearch) {
    const Result r = typesetter->typeset(
            {QString::fromStdString(test::readFile(XQT_TYPST_EXAMPLE)), fs::path(XQT_TYPST_EXAMPLE), 60000});
    EXPECT_EQ(r.status, Status::Ok) << said(r);
}

TEST_F(RustTypesetterTest, theReportWithPicturesReferencesAndABibliography) {
    const fs::path report = fs::path(XQT_TYPST_DOCUMENTS) / "report.typ";
    const Result r = typesetter->typeset({QString::fromStdString(test::readFile(report)), report, 60000});
    ASSERT_EQ(r.status, Status::Ok) << said(r);
    EXPECT_GE(r.pages.size(), 2u);
    EXPECT_GE(r.files.size(), 4u);  // (the picture, the chapter, the table's data, the bibliography)
}
