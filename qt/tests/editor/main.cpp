/*
 * xournal-qt: test runner of the source editor's parts without a window (label editor; ADR 0010). Off-screen.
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
