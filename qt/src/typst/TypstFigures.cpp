#include "TypstFigures.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMimeData>
#include <QObject>
#include <QSaveFile>
#include <QUrl>

namespace xqt::typst::figures {

namespace {
QString qpath(const fs::path& p) { return QString::fromStdString(p.string()); }

/// "/a/b.png" for folder/a/b.png; nullopt: it is not in the folder
std::optional<QString> nameIn(const fs::path& folder, const fs::path& file) {
    std::error_code ec;
    const fs::path root = fs::weakly_canonical(folder, ec);
    const fs::path real = fs::weakly_canonical(file, ec);
    if (ec) {
        return std::nullopt;
    }
    const fs::path relative = real.lexically_relative(root);
    if (relative.empty() || *relative.begin() == "..") {
        return std::nullopt;
    }
    return u'/' + QString::fromStdString(relative.generic_string());
}

/// `name` in `folder`, or with "-2", "-3"... if it is taken
fs::path freeIn(const fs::path& folder, const QString& name) {
    const QFileInfo info(name);
    const QString stem = info.completeBaseName(), suffix = info.suffix();
    fs::path path = folder / name.toStdString();
    for (int n = 2; fs::exists(path) && n < 10000; ++n) {
        path = folder / QStringLiteral("%1-%2.%3").arg(stem).arg(n).arg(suffix).toStdString();
    }
    return path;
}
}  // namespace

bool isPicture(const QString& name) {
    static const QStringList kinds{"png", "jpg", "jpeg", "gif", "svg", "webp", "pdf"};
    return kinds.contains(QFileInfo(name).suffix().toLower());
}

std::optional<QString> keep(const fs::path& folder, const fs::path& file, QString& error) {
    if (const auto there = nameIn(folder, file)) {
        return there;
    }
    const QString name = QString::fromStdString(file.filename().string());
    QFile from(qpath(file));
    if (!from.open(QIODevice::ReadOnly)) {
        error = QObject::tr("\"%1\" cannot be read.").arg(name);
        return std::nullopt;
    }
    const fs::path figures = folder / "figures";
    QDir().mkpath(qpath(figures));
    const fs::path target = freeIn(figures, name);
    QSaveFile to(qpath(target));
    if (!to.open(QIODevice::WriteOnly)) {
        error = QObject::tr("The picture could not be saved in %1.").arg(qpath(figures));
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
        error = QObject::tr("The picture could not be saved in %1.").arg(qpath(figures));
        return std::nullopt;
    }
    return nameIn(folder, target);
}

std::optional<QString> save(const fs::path& folder, const QImage& image, QString& error, const QDateTime& now) {
    const fs::path figures = folder / "figures";
    if (image.isNull()) {
        error = QObject::tr("The pasted picture is empty.");
        return std::nullopt;
    }
    QDir().mkpath(qpath(figures));
    const fs::path target = freeIn(figures, now.toString(QStringLiteral("'pasted-'yyyy-MM-dd-HHmmss'.png'")));
    QSaveFile file(qpath(target));
    if (!file.open(QIODevice::WriteOnly) || !image.save(&file, "PNG") || !file.commit()) {
        error = QObject::tr("The picture could not be saved in %1.").arg(qpath(figures));
        return std::nullopt;
    }
    return nameIn(folder, target);
}

std::optional<std::vector<QString>> pasted(const fs::path& folder, const QMimeData* mime, QString& error) {
    std::vector<QString> out;
    if (!mime) {
        return out;
    }
    QList<QUrl> files;
    for (const QUrl& url: mime->urls()) {
        if (url.isLocalFile() && isPicture(url.fileName())) {
            files.push_back(url);
        }
    }
    const bool onlyPictureFiles = !files.isEmpty() && files.size() == mime->urls().size();
    // (a browser gives a picture with its address as the text: still a picture)
    const QString text = mime->text().trimmed();
    const bool textIsNoText = text.isEmpty() || (!text.contains(u'\n') && QUrl(text).isValid() &&
                                                 !QUrl(text).scheme().isEmpty());
    if (onlyPictureFiles) {
        for (const QUrl& url: files) {
            const auto name = keep(folder, url.toLocalFile().toStdString(), error);
            if (!name) {
                return std::nullopt;
            }
            out.push_back(*name);
        }
    } else if (mime->hasImage() && textIsNoText) {
        const auto name = save(folder, qvariant_cast<QImage>(mime->imageData()), error);
        if (!name) {
            return std::nullopt;
        }
        out.push_back(*name);
    }
    return out;
}

QString figureOf(const QString& picture) {
    QString label = QFileInfo(picture).completeBaseName().toLower();
    for (QChar& c: label) {
        if (!c.isLetterOrNumber() && c != u'-' && c != u'_') {
            c = u'-';
        }
    }
    QString quoted = picture;
    quoted.replace(u'\\', QStringLiteral("\\\\")).replace(u'"', QStringLiteral("\\\""));
    return QStringLiteral("#figure(\n  image(\"%1\", width: 80%),\n  caption: [${Caption}],\n) <fig:%2>\n")
            .arg(quoted, label.isEmpty() ? QStringLiteral("figure") : label);
}

}  // namespace xqt::typst::figures
