/*
 * xournal-qt: test runner of git (label git; qt/docs/features/git.md). Off-screen, without the git settings of whoever
 * runs it.
 *
 * @license GNU GPLv2 or later
 */
#include <QCoreApplication>
#include <QTemporaryDir>

#include <gtest/gtest.h>

int main(int argc, char* argv[]) {
    QTemporaryDir home;
    qputenv("HOME", home.path().toUtf8());
    qputenv("XDG_CONFIG_HOME", home.path().toUtf8());
    qputenv("GIT_CONFIG_NOSYSTEM", "1");
    for (const char* name: {"http_proxy", "https_proxy", "HTTP_PROXY", "HTTPS_PROXY", "GIT_DIR", "GIT_WORK_TREE", "GIT_INDEX_FILE"}) {
        qunsetenv(name);
    }
    QCoreApplication app(argc, argv);
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
