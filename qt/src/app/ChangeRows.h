/*
 * xournal-qt: what was changed in a source, line by line, for a list (qt/docs/features/text-changes.md; ChangesView.qml,
 * ChangePeek.qml): the lines removed and added with their words marked and in their colours, the lines around them, the
 * others folded. In one column, or old and new beside each other.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QAbstractListModel>
#include <QPointer>
#include <map>
#include <set>
#include <vector>

#include "editor/TextDiff.h"

#include "SourceDocument.h"

class QTextBlock;

namespace xqt {

class ChangeRows: public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(xqt::SourceDocument* document READ document WRITE setDocument NOTIFY asked)
    /// SourceChanges::Base
    Q_PROPERTY(int base READ base WRITE setBase NOTIFY asked)
    /// Old and new beside each other
    Q_PROPERTY(bool beside READ beside WRITE setBeside NOTIFY asked)
    /// Only this change, with nothing around it; -1: all of them. -2: none
    Q_PROPERTY(int only READ only WRITE setOnly NOTIFY asked)
    Q_PROPERTY(int count READ count NOTIFY rowsChanged)

public:
    /// What a row is: a line that is the same, a removed or an added one, both beside each other, or lines not shown
    enum Kind { Same, Removed, Added, Both, Folded };
    Q_ENUM(Kind)
    /// The numbers from 1 (0: none there), the texts as HTML; begins: the first row of its change; folded: how many
    /// lines
    enum Role { KindRole = Qt::UserRole + 1, OldNumberRole, NewNumberRole, OldTextRole, NewTextRole, HunkRole, BeginsRole, FoldedRole };

    explicit ChangeRows(QObject* parent = nullptr);
    ~ChangeRows() override;

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    SourceDocument* document() const { return shown; }
    void setDocument(SourceDocument* document);
    int base() const { return compared; }
    void setBase(int base);
    bool beside() const { return two; }
    void setBeside(bool on);
    int only() const { return single; }
    void setOnly(int hunk);
    int count() const { return static_cast<int>(rows.size()); }

    /// The lines folded in this row are shown.
    Q_INVOKABLE void unfold(int row);
    /// The first row of a change (-1: none), and the change a row is in or the next one after it
    Q_INVOKABLE int rowOf(int hunk) const;
    /// The change that is nearest to a position in the text (-1: none)
    Q_INVOKABLE int hunkNear(int position) const;

Q_SIGNALS:
    void asked();
    void rowsChanged();

private:
    struct Row {
        Kind kind = Same;
        int oldLine = -1, newLine = -1;
        int hunk = -1;
        bool begins = false;
        int folded = 0;
    };
    /// The marked words of a change, by line
    struct Marks {
        std::vector<std::vector<diff::Range>> before, after;
    };
    void build();
    const Marks& marksOf(int hunk) const;
    QString html(const QTextBlock& line, const std::vector<diff::Range>* marks, const char* mark) const;
    QString oldHtml(const Row& row) const;
    QString newHtml(const Row& row) const;

    QPointer<SourceDocument> shown;
    int compared = 0;
    bool two = false;
    int single = -1;
    std::vector<Row> rows;
    std::set<int> unfolded;  ///< (by the new text's line they begin at)
    mutable std::map<int, Marks> words;
};

}  // namespace xqt
