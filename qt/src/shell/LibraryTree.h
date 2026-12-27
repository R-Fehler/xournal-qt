/*
 * xournal-qt: the folder tree of the library's sidebar (qt/docs/features/library.md, "The sidebar"): the library's
 * folders and documents as a flat list with a depth, a folder's content below it while it is unfolded.
 *
 * It lists what the library shows (its "Show" filter, LibraryModel::shown) and reads only the folders that are
 * unfolded, when the library was read again (LibraryModel::filesChanged) and only while it is shown (active). The rows
 * that stay keep their place in the view: only the ones that came or went are told.
 *
 * Two places show one: the library's own sidebar follows the grid (followsGrid: the grid's folder is marked and
 * unfolded), the one beside a document marks the open document (currentFile) and leaves the grid alone.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <set>
#include <vector>

#include <QAbstractListModel>
#include <QPointer>
#include <QTimer>

#include "filesystem.h"

namespace xqt {

class LibraryModel;

class LibraryTreeModel: public QAbstractListModel {  // (not final: QML derives from it)
    Q_OBJECT
    /// The library shown (LibraryModel)
    Q_PROPERTY(QObject* library READ libraryObject WRITE setLibraryObject NOTIFY libraryChanged)
    /// It is shown: else nothing is read
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    /// The grid's folder is the current row, and the folders above it are unfolded
    Q_PROPERTY(bool followsGrid READ followsGrid WRITE setFollowsGrid NOTIFY followsGridChanged)
    /// The open document's file: the current row (not with followsGrid), the folders above it unfolded once
    Q_PROPERTY(QString currentFile READ currentFile WRITE setCurrentFile NOTIFY currentFileChanged)
    /// The current row (-1: not in the tree, or in a folded folder)
    Q_PROPERTY(int currentRow READ currentRow NOTIFY currentRowChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
public:
    enum Roles {
        NameRole = Qt::UserRole + 1,  ///< a folder's name; a document's file name ("Week 01.xopp")
        PathRole,                     ///< the folder, or the document's main file (absolute)
        FolderRole,                   ///< the folder, or the document's folder, relative to the library ("": the top)
        DepthRole,                    ///< 0: at the top of the library
        IsFolderRole,
        ExpandedRole,     ///< a folder: its content is listed below it
        HasChildrenRole,  ///< a folder: there is something in it to list
        CurrentRole,
        KindRole,      ///< a document: DocumentItem::kindName(); a folder: ""
        FileIconRole,  ///< a text or other file: the icon for its type; else ""
    };

    explicit LibraryTreeModel(QObject* parent = nullptr);
    ~LibraryTreeModel() override;

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QObject* libraryObject() const;
    void setLibraryObject(QObject* o);
    bool active() const { return isActive; }
    void setActive(bool on);
    bool followsGrid() const { return follows; }
    void setFollowsGrid(bool on);
    QString currentFile() const { return file; }
    void setCurrentFile(const QString& path);
    int currentRow() const { return current; }
    int count() const { return static_cast<int>(rows.size()); }

    /// Unfold or fold a folder (relative to the library).
    Q_INVOKABLE void setExpanded(const QString& folder, bool on);
    Q_INVOKABLE bool isExpanded(const QString& folder) const { return expanded.count(folder) > 0; }
    /// Unfold the folders above `folder` (relative), so that it is in the list.
    Q_INVOKABLE void reveal(const QString& folder);
    /// The row of a folder or a document's main file (absolute path; -1: not listed)
    Q_INVOKABLE int rowOf(const QString& path) const;
    /// Read the unfolded folders again (also done when the library's files change).
    Q_INVOKABLE void refresh();

Q_SIGNALS:
    void libraryChanged();
    void activeChanged();
    void followsGridChanged();
    void currentFileChanged();
    void currentRowChanged();
    void countChanged();

private:
    struct Row {
        QString name, path, folder, kind, icon;
        int depth = 0;
        bool isFolder = false;
        bool expanded = false;
        bool hasChildren = false;
        bool operator==(const Row& o) const = default;
    };
    void list(const fs::path& dir, const QString& relative, int depth, std::vector<Row>& into) const;
    void setRows(std::vector<Row> next);
    /// The current row anew, with the folders above it unfolded (`unfold`: it is another one than before)
    void followCurrent(bool unfold);
    void unfoldAbove(const QString& folder);
    int findCurrent() const;

    QPointer<LibraryModel> library;
    std::vector<Row> rows;
    std::set<QString> expanded;  ///< folders unfolded (relative; forgotten with the library)
    QString file;
    int current = -1;
    bool isActive = false;
    bool follows = false;
    bool stale = true;  ///< the files changed while it was not shown
};

}  // namespace xqt
