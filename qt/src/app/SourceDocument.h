/*
 * xournal-qt: a text file in the source editor (SourceEditor.qml, ADR 0010): the text of the editor (its
 * QTextDocument) and of the document (DocumentSession::currentText) kept together, each following the other, with the
 * editor's own undo history. What is particular to a language is in its SourceLanguage; what a kind of file has besides
 * its text (Typst: pages, errors, suggestions) in a subclass.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QQuickTextDocument>
#include <QString>
#include <QStringList>
#include <QTextCursor>
#include <QTextDocument>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <memory>
#include <utility>
#include <vector>

#include "MdEditSet.h"
#include "MdFormat.h"
#include "editor/SourceLanguage.h"

namespace xqt {

class DocumentSession;
class SourceChanges;
class SourceHighlighter;
struct SourceMark;

class SourceDocument: public QObject {
    Q_OBJECT
    Q_MOC_INCLUDE("SourceChanges.h")
    /// The text can be changed (the file can be written, and the window is not read-only)
    Q_PROPERTY(bool editable READ editable NOTIFY editableChanged)
    /// The language's name ("typst", "plain", …)
    Q_PROPERTY(QString language READ language CONSTANT)
    /// What was changed since the file was saved and opened
    Q_PROPERTY(xqt::SourceChanges* changes READ changes CONSTANT)

public:
    SourceDocument(DocumentSession& session, std::unique_ptr<SourceLanguage> language, QObject* parent);
    /// A text of its own, without a document: `begin` gives it, `currentText` has it, `edited` says that it changed.
    SourceDocument(std::unique_ptr<SourceLanguage> language, QObject* parent);
    ~SourceDocument() override;
    /// Another text to write (without a document), its undo history begins here
    Q_INVOKABLE void begin(const QString& text);

    DocumentSession* session() const;
    bool editable() const;
    QString language() const { return speaks->name(); }
    /// The window's read-only switch changed.
    void setLocked(bool on);
    /// What an on-screen keyboard is writing at the cursor and has not put into the text yet
    Q_PROPERTY(QString composing MEMBER composed)
    /// The text now (perhaps not saved)
    const QString& currentText() const { return text; }

    /// The editor's document from now on: it gets the text, its colours and marks. nullptr: none.
    Q_INVOKABLE void attach(QQuickTextDocument* editor);
    bool canUndo() const { return editor && editable() && editor->isUndoAvailable(); }
    bool canRedo() const { return editor && editable() && editor->isRedoAvailable(); }
    /// A step of the text; the cursor goes there.
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    /// The lines (from 0) with an error (2) or a warning (1), for the line numbers. (`marksChanged`, or an edit)
    QHash<int, int> markedLines() const;
    /// The app's own changes of the text beside what is written (the results of cells, qt/docs/features/calc-cells.md; places in
    /// UTF-8): undone together with the last step. The cursor and the selection stay. What was undone cannot be redone after it.
    void changeBeside(const md::EditSet& edits);
    /// A change of a formatting tool, with the selection after it: a step of its own
    void change(const md::format::Edit& edit);
    SourceChanges* changes() const { return difference.get(); }
    /// The editor's text (nullptr: it is not in an editor)
    const QTextDocument* editorText() const { return editor; }
    /// Other lines in place of `count` ones from `line` on (from 0)
    struct Lines {
        int line = 0, count = 0;
        QStringList with;
    };
    /// Lines replaced, in order: one step to undo. The cursor goes to the last of them.
    void replaceLines(const std::vector<Lines>& changes);
    /// The colours of its language for another text
    void colour(QTextDocument& other) const;
    /// The cursor's place in UTF-8
    size_t cursorByte() const;
    /// The cursor goes to the start of a line (from 1).
    virtual void goToLine(int line);

    // --- the editor's keys and buttons: one undo step each, and the selection after it as {anchor, caret} ---
    /// A command of the language (SourceLanguage::run)
    Q_INVOKABLE void setIndent(int spaces);
    Q_INVOKABLE QVariantMap edit(int anchor, int caret, const QString& command);
    /// A sign was typed, or Backspace ("\b"), where the setting for pairs is on: {} if it is typed as it is
    Q_INVOKABLE QVariantMap typed(int anchor, int caret, const QString& sign);
    /// The address on the clipboard on the selected words: they are a link to it. {}: pasted as it is
    Q_INVOKABLE QVariantMap pasteLink(int anchor, int caret);
    /// Home at `position`: where the line's text begins, or the line itself (source::homeOf)
    Q_INVOKABLE int homeOf(int position) const;
    /// "12" or "12:5": the cursor to that line and column (from 1; counted from the end: "-1"). False: no such words
    Q_INVOKABLE bool goToPlace(const QString& place);
    /// The headings and labels, in the text's order: {title, level (0: a label), position}
    Q_INVOKABLE QVariantList outline() const;
    /// Every hit of the last find, as it is now, until clearHits: from and to
    const std::vector<std::pair<int, int>>& hits() const { return found; }
    Q_INVOKABLE void clearHits();
    /// {line, column (from 1), words, characters, of (the selection's: true)}
    Q_INVOKABLE QVariantMap statusOf(int anchor, int caret) const;
    /// A suggestion (suggested) in place of the text from `from` to `to`: the selection after it
    Q_INVOKABLE virtual QVariantMap applySuggestion(int from, int to, const QString& apply);
    /// Find `query`, from `from` on, or before it. {count, index (from 0, -1: none), anchor, caret}
    Q_INVOKABLE QVariantMap find(const QString& query, bool caseSensitive, bool wholeWord, bool regex, int from,
                                 bool backward);

    // --- what a kind of file may know of its text (nothing here) ---
    /// The cursor is here in the text. `follow`: what is shown beside it goes there too.
    Q_INVOKABLE virtual void setCursor(int position, bool follow);
    /// What may be written at `position`: suggested. `asked`: Ctrl+Space (also where nothing was typed)
    Q_INVOKABLE virtual void suggest(int position, bool asked);
    /// No suggestions wanted any more (the answer that is still to come is dropped)
    Q_INVOKABLE virtual void stopSuggesting();
    /// The function whose brackets `position` is in, and its arguments ({}: none; SignatureHint.qml says what is in it)
    Q_INVOKABLE virtual QVariantMap signatureAt(int position) const { (void)position; return {}; }
    /// What the thing at `position` is: described
    Q_INVOKABLE virtual void describe(int position);
    /// To where the thing at `position` is defined: selectionRequested, or nothing: definitionNotFound
    Q_INVOKABLE virtual void goToDefinition(int position);

    /// Where the cursor is (setCursor)
    int cursorPosition() const { return cursor; }
    /// The cursor goes to `position` as a jump (the outline, a line, a definition): Back comes back to where it was.
    Q_INVOKABLE void jumpTo(int position);

Q_SIGNALS:
    void editableChanged();
    /// The text is another one, changed here or elsewhere.
    void edited();
    /// The cursor moved. `follow`: what is shown beside the text goes there too.
    void cursorMoved(bool follow);
    /// The text of one without a document was changed in the editor.
    void written();
    void undoRedoChanged();
    void marksChanged();
    void hitsChanged();
    /// The editor's cursor is to go there (the position in the text)
    void cursorRequested(int position);
    /// A jump in the text (jumpTo) leaves `from` (the window's Back and Forward, qt/docs/features/navigation.md)
    void jumped(int from);
    /// Suggestions for `position` (suggest): they replace the text from `from` to it. Each item: label, apply (`${name}`
    /// marks places to fill in), detail, kind ("function", "label", ...).
    void suggested(int position, int from, const QVariantList& items);
    /// What the thing at `position` is (describe); text "": nothing to say
    void described(int position, const QString& text, bool code);
    /// The selection `start` to `end` in this file (goToDefinition)
    void selectionRequested(int start, int end);
    void definitionNotFound();

protected:
    /// `added` characters in place of `removed` ones at `at`
    struct Difference {
        qsizetype at = 0, removed = 0, added = 0;
    };
    /// The text was changed, in the editor or elsewhere (currentText is the new one).
    virtual void textChanged(const Difference& change);
    /// The editor is there with the text and its colours: its marks may be set.
    virtual void attached() {}
    /// A step was undone or redone, before the cursor goes there.
    virtual void stepped() {}
    /// Marks in the text (the editor's document changes by it, its text does not).
    void setMarks(const std::vector<SourceMark>& marks);
    /// Where mark `index` is now; -1: nowhere
    int positionOfMark(int index) const;

    QPointer<DocumentSession> shown;
    QString text;    ///< the text now
    int cursor = 0;
    QString composed;

private:
    void follow();
    /// The editor's text is `text`, without a step to undo
    void fill();
    /// The text is `now`
    void take(const QString& now);
    void step(bool back);
    /// What is searched for, in the text now
    void findHits();

    struct Search {
        QString query;
        bool caseSensitive = false, wholeWord = false, regex = false;
        bool operator==(const Search&) const = default;
    };
    Search search;
    std::vector<std::pair<int, int>> found;
    QTimer findAgain;

    /// Text of the editor replaced, places in UTF-8 (sorted)
    void replaceIn(QTextCursor& cursor, const md::EditSet& edits) const;
    /// Steps of the editor's history that belong to the one before them (changeBeside): how many it had before and after
    std::vector<std::pair<int, int>> beside;
    int steps = 0;  ///< …it has now
    bool stepping = false;

    std::unique_ptr<SourceLanguage> speaks;
    std::unique_ptr<SourceChanges> difference;
    QPointer<QObject> field;  ///< the text field of `editor`
    QPointer<QTextDocument> editor;
    QPointer<SourceHighlighter> highlighter;
    bool following = false;  ///< (the editor takes the session's text, or gives it)
    bool locked = false;
    const bool own = false;  ///< (a text without a document)
    bool kept = true;  ///< the editor has the text as it is
};

}  // namespace xqt
