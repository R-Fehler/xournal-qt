/*
 * xournal-qt: what was changed in a text of the source editor (qt/docs/features/text-changes.md): since its file was
 * saved last, since it was opened, and since it was committed (qt/docs/features/git.md). The bars in the margin, the change shown at its place, the ticks at the edge and
 * the list of all changes are made of it (LineGutter, ChangeTicks, ChangeRows; ChangePeek.qml, ChangesView.qml).
 *
 * Found again after each edit: at once in a text of usual length, in a long one a moment later.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantMap>
#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "editor/TextDiff.h"

class QTextDocument;

namespace xqt {

class SourceDocument;

class SourceChanges final: public QObject {
    Q_OBJECT
    /// The text is a file's: there is something to compare it with
    Q_PROPERTY(bool available READ available CONSTANT)
    /// How many places were changed since it was saved, and since it was opened
    Q_PROPERTY(int unsaved READ unsaved NOTIFY changed)
    Q_PROPERTY(int sinceOpened READ sinceOpened NOTIFY changed)
    Q_PROPERTY(int sinceCommitted READ sinceCommitted NOTIFY changed)
    Q_PROPERTY(bool hasCommitted READ hasCommitted NOTIFY changed)
    /// {base, count, added, removed (lines)}: not saved yet; if there is nothing, since the last commit or since it was opened
    Q_PROPERTY(QVariantMap latest READ latest NOTIFY changed)

public:
    /// What the text is compared with
    enum Base { Saved = 0, Opened = 1, Committed = 2 };
    Q_ENUM(Base)

    explicit SourceChanges(SourceDocument& document);
    ~SourceChanges() override;

    /// A place for the margin: lines changed or added, or (count 0) lines removed before `line`.
    struct Mark {
        int line = 0, count = 0;
        bool unsaved = false;
        bool operator==(const Mark&) const = default;
    };
    /// Each line has one at most: what is not saved goes before what was changed since the last commit (a text in none:
    /// since it was opened). Sorted.
    const std::vector<Mark>& marks() const { return places; }
    const std::vector<diff::Hunk>& hunks(Base base) const { return found[base]; }

    bool available() const { return session != nullptr; }
    int unsaved() const { return static_cast<int>(found[Saved].size()); }
    int sinceOpened() const { return static_cast<int>(found[Opened].size()); }
    int sinceCommitted() const { return static_cast<int>(found[Committed].size()); }
    /// The text of the last commit (nothing: it is not in one)
    void setCommitted(std::optional<QString> text);
    bool hasCommitted() const { return committed.has_value(); }
    QVariantMap latest() const;
    Q_INVOKABLE QVariantMap summary(int base) const;

    /// The change on this line (from 0) as {base, hunk}; {}: it is as it was
    Q_INVOKABLE QVariantMap at(int line) const;
    /// The next change after the line of `position` in the text, or the one before it, around the ends: {base, hunk,
    /// position}; {}: none
    Q_INVOKABLE QVariantMap next(int position, bool backward) const;
    /// Where a change begins in the text, and where its last line ends (removed lines: the line before them; -1: they
    /// were at the top)
    Q_INVOKABLE int positionOf(int base, int hunk) const;
    Q_INVOKABLE int endOf(int base, int hunk) const;
    /// What was there before
    Q_INVOKABLE QString oldText(int base, int hunk) const;
    Q_INVOKABLE void copyOldText(int base, int hunk) const;
    /// The text there as it was, or all of it: one step to undo
    Q_INVOKABLE void undo(int base, int hunk);
    Q_INVOKABLE void undoAll(int base);

    /// The text it is compared with, in the colours of its language; made when it is asked for, until letOld.
    const QTextDocument* old(Base base);
    /// The older texts are not shown any more (also before `changed` when the file's text is another one).
    void letOld();

    /// What changed is found now, if that was still to come; and in any case.
    void update();
    void compareNow() { compare(); }

Q_SIGNALS:
    void changed();
    /// old() got its colours.
    void oldColoured();

private:
    void soon();
    void compare();
    std::string baseText(Base base) const;
    bool has(int base, int hunk) const;
    /// What a saved text is compared with in the margin
    Base older() const { return committed ? Committed : Opened; }

    SourceDocument& document;
    class DocumentSession* const session;
    std::array<std::vector<diff::Hunk>, 3> found;
    std::vector<Mark> places;
    std::array<std::unique_ptr<QTextDocument>, 3> olds;
    std::optional<std::string> committed;
    QTimer later;
};

}  // namespace xqt
