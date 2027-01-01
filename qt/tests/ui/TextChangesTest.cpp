// What was changed in a text (qt/docs/features/text-changes.md): the bars beside it, the change at its place, the list of
// all. XQT_EDITOR_SHOTS=<folder>: pictures of them.
#include <QAbstractItemModel>
#include <QClipboard>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QTemporaryDir>
#include <QTest>

#include "UiFixture.h"

#include "AppController.h"
#include "SourceChanges.h"
#include "SourceControl.h"
#include "session/AppContext.h"
#include "session/DocumentSession.h"
#include "shell/EditorSettings.h"
#include "shell/TabManager.h"
#include "support/TestSupport.h"

using namespace xqt;
using xqt::test::writeFile;

namespace {
class TextChangesTest: public xqt::test::UiFixture {
protected:
    void SetUp() override { ASSERT_TRUE(tmp.isValid()); }
    void TearDown() override {
        if (controller) {
            editor().reset();  // (the settings live as long as the process)
        }
        closeApp();
    }
    void open(const char* name, const std::string& bytes, QSize size = {1300, 850}) {
        file = fs::path(tmp.path().toStdString()) / "Library" / name;
        writeFile(file, bytes);
        makeController();
        controller->setLibraryRoot(file.parent_path());
        ASSERT_NO_FATAL_FAILURE(loadWindow({.size = size, .activate = true}));
        ASSERT_TRUE(controller->openPath(test::qstr(file)));
        ASSERT_TRUE(until([&] { return area() && area()->hasActiveFocus(); }));
    }
    EditorSettings& editor() const { return *qobject_cast<EditorSettings*>(controller->editorObject()); }
    QQuickItem* area() const { return findItem("textArea", true); }
    DocumentSession& session() const { return *controller->tabManager().currentSession(); }
    SourceChanges& changes() const {
        auto* document = findItem("textEditor", true)->property("document").value<SourceDocument*>();
        return *document->changes();
    }
    std::string now() const { return session().currentText(); }
    void cursorTo(int position) const { area()->setProperty("cursorPosition", position); }
    int cursor() const { return area()->property("cursorPosition").toInt(); }
    void write(const QString& words) {
        for (const QChar c: words) {
            QTest::keyClick(window, c.toLatin1());
        }
    }
    /// Line by line: "!" not saved, "s" saved since opening, "." as it was; "<" before a line: removed there
    std::string bars(int lines) const {
        std::string all(static_cast<size_t>(lines), '.');
        std::string removed;
        for (const auto& m: changes().marks()) {
            for (int i = m.line; i < m.line + m.count; ++i) {
                all[static_cast<size_t>(i)] = m.unsaved ? '!' : 's';
            }
            if (m.count == 0) {
                removed += (m.unsaved ? " !<" : " s<") + std::to_string(m.line);
            }
        }
        return all + removed;
    }
    void shot(const QString& name) {
        if (const QString folder = qEnvironmentVariable("XQT_EDITOR_SHOTS"); !folder.isEmpty()) {
            wait(400);
            window->grabWindow().save(folder + "/" + name + ".png");
        }
    }
    /// A click at the bar beside a line (from 0)
    void clickBar(int line) {
        auto* gutter = findItem("textGutter", true);
        ASSERT_TRUE(gutter);
        QRectF at;
        QMetaObject::invokeMethod(area(), "positionToRectangle", Q_RETURN_ARG(QRectF, at), Q_ARG(int, changesStart(line)));
        const QPointF p = area()->mapToScene(at.center());
        const QPointF g = gutter->mapToScene({gutter->width() - 3, 0});
        QTest::mouseClick(window, Qt::LeftButton, {}, QPoint(static_cast<int>(g.x()), static_cast<int>(p.y())));
    }
    int changesStart(int line) const {
        const QString text = area()->property("text").toString();
        int position = 0;
        for (int i = 0; i < line; ++i) {
            position = static_cast<int>(text.indexOf('\n', position)) + 1;
        }
        return position;
    }
    QAbstractItemModel* rows(const char* list) const {
        QQuickItem* view = findInScene(list, true);
        return view ? view->property("model").value<QAbstractItemModel*>() : nullptr;
    }
    /// The rows of a list as "−old", "+new", "-old|+new", " same", "~folded"
    QStringList textOf(const char* list) const {
        QStringList all;
        const QAbstractItemModel* m = rows(list);
        for (int i = 0; m && i < m->rowCount(); ++i) {
            QVariantMap row;
            for (auto [role, name]: m->roleNames().asKeyValueRange()) {
                row[name] = m->index(i, 0).data(role);
            }
            static const QRegularExpression tags("<[^>]*>");
            const QString before = row["oldText"].toString().remove(tags), after = row["newText"].toString().remove(tags);
            switch (row["kind"].toInt()) {
                case 0: all << " " + after; break;
                case 1: all << "-" + before; break;
                case 2: all << "+" + after; break;
                case 3: all << "-" + before + "|+" + after; break;
                default: all << "~" + row["folded"].toString();
            }
        }
        return all;
    }
    QTemporaryDir tmp;
    fs::path file;
};
}  // namespace

TEST_F(TextChangesTest, whatIsNotSavedAndWhatWasSavedSinceOpening) {
    ASSERT_NO_FATAL_FAILURE(open("a.txt", "one\ntwo\nthree\nfour\nfive\n"));
    EXPECT_EQ(bars(6), "......");
    cursorTo(0);
    write("x");
    EXPECT_EQ(bars(6), "!.....");
    key(Qt::Key_Backspace);
    EXPECT_EQ(bars(6), "......") << "as it was: no change";
    write("x");
    ASSERT_TRUE(controller->save());
    EXPECT_EQ(bars(6), "s.....") << "saved, but not as it was opened";
    EXPECT_EQ(changes().unsaved(), 0);
    EXPECT_EQ(changes().sinceOpened(), 1);
    cursorTo(changesStart(3));
    write("y");
    EXPECT_EQ(bars(6), "s..!..");
    // A line removed: a wedge
    key(Qt::Key_K, Qt::ControlModifier | Qt::ShiftModifier);
    EXPECT_EQ(bars(5), "s.... !<3");
    EXPECT_EQ(now(), "xone\ntwo\nthree\nfive\n");
    EXPECT_EQ(changes().latest()["removed"], 1);
    // Back to what was saved
    controller->undo();
    controller->undo();
    EXPECT_EQ(bars(6), "s.....");
    // and to what was opened, which is not saved
    controller->undo();
    EXPECT_EQ(bars(6), "!.....");
    EXPECT_EQ(changes().sinceOpened(), 0);
}

TEST_F(TextChangesTest, aFileAnotherProgramWroteIsComparedWithWhatItHoldsNow) {
    ASSERT_NO_FATAL_FAILURE(open("a.txt", "one\ntwo\n"));
    writeFile(file, "one\ntwo\nthree\n");
    ASSERT_TRUE(until([&] { controller->checkTextFiles(); return now() == "one\ntwo\nthree\n"; }));
    EXPECT_EQ(bars(4), "..s.") << "other than it was opened";
}

TEST_F(TextChangesTest, theChangeAtItsPlaceIsUndone) {
    ASSERT_NO_FATAL_FAILURE(open("a.txt", "one\ntwo\nthree\nfour\nfive\nsix\n"));
    cursorTo(changesStart(1));
    write("new ");
    cursorTo(changesStart(4));
    write("so ");
    clickBar(1);
    ASSERT_TRUE(until([&] { return findInScene("textPeekLines", true) != nullptr; }));
    EXPECT_EQ(textOf("textPeekLines"), (QStringList{"-two", "+new two"}));
    EXPECT_TRUE(area()->hasActiveFocus()) << "the keys stay in the text";
    // To the next one and around the end
    click(findInScene("textPeekNext", true));
    ASSERT_TRUE(until([&] { return textOf("textPeekLines") == QStringList{"-five", "+so five"}; }));
    EXPECT_EQ(cursor(), changesStart(4));
    // Written on: it follows
    write("!");
    ASSERT_TRUE(until([&] { return textOf("textPeekLines") == QStringList{"-five", "+!so five"}; }));
    click(findInScene("textPeekCopy", true));
    EXPECT_EQ(QGuiApplication::clipboard()->text(), "five");
    EXPECT_FALSE(findInScene("textPeekLines", true));
    key(Qt::Key_F3, Qt::AltModifier);
    ASSERT_TRUE(until([&] { return findInScene("textPeekUndo", true) != nullptr; }));
    click(findInScene("textPeekUndo", true));
    EXPECT_EQ(now(), "one\nnew two\nthree\nfour\nfive\nsix\n");
    EXPECT_FALSE(findInScene("textPeekLines", true));
    controller->undo();
    EXPECT_EQ(now(), "one\nnew two\nthree\nfour\n!so five\nsix\n") << "undoing a change is a change";
    // A second click on the same bar closes it, and Escape does
    clickBar(1);
    ASSERT_TRUE(until([&] { return findInScene("textPeekLines", true) != nullptr; }));
    clickBar(1);
    EXPECT_FALSE(findInScene("textPeekLines", true));
    clickBar(1);
    ASSERT_TRUE(until([&] { return findInScene("textPeekLines", true) != nullptr; }));
    key(Qt::Key_Escape);
    EXPECT_FALSE(findInScene("textPeekLines", true));
}

TEST_F(TextChangesTest, everyKindOfChangeIsUndoneWhereverItIs) {
    const std::string was = "a\nb\nc\nd\ne";
    ASSERT_NO_FATAL_FAILURE(open("a.txt", was));
    for (const char* next: {"b\nc\nd\ne", "a\nb\nc\nd", "x\na\nb\nc\nd\ne", "a\nb\nc\nd\ne\n", "a\nb\nc\nd\ne\nf\ng", "a\nX\nY\nc\nd\ne", "",
                            "a\nc\nd\ne\nf", "X\nb\nc\nd\nX", "a\nb\n\nc\nd\ne", "q"}) {
        session().setSourceText(next);
        ASSERT_TRUE(until([&] { return area()->property("text").toString().toStdString() == next; })) << next;
        ASSERT_GT(changes().unsaved(), 0) << next;
        for (int i = changes().unsaved(); i > 0; --i) {
            changes().undo(SourceChanges::Saved, i - 1);
        }
        EXPECT_EQ(now(), was) << next;
        session().setSourceText(next);
        ASSERT_TRUE(until([&] { return area()->property("text").toString().toStdString() == next; })) << next;
        changes().undoAll(SourceChanges::Saved);
        EXPECT_EQ(now(), was) << next;
        controller->undo();
        EXPECT_EQ(now(), next) << "one step";
    }
}

TEST_F(TextChangesTest, theListOfAllChanges) {
    std::string text;
    for (int i = 1; i <= 40; ++i) {
        text += "line " + std::to_string(i) + " of the text\n";
    }
    ASSERT_NO_FATAL_FAILURE(open("a.txt", text));
    EXPECT_FALSE(findItem("textStatusChanges", true));
    cursorTo(changesStart(9));
    write("My ");
    ASSERT_TRUE(controller->save());
    cursorTo(changesStart(29));
    write("new");
    key(Qt::Key_Return);
    click(findItem("textStatusChanges", true));
    ASSERT_TRUE(until([&] { return findItem("textChanges", true) != nullptr; }));
    const auto rows = [&] { return textOf("textChangesList"); };
    // Old and new beside each other: what is not saved
    EXPECT_EQ(rows(), (QStringList{"~26", " line 27 of the text", " line 28 of the text", " line 29 of the text", "-|+new",
                                   " line 30 of the text", " line 31 of the text", " line 32 of the text", "~9"}));
    click(findItem("textChangesOpened", true));
    EXPECT_EQ(rows().size(), 1 + 3 + 1 + 3 + 1 + 3 + 1 + 3 + 1);
    EXPECT_EQ(rows()[4], "-line 10 of the text|+My line 10 of the text");
    // In one column
    click(findItem("textChangesBeside", true));
    EXPECT_FALSE(editor().changesBeside());
    EXPECT_EQ(rows().mid(4, 2), (QStringList{"-line 10 of the text", "+My line 10 of the text"}));
    // A fold is opened
    EXPECT_EQ(rows()[0], "~6");
    nextFrame();
    click(findItem("textChangeFold", true));
    EXPECT_EQ(rows()[0], " line 1 of the text");
    EXPECT_EQ(rows().filter("~").size(), 2);
    // One is undone here, the other stays
    auto* view = findItem("textChanges", true);
    key(Qt::Key_F5, Qt::AltModifier);
    EXPECT_EQ(view->property("hunk").toInt(), 0) << "around the end";
    ASSERT_TRUE(until([&] { return findItem("textChangeUndo0", true) != nullptr; }));
    nextFrame();
    click(findItem("textChangeUndo0", true));
    EXPECT_EQ(changes().sinceOpened(), 1);
    EXPECT_NE(now().find("\nline 10 of"), std::string::npos);
    // To the place in the text
    key(Qt::Key_Return);
    EXPECT_FALSE(findItem("textChanges", true));
    EXPECT_TRUE(until([&] { return area()->hasActiveFocus(); }));
    EXPECT_EQ(cursor(), changesStart(29));
    // By its key, and away again
    key(Qt::Key_D, Qt::ControlModifier | Qt::AltModifier);
    ASSERT_TRUE(findItem("textChanges", true));
    key(Qt::Key_Escape);
    EXPECT_FALSE(findItem("textChanges", true));
    EXPECT_TRUE(until([&] { return area()->hasActiveFocus(); }));
}

TEST_F(TextChangesTest, theKeysGoFromChangeToChange) {
    ASSERT_NO_FATAL_FAILURE(open("a.txt", "1\n2\n3\n4\n5\n6\n7\n8"));
    cursorTo(changesStart(1));
    write("x");
    cursorTo(changesStart(4));
    write("x");
    cursorTo(changesStart(7));
    key(Qt::Key_K, Qt::ControlModifier | Qt::ShiftModifier);  // (the last line goes)
    EXPECT_EQ(now(), "1\nx2\n3\n4\nx5\n6\n7");
    cursorTo(0);
    std::vector<int> lines;
    for (int i = 0; i < 4; ++i) {
        key(Qt::Key_F5, Qt::AltModifier);
        const std::string before = now().substr(0, static_cast<size_t>(cursor()));
        lines.push_back(static_cast<int>(std::count(before.begin(), before.end(), '\n')));
    }
    EXPECT_EQ(lines, (std::vector<int>{1, 4, 6, 1}));
    key(Qt::Key_F5, Qt::AltModifier | Qt::ShiftModifier);
    EXPECT_EQ(cursor(), changesStart(6));
}

TEST_F(TextChangesTest, theBarsAreThereWithoutNumbersAndGoWithTheSetting) {
    ASSERT_NO_FATAL_FAILURE(open("a.txt", "1\n2\n"));
    EXPECT_TRUE(findItem("textGutter", true));
    editor().setLineNumbers(false);
    auto* gutter = findItem("textGutter", true);
    ASSERT_TRUE(gutter);
    EXPECT_LT(gutter->width(), 12);
    editor().setChangeMarks(false);
    EXPECT_FALSE(findItem("textGutter", true));
    EditorSettings again(*controller->context().getSettings());
    EXPECT_FALSE(again.changeMarks());
}

TEST_F(TextChangesTest, pictures) {
    if (!qEnvironmentVariableIsSet("XQT_EDITOR_SHOTS")) {
        GTEST_SKIP() << "XQT_EDITOR_SHOTS not set";
    }
    std::string text = "# Kalman filter\n\nA *linear* estimator of the state of a system from noisy measurements. It works in two steps, which "
                       "are repeated for each new measurement, and needs only the last estimate.\n\n- [ ] prove it\n- [x] read the paper\n\n"
                       "1. predict\n2. update\n\n```python\ndef predict(x, P):\n    x = F @ x\n    P = F @ P @ F.T + Q\n    return x, P\n\n"
                       "def update(x, P, z):\n    y = z - H @ x\n    S = H @ P @ H.T + R\n    K = P @ H.T @ inv(S)\n    return x + K @ y, P - K @ H @ P\n```\n\n"
                       "## Notes\n\nThe gain is large if the measurement is good.\n\nAn old remark that goes.\n\n";
    for (int i = 0; i < 30; ++i) {
        text += "More about it, paragraph " + std::to_string(i) + ".\n\n";
    }
    ASSERT_NO_FATAL_FAILURE(open("kalman.txt", text));
    const auto replace = [&](const std::string& from, const std::string& to) {
        std::string t = now();
        t.replace(t.find(from), from.size(), to);
        session().setSourceText(t);
        wait(50);
    };
    replace("repeated for each new measurement", "repeated whenever a measurement comes");
    replace("- [ ] prove it", "- [x] prove it\n- [ ] write it down");
    replace("paragraph 20.", "paragraph twenty.");
    ASSERT_TRUE(controller->save());
    replace("    y = z - H @ x\n    S = H @ P @ H.T + R", "    # what is new in the measurement\n    y = z - h(x)\n    S = H @ P @ H.T + R");
    replace("An old remark that goes.\n\n", "");
    replace("The gain is large", "The gain K is large");
    cursorTo(0);
    shot("changes-bars");
    clickBar(18);
    shot("changes-peek");
    key(Qt::Key_Escape);
    key(Qt::Key_D, Qt::ControlModifier | Qt::AltModifier);
    shot("changes-beside");
    click(findItem("textChangesOpened", true));
    click(findItem("textChangesBeside", true));
    shot("changes-column");
    resize(412, 915, 500);
    shot("changes-phone");
    key(Qt::Key_Escape);
    clickBar(18);
    shot("changes-peek-phone");
    // In the colours of a language
    resize(1300, 850, 300);
    writeFile(file.parent_path() / "code.md", text);
    ASSERT_TRUE(controller->openPath(test::qstr(file.parent_path() / "code.md")));
    controller->setTextSource(true);
    ASSERT_TRUE(until([&] { return area() && area()->property("text").toString().contains("Kalman"); }));
    wait(500);
    replace("    y = z - H @ x\n", "    # what is new\n    y = z - h(x)\n");
    replace("## Notes\n\nThe gain", "## Notes on it\n\nThe **gain**");
    area()->forceActiveFocus();
    key(Qt::Key_D, Qt::ControlModifier | Qt::AltModifier);
    shot("changes-markdown");
    editor().setChangesBeside(true);
    window->setProperty("width", 1700);
    shot("changes-markdown-wide");
}

// XQT_BENCH_TEXT=<kB>: what a key costs to compare
TEST_F(TextChangesTest, benchComparing) {
    if (!qEnvironmentVariableIsSet("XQT_BENCH_TEXT")) {
        GTEST_SKIP() << "XQT_BENCH_TEXT not set";
    }
    std::string text;
    for (int i = 0; text.size() < static_cast<size_t>(qEnvironmentVariableIntValue("XQT_BENCH_TEXT")) * 1000; ++i) {
        text += "A paragraph with some words, as long as one is on most days of the week, number " + std::to_string(i) + ".\n\n";
    }
    ASSERT_NO_FATAL_FAILURE(open("big.txt", text));
    std::string other = text;
    for (size_t at = 500; at < other.size(); at += 5000) {
        other[at] = '#';
    }
    session().setSourceText(other);
    wait(1000);
    QElapsedTimer t;
    t.start();
    for (int i = 0; i < 10; ++i) {
        changes().compareNow();
    }
    const qint64 comparing = t.restart() / 10;
    key(Qt::Key_D, Qt::ControlModifier | Qt::AltModifier);
    window->grabWindow();
    std::cerr << text.size() / 1000 << " kB, " << changes().unsaved() << " changes: comparing " << comparing << " ms, the list " << t.elapsed() << " ms\n";
}
