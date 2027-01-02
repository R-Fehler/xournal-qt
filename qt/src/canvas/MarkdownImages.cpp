#include "MarkdownImages.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMimeData>
#include <QObject>
#include <QSaveFile>
#include <QUrl>

#include "session/DocumentImages.h"
#include "session/DocumentSession.h"
#include "session/TextFile.h"
#include "session/Vault.h"

#include "MdCells.h"
#include "MdImages.h"

namespace xqt::MarkdownImages {

namespace {
QString qpath(const fs::path& p) {
    const std::u8string s = p.u8string();
    return QString::fromUtf8(reinterpret_cast<const char*>(s.data()), static_cast<qsizetype>(s.size()));
}
fs::path pathOf(const QString& s) {
    const QByteArray u = s.toUtf8();
    return fs::path(std::u8string(reinterpret_cast<const char8_t*>(u.constData()), static_cast<size_t>(u.size())));
}
bool taken(const fs::path& p) {
    std::error_code ec;
    return fs::exists(p, ec);
}
}  // namespace

namespace {
/// The vault a .md is in.
std::optional<Vault> vaultOf(const DocumentSession& session) {
    return session.textFile() && !session.hasFilePath() ? Vault::of(session.textFile()->path()) : std::nullopt;
}
}  // namespace

std::optional<Place> placeOf(const DocumentSession& session) {
    if (const auto vault = vaultOf(session)) {
        const fs::path& note = session.textFile()->path();
        const fs::path folder = vault->attachmentFolder(note);
        const std::u8string rel = folder.lexically_relative(note.parent_path()).generic_u8string();
        return Place{folder, rel == u8"." ? std::string() : std::string(rel.begin(), rel.end()) + "/"};
    }
    const md::images::Root* root = session.imageRootOf();
    if (!root || root->assetsDir.empty() || root->assetsName.empty()) {
        return std::nullopt;
    }
    return Place{pathOf(QString::fromStdString(root->assetsDir)), root->assetsName + "/"};
}

std::string newName(const fs::path& folder, const std::string& extension, const QDateTime& now) {
    const std::string stem = "image-" + now.toString(QStringLiteral("yyyy-MM-dd-HHmmss")).toStdString();
    std::string name = stem + "." + extension;
    for (int n = 2; taken(folder / pathOf(QString::fromStdString(name))); ++n) {
        name = stem + "-" + std::to_string(n) + "." + extension;
    }
    return name;
}

std::string freeName(const fs::path& folder, const std::string& given) {
    QString name = QFileInfo(QString::fromStdString(given)).fileName();  // (no folders)
    name.replace(QLatin1Char('\\'), QLatin1Char('_'));
    while (name.startsWith(QLatin1Char('.'))) {
        name.remove(0, 1);  // (not hidden)
    }
    if (name.isEmpty()) {
        name = QStringLiteral("image");
    }
    const QFileInfo info(name);
    const QString base = info.completeBaseName();
    const QString suffix = info.suffix().isEmpty() ? QString() : "." + info.suffix();
    QString candidate = name;
    for (int n = 2; taken(folder / pathOf(candidate)); ++n) {
        candidate = QStringLiteral("%1 (%2)%3").arg(base).arg(n).arg(suffix);
    }
    return candidate.toStdString();
}

std::string linkFor(const Place& place, const std::string& name) {
    // The folder is written as an address too ("my notes.assets/" -> "my%20notes.assets/"): a link with blanks or
    // brackets as they are is not a link in Markdown. (linkEncoded keeps the '/'.)
    return DocumentImages::linkEncoded(place.prefix) + DocumentImages::linkEncoded(name);
}

bool isPictureName(const QString& name) {
    static const QStringList kinds = {"png", "jpg", "jpeg", "gif", "webp", "svg", "bmp"};
    return kinds.contains(QFileInfo(name).suffix().toLower());
}

std::string markdownFor(const std::string& link, const std::string& alt) {
    std::string escaped;
    for (const char c: alt) {
        if (c == '[' || c == ']' || c == '\\') {
            escaped += '\\';
        }
        escaped += c;
    }
    return "![" + escaped + "](" + link + ")";
}

std::string markdownIn(const DocumentSession& session, const std::string& link, const std::string& alt) {
    const auto vault = vaultOf(session);
    const std::string rel = md::images::percentDecoded(md::images::relativePath(link));
    if (!vault || vault->markdownLinks() || rel.empty() || md::images::kindOf(link) != md::images::LinkKind::Local) {
        return markdownFor(link, alt);
    }
    const std::string name = vault->linkName((session.textFile()->path().parent_path() / pathOf(QString::fromStdString(rel))).lexically_normal());
    return name.find_first_of("[]|#^") == std::string::npos ? "![[" + name + "]]" : markdownFor(link, alt);
}

std::optional<std::string> savePicture(const DocumentSession& session, const QImage& image, QString& error,
                                       const QDateTime& now) {
    const auto place = placeOf(session);
    if (!place) {
        error = QObject::tr("Pictures can be added once the document is saved.");
        return std::nullopt;
    }
    if (image.isNull()) {
        error = QObject::tr("The clipboard holds no picture that can be read.");
        return std::nullopt;
    }
    QDir().mkpath(qpath(place->folder));
    const std::string name = newName(place->folder, "png", now);
    QSaveFile file(qpath(place->folder / pathOf(QString::fromStdString(name))));
    if (!file.open(QIODevice::WriteOnly) || !image.save(&file, "PNG") || !file.commit()) {
        error = QObject::tr("The picture could not be saved in %1.").arg(qpath(place->folder));
        return std::nullopt;
    }
    md::images::changed();
    return linkFor(*place, name);
}

namespace {
constexpr std::string_view PLOT_MARK = "<!-- xqt:plot ", PLOT_RUN = " ran=", PLOT_CLOSE = " -->";
constexpr size_t SUM = 12;

/// The last line of a plot: its checksum, and what it was made by
struct PlotMark {
    size_t at = 0;
    std::string sum, ran;
};
std::optional<PlotMark> plotMark(std::string_view bytes) {
    const size_t at = bytes.rfind(PLOT_MARK);
    if (at == std::string_view::npos) {
        return std::nullopt;
    }
    std::string_view rest = bytes.substr(at + PLOT_MARK.size());
    PlotMark m{at, std::string(rest.substr(0, SUM)), {}};
    rest.remove_prefix(std::min(rest.size(), SUM));
    if (rest.starts_with(PLOT_RUN)) {
        m.ran = std::string(rest.substr(PLOT_RUN.size(), SUM));
        rest.remove_prefix(std::min(rest.size(), PLOT_RUN.size() + SUM));
    }
    const bool ends = rest.starts_with(PLOT_CLOSE) && rest.substr(PLOT_CLOSE.size()).find_first_not_of(" \t\r\n") == std::string_view::npos;
    return ends ? std::optional(m) : std::nullopt;
}
/// The name of a picture in the document's own folder ("": it is elsewhere)
std::string ownName(const Place& place, const std::string& link) {
    const std::string start = linkFor(place, "");
    if (link.size() <= start.size() || !link.starts_with(start)) {
        return {};
    }
    const std::string name = md::images::percentDecoded(std::string_view(link).substr(start.size()));
    return name.find_first_of("/\\") == std::string::npos ? name : std::string();
}
}  // namespace

std::string plotRun(const DocumentSession& session, const std::string& link) {
    const auto place = placeOf(session);
    const std::string name = place ? ownName(*place, link) : std::string();
    if (name.empty()) {
        return {};
    }
    QFile file(qpath(place->folder / pathOf(QString::fromStdString(name))));
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    file.seek(std::max<qint64>(0, file.size() - 256));
    const auto mark = plotMark(file.read(256).toStdString());
    return mark ? mark->ran : std::string();
}

std::optional<std::string> savePlot(const DocumentSession& session, const std::string& svg, const std::string& ranAs, const std::string& old,
                                    QString& error) {
    const auto place = placeOf(session);
    if (!place) {
        error = QObject::tr("Pictures can be added once the document is saved.");
        return std::nullopt;
    }
    const auto isOwn = [&](const std::string& bytes) {
        const auto mark = plotMark(bytes);
        return mark && mark->sum == md::cells::checksum(std::string_view(bytes).substr(0, mark->at));
    };
    const auto pathFor = [&](const std::string& name) { return qpath(place->folder / pathOf(QString::fromStdString(name))); };
    std::string name;
    if (const std::string known = ownName(*place, old); !known.empty()) {
        QFile file(pathFor(known));
        const bool here = !QFileInfo(file.fileName()).isSymLink();
        if (here && file.size() < 16 * 1024 * 1024 && file.open(QIODevice::ReadOnly) && isOwn(file.readAll().toStdString())) {
            name = known;
        }
    }
    QDir().mkpath(qpath(place->folder));
    if (name.empty()) {
        name = "plot.svg";
        for (int n = 2; taken(place->folder / name); ++n) {
            name = "plot-" + std::to_string(n) + ".svg";
        }
    }
    const std::string all = svg + std::string(PLOT_MARK) + md::cells::checksum(svg) + (ranAs.empty() ? "" : std::string(PLOT_RUN) + ranAs) + std::string(PLOT_CLOSE) + "\n";
    QSaveFile file(pathFor(name));
    if (!file.open(QIODevice::WriteOnly) || file.write(all.data(), static_cast<qint64>(all.size())) < 0 || !file.commit()) {
        error = QObject::tr("The picture could not be saved in %1.").arg(qpath(place->folder));
        return std::nullopt;
    }
    md::images::changed();
    return linkFor(*place, name);
}

std::optional<std::string> addPictureFile(const DocumentSession& session, const QString& source, const QString& name,
                                          QString& error) {
    const auto place = placeOf(session);
    if (!place) {
        error = QObject::tr("Pictures can be added once the document is saved.");
        return std::nullopt;
    }
    // A file of the folder already: linked as it is
    const QFileInfo in(source);
    if (in.exists() && QFileInfo(in.absolutePath()) == QFileInfo(qpath(place->folder))) {
        return linkFor(*place, in.fileName().toStdString());
    }
    QFile from(source);
    if (!from.open(QIODevice::ReadOnly)) {
        error = QObject::tr("\"%1\" cannot be read.").arg(name);
        return std::nullopt;
    }
    QDir().mkpath(qpath(place->folder));
    const std::string target = freeName(place->folder, name.toStdString());
    QSaveFile to(qpath(place->folder / pathOf(QString::fromStdString(target))));
    if (!to.open(QIODevice::WriteOnly)) {
        error = QObject::tr("The picture could not be saved in %1.").arg(qpath(place->folder));
        return std::nullopt;
    }
    while (!from.atEnd()) {
        const QByteArray chunk = from.read(1 << 20);
        if (chunk.isEmpty() || to.write(chunk) != chunk.size()) {
            to.cancelWriting();
            error = QObject::tr("\"%1\" could not be copied.").arg(name);
            return std::nullopt;
        }
    }
    if (!to.commit()) {
        error = QObject::tr("The picture could not be saved in %1.").arg(qpath(place->folder));
        return std::nullopt;
    }
    md::images::changed();
    return linkFor(*place, target);
}

std::optional<std::string> pastedPictures(const DocumentSession& session, const QMimeData* mime, QString& error) {
    if (!mime) {
        return std::nullopt;
    }
    // Copied picture files (a file manager's copy)
    QList<QUrl> files;
    for (const QUrl& url: mime->urls()) {
        if (url.isLocalFile() && isPictureName(url.fileName())) {
            files.push_back(url);
        }
    }
    const bool onlyPictureFiles = !files.isEmpty() && files.size() == mime->urls().size();
    const QString text = mime->text().trimmed();
    const bool textIsNoText = text.isEmpty() || (!text.contains(QLatin1Char('\n')) && QUrl(text).isValid() &&
                                                 !QUrl(text).scheme().isEmpty());
    if (!onlyPictureFiles && !(mime->hasImage() && textIsNoText)) {
        return std::nullopt;
    }
    if (!placeOf(session)) {
        return std::nullopt;  // (nowhere to keep them: the text, if any, as before)
    }
    std::string out;
    if (onlyPictureFiles) {
        for (const QUrl& url: files) {
            const auto link = addPictureFile(session, url.toLocalFile(), url.fileName(), error);
            if (!link) {
                return std::string();
            }
            out += (out.empty() ? "" : "\n\n") + markdownIn(session, *link, QFileInfo(url.fileName()).completeBaseName().toStdString());
        }
        return out;
    }
    const auto link = savePicture(session, qvariant_cast<QImage>(mime->imageData()), error);
    if (!link) {
        return std::string();
    }
    return markdownIn(session, *link);
}

}  // namespace xqt::MarkdownImages
