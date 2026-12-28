/*
 * xournal-qt: the library's to-do lists (TodoLists.h) as rows to write in: each file's lists with their names, the
 * tasks below them in the order of the file, and a row for a new one at the end of each. Reading and writing go
 * through the file itself, or through its tab where it is open (`Files`), so a change shows at once, not when the
 * library's index has it.
 *
 * Two of them: the To-dos view's (every list of the library, or of the folder shown and those below it) and the one
 * beside a document (`linkedTo`: only the to-dos with a link to it; a new one gets the link).
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <QAbstractListModel>
#include <QPointer>
#include <QTimer>
#include <QVariantList>

#include "filesystem.h"
#include "session/FileIo.h"

#include "TodoLists.h"

namespace xqt {

class LibraryModel;
class LibraryTodosModel;

class TodoListsModel final: public QAbstractListModel {
    Q_OBJECT
    /// To-dos listed (not the other rows)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    /// To-dos in the files read, before the filters
    Q_PROPERTY(int total READ total NOTIFY countChanged)
    /// Shown: it follows the files (else it is not made at all)
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    /// Only to-dos with a link to this document (its main file; "": all)
    Q_PROPERTY(QString linkedTo READ linkedTo WRITE setLinkedTo NOTIFY linkedToChanged)
    /// Beside a document: its done ones, too (`doneCount`: how many there are)
    Q_PROPERTY(bool showDone READ showDone WRITE setShowDone NOTIFY countChanged)
    Q_PROPERTY(int doneCount READ doneCount NOTIFY countChanged)
public:
    enum Roles {
        KindRole = Qt::UserRole + 1,  ///< "file" (a folder's name, where there are several), "list" (its name),
                                      ///< "todo", "add" (a new to-do at the end of the list above), "addList"
        PathRole,                     ///< the lists' file
        TextRole,                     ///< "file": its folder; "list": its name; "todo": as shown (no links at its end,
                                      ///< no due date)
        EditTextRole,                 ///< "todo": what is edited (with the due date)
        RawTextRole,                  ///< "todo": as written
        DoneRole,
        DueRole,       ///< "YYYY-MM-DD" ("": none)
        DueStateRole,  ///< LibraryTodosModel::dueState
        LinksRole,     ///< [{ title, target, here (it leads to `linkedTo`) }] in the order written
        DepthRole,
        ListRole,   ///< the list's number in its file (0: the tasks before the first heading)
        EmptyRole,  ///< "list": no to-do is in it, not even a hidden one (it can be taken away)
    };
    /// How a list's file is read and written: through its tab where it is open
    struct Files {
        /// Its text in a tab; nothing when it is not open
        std::function<std::optional<std::string>(const fs::path&)> openText;
        /// Change it (TodoLists' changeFile, or one undo step in its tab). False: not done, the user was told why.
        std::function<bool(const fs::path&, const todolists::Change&)> change;
    };

    /// `page`: the To-dos view's other list, whose filters apply to the lists, too (nullptr: every open and done one)
    TodoListsModel(LibraryModel* library, const LibraryTodosModel* page, Files files, QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return listedCount; }
    int total() const { return totalCount; }
    bool active() const { return isActive; }
    void setActive(bool on);
    QString linkedTo() const { return document; }
    void setLinkedTo(const QString& path);
    bool showDone() const { return withDone; }
    void setShowDone(bool on);
    int doneCount() const { return doneOnes; }
    /// A to-do as the other list gives its rows (calendar, exports): text, due, done, name (its list's), path, page
    Q_INVOKABLE QVariantMap get(int row) const;
    /// The to-dos listed, so
    QVariantList listed() const;

    /// What names the to-do of a row, and its row now (-1: gone): a menu or a picker keeps the name, the rows may change
    /// below it
    Q_INVOKABLE QVariantMap keyOf(int row) const;
    Q_INVOKABLE int rowOf(const QVariantMap& key) const;
    /// The row of the first "add" (-1: none), to write in it at once
    Q_INVOKABLE int firstAddRow() const;
    /// A new to-do at the end of the list of this "add" row (beside a document: with a link to it)
    Q_INVOKABLE bool add(int row, const QString& text);
    /// A new list at the end of the file of this "addList" row
    Q_INVOKABLE bool addList(int row, const QString& name);
    Q_INVOKABLE bool renameList(int row, const QString& name);
    /// Take an empty list away
    Q_INVOKABLE bool removeList(int row);
    Q_INVOKABLE bool setDone(int row, bool done);
    Q_INVOKABLE bool setText(int row, const QString& text);
    Q_INVOKABLE bool remove(int row);
    /// The to-do of row `from` before the row `to` (a "todo", or an "add": to the end of its list), in the same file
    Q_INVOKABLE bool moveTo(int from, int to);
    /// Whether moveTo can put it there
    Q_INVOKABLE bool canMoveTo(int from, int to) const;
    /// One place up or down (into the list above or below at the ends)
    Q_INVOKABLE bool moveBy(int row, int step);
    /// To the end of the list `list` of its file
    Q_INVOKABLE bool moveToList(int row, int list);
    /// The lists of a row's file: [{ list, name }]
    Q_INVOKABLE QVariantList listsOf(int row) const;
    /// A link to a document at its end
    Q_INVOKABLE bool link(int row, const QString& path);
    Q_INVOKABLE bool unlink(int row, const QString& target);
    /// Read the files again (only what changed)
    Q_INVOKABLE void refresh();

Q_SIGNALS:
    void countChanged();
    void activeChanged();
    void linkedToChanged();
    /// A file was changed from here
    void changed();

private:
    struct Row {
        enum Kind { File, List, Todo, Add, AddList } kind = Todo;
        fs::path file;
        int list = 0;
        QString text;
        todolists::Task task;
        QString due, dueState;
        struct Link {
            QString title, target;
            bool here = false;
            bool operator==(const Link&) const = default;
        };
        std::vector<Link> links;
        bool empty = false;
        /// The same row, maybe with other contents
        bool sameAs(const Row& o) const;
        bool operator==(const Row& o) const;
    };
    struct Read {
        fileio::FileStamp stamp;
        std::string text;
    };
    /// The lists' files shown, the one new to-dos go to among them (`target`)
    std::vector<fs::path> files(fs::path& target) const;
    /// The file a new to-do of the document goes to: of its folder or the nearest one above it, else the library's
    fs::path fileFor(const fs::path& document) const;
    std::string textOf(const fs::path& file);
    /// Where a to-do dragged to the row `to` goes: a list, and the task it comes before (none: the list's end)
    struct Goal {
        int list = 0;
        std::optional<todolists::Id> before;
    };
    std::optional<Goal> goalOf(int from, int to) const;
    /// The place after a to-do in its list, whatever the filters hide there
    std::optional<Goal> after(const Row& row) const;
    const Row* at(int row, Row::Kind kind) const;
    bool change(const fs::path& file, const todolists::Change& change);
    void setRows(std::vector<Row> next);

    QPointer<LibraryModel> library;
    QPointer<const LibraryTodosModel> page;
    Files access;
    std::vector<Row> rows;
    std::map<fs::path, Read> texts;  ///< the files as they were read last (only those shown)
    /// Ticked while the view shows them: they stay where they are until it is opened again (file, text)
    std::set<std::pair<fs::path, QString>> ticked;
    int listedCount = 0;
    int totalCount = 0;
    int doneOnes = 0;
    bool withDone = false;
    bool isActive = false;
    QString document;
    QTimer poll;  ///< (a list written in its tab, or by another program)
};

}  // namespace xqt
