/*
 * xournal-qt: pictures of Markdown texts opened in another program (qt/docs/features/md-images.md, "The menu of a
 * picture"), and those from the web ("Web images"). A picture at an https://
 * address is never fetched unasked: its "Load image" asks the window (webImageRequested), which shows the whole
 * address, and loadWebImage() fetches it through NetFetch (opt-in: `networkAccess`) into the app cache only. The texts
 * that show it are laid out again.
 *
 * @license GNU GPLv2 or later
 */
#include <algorithm>
#include <mutex>

#include <QFileInfo>
#include <QImage>
#include <QPointer>
#include <QTimer>
#include <QUrl>

#include "control/settings/Settings.h"
#include "model/Document.h"
#include "model/Layer.h"
#include "model/Text.h"
#include "session/FileIo.h"
#include "model/XojPage.h"

#include "AppController.h"
#include "AppServices.h"
#include "MdBox.h"
#include "MdImages.h"
#include "session/AppContext.h"
#include "session/DocumentImages.h"
#include "session/DocumentSession.h"
#include "session/TextFile.h"
#include "session/Vault.h"
#include "shell/SystemApps.h"
#include "shell/NetFetch.h"
#include "shell/TabManager.h"

using namespace xqt;

namespace {
/// Settings `networkAccess`: "ask" (not decided yet), "on", "off" (as Citations reads it)
QString networkAccessOf(Settings& settings) {
    std::string v;
    settings.getCustomElement("xournalQt").getString("networkAccess", v);
    return v == "on" || v == "off" ? QString::fromStdString(v) : QStringLiteral("ask");
}
}  // namespace

bool AppController::loadWebImage(const QString& address) {
    const QUrl url(address);
    if (!url.isValid() || (url.scheme() != QLatin1String("https") && url.scheme() != QLatin1String("http"))) {
        return false;
    }
    const std::string cache = md::images::webCachePath(address.toStdString());
    if (cache.empty()) {
        return false;
    }
    Settings& settings = *context().getSettings();
    if (networkAccessOf(settings) == QLatin1String("off")) {
        Q_EMIT message(tr("Load image"),
                       tr("Connecting to the web is turned off (Settings → Documents → Web and citations)."), true);
        return false;
    }
    // (the window showed the address and the user chose "Load": that is the opt-in when it was not decided yet)
    if (networkAccessOf(settings) == QLatin1String("ask")) {
        settings.getCustomElement("xournalQt").setString("networkAccess", "on");
        settings.customSettingsChanged();
    }
    QPointer<AppController> self(this);
    Q_EMIT pageActionDone(tr("Loading the picture from %1…").arg(url.host()), false);
    NetFetch::instance().get(url, 20000, 40 * 1024 * 1024, [self, address, cache](const NetFetch::Reply& reply) {
        if (!self) {
            return;
        }
        if (!reply.error.isEmpty() || reply.status != 200) {
            Q_EMIT self->message(tr("Load image"),
                                 tr("The picture could not be loaded: %1")
                                         .arg(reply.error.isEmpty() ? QString::number(reply.status) : reply.error),
                                 true);
            return;
        }
        if (QImage::fromData(reply.body).isNull() && !reply.body.trimmed().startsWith("<svg") &&
            !reply.body.contains("<svg")) {
            Q_EMIT self->message(tr("Load image"), tr("What that address gave is no picture."), true);
            return;
        }
        if (!fileio::writeFileAtomically(QString::fromStdString(cache), reply.body, fileio::Sync::None)) {  // (a cache)
            Q_EMIT self->message(tr("Load image"), tr("The picture could not be kept in the app's cache."), true);
            return;
        }
        md::images::changed();
        self->relayoutPictures(address.toStdString());
        Q_EMIT self->pageActionDone(tr("Picture loaded"), false);
    });
    return true;
}

bool AppController::openPicture(const QString& file, const QString& link) {
    if (!openWithSystemApp(file)) {
        return false;
    }
    if (!pictureWatcher) {
        pictureWatcher = std::make_unique<QFileSystemWatcher>();
        connect(pictureWatcher.get(), &QFileSystemWatcher::fileChanged, this, [this](const QString& changed) {
            // (a program may write it in several steps, or as a new file under the old name: looked at once it is done,
            // and watched again)
            QTimer::singleShot(300, this, [this, changed] {
                const auto it = std::find_if(openedPictures.begin(), openedPictures.end(),
                                             [&](const auto& p) { return p.first == changed; });
                if (it == openedPictures.end() || !QFileInfo::exists(changed)) {
                    return;
                }
                if (!pictureWatcher->files().contains(changed)) {
                    pictureWatcher->addPath(changed);
                }
                md::images::changed();
                relayoutPictures(it->second.toStdString());
                for (DocumentSession* s: appServices->openDocuments().all()) {
                    if (const md::images::Root* root = s->imageRootOf();
                        root && !root->assetsDir.empty() &&
                        changed.startsWith(QString::fromStdString(root->assetsDir) + QLatin1Char('/'))) {
                        s->setUnsaved();  // (nothing for a .md: its pictures are files next to it)
                    }
                }
            });
        });
    }
    std::erase_if(openedPictures, [&](const auto& p) { return p.first == file; });
    openedPictures.emplace_back(file, link);
    if (openedPictures.size() > WATCHED_PICTURES) {
        pictureWatcher->removePath(openedPictures.front().first);
        openedPictures.erase(openedPictures.begin());
    }
    if (!pictureWatcher->files().contains(file)) {
        pictureWatcher->addPath(file);
    }
    return true;
}

void AppController::relayoutPictures(const std::string& link) {
    relayoutTexts([&](const std::string& text) { return text.find(link) != std::string::npos; });
}

void AppController::relayoutTexts(const std::function<bool(const std::string&)>& shows) {
    for (DocumentSession* s: appServices->openDocuments().all()) {
        Document* doc = s->getDocument();
        if (!doc) {
            continue;
        }
        for (size_t p = 0; p < doc->getPageCount(); ++p) {
            const PageRef page = doc->getPage(p);
            bool changed = false;
            {
                std::unique_lock lock(*doc);
                for (Text* text: md::boxesOf(*page)) {  // (the Markdown layer's and the sticky notes' texts)
                    if (shows(text->getText())) {
                        text->setText(text->getText());  // (its size again)
                        changed = true;
                    }
                }
            }
            if (changed) {
                page->firePageChanged();
                s->firePageChanged(p);
            }
        }
    }
}

// --- Remove unused images (qt/docs/features/md-images.md, "Clean-up") -----------------------------------------------------------

QStringList AppController::unusedMarkdownImages() const {
    const DocumentSession* s = session();
    if (!s || !s->textFile() || s->hasFilePath() || s->textFile()->kind() != TextFile::Kind::Markdown) {
        return {};
    }
    const fs::path md = s->textFile()->path();
    if (Vault::of(md)) {
        return {};  // (any note of an Obsidian vault may show them, by their names)
    }
    const fs::path folder = DocumentImages::assetsFolder(md);
    QStringList out;
    for (const fs::path& f: DocumentImages::unusedPictures(md, s->currentText())) {
        const std::u8string rel = fs::relative(f, folder).generic_u8string();
        out.push_back(QString::fromUtf8(reinterpret_cast<const char*>(rel.data()), static_cast<qsizetype>(rel.size())));
    }
    return out;
}

int AppController::trashMarkdownImages(const QStringList& files) {
    const QStringList unused = unusedMarkdownImages();  // (only those: never a picture the text links to)
    if (unused.isEmpty()) {
        return 0;
    }
    const fs::path folder = DocumentImages::assetsFolder(session()->textFile()->path());
    int moved = 0;
    for (const QString& f: files) {
        if (!unused.contains(f)) {
            continue;
        }
        const QByteArray u = f.toUtf8();
        const fs::path file = folder / fs::path(std::u8string(u.begin(), u.end()));
        if (SystemApps::instance().moveToTrash(QString::fromStdString(file.string()))) {
            ++moved;
        } else {
            Q_EMIT message(tr("Remove unused images"), tr("\"%1\" could not be moved to the trash.").arg(f), true);
        }
    }
    if (moved > 0) {
        md::images::changed();
        Q_EMIT pageActionDone(tr("%n unused image(s) moved to the trash", nullptr, moved), false);
    }
    return moved;
}
