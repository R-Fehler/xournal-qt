/*
 * xournal-qt: Typst files in the window (qt/docs/features/typst.md), the QML object `app.typst`.
 *
 * It keeps a TypstDocument for each tab with a .typ (`documents`: the window has an editor for each, so that each keeps
 * its undo history), and the worker that makes their pages, one for the window. A file's pages are made the first time
 * its tab is shown.
 *
 * Opening, saving, the autosave and a change by another program are those of every text file (DocumentSession,
 * TextFile, AppTextFiles.cpp). The compiler may be missing: files are then edited as text, and `state` of the document
 * says so.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QAbstractListModel>
#include <QObject>
#include <QTimer>
#include <QQuickTextDocument>
#include <QUrl>
#include <QVariantMap>
#include <map>
#include <memory>
#include <vector>

#include "TypstDocument.h"
#include "WindowContext.h"

namespace xqt {

/// The Typst files of the window's tabs: role "document" (TypstDocument).
class TypstDocuments final: public QAbstractListModel {
    Q_OBJECT
public:
    using QAbstractListModel::QAbstractListModel;
    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    TypstDocument* of(const DocumentSession* session) const;
    TypstDocument* byId(quint64 id) const;
    const std::vector<std::unique_ptr<TypstDocument>>& all() const { return list; }
    void add(std::unique_ptr<TypstDocument> document);
    /// Those whose session is not in `sessions` go.
    void keepOnly(const std::vector<const DocumentSession*>& sessions);

private:
    std::vector<std::unique_ptr<TypstDocument>> list;
};

class TypstControl final: public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject* documents READ documentsObject CONSTANT)
    /// The current tab's Typst file (null: it is something else)
    Q_PROPERTY(QObject* current READ currentObject NOTIFY currentChanged)
    /// The window shows documents for reading only (ViewModes): the source cannot be changed
    Q_PROPERTY(bool locked READ locked WRITE setLocked NOTIFY lockedChanged)
    /// The review copies of the current file's document, the newest first (qt/docs/features/typst.md, "Review
    /// copies"): path, name, made (the time, as text), notes (written on)
    Q_PROPERTY(QVariantList reviews READ reviews NOTIFY reviewsChanged)
    /// Review (qt/docs/features/typst.md, "Review"): the current tab is a review copy, its pages frozen, and its
    /// document's source is open in another tab: `current` is that, the cursor and taps go to the copy's pages
    Q_PROPERTY(bool reviewing READ reviewing NOTIFY currentChanged)
    /// The current tab is a review copy (of a document open or not): the name of its main file ("": it is none), and
    /// when it was made (as text)
    Q_PROPERTY(QString reviewOf READ reviewOf NOTIFY currentChanged)
    Q_PROPERTY(QString reviewMade READ reviewMade NOTIFY currentChanged)
    Q_PROPERTY(QString reviewPath READ reviewPath NOTIFY currentChanged)
    /// The source's editor has the keys (TypstEditor sets it). In review undo goes to the source then, else to the
    /// notes on the frozen pages.
    Q_PROPERTY(bool sourceFocused READ sourceFocused WRITE setSourceFocused NOTIFY undoRedoChanged)

public:
    explicit TypstControl(const WindowContext& window, QObject* parent = nullptr);
    /// Gives up what is being made (it does not wait for it).
    ~TypstControl() override;

    QObject* documentsObject() const { return documents.get(); }
    QObject* currentObject() const { return current(); }
    TypstDocument* current() const;
    bool locked() const { return lockedNow; }
    void setLocked(bool on);
    /// The window's current tab changed (AppController), or its tabs.
    void tabsChanged();

    // --- the editor's keys (typst/SourceEdit.h): one undo step each, and the selection after it as {anchor, caret} ---
    /// "indent", "unindent", "newLine", "comment", "strong", "emphasis", "raw", "formula"
    Q_INVOKABLE QVariantMap edit(QQuickTextDocument* editor, int anchor, int caret, const QString& action) const;
    /// A suggestion (TypstDocument::suggested) in place of the text from `from` to `to`: the selection after it
    Q_INVOKABLE QVariantMap applySuggestion(QQuickTextDocument* editor, int from, int to, const QString& apply) const;
    /// A picture as a figure at the cursor of the current file (copied into its document's folder if it is not there):
    /// the selection after it (its caption), or {} (message says why)
    Q_INVOKABLE QVariantMap insertFigure(QQuickTextDocument* editor, int anchor, int caret, const QUrl& picture);
    /// Pasted pictures (a copied picture, or picture files) as figures; {}: the paste has none (it is pasted as text)
    Q_INVOKABLE QVariantMap pasteFigures(QQuickTextDocument* editor, int anchor, int caret);
    /// Find `query` in the source, from `from` on, or before it. {count, index (from 0, -1: none), anchor, caret}
    Q_INVOKABLE QVariantMap find(QQuickTextDocument* editor, const QString& query, bool caseSensitive, bool wholeWord,
                                 bool regex, int from, bool backward) const;

    /// Where the current document's PDF is suggested to go: next to it ("report.typ" → "report.pdf")
    Q_INVOKABLE QUrl suggestedPdf() const;

    // --- review copies (TypstReviews.h) ---
    QVariantList reviews() const { return reviewList; }
    /// Read them again (their folder may have changed)
    Q_INVOKABLE void refreshReviews();
    /// The pages as they are now as a new review copy: its path, "" (message says why)
    Q_INVOKABLE QString makeReviewCopy();
    /// A copy of a review copy, notes and all, next to the document's main file if that is in the library, else in the
    /// library's folder (or next to the main file without a library): its path, "" (message says why)
    Q_INVOKABLE QString copyReviewToLibrary(const QString& path);
    bool reviewing() const;
    bool sourceFocused() const { return sourceFocusedNow; }
    void setSourceFocused(bool on) {
        if (on != sourceFocusedNow) {
            sourceFocusedNow = on;
            Q_EMIT undoRedoChanged();
        }
    }
    QString reviewOf() const;
    QString reviewMade() const;
    QString reviewPath() const { return QString::fromStdString(currentCopy().string()); }
    /// Review: the newest review copy of the current document (one made now if there is none) in its tab, next to
    /// the source's. False: there are no pages to freeze (message says why).
    Q_INVOKABLE bool enterReview();
    /// Back to the source's tab (opened if it is not: from a copy opened on its own)
    Q_INVOKABLE bool showSource();
    /// The copy is resolved: its tab closes, it and its texts go to the bin; the window is told (resolvedReview) so it
    /// can offer to bring it back (restoreReview)
    Q_INVOKABLE bool resolveReview(const QString& path);
    Q_INVOKABLE bool restoreReview();
    /// Write the current document as a PDF. Said in `message` how it went. Off the UI thread.
    Q_INVOKABLE void exportPdf(const QUrl& target);

    /// Where typesetters come from (tests: a fake, or none); {}: the Rust library. For windows made from now on.
    static void setFactory(typst::Factory factory);
    typst::TypesetQueue& worker() { return *queue; }

Q_SIGNALS:
    void currentChanged();
    void lockedChanged();
    void reviewsChanged();
    void undoRedoChanged();
    /// To tell: `error`: in a dialog, else in passing
    void message(const QString& title, const QString& text, bool error);

    /// Open this file of the document's folder in the window
    void fileRequested(const QString& path);
    /// A review copy was resolved: it goes to the bin (`inBin`; where there is none: it is deleted) in a few seconds,
    /// restoreReview brings it back until then
    void resolvedReview(const QString& name, bool inBin);

private:
    QVariantList reviewList;
    /// The current tab's review copy (empty: it is none), and its document's main file
    fs::path currentCopy(fs::path* main = nullptr) const;
    /// Its frozen pages (being made the first time they are asked for)
    std::shared_ptr<TypstDocument::Frozen> frozenOf(const fs::path& copy, const fs::path& main);
    void linkReview();
    std::map<fs::path, std::shared_ptr<TypstDocument::Frozen>> frozen;
    /// The work that makes frozen pages: its number → the copy
    std::map<quint64, fs::path> freezing;
    std::vector<std::pair<fs::path, fs::path>> resolved;  ///< (the last resolved copy, held aside for an undo)
    fs::path resolvedFolder;
    QTimer releaseTimer;  ///< then it goes to the bin
    void releaseResolved();
    void pageTapped(int page, QPointF at);
    /// The document a file is a part of: one that an open tab's last pages read it for, else one in its folder or
    /// above that includes it (and the one that includes that, ...). Empty: none.
    fs::path mainOf(const fs::path& file) const;
    static QString onOwnLine(const QTextDocument& d, int at, const QString& snippet);
    /// The open file that makes the pages of `d`'s document: the document's own tab, else the first of its files
    TypstDocument* leaderOf(const TypstDocument& d) const;
    void otherFile(const TypstDocument& from, const QString& file, int line, bool open);
    void exportPdf(const QPointer<TypstDocument>& document, const QUrl& target);
    void write(std::shared_ptr<const typst::Typeset> document, const QString& path);

    WindowContext window;
    std::unique_ptr<typst::TypesetQueue> queue;  // (outlives the documents)
    std::unique_ptr<TypstDocuments> documents;
    QPointer<TypstDocument> shown;
    fs::path shownCopy;
    /// Review: the file of the document in the source panel beside the frozen pages (one of its files open in a tab;
    /// empty: its main)
    fs::path reviewedFile;
    /// Between a source's tab and a review copy of it, the place in view goes along (the text that was in the middle of
    /// one is at the same height in the other; where there is no text, the same spot of the same page)
    void carryPlace(DocumentSession* from, DocumentSession* to);
    QPointer<DocumentSession> lastSession;
    bool hopping = false;
    bool sourceFocusedNow = false;  ///< (a tap leads into another file: the window goes there and back)
    bool lockedNow = false;
};

}  // namespace xqt
