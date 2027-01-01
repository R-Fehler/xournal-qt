/*
 * xournal-qt: what git needs of the window (GitControl.h; qt/docs/features/git.md): the library's folder, the open
 * documents saved before it works on their files and shown as they are after it.
 *
 * @license GNU GPLv2 or later
 */
#include <QGuiApplication>
#include <QPointer>

#include "AppController.h"
#include "AppServices.h"
#include "control/settings/Settings.h"
#include "session/AppContext.h"
#include "session/DocumentSession.h"
#include "session/TextFile.h"
#include "shell/LibraryModel.h"
#include "OpenDocuments.h"
#include "shell/TabManager.h"

#ifdef XQT_HAVE_GIT
#include "GitControl.h"
#endif

using namespace xqt;

QObject* AppController::gitObject() const { return gitControl.get(); }

#ifndef XQT_HAVE_GIT
void AppController::makeGitControl() {}
void AppController::saveForGit(const QString&, std::function<void(bool)> then) { then(false); }
#else

namespace {
const char* const NAME = "gitName";  // who makes commits, where git's own settings do not say it
const char* const EMAIL = "gitEmail";
const char* const NEWS = "gitLooksForNews";  // the server is asked what is new when a library opens
}  // namespace

void AppController::makeGitControl() {
    GitControl::Window w;
    w.library = [this] { return library->available() && !library->temporary() ? library->rootPath() : QString(); };
    w.save = [this](const QString& folder, std::function<void(bool)> then) { saveForGit(folder, std::move(then)); };
    w.filesChanged = [this] {
        library->refresh();
        for (AppController* window: appServices->openDocuments().windows()) {
            window->checkTextFiles();
        }
    };
    w.open = [this](const QString& path) { return openPath(path); };
    w.openBeside = [this](const QString& path, const QString& beside) { return compareConflict(path, beside); };
    w.openLibrary = [this](const QString& path) {
        openLibraryAt(path);
        return true;
    };
    w.person = [this] {
        std::string name, email;
        auto& own = context().getSettings()->getCustomElement("xournalQt");
        own.getString(NAME, name);
        own.getString(EMAIL, email);
        return git::Person{QString::fromStdString(name), QString::fromStdString(email)};
    };
    w.keepPerson = [this](const git::Person& person) {
        auto& own = context().getSettings()->getCustomElement("xournalQt");
        own.setString(NAME, person.name.toStdString());
        own.setString(EMAIL, person.email.toStdString());
        context().getSettings()->customSettingsChanged();
    };
    w.looksForNews = [this] {
        bool on = true;
        std::string access;
        auto& own = context().getSettings()->getCustomElement("xournalQt");
        own.getBool(NEWS, on);
        own.getString("networkAccess", access);  // (off: nothing goes out that was not asked for)
        return on && access != "off";
    };
    w.keepLooksForNews = [this](bool on) {
        context().getSettings()->getCustomElement("xournalQt").setBool(NEWS, on);
        context().getSettings()->customSettingsChanged();
    };
    auto control = std::make_unique<GitControl>(std::move(w));
    GitControl* git = control.get();
    gitControl = std::move(control);
    connect(library, &LibraryModel::libraryChanged, git, &GitControl::refresh);
    connect(library, &LibraryModel::filesChanged, git, &GitControl::refresh);
    connect(tabs.get(), &TabManager::savingChanged, git, [this, git] {
        if (!tabs->anySaving()) {
            git->refresh();
        }
    });
    connect(qGuiApp, &QGuiApplication::applicationStateChanged, git, [git](Qt::ApplicationState state) {
        if (state == Qt::ApplicationActive) {
            git->comeBack();
        }
    });
    git->refresh();
}

void AppController::saveForGit(const QString& folder, std::function<void(bool)> then) {
    // All of them, then `then` once
    struct Wait {
        int open = 1;
        bool good = true;
        std::function<void(bool)> then;
        void end(bool ok) {
            good = good && ok;
            if (--open == 0) {
                then(good);
            }
        }
    };
    const auto wait = std::make_shared<Wait>();
    wait->then = std::move(then);
    for (AppController* window: appServices->openDocuments().windows()) {
        for (int i = 0; i < window->tabs->count(); ++i) {
            DocumentSession* s = window->tabs->session(i);
            const fs::path file = s->textFile() && !s->hasFilePath() ? s->textFile()->path() : s->documentFile();
            if (!s->isModified() || !QString::fromStdString(file.string()).startsWith(folder + u'/')) {
                continue;
            }
            ++wait->open;
            if (!window->startSave(SaveWay::Save, {}, [wait](bool ok) { wait->end(ok); }, s)) {
                wait->end(false);  // (a PDF whose notes have no file yet: it stays as it is)
            }
        }
    }
    wait->end(true);
}
#endif
