/*
 * xournal-qt: an open Typst file in the window (qt/docs/features/typst.md): its text in the editor and its pages in the
 * canvas, kept together. TypstControl (`app.typst`) has one for each tab with a .typ; the window's editor of that tab
 * works on it.
 *
 * The text belongs to the document (DocumentSession::currentText); the editor's QTextDocument follows it and the other
 * way round. A pause after a change, the text goes to the worker (TypesetQueue); its pages come into the document
 * without a step of its undo history. With an error, the last good pages stay (`stale`).
 *
 * Places are asked of the last good result. What was typed since is taken into account, so a click on a page goes to
 * the right word while the next pages are being made.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QElapsedTimer>
#include <QFileSystemWatcher>
#include <QObject>
#include <QPointer>
#include <QQuickTextDocument>
#include <QRectF>
#include <QTimer>
#include <QVariantList>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <vector>

#include "typst/TypesetQueue.h"

namespace xqt {

class DocumentSession;

namespace typst {
class TypstHighlighter;
}

class TypstDocument final: public QObject {
    Q_OBJECT
    /// The text can be changed (the file can be written, and the window is not read-only)
    Q_PROPERTY(bool editable READ editable NOTIFY editableChanged)
    /// "waiting" (nothing made yet), "ok", "errors" (the pages are those before the error, if any), "stopped" (it took
    /// too long, too much memory, or was stopped by hand; `message` says which) or "missing" (Typst is not available
    /// here: `message` says why)
    Q_PROPERTY(QString state READ state NOTIFY resultChanged)
    Q_PROPERTY(QString message READ message NOTIFY resultChanged)
    /// The pages show an older text, as this one has errors or was stopped
    Q_PROPERTY(bool stale READ stale NOTIFY resultChanged)
    /// There are pages of this document (else an empty one is shown)
    Q_PROPERTY(bool hasPages READ hasPages NOTIFY resultChanged)
    /// It has been working for a while (a sign and a way to stop it are due)
    Q_PROPERTY(bool slow READ slow NOTIFY slowChanged)
    Q_PROPERTY(bool working READ working NOTIFY workingChanged)
    Q_PROPERTY(int errorCount READ errorCount NOTIFY resultChanged)
    Q_PROPERTY(int warningCount READ warningCount NOTIFY resultChanged)
    /// {error, message, hints, file, line, column} each, as the compiler gave them, errors first
    Q_PROPERTY(QVariantList diagnostics READ diagnostics NOTIFY resultChanged)
    /// Where the editor's cursor is on the pages: the page (from 0; -1: nowhere) and the box there, in page points
    Q_PROPERTY(int spotPage READ spotPage NOTIFY spotChanged)
    Q_PROPERTY(QRectF spotRect READ spotRect NOTIFY spotChanged)
    /// ... and from the box's left to the cursor (-1: the box only, the cursor is not in written text)
    Q_PROPERTY(qreal spotCaret READ spotCaret NOTIFY spotChanged)
    /// Packages it imports that are not on this machine (qt/docs/features/typst.md, "Packages"): those of Typst
    /// Universe, which can be downloaded once the user agreed (downloadPackages), and others ("@local/…"), which only
    /// the user can put into `localPackageFolder`
    Q_PROPERTY(QStringList downloadablePackages READ downloadablePackages NOTIFY packageListChanged)
    Q_PROPERTY(QStringList otherPackages READ otherPackages NOTIFY packageListChanged)
    /// "" (nothing to do, or "Not now"), "asking" (the list is shown), "downloading", "failed" (`packagesMessage`)
    Q_PROPERTY(QString packagesState READ packagesState NOTIFY packagesChanged)
    Q_PROPERTY(QString packagesMessage READ packagesMessage NOTIFY packagesChanged)
    /// Downloads done, and of how many, of this round
    Q_PROPERTY(int packagesDone READ packagesDone NOTIFY packagesChanged)
    Q_PROPERTY(int packagesTotal READ packagesTotal NOTIFY packagesChanged)
    Q_PROPERTY(QString localPackageFolder READ localPackageFolder CONSTANT)
    Q_PROPERTY(QString downloadedPackageFolder READ downloadedPackageFolder CONSTANT)
    /// The document this file is a part of (it is included there): its pages are made, with this text in them, and the
    /// places are this file's (qt/docs/features/typst.md, "Included files"). "": it is a document of its own.
    Q_PROPERTY(QString mainName READ mainName NOTIFY mainChanged)

public:
    TypstDocument(DocumentSession& session, typst::TypesetQueue& queue, QObject* parent);
    ~TypstDocument() override;

    DocumentSession* session() const;
    quint64 id() const { return number; }

    bool editable() const;
    QString state() const { return stateName; }
    QString message() const { return stateMessage; }
    bool stale() const { return staleNow; }
    bool hasPages() const { return document != nullptr; }
    bool slow() const { return slowNow; }
    bool working() const { return workingNow; }
    int errorCount() const { return errors; }
    int warningCount() const { return static_cast<int>(found.size()) - errors; }
    QVariantList diagnostics() const;
    int spotPage() const { return spot ? spot->page : -1; }
    QRectF spotRect() const { return spot ? spot->box : QRectF(); }
    qreal spotCaret() const { return spot && spot->exact ? spot->caret : -1; }
    QStringList downloadablePackages() const { return downloadable; }
    QStringList otherPackages() const { return others; }
    QString packagesState() const { return packageState; }
    QString packagesMessage() const { return packageMessage; }
    int packagesDone() const { return packageDone; }
    int packagesTotal() const { return packageTotal; }
    QString mainName() const;
    /// The tab's file (absolute; empty without one), and the one that is compiled: its main, or itself
    fs::path ownFile() const;
    fs::path compiledFile() const { return mainFile.empty() ? ownFile() : mainFile; }
    /// The compiled file's folder: what the names of other files are from
    fs::path folder() const { return compiledFile().parent_path(); }
    /// Compile `main` (absolute, a file whose folder has this one in it) in place of this file; empty: this file.
    void setMain(const fs::path& main);
    /// This file alone again, not as a part of its main
    Q_INVOKABLE void compileAlone();

    // Writing help (qt/docs/features/typst.md, "Writing help"): asked on a thread of its own, about the text as it is
    // now, over the last pages there are. The answers come as signals; an answer to an older question is dropped.
    /// What may be written at `position`: suggested. `asked`: Ctrl+Space (also where nothing was typed)
    Q_INVOKABLE void suggest(int position, bool asked);
    /// No suggestions wanted any more (the answer that is still to come is dropped)
    Q_INVOKABLE void stopSuggesting();
    /// What the thing at `position` is: described
    Q_INVOKABLE void describe(int position);
    /// To where the thing at `position` is defined: in this file the cursor goes there (cursorRequested, selected), in
    /// another the window opens it at its line; nothing: definitionNotFound
    Q_INVOKABLE void goToDefinition(int position);
    /// The text now (perhaps not saved)
    const QString& currentText() const { return text; }
    /// The files of its folder the last compilation read (absolute)
    const std::vector<QString>& readFiles() const { return lastFiles; }
    /// Make the pages again after the usual pause (another file of it changed)
    void soon();
    /// The tab that makes the pages of this document (TypstControl sets it): this one, or another open file of the same
    /// document, whose results this one takes (adopt) instead of making them again
    std::function<TypstDocument*(const TypstDocument& asking)> leaderOf;
    /// A result of `from` (another open file of the same document): its pages, and the places and errors as they are in
    /// this file. False: it cannot be taken (its PDF is gone).
    bool adopt(const typst::TypesetQueue::Done& done);
    /// The last result with pages that was taken (its PDF is the one shown), if any
    const std::optional<typst::TypesetQueue::Done>& lastResult() const { return last; }
    /// From the compiled file's folder ("a/b.typ"); "": it is the compiled file
    QString currentName() const;
    /// The texts of the other files open in the window (TypstControl sets it): they win over the disk
    std::function<std::vector<std::pair<fs::path, QString>>(const TypstDocument& asking)> openTexts;
    /// The text of a file: of its tab if it is open, else of the disk (TypstControl sets it)
    std::function<QString(const fs::path& file)> textOfFile;
    QString localPackageFolder() const;
    QString downloadedPackageFolder() const;
    /// The user agreed: download `downloadablePackages` (one after the other), unpack them, make the pages again. Its
    /// own packages, if they need more, are asked for again.
    Q_INVOKABLE void downloadPackages();
    /// "Not now": the list goes, until another is missing.
    Q_INVOKABLE void dismissPackages();
    /// One of `otherPackages` from a tag of a public Git repository the user named (typst::repositoryArchives); false:
    /// that is no repository's address. The address is kept for the package's next versions.
    Q_INVOKABLE bool downloadFromRepository(const QString& spec, const QString& repository);
    /// Where a package of `otherPackages` came from before ("": nowhere known)
    Q_INVOKABLE QString rememberedRepository(const QString& spec) const;

    /// The editor's document from now on: it gets the text, its colours and marks. nullptr: none.
    Q_INVOKABLE void attach(QQuickTextDocument* editor);
    bool canUndo() const { return editor && editable() && editor->isUndoAvailable(); }
    bool canRedo() const { return editor && editable() && editor->isRedoAvailable(); }
    /// A step of the text; the cursor goes there.
    void undo();
    void redo();
    /// The lines (from 0) with an error (2) or a warning (1), for the line numbers. (`resultChanged`, or an edit)
    QHash<int, int> markedLines() const;
    /// The cursor is here in the text. `follow`: the pages scroll to it if they do not show it (the cursor was put
    /// there; while typing they only do if they showed the place before).
    Q_INVOKABLE void setCursor(int position, bool follow);
    /// Scroll the pages to the cursor's place. False: it is nowhere on them.
    Q_INVOKABLE bool showInPages();
    /// The cursor goes to what stands at a point of a page (cursorRequested), or the window is told that it comes from
    /// another file (placeInOtherFile). False: nothing there.
    Q_INVOKABLE bool goToSource(int page, const QPointF& at);
    /// The cursor goes to error or warning `index` (one in another file: that file is opened there).
    Q_INVOKABLE bool goToDiagnostic(int index);
    /// The cursor goes to the start of a line (from 1).
    void goToLine(int line);
    /// End the work that runs.
    Q_INVOKABLE void stop();
    /// Make the pages now, whether the text changed or not.
    Q_INVOKABLE void refresh();
    /// The first time it is shown: the pages are made.
    void begin();
    /// The window's read-only switch changed.
    void setLocked(bool on);

    /// Review (qt/docs/features/typst.md, "Review"): the window shows a review copy of the document, frozen pages,
    /// in place of the pages now. The cursor's place, a tap on a page and the scrolling to the cursor go to them: made
    /// of the texts the copy was made of (`sources`, by their names from the document's folder, "" its main file),
    /// whose places are found in the texts as they are now (typst::TextMap).
    struct Frozen {
        std::shared_ptr<const typst::Typeset> pages;  ///< (nullptr: still being made)
        std::map<QString, QString> sources;
        QPointer<DocumentSession> session;            ///< the copy's tab
        std::function<bool(int page, const QRectF& box)> visible;
        /// (each file's places, once asked for)
        mutable std::map<QString, std::shared_ptr<const typst::Typeset>> files;
    };
    /// nullptr: the pages now again
    void setFrozen(std::shared_ptr<Frozen> frozen);
    /// Where a point of a page is in the source as it is now: a file of the document (from its folder; "" its main
    /// file) and the position in its text now. Of the frozen pages `frozen`, else of the pages now. (Going between the
    /// two keeps the place in view: TypstControl.)
    std::optional<std::pair<QString, qsizetype>> sourcePlace(const Frozen* frozen, int page, QPointF at) const;
    /// ... and where such a place is on them
    std::optional<typst::PagePlace> pagePlace(const Frozen* frozen, const QString& file, qsizetype position) const;
    bool isFrozen() const { return frozenPages != nullptr; }
    /// ... and the places of its pages are known (till then a tap on them goes by the pages now)
    bool frozenReady() const { return frozenPages && frozenPages->pages; }

    /// A result of the queue for this document.
    void take(const typst::TypesetQueue::Done& done);
    /// The last good result (nullptr: none), and whether it is of the text as it is now.
    std::shared_ptr<const typst::Typeset> result() const { return document; }
    /// The pages of the newest text are still to come.
    bool pending() const { return pause.isActive() || workingNow; }

    /// A box of a page is in what the window shows (TypstControl sets it)
    std::function<bool(int page, const QRectF& box)> placeVisible;

    /// Milliseconds from a change to its pages: the pause after the last key (tests).
    static void setPause(int ms);

Q_SIGNALS:
    void editableChanged();
    void resultChanged();
    void slowChanged();
    void workingChanged();
    void spotChanged();
    void undoRedoChanged();
    void packagesChanged();
    void mainChanged();
    /// The text was changed (the others of the same document make their pages again)
    void edited();
    /// (only when the lists change: what the user typed beside them stays)
    void packageListChanged();
    /// Its pages are there for the first time
    void firstPages();
    /// New pages were shown
    void pagesUpdated();
    /// The editor's cursor is to go there (the position in the text)
    void cursorRequested(int position);
    /// Suggestions for `position` (suggest): they replace the text from `from` to it. Each item: label, apply (`${name}`
    /// marks places to fill in), detail, kind ("function", "label", ...).
    void suggested(int position, int from, const QVariantList& items);
    /// What the thing at `position` is (describe); text "": nothing to say
    void described(int position, const QString& text, bool code);
    /// The selection `start` to `end` in this file (goToDefinition)
    void selectionRequested(int start, int end);
    void definitionNotFound();
    /// It is in a file that this one includes (from its folder; the line from 1, 0: unknown). `open`: go there.
    void placeInOtherFile(const QString& file, int line, bool open);
    /// The newest text has its answer
    void settled();

private:
    void textChanged();
    void ask();
    void show(const typst::TypesetQueue::Done& done);
    void setResult(const QString& state, const QString& message, std::vector<typst::Diagnostic> diagnostics);
    void setWorking(bool on);
    void updateSpot();
    void watch(const std::vector<QString>& files);
    void setMissing(const std::vector<QString>& missing);
    void downloadNext();
    void setPackageState(const QString& state, const QString& message = {});
    /// The place is in what the view shows
    bool visible(const typst::PagePlace& place) const;

    /// A change of the text: `added` characters in place of `removed` ones.
    struct Change {
        quint64 before = 0;  ///< the text asked for last when it was made
        qsizetype at = 0, removed = 0, added = 0;
    };
    /// From the text of the last good pages to the text now, and back.
    qsizetype toNow(qsizetype position) const;
    qsizetype toShown(qsizetype position) const;

    QPointer<DocumentSession> shown;
    QPointer<typst::TypesetQueue> queue;
    std::shared_ptr<Frozen> frozenPages;
    /// Of the frozen pages: those of file `name` (its text then: `old`), or nullptr
    std::shared_ptr<const typst::Typeset> frozenFor(const QString& name, QString* old) const {
        return frozenPages ? frozenFor(*frozenPages, name, old) : nullptr;
    }
    static std::shared_ptr<const typst::Typeset> frozenFor(const Frozen& f, const QString& name, QString* old);
    /// The text now of a file of the document (from its folder; "" its main file)
    QString textNow(const QString& name) const;
    std::optional<typst::PagePlace> frozenSpot() const;
    bool frozenSource(int page, const QPointF& at);
    const quint64 number;
    QPointer<QTextDocument> editor;
    QPointer<typst::TypstHighlighter> highlighter;
    bool following = false;  ///< (the editor takes the session's text, or gives it)
    bool begun = false;
    bool locked = false;
    bool kept = true;  ///< the editor has the text as it is
    QString text;      ///< the text now

    QTimer pause;
    quint64 asked = 0;            ///< the number of the text asked for last
    quint64 answered = 0;         ///< ... and of the last answer
    quint64 shownText = 0;        ///< ... and of the pages
    std::vector<Change> changes;  ///< since the text of the pages
    std::shared_ptr<const typst::Typeset> document;

    QString stateName = QStringLiteral("waiting");
    QString stateMessage;
    bool staleNow = false;
    bool workingNow = false;
    bool slowNow = false;
    QTimer slowTimer;
    std::vector<typst::Diagnostic> found;
    int errors = 0;

    int cursor = 0;
    std::optional<typst::PagePlace> spot;
    QTimer spotTimer;
    QTimer typed;  ///< runs until the event that changed the text is over: the cursor moved with it
    bool followSpot = false;

    QFileSystemWatcher files;
    QTimer filesChanged;
    fs::path mainFile;
    bool alone = false;  ///< compileAlone()
    std::optional<typst::TypesetQueue::Done> last;
    quint64 suggestAsked = 0, describeAsked = 0, definitionAsked = 0;
    /// `work` on a thread of its own, its answer to `deliver` here if `number` is still `counter` then
    template <class Work, class Deliver>
    void help(quint64 TypstDocument::*counter, Work work, Deliver deliver);
    std::vector<QString> lastFiles;
    QStringList downloadable, others;
    QStringList dismissed;  ///< the list that "Not now" was said to
    struct Download {
        QString spec;
        QList<QUrl> urls;    ///< tried in this order
        QString repository;  ///< "": of Typst Universe
    };
    std::vector<Download> downloads;  ///< still to do
    QString packageState, packageMessage;
    int packageDone = 0, packageTotal = 0;
};

}  // namespace xqt
