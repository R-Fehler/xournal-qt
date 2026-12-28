// The worker (src/typst/TypesetQueue.h) with a fake typesetter: only the newest text, limits, giving up.
#include <QElapsedTimer>
#include <QTemporaryDir>

#include <gtest/gtest.h>

#include "support/FakeTypesetter.h"
#include "support/TestSupport.h"
#include "typst/TypesetQueue.h"

using namespace xqt;
using namespace xqt::typst;
using test::FakeTypesetter;
using test::waitFor;

namespace {
struct TypesetQueueTest: ::testing::Test {
    QTemporaryDir dir;
    std::vector<std::shared_ptr<const TypesetQueue::Done>> done;

    void listen(TypesetQueue& queue) {
        QObject::connect(&queue, &TypesetQueue::done, &queue, [this](auto d) { done.push_back(d); });
    }
    TypesetQueue::Job job(quint64 document, quint64 number, const QString& text) {
        TypesetQueue::Job j;
        j.document = document;
        j.number = number;
        j.request.text = text;
        j.request.file = file("a.typ");
        j.pdf = file(QStringLiteral("%1-%2.pdf").arg(document).arg(number));
        return j;
    }
    fs::path file(const QString& name) const { return dir.filePath(name).toStdString(); }
};
}  // namespace

TEST_F(TypesetQueueTest, theResultComesWithItsPdfInTheFile) {
    TypesetQueue queue(FakeTypesetter::factory());
    listen(queue);
    queue.start(job(1, 1, "One#pagebreak()Two"));
    ASSERT_TRUE(waitFor([&] { return done.size() == 1; }));
    EXPECT_EQ(done[0]->result.status, Status::Ok);
    EXPECT_EQ(done[0]->result.pages.size(), 2u);
    EXPECT_EQ(done[0]->pdf, file("1-1.pdf"));
    EXPECT_TRUE(test::readFile(file("1-1.pdf")).starts_with("%PDF"));
}

TEST_F(TypesetQueueTest, onlyTheNewestTextOfADocumentIsMade) {
    TypesetQueue queue(FakeTypesetter::factory());
    listen(queue);
    const int before = FakeTypesetter::runs;
    queue.start(job(1, 1, "#endless"));  // (keeps the worker while the others come)
    ASSERT_TRUE(waitFor([&] { return FakeTypesetter::runs > before; }));
    for (quint64 n = 1; n <= 5; ++n) {
        queue.start(job(2, n, QStringLiteral("Text %1").arg(n)));
    }
    EXPECT_TRUE(queue.stop(1));
    ASSERT_TRUE(waitFor([&] { return done.size() >= 2; }));
    test::processEventsFor(100);
    ASSERT_EQ(done.size(), 2u);
    EXPECT_EQ(done[0]->result.status, Status::Cancelled);
    EXPECT_EQ(done[1]->document, 2u);
    EXPECT_EQ(done[1]->number, 5u);
}

TEST_F(TypesetQueueTest, aTextThatDoesNotEndIsGivenUpAtTheLimit) {
    TypesetQueue queue(FakeTypesetter::factory());
    queue.setLimits(200, 4000);
    listen(queue);
    queue.start(job(1, 1, "#endless"));
    ASSERT_TRUE(waitFor([&] { return done.size() == 1; }));
    EXPECT_EQ(done[0]->result.status, Status::TimedOut);
    // ... and the next one is made
    queue.start(job(1, 2, "One"));
    ASSERT_TRUE(waitFor([&] { return done.size() == 2; }));
    EXPECT_EQ(done[1]->result.status, Status::Ok);
}

TEST_F(TypesetQueueTest, aTextThatRunsLongGivesWayToANewerOne) {
    TypesetQueue queue(FakeTypesetter::factory());
    queue.setLimits(60000, 300);
    listen(queue);
    QElapsedTimer time;
    time.start();
    queue.start(job(1, 1, "#endless"));
    test::processEventsFor(20);
    queue.start(job(1, 2, "One"));
    ASSERT_TRUE(waitFor([&] { return done.size() == 2; }));
    EXPECT_GE(time.elapsed(), 300);
    EXPECT_EQ(done[0]->result.status, Status::Cancelled);
    EXPECT_EQ(done[1]->result.status, Status::Ok);
    EXPECT_EQ(done[1]->number, 2u);
}

TEST_F(TypesetQueueTest, closingDoesNotWaitForATextThatDoesNotEnd) {
    QElapsedTimer time;
    {
        TypesetQueue queue(FakeTypesetter::factory());
        queue.start(job(1, 1, "#endless"));
        test::processEventsFor(50);
        time.start();
    }
    EXPECT_LT(time.elapsed(), 2000);
}

TEST_F(TypesetQueueTest, stoppingWhatOnlyWaitsSaysSo) {
    TypesetQueue queue(FakeTypesetter::factory());
    listen(queue);
    EXPECT_FALSE(queue.stop(7));
    queue.start(job(1, 1, "#endless"));
    queue.start(job(2, 1, "One"));
    EXPECT_FALSE(queue.stop(2));
    test::processEventsFor(50);
    EXPECT_TRUE(queue.stop(1));
    ASSERT_TRUE(waitFor([&] { return done.size() == 1; }));
    test::processEventsFor(100);
    EXPECT_EQ(done.size(), 1u);
}

TEST_F(TypesetQueueTest, withoutATypesetterItSaysWhy) {
    TypesetQueue queue(FakeTypesetter::missing("Nothing here"));
    listen(queue);
    queue.start(job(1, 1, "One"));
    ASSERT_TRUE(waitFor([&] { return done.size() == 1; }));
    EXPECT_EQ(done[0]->why, QStringLiteral("Nothing here"));
    EXPECT_TRUE(done[0]->pdf.empty());
}

TEST_F(TypesetQueueTest, aPdfThatCannotBeWrittenIsAnError) {
    TypesetQueue queue(FakeTypesetter::factory());
    listen(queue);
    auto j = job(1, 1, "One");
    j.pdf = file("no/such/folder/a.pdf");
    queue.start(j);
    ASSERT_TRUE(waitFor([&] { return done.size() == 1; }));
    EXPECT_EQ(done[0]->result.status, Status::Failed);
    EXPECT_FALSE(done[0]->result.diagnostics.empty());
}
