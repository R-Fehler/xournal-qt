/*
 * xournal-qt: typesetting off the UI thread (qt/docs/features/typst.md, "The worker"): one worker of its own, which
 * makes the pages of the newest text of each document, one after the other.
 *
 * - A text that waits is replaced by a newer one of the same document; only the newest is ever made.
 * - A text that is made while a newer one comes is finished and shown, unless it has been running for PATIENCE_MS:
 *   then it is given up, so that a document that does not end goes on as soon as its text was changed.
 * - LIMIT_MS: a text that takes longer is given up (Status::TimedOut). `stop` ends it by hand.
 * - The queue never waits for the compiler: closing the document, the window or the app cancels what runs, and that
 *   returns at once (Typesetter::cancel).
 *
 * Results come back on the UI thread (`done`), also for a document that was closed meanwhile (its PDF is then removed
 * by whoever hears it).
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QThreadPool>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

#include "Typesetter.h"

namespace xqt::typst {

class TypesetQueue final: public QObject {
    Q_OBJECT
public:
    static constexpr int LIMIT_MS = 30000;
    static constexpr int PATIENCE_MS = 4000;

    struct Job {
        quint64 document = 0;  ///< who asked
        quint64 number = 0;    ///< (of the document's texts, rising)
        Request request;
        fs::path pdf;  ///< where the PDF is written
    };
    struct Done {
        quint64 document = 0;
        quint64 number = 0;
        fs::path pdf;  ///< written there (Status::Ok)
        qint64 ms = 0;
        Result result;  ///< (without the PDF's bytes)
        QString why;    ///< there is no typesetter
    };

    explicit TypesetQueue(Factory factory, QObject* parent = nullptr);
    /// Cancels what runs.
    ~TypesetQueue() override;

    /// Make the pages of this text (in place of an older one of the document that waits).
    void start(Job job);
    /// The document's running or waiting work ends. True if it ran: `done` says Cancelled.
    bool stop(quint64 document);
    /// No limit but this one (tests).
    void setLimits(int limitMs, int patienceMs);

Q_SIGNALS:
    void done(std::shared_ptr<const xqt::typst::TypesetQueue::Done> done);

private:
    void run();
    void cancelRunning();  // (under the mutex)

    const Factory factory;
    int limit = LIMIT_MS;
    int patience = PATIENCE_MS;
    std::mutex mtx;
    std::vector<Job> waiting;
    bool working = false;
    bool closing = false;
    quint64 running = 0;     ///< the document (0: none)
    bool cancelled = false;  ///< the running one is not wanted any more
    QElapsedTimer since;
    std::unique_ptr<Typesetter> typesetter;  ///< (the worker's; `cancel` from any thread under the mutex)
    QThreadPool pool;
};

}  // namespace xqt::typst
