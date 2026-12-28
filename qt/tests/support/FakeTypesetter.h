/*
 * xournal-qt: a typesetter for tests (src/typst/Typesetter.h), so that all that is around the compiler is tested
 * without the Rust library. Each part of the text between "#pagebreak()"s is a page with its first line on it.
 *   #error    a syntax error there
 *   #warning  a warning there
 *   #endless  does not end by itself
 *   "@ns/name:1.0.0"  a package: an error, and missing, unless installed() has it
 * A place on a page is the beginning of its part of the text, and the other way round.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QHash>
#include <QRegularExpression>
#include <set>
#include <QStringList>
#include <QTemporaryDir>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>

#include "typst/Typesetter.h"

#include "TestSupport.h"

namespace xqt::test {

class FakeTypesetter final: public typst::Typesetter {
public:
    /// How often a text was typeset, and the last one (all of the process).
    static inline std::atomic<int> runs = 0;
    static typst::Factory factory() {
        return [](QString*) { return std::make_unique<FakeTypesetter>(); };
    }
    /// There is none here.
    static typst::Factory missing(const QString& reason = QStringLiteral("Not built in")) {
        return [reason](QString* why) {
            *why = reason;
            return std::unique_ptr<typst::Typesetter>();
        };
    }

    /// The packages that are "on this machine" (any thread).
    static std::set<QString> installed() {
        std::lock_guard lock(packageMutex());
        return packages();
    }
    static void install(const QString& spec) {
        std::lock_guard lock(packageMutex());
        packages().insert(spec);
    }
    static void uninstallAll() {
        std::lock_guard lock(packageMutex());
        packages().clear();
    }

    typst::Result typeset(const typst::Request& request) override {
        ++runs;
        typst::Result out;
        static const QRegularExpression spec(QStringLiteral("\"(@[a-z]+/[a-z0-9-]+:\\d+\\.\\d+\\.\\d+)\""));
        const std::set<QString> here = installed();
        for (auto it = spec.globalMatch(request.text); it.hasNext();) {
            const QString s = it.next().captured(1);
            if (!here.contains(s) && std::find(out.missingPackages.begin(), out.missingPackages.end(), s) ==
                                             out.missingPackages.end()) {
                out.missingPackages.push_back(s);
            }
        }
        if (!out.missingPackages.empty()) {
            std::sort(out.missingPackages.begin(), out.missingPackages.end());
            typst::Diagnostic d;
            d.message = QStringLiteral("package not found: %1").arg(out.missingPackages.front());
            out.diagnostics.push_back(d);
            out.status = typst::Status::Errors;
            return out;
        }
        if (request.text.contains(QStringLiteral("#endless"))) {
            std::unique_lock lock(mtx);
            const bool ended =
                    wake.wait_for(lock, std::chrono::milliseconds(request.limitMs), [&] { return cancelled; });
            out.status = ended ? typst::Status::Cancelled : typst::Status::TimedOut;
            return out;
        }
        for (const auto& [word, error]:
             {std::pair{QStringLiteral("#error"), true}, {QStringLiteral("#warning"), false}}) {
            if (const qsizetype at = request.text.indexOf(word); at >= 0) {
                typst::Diagnostic d;
                d.error = error;
                d.message = error ? QStringLiteral("an error") : QStringLiteral("a warning");
                d.start = at;
                d.end = at + word.size();
                d.startByte = request.text.left(at).toUtf8().size();
                d.endByte = d.startByte + word.size();
                d.line = static_cast<int>(request.text.left(at).count(u'\n')) + 1;
                d.column = static_cast<int>(at - request.text.lastIndexOf(u'\n', at));
                out.diagnostics.push_back(d);
            }
        }
        if (!out.diagnostics.empty() && out.diagnostics.front().error) {
            out.status = typst::Status::Errors;
            return out;
        }
        auto document = std::make_shared<Document>();
        std::vector<std::string> pages;
        qsizetype from = 0;
        for (const QString& part: request.text.split(QStringLiteral("#pagebreak()"))) {
            pages.push_back(part.trimmed().section(u'\n', 0, 0).toStdString());
            document->starts.push_back(from);
            out.pages.push_back({595, 842, static_cast<quint64>(qHash(part, 7))});
            from += part.size() + 12;
        }
        QTemporaryDir dir;
        const fs::path pdf = fs::path(dir.path().toStdString()) / "pages.pdf";
        makeTextPdf(pdf, pages);
        out.pdf = readFile(pdf);
        document->pdf = out.pdf;
        out.document = document;
        out.status = typst::Status::Ok;
        return out;
    }
    void cancel() override {
        std::lock_guard lock(mtx);
        cancelled = true;
        wake.notify_all();
    }

private:
    struct Document final: public typst::Typeset {
        std::vector<qsizetype> starts;
        std::string pdf;
        std::optional<typst::SourcePlace> sourceAt(int page, QPointF) const override {
            if (page < 0 || page >= static_cast<int>(starts.size())) {
                return std::nullopt;
            }
            return typst::SourcePlace{{}, starts[static_cast<size_t>(page)]};
        }
        std::optional<typst::PagePlace> pageOf(qsizetype position) const override {
            typst::PagePlace place;
            while (place.page + 1 < static_cast<int>(starts.size()) &&
                   starts[static_cast<size_t>(place.page) + 1] <= position) {
                ++place.page;
            }
            place.box = QRectF(72, 80, 120, 24);
            place.caret = 10;
            return place;
        }
        bool exportPdf(std::string& to, QString&) const override {
            to = pdf;
            return true;
        }
        std::shared_ptr<const typst::Typeset> forFile(const QString&, const QString&) const override {
            return std::make_shared<Document>(*this);
        }
    };
    static std::mutex& packageMutex() {
        static std::mutex m;
        return m;
    }
    static std::set<QString>& packages() {
        static std::set<QString> s;
        return s;
    }
    std::mutex mtx;
    std::condition_variable wake;
    bool cancelled = false;
};

}  // namespace xqt::test
