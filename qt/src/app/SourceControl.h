/*
 * xournal-qt: the texts of a window that are written as their source (qt/docs/features/source-editor.md; Typst's are
 * TypstControl's): `app.sources`. A .txt or another text file always is; a .md while its source is shown. The session
 * keeps the text then (DocumentSession::keepsSource), and its pages follow it: a moment after typing while they may be
 * seen, and before they are printed or read (layPages).
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QAbstractListModel>
#include <QObject>
#include <QTimer>
#include <memory>
#include <vector>

#include "MarkdownSource.h"
#include "WindowContext.h"

class GroupUndoAction;

namespace xqt {

class MarkdownSession;

/// A text beside its pages: its document in the editor, and the pages that follow it.
class TextSource final: public QObject {
    Q_OBJECT
public:
    TextSource(DocumentSession& session, std::unique_ptr<SourceDocument> document);
    ~TextSource() override;

    /// Nothing of the session is used any more after this, whose pages are as the text (it closes, or its text is
    /// written on the pages again).
    void end();
    /// The pages are as the text now.
    void layPages();
    DocumentSession* session() const { return shown; }
    SourceDocument* document() const { return source.get(); }

Q_SIGNALS:
    /// The pages took the text.
    void pagesLaid();

private:
    void write();
    void finish();

    DocumentSession* shown;
    std::unique_ptr<SourceDocument> source;
    std::unique_ptr<GroupUndoAction> steps;  ///< (a plain text's pages: no steps to undo of their own)
    std::unique_ptr<MarkdownSession> pages;
    QTimer soon;
};

/// The texts beside their pages of the window, for the editors (a Repeater: each keeps its editor). Role "document".
class SourceDocuments final: public QAbstractListModel {
    Q_OBJECT
public:
    using QAbstractListModel::QAbstractListModel;
    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    TextSource* of(const DocumentSession* session) const;
    const std::vector<std::unique_ptr<TextSource>>& all() const { return list; }
    TextSource* add(std::unique_ptr<TextSource> source);
    /// Those whose session is not in `sessions` go.
    void keepOnly(const std::vector<const DocumentSession*>& sessions);

private:
    std::vector<std::unique_ptr<TextSource>> list;
};

class SourceControl final: public QObject {
    Q_OBJECT
    /// The Markdown of a page or a box, written beside it (MarkdownPanel.qml)
    Q_PROPERTY(xqt::MarkdownSource* beside READ besideSource CONSTANT)
    /// The files written as their source, and the current tab's (null: it is something else)
    Q_PROPERTY(QObject* documents READ documentsObject CONSTANT)
    Q_PROPERTY(QObject* current READ currentObject NOTIFY currentChanged)

public:
    explicit SourceControl(const WindowContext& window, QObject* parent = nullptr);
    ~SourceControl() override;

    MarkdownSource* besideSource() { return &beside; }
    QObject* documentsObject() { return &documents; }
    QObject* currentObject() const { return current(); }
    SourceDocument* current() const;

    /// The tabs changed, or the current one, or what its text is written in.
    void tabsChanged();
    /// The window shows documents for reading only
    void setLocked(bool on);
    /// The current .md: its source beside the pages, or its text on them again. The cursor stays in its place.
    void setBeside(bool on);
    /// The pages of the current text are as its text now (to be printed, exported, read).
    Q_INVOKABLE void layPages();
    /// A text field that is only read keeps no keys from the window's shortcuts but copying, selecting all and those its
    /// function takesKey(key, modifiers) says. (Qt 6.8 takes all of them then, and never asks Keys.onShortcutOverride.)
    Q_INVOKABLE void leaveKeysToWindow(QObject* textField);
    void layPages(const DocumentSession& session);
    /// The text of this session written as its source (nullptr: none).
    SourceDocument* of(const DocumentSession* session) const;

Q_SIGNALS:
    void currentChanged();
    void undoRedoChanged();
    /// A jump in one of the texts (SourceDocument::jumped)
    void jumped(xqt::SourceDocument* document, int from);

private:
    void add(DocumentSession& session);
    /// The current source's cursor in view on the pages
    void showPlace();
    void pageTapped(int page, QPointF at);

    WindowContext window;
    MarkdownSource beside;
    SourceDocuments documents;
    QPointer<SourceDocument> shown;
    QTimer placeSoon;
    bool lockedNow = false;
};

}  // namespace xqt
