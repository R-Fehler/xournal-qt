// Finding and opening the Rust library (src/typst/TypstLibrary.h): it may be missing, broken or another version's.
#include <QTemporaryDir>

#include <gtest/gtest.h>

#include "support/TestSupport.h"
#include "typst/RustTypesetter.h"
#include "typst/TypstFunctions.h"
#include "typst/TypstInfo.h"
#include "typst/TypstLibrary.h"

using namespace xqt;
using namespace xqt::typst;

TEST(TypstLibrary, itIsLookedForWhereTheAppIsInstalledAndNextToIt) {
    QStringList list = libraryCandidates("/opt/app/bin", {});
#ifdef Q_OS_MACOS
    ASSERT_FALSE(list.isEmpty());
    EXPECT_TRUE(list.takeFirst().startsWith("/opt/app/Frameworks/"));
#endif
    ASSERT_EQ(list.size(), 3);
    EXPECT_TRUE(list[0].startsWith("/opt/app/lib/xournal-qt/")) << list[0].toStdString();
    EXPECT_TRUE(list[1].startsWith("/opt/app/bin/")) << list[1].toStdString();
}

TEST(TypstLibrary, theFileNamedInTheEnvironmentIsTheOnlyOne) {
    EXPECT_EQ(libraryCandidates("/opt/app/bin", "/tmp/mine.so"), QStringList{"/tmp/mine.so"});
}

TEST(TypstLibrary, aMissingLibraryIsSaid) {
    QTemporaryDir dir;
    QString path, why;
    EXPECT_EQ(openLibrary({dir.filePath("none.so")}, &path, &why), nullptr);
    EXPECT_TRUE(path.isEmpty());
    EXPECT_TRUE(why.contains("not found")) << why.toStdString();
}

TEST(TypstLibrary, aFileThatIsNoLibraryIsSaid) {
    QTemporaryDir dir;
    test::writeFile(dir.filePath("broken.so").toStdString(), "this is text");
    QString why;
    EXPECT_EQ(openLibrary({dir.filePath("broken.so")}, nullptr, &why), nullptr);
    EXPECT_TRUE(why.contains("cannot be opened")) << why.toStdString();
}

TEST(TypstLibrary, aLibraryOfAnotherVersionIsRefused) {
    QString why;
    EXPECT_EQ(openLibrary({QStringLiteral(XQT_TYPST_WRONG)}, nullptr, &why), nullptr);
    EXPECT_TRUE(why.contains("another version")) << why.toStdString();
}

TEST(TypstLibrary, itsVersionIsKnown) {
    QString why;
    if (!library(&why)) {
        GTEST_SKIP() << "The Rust library is not here (qt/scripts/rust-build.sh builds it): " << why.toStdString();
    }
    EXPECT_FALSE(libraryPath().isEmpty());
    EXPECT_EQ(typstVersion(), QStringLiteral("0.15.1"));
}

TEST(TypstLibrary, whatItCanDoIsToldForThePackagesSmokeTests) {
    const Report report = describe();
    if (!library(nullptr)) {
        EXPECT_FALSE(report.ok);
        EXPECT_NE(report.text.find("library: not found"), std::string::npos) << report.text;
        return;
    }
    EXPECT_TRUE(report.ok) << report.text;
    EXPECT_NE(report.text.find("typst: ready"), std::string::npos) << report.text;
}

TEST(TypstLibrary, theMemoryLimitFitsTheMachine) {
    EXPECT_GE(memoryLimit(), 512ull * 1024 * 1024);
    EXPECT_LE(memoryLimit(), 2048ull * 1024 * 1024);
}
