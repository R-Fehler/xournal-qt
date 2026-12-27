/*
 * xournal-qt: the quick switcher's list (qt/docs/features/library.md, "Going to a document or a library"): the order of
 * its groups, what the typed words match, each document once, the libraries read from the disk.
 *
 * @license GNU GPLv2 or later
 */
#include <chrono>
#include <cstdio>

#include <QAbstractItemModelTester>
#include <QTemporaryDir>
#include <gtest/gtest.h>

#include "shell/DocumentFiles.h"
#include "shell/QuickSwitch.h"
#include "support/TestSupport.h"

using namespace xqt;
using xqt::test::writeFile;

namespace {
using Model = QuickSwitchModel;
Model::Entry entry(Model::Group group, const char* name, const char* place, int tab = -1) {
    const QString path = QString("/%1/%2").arg(QString::fromUtf8(place), QString::fromUtf8(name));
    return {group, QString::fromUtf8(name), QString::fromUtf8(place), path, "notes", tab, false};
}
/// "group: name", as listed
QStringList shown(const Model& m) {
    QStringList out;
    for (int i = 0; i < m.rowCount(); ++i) {
        out << m.data(m.index(i), Model::GroupRole).toString() + ": " + m.data(m.index(i), Model::NameRole).toString();
    }
    return out;
}
std::vector<Model::Entry> someEntries() {
    return {entry(Model::Open, "Week 02", "Uni/Mechanics", 1), entry(Model::Open, "Week 01", "Uni/Mechanics", 0),
            entry(Model::Recent, "Week 01", "Uni/Mechanics"), entry(Model::Recent, "Shopping", "Home"),
            entry(Model::Libraries, "Uni", ""), entry(Model::Libraries, "Home", "")};
}
std::vector<Model::Entry> someDocuments() {
    return {entry(Model::Documents, "Week 01", "Uni/Mechanics"), entry(Model::Documents, "Week 03", "Uni/Mechanics"),
            entry(Model::Documents, "Lineare Algebra", "Uni/Mathe/Übungen"),
            entry(Model::Documents, "Midweek plan", "Home"), entry(Model::Documents, "Bills", "Home/Week 12")};
}
}  // namespace

// Open, recent, documents, libraries; each file once; nothing typed: the documents only wait for a word
TEST(QuickSwitch, theGroupsInTheirOrder) {
    Model m;
    QAbstractItemModelTester tester(&m, QAbstractItemModelTester::FailureReportingMode::Fatal);
    m.setEntries(someEntries());
    m.setDocuments(someDocuments());
    EXPECT_EQ(shown(m), QStringList({"open: Week 02", "open: Week 01", "recent: Shopping", "library: Uni", "library: Home"}));
    m.setQuery("week");
    // (the documents: one that starts with it, one that has it inside, one whose folder has it)
    EXPECT_EQ(shown(m), QStringList({"open: Week 02", "open: Week 01", "document: Week 03", "document: Midweek plan",
                                     "document: Bills"}));
    EXPECT_EQ(m.at(1)->tab, 0);
    EXPECT_EQ(m.rowOf(m.pathAt(3)), 3);
    m.setQuery("");
    EXPECT_EQ(m.rowCount(), 5);
}

// Every word must be in the name or in the folder, whatever the order, capitals or not
TEST(QuickSwitch, typingFiltersByNameAndFolder) {
    Model m;
    m.setEntries(someEntries());
    m.setDocuments(someDocuments());
    m.setQuery("  MECH 03 ");
    EXPECT_EQ(shown(m), QStringList({"document: Week 03"}));
    m.setQuery("mechanics/week 03");
    EXPECT_EQ(shown(m), QStringList({"document: Week 03"}));
    m.setQuery("übungen");
    EXPECT_EQ(shown(m), QStringList({"document: Lineare Algebra"}));
    m.setQuery("home");
    EXPECT_EQ(shown(m), QStringList({"recent: Shopping", "document: Midweek plan", "document: Bills", "library: Home"}));
    m.setQuery("nothing has this");
    EXPECT_EQ(m.rowCount(), 0);
    // The fuzzy search, where it is on: the letters in their order; else they must stand together
    m.setQuery("linalg");
    EXPECT_EQ(m.rowCount(), 0);
    m.setFuzzy(true);
    EXPECT_EQ(shown(m), QStringList({"document: Lineare Algebra"}));
    m.setQuery("(week");
    EXPECT_EQ(m.rowCount(), 0) << "an expression that is not valid: plain text";
}

// Every document of every library, with the library and the folder it is in; other files are none
TEST(QuickSwitch, readsTheLibraries) {
    QTemporaryDir tmp;
    const fs::path root = fs::path(tmp.path().toStdString());
    writeFile(root / "Uni" / "Mechanics" / "Week 01.xopp", "x");
    writeFile(root / "Uni" / "paper.pdf", "%PDF");
    writeFile(root / "Uni" / "table.xlsx", "x");
    writeFile(root / "Uni" / "main.py", "x");
    writeFile(root / "Uni" / ".hidden" / "secret.pdf", "%PDF");
    writeFile(root / "Home" / "list.md", "x");
    std::atomic<bool> stop = false;
    // (the third: a library inside the first)
    const auto found = Model::scan({{root / "Uni", "Uni", DocumentFiles::TextFiles},
                                    {root / "Home", "Home", DocumentFiles::Documents},
                                    {root / "Uni" / "Mechanics", "Mechanics", DocumentFiles::Documents}}, stop);
    QStringList names;
    for (const auto& e: found) {
        names << e.place + "/" + e.name + " " + e.kind;
    }
    names.sort();
    EXPECT_EQ(names, QStringList({"Home/list md", "Uni/Mechanics/Week 01 notes", "Uni/main.py text", "Uni/paper pdf"}));
    stop = true;
    EXPECT_TRUE(Model::scan({{root / "Uni", "Uni", 0}}, stop).empty());
}

// A bound for the memory and for a key press: many documents are cut off, and filtered well within a frame or two
TEST(QuickSwitch, manyDocuments) {
    std::vector<Model::Entry> many;
    for (size_t i = 0; i < Model::MAX_DOCUMENTS + 10; ++i) {
        many.push_back(entry(Model::Documents, qPrintable(QString("Document %1").arg(i)), "Library/Some folder/Another one"));
    }
    Model m;
    m.setEntries(someEntries());
    m.setDocuments(std::move(many));
    const auto start = std::chrono::steady_clock::now();
    m.setQuery("folder document 9");
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    std::printf("filtered %zu documents in %.1f ms\n", Model::MAX_DOCUMENTS, ms);
    EXPECT_EQ(m.rowCount(), Model::MAX_SHOWN);
    m.setQuery(QString("document %1").arg(Model::MAX_DOCUMENTS + 5));
    EXPECT_EQ(m.rowCount(), 0) << "beyond the limit";
}
