#include "RustTypesetter.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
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
    RustTypeset(const Functions& f, std::shared_ptr<xqt_typst_document> document,
                std::shared_ptr<const Utf8Places> places, fs::path folder, QString current, QString mainName):
            f(f),
            handle(std::move(document)),
            document(handle.get()),
            places(std::move(places)),
            folder(std::move(folder)),
            current(std::move(current)),
            currentUtf8(this->current.toUtf8()),
            mainName(std::move(mainName)) {}
    std::shared_ptr<const Typeset> forFile(const QString& file, const QString& text) const override {
        return std::make_shared<RustTypeset>(f, handle, std::make_shared<const Utf8Places>(text), folder, file,
                                             mainName);
    }

    Suggestions suggest(const QString& text, qsizetype position, bool asked, int limitMs) const override {
        Suggestions out;
        if (!f.suggest) {
            return out;
        }
        const Utf8Places now(text);
        const QByteArray utf8 = text.toUtf8();
        uint64_t from = 0;
        char* found = f.suggest(document, fileArg(), fileSize(), utf8.constData(), static_cast<size_t>(utf8.size()),
                                static_cast<uint64_t>(now.byteOf(position)), asked ? 1 : 0, limit(limitMs), &from);
        if (!found) {
            return out;
        }
        const QString all = QString::fromUtf8(found);
        f.stringFree(found);
        out.from = now.positionOf(static_cast<qsizetype>(from));
        for (const QString& record: all.split(QChar(0x1e), Qt::SkipEmptyParts)) {
            const QStringList fields = record.split(QChar(0x1f));
            if (fields.size() != 4) {
                continue;
            }
            Suggestion s;
            s.kind = static_cast<Suggestion::Kind>(std::clamp(fields[0].toInt(), 0, static_cast<int>(Suggestion::Symbol)));
            s.label = fields[1];
            s.apply = fields[2];
            s.detail = fields[3];
            out.items.push_back(std::move(s));
        }
        return out;
    }
    std::optional<Description> describe(const QString& text, qsizetype position, int limitMs) const override {
        if (!f.describe) {
            return std::nullopt;
        }
        const Utf8Places now(text);
        const QByteArray utf8 = text.toUtf8();
        int32_t code = 0;
        char* said = f.describe(document, fileArg(), fileSize(), utf8.constData(), static_cast<size_t>(utf8.size()),
                                static_cast<uint64_t>(now.byteOf(position)), limit(limitMs), &code);
        if (!said) {
            return std::nullopt;
        }
        Description d{QString::fromUtf8(said), code != 0};
        f.stringFree(said);
        return d;
    }
    std::optional<Definition> definition(const QString& text, qsizetype position, int limitMs) const override {
        if (!f.definition) {
            return std::nullopt;
        }
        const Utf8Places now(text);
        const QByteArray utf8 = text.toUtf8();
        char* file = nullptr;
        uint64_t start = 0, end = 0;
        if (!f.definition(document, fileArg(), fileSize(), utf8.constData(), static_cast<size_t>(utf8.size()),
                          static_cast<uint64_t>(now.byteOf(position)), limit(limitMs), &file, &start, &end)) {
            return std::nullopt;
        }
        Definition d;
        d.file = file ? QString::fromUtf8(file) : QString();
        if (file) {
            f.stringFree(file);
        }
        if (start != 0 || end != 0) {
            d.startByte = static_cast<qint64>(start);
            d.endByte = static_cast<qint64>(end);
        }
        if (d.file == current && d.startByte >= 0) {
            d.start = now.positionOf(d.startByte);
            d.end = now.positionOf(d.endByte);
        }
        return d;
    }

    std::vector<Landmark> landmarks(int limitMs) const override {
        std::vector<Landmark> out;
        char* found = f.landmarks ? f.landmarks(document, limit(limitMs)) : nullptr;
        if (!found) {
            return out;
        }
        const QString all = QString::fromUtf8(found);
        f.stringFree(found);
        for (const QString& record: all.split(QChar(0x1e), Qt::SkipEmptyParts)) {
            const QStringList fields = record.split(QChar(0x1f));
            if (fields.size() != 8) {
                continue;
            }
            out.push_back({fields[0] == QLatin1String("1"), fields[1], fields[2], fields[3].toInt(),
                           QPointF(fields[4].toDouble(), fields[5].toDouble()), fields[6], fields[7].toLongLong()});
        }
        return out;
    }

    std::optional<SourcePlace> sourceAt(int page, QPointF at) const override {
        xqt_typst_place found{};
        if (page < 0 || !f.placeAt(document, static_cast<uint32_t>(page), at.x(), at.y(), &found)) {
            return std::nullopt;
        }
        const QString file = found.file ? QString::fromUtf8(found.file) : QString();
        f.stringFree(found.file);
        if (file == current) {
            return SourcePlace{{}, places->positionOf(static_cast<qsizetype>(found.offset))};
        }
        SourcePlace out{file.isEmpty() ? mainName : file, 1};
        // (the line is what a user can look for)
        QFile there(QString::fromStdString((folder / fs::path(out.file.toStdString())).string()));
        if (there.open(QIODevice::ReadOnly)) {
            out.position += there.read(static_cast<qint64>(found.offset)).count('\n');
        }
        return out;
    }
    std::optional<PagePlace> pageOf(qsizetype position) const override {
        xqt_typst_spot spot{};
        if (!f.spotOf(document, current.isEmpty() ? nullptr : currentUtf8.constData(),
                      static_cast<size_t>(currentUtf8.size()), static_cast<uint64_t>(places->byteOf(position)),
                      &spot)) {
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
    std::shared_ptr<xqt_typst_document> handle;  ///< (shared by those of the other files)
    xqt_typst_document* document;
    std::shared_ptr<const Utf8Places> places;  ///< of the file asked for
    const char* fileArg() const { return current.isEmpty() ? nullptr : currentUtf8.constData(); }
    size_t fileSize() const { return static_cast<size_t>(currentUtf8.size()); }
    static uint32_t limit(int ms) { return static_cast<uint32_t>(std::max(ms, 1)); }
    fs::path folder;
    QString current;  ///< "": the document itself
    QByteArray currentUtf8;
    QString mainName;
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
        std::vector<std::pair<std::string, QByteArray>> held;  // (alive during the call)
        std::vector<xqt_typst_overlay> overlays;
        held.reserve(request.overlays.size());
        for (const auto& [file, content]: request.overlays) {
            held.emplace_back(file.string(), content.toUtf8());
        }
        for (const auto& [file, content]: held) {
            overlays.push_back({file.data(), file.size(), content.constData(), static_cast<size_t>(content.size())});
        }
        xqt_typst_result* made =
                f.compile(engine, text.constData(), static_cast<size_t>(text.size()), path.data(), path.size(),
                          overlays.data(), overlays.size(), offset, static_cast<uint32_t>(std::max(0, request.limitMs)));
        if (!made) {
            return out;
        }
        out.status = statusOf(made->status);
        out.pdf.assign(reinterpret_cast<const char*>(made->pdf), made->pdf_size);
        const bool own = request.current.isEmpty();
        const auto places = std::make_shared<const Utf8Places>(own ? request.text : request.currentText);
        const QString mainName = QString::fromStdString(request.file.filename().string());
        for (size_t i = 0; i < made->page_count; ++i) {
            out.pages.push_back({made->pages[i].width, made->pages[i].height, made->pages[i].hash});
        }
        for (size_t i = 0; i < made->diagnostic_count; ++i) {
            const xqt_typst_diagnostic& d = made->diagnostics[i];
            Diagnostic to;
            to.error = d.is_error != 0;
            to.message = QString::fromUtf8(d.message);
            to.hints = QString::fromUtf8(d.hints);
            const QString file = d.file ? QString::fromUtf8(d.file) : QString();
            const bool here = file == request.current;  // (in the file asked for)
            to.file = here ? QString() : file.isEmpty() ? mainName : file;
            to.line = static_cast<int>(d.line);
            to.column = static_cast<int>(d.column);
            to.source = file;
            if (d.start <= d.end) {
                to.startByte = static_cast<qint64>(d.start);
                to.endByte = static_cast<qint64>(d.end);
            }
            if (here && d.start <= d.end) {
                to.start = places->positionOf(static_cast<qsizetype>(d.start));
                to.end = places->positionOf(static_cast<qsizetype>(d.end));
            }
            out.diagnostics.push_back(std::move(to));
        }
        for (size_t i = 0; i < made->file_count; ++i) {
            out.files.push_back(QDir::fromNativeSeparators(QString::fromUtf8(made->files[i])));
        }
        for (size_t i = 0; i < made->missing_package_count; ++i) {
            out.missingPackages.push_back(QString::fromUtf8(made->missing_packages[i]));
        }
        if (xqt_typst_document* document = f.takeDocument(made)) {
            const Functions* fs = &f;
            out.document = std::make_shared<RustTypeset>(
                    f, std::shared_ptr<xqt_typst_document>(document, [fs](xqt_typst_document* d) { fs->documentFree(d); }),
                    places, request.file.parent_path(), request.current, mainName);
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
