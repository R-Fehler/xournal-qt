/*
 * xournal-qt: test runner of the Typst module (label typst; qt/docs/features/typst.md). Off-screen. The tests of the
 * real compiler skip when its library is not there: build it with qt/scripts/rust-build.sh.
 *
 * @license GNU GPLv2 or later
 */
#include <QGuiApplication>

#include <gtest/gtest.h>

int main(int argc, char* argv[]) {
    qputenv("QT_QPA_PLATFORM", "offscreen");  // (also when the build lists the tests: CI machines have no display)
    QGuiApplication app(argc, argv);
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
