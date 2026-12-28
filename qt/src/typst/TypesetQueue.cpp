#include "TypesetQueue.h"

#include <QCoreApplication>
#include <QTimer>
#include <algorithm>
#include <fstream>

namespace xqt::typst {

TypesetQueue::TypesetQueue(Factory factory, QObject* parent): QObject(parent), factory(std::move(factory)) {
    pool.setMaxThreadCount(1);
}

TypesetQueue::~TypesetQueue() {
    {
        std::lock_guard lock(mtx);
        closing = true;
        waiting.clear();
        cancelRunning();
    }
    pool.waitForDone();  // (within milliseconds: cancelled)
}

void TypesetQueue::setLimits(int limitMs, int patienceMs) {
    std::lock_guard lock(mtx);
    limit = limitMs;
    patience = patienceMs;
}

void TypesetQueue::cancelRunning() {
    if (running) {
        cancelled = true;
        if (typesetter) {
            typesetter->cancel();
        }
    }
}

void TypesetQueue::start(Job job) {
    std::lock_guard lock(mtx);
    if (job.document == running && running) {
        // Give the older text up now, or once it has run too long
        if (const qint64 left = patience - since.elapsed(); left <= 0) {
            cancelRunning();
        } else {
            QTimer::singleShot(static_cast<int>(left), this, [this, document = job.document] {
                std::lock_guard lock(mtx);
                const bool newer = std::any_of(waiting.begin(), waiting.end(),
                                               [&](const Job& j) { return j.document == document; });
                if (running == document && newer && since.elapsed() >= patience) {
                    cancelRunning();
                }
            });
        }
    }
    const auto old =
            std::find_if(waiting.begin(), waiting.end(), [&](const Job& j) { return j.document == job.document; });
    if (old != waiting.end()) {
        *old = std::move(job);
    } else {
        waiting.push_back(std::move(job));
    }
    if (!working) {
        working = true;
        pool.start([this] { run(); });
    }
}

bool TypesetQueue::stop(quint64 document) {
    std::lock_guard lock(mtx);
    std::erase_if(waiting, [&](const Job& j) { return j.document == document; });
    if (running != document) {
        return false;
    }
    cancelRunning();
    return true;
}

void TypesetQueue::run() {
    for (;;) {
        Job job;
        QString why;
        int limitMs = 0;
        {
            std::lock_guard lock(mtx);
            if (closing || waiting.empty()) {
                working = false;
                return;
            }
            job = std::move(waiting.front());
            waiting.erase(waiting.begin());
            limitMs = limit;
            running = job.document;
            cancelled = false;
            since.start();
        }
        // (made without the lock: the first one opens the library, which takes a moment)
        std::unique_ptr<Typesetter> fresh = typesetter ? nullptr : factory(&why);
        {
            std::lock_guard lock(mtx);
            if (fresh) {
                typesetter = std::move(fresh);
            }
            if (cancelled && typesetter) {
                typesetter->cancel();  // (while it was made)
            }
        }
        auto done = std::make_shared<Done>();
        done->document = job.document;
        done->number = job.number;
        if (typesetter) {
            job.request.limitMs = limitMs;
            done->result = typesetter->typeset(job.request);
            if (done->result.status == Status::Ok) {
                std::ofstream out(job.pdf, std::ios::binary | std::ios::trunc);
                out.write(done->result.pdf.data(), static_cast<std::streamsize>(done->result.pdf.size()));
                out.close();
                if (out) {
                    done->pdf = job.pdf;
                } else {
                    done->result.status = Status::Failed;
                    done->result.diagnostics.push_back(
                            {true, QCoreApplication::translate("Typst", "The pages cannot be written to %1.")
                                           .arg(QString::fromStdString(job.pdf.string()))});
                }
                done->result.pdf = {};
                if (std::lock_guard lock(mtx); closing) {
                    std::error_code ec;
                    fs::remove(job.pdf, ec);  // (nobody hears of it)
                }
            }
        } else {
            done->why = why;
        }
        {
            std::lock_guard lock(mtx);
            done->ms = since.elapsed();
            running = 0;
            const Status status = done->result.status;
            if (status == Status::Cancelled || status == Status::TimedOut || status == Status::OutOfMemory) {
                typesetter.reset();  // (of no use any more)
            }
        }
        QMetaObject::invokeMethod(this, [this, done] { Q_EMIT this->done(done); }, Qt::QueuedConnection);
    }
}

}  // namespace xqt::typst
