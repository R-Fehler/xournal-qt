#include "RustTypesetter.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <algorithm>
#include <mutex>

#ifdef Q_OS_UNIX
#include <unistd.h>
#endif

#include "TypstFunctions.h"
#include "TypstLibrary.h"

namespace xqt::typst {

namespace {
QString tr(const char* text) { return QCoreApplication::translate("Typst", text); }

/// Where a byte of a text's UTF-8 is in its UTF-16, and the other way: asked for places all over a long text.
class Utf8Places {
public:
    explicit Utf8Places(const QString& text): text(text) {
        for (qsizetype i = 0, byte = 0; i < text.size(); ++i) {
            if (i % STEP == 0) {
                bytes.push_back(byte);
            }
            byte += bytesOf(text[i]);
        }
    }
    qsizetype byteOf(qsizetype position) const {
        position = std::clamp<qsizetype>(position, 0, text.size());
        if (bytes.empty()) {
            return 0;
        }
        const size_t step = std::min(static_cast<size_t>(position / STEP), bytes.size() - 1);
        qsizetype byte = bytes[step];
        for (qsizetype i = static_cast<qsizetype>(step) * STEP; i < position; ++i) {
            byte += bytesOf(text[i]);
        }
        return byte;
    }
    qsizetype positionOf(qsizetype wanted) const {
        if (bytes.empty()) {
            return 0;
        }
        const auto after = std::upper_bound(bytes.begin(), bytes.end(), wanted);
        const auto step = after == bytes.begin() ? 0 : after - bytes.begin() - 1;
        qsizetype byte = bytes[static_cast<size_t>(step)];
        qsizetype i = step * STEP;
        while (i < text.size() && byte < wanted) {
            byte += bytesOf(text[i++]);
        }
        return i;
    }

private:
    static constexpr qsizetype STEP = 1024;
    /// (a pair of surrogates is 4 bytes, 2 each; a lonely one becomes U+FFFD, 3: never in a text file)
    static int bytesOf(QChar c) { return c.unicode() < 0x80 ? 1 : c.unicode() < 0x800 || c.isSurrogate() ? 2 : 3; }
    QString text;
    std::vector<qsizetype> bytes;
};

class RustTypeset final: public Typeset {
public:
    RustTypeset(const Functions& f, xqt_typst_document* document, std::shared_ptr<const Utf8Places> places,
                fs::path folder):
            f(f), document(document), places(std::move(places)), folder(std::move(folder)) {}
    ~RustTypeset() override { f.documentFree(document); }

    std::optional<SourcePlace> sourceAt(int page, QPointF at) const override {
        xqt_typst_place found{};
        if (page < 0 || !f.placeAt(document, static_cast<uint32_t>(page), at.x(), at.y(), &found)) {
            return std::nullopt;
        }
        if (!found.file) {
            return SourcePlace{{}, places->positionOf(static_cast<qsizetype>(found.offset))};
        }
        SourcePlace out{QString::fromUtf8(found.file), 1};
        f.stringFree(found.file);
        // (the line is what a user can look for)
        QFile file(QString::fromStdString((folder / fs::path(out.file.toStdString())).string()));
        if (file.open(QIODevice::ReadOnly)) {
            out.position += file.read(static_cast<qint64>(found.offset)).count('\n');
        }
        return out;
    }
    std::optional<PagePlace> pageOf(qsizetype position) const override {
        xqt_typst_spot spot{};
        if (!f.spotOf(document, static_cast<uint64_t>(places->byteOf(position)), &spot)) {
            return std::nullopt;
        }
        return PagePlace{static_cast<int>(spot.page), QRectF(spot.x, spot.y, spot.width, spot.height), spot.caret,
                         spot.exact != 0};
    }
    bool exportPdf(std::string& pdf, QString& error) const override {
        size_t size = 0;
        char* message = nullptr;
        uint8_t* data = f.documentPdf(document, 1, &size, &message);
        if (!data) {
            error = message ? QString::fromUtf8(message) : tr("The PDF could not be made.");
            f.stringFree(message);
            return false;
        }
        pdf.assign(reinterpret_cast<const char*>(data), size);
        f.bytesFree(data, size);
        return true;
    }

private:
    const Functions& f;
    xqt_typst_document* document;
    std::shared_ptr<const Utf8Places> places;
    fs::path folder;
};

Status statusOf(int32_t status) {
    switch (status) {
        case XQT_TYPST_OK:
            return Status::Ok;
        case XQT_TYPST_ERRORS:
            return Status::Errors;
        case XQT_TYPST_TIMED_OUT:
            return Status::TimedOut;
        case XQT_TYPST_CANCELLED:
            return Status::Cancelled;
        case XQT_TYPST_OUT_OF_MEMORY:
            return Status::OutOfMemory;
        default:
            return Status::Failed;
    }
}

class RustTypesetter final: public Typesetter {
public:
    RustTypesetter(const Functions& f, xqt_typst_engine* engine): f(f), engine(engine) {}
    ~RustTypesetter() override { f.engineFree(engine); }

    void cancel() override { f.cancel(engine); }

    Result typeset(const Request& request) override {
        const QByteArray text = request.text.toUtf8();
        const std::string path = request.file.string();
        const int offset = QDateTime::currentDateTime().offsetFromUtc() / 60;
        Result out;
        xqt_typst_result* made = f.compile(engine, text.constData(), static_cast<size_t>(text.size()), path.data(),
                                           path.size(), offset, static_cast<uint32_t>(std::max(0, request.limitMs)));
        if (!made) {
            return out;
        }
        out.status = statusOf(made->status);
        out.pdf.assign(reinterpret_cast<const char*>(made->pdf), made->pdf_size);
        const auto places = std::make_shared<const Utf8Places>(request.text);
        for (size_t i = 0; i < made->page_count; ++i) {
            out.pages.push_back({made->pages[i].width, made->pages[i].height, made->pages[i].hash});
        }
        for (size_t i = 0; i < made->diagnostic_count; ++i) {
            const xqt_typst_diagnostic& d = made->diagnostics[i];
            Diagnostic to;
            to.error = d.is_error != 0;
            to.message = QString::fromUtf8(d.message);
            to.hints = QString::fromUtf8(d.hints);
            to.file = d.file ? QString::fromUtf8(d.file) : QString();
            to.line = static_cast<int>(d.line);
            to.column = static_cast<int>(d.column);
            if (!d.file && d.start <= d.end) {
                to.start = places->positionOf(static_cast<qsizetype>(d.start));
                to.end = places->positionOf(static_cast<qsizetype>(d.end));
            }
            out.diagnostics.push_back(std::move(to));
        }
        for (size_t i = 0; i < made->file_count; ++i) {
            out.files.push_back(QString::fromUtf8(made->files[i]));
        }
        for (size_t i = 0; i < made->missing_package_count; ++i) {
            out.missingPackages.push_back(QString::fromUtf8(made->missing_packages[i]));
        }
        if (xqt_typst_document* document = f.takeDocument(made)) {
            out.document = std::make_shared<RustTypeset>(f, document, places, request.file.parent_path());
        }
        f.resultFree(made);
        return out;
    }

private:
    const Functions& f;
    xqt_typst_engine* engine;
};
}  // namespace

quint64 memoryLimit() {
    constexpr quint64 MB = 1024 * 1024;
    quint64 total = 4096 * MB;
#ifdef Q_OS_UNIX
    if (const long pages = sysconf(_SC_PHYS_PAGES), size = sysconf(_SC_PAGE_SIZE); pages > 0 && size > 0) {
        total = static_cast<quint64>(pages) * static_cast<quint64>(size);
    }
#endif
    return std::clamp<quint64>(total / 4, 512 * MB, 2048 * MB);
}

std::unique_ptr<Typesetter> makeRustTypesetter(QString* why) {
    const Functions* f = library(why);
    if (!f) {
        return nullptr;
    }
    if (f->abandoned() >= static_cast<size_t>(MAX_ABANDONED)) {
        if (why) {
            *why = tr(
                    "Several documents did not come to an end and still use the processor. Restart the app to go on.");
        }
        return nullptr;
    }
    xqt_typst_engine* engine = f->engineNew(1, memoryLimit());
    if (!engine) {
        if (why) {
            *why = tr("The Typst compiler could not be started.");
        }
        return nullptr;
    }
    return std::make_unique<RustTypesetter>(*f, engine);
}

}  // namespace xqt::typst
