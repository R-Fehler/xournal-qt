/*
 * xournal-qt: the quick switcher's list (qt/docs/features/library.md, "Going to a document or a library"): the open
 * documents, the recent ones, every document of every library and the libraries, filtered by what is typed (by name and
 * by folder).
 *
 * The caller fills it (AppQuickSwitch.cpp): the open documents, the recent ones and the libraries each time it opens;
 * the documents of the libraries come from the disk in the background (scan() on a worker, setDocuments() on the UI
 * thread). What was found stays here for the next time, at most MAX_DOCUMENTS of them, and is read anew behind it.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <atomic>
#include <vector>

#include <QAbstractListModel>
#include <QString>

#include "filesystem.h"

namespace xqt {

class QuickSwitchModel final: public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY queryChanged)
    /// The libraries' folders are being read
    Q_PROPERTY(bool reading READ reading NOTIFY readingChanged)
public:
    enum Group { Open, Recent, Documents, Libraries };  ///< (in the order they are listed)
    enum Roles {
        GroupRole = Qt::UserRole + 1,  ///< "open", "recent", "document", "library"
        NameRole,
        PlaceRole,  ///< the library and the folder it is in ("" for none); a library: where it is
        PathRole,
        KindRole,      ///< DocumentItem::kindName ("" if it is not known), of a library "library" or "folder" (elsewhere)
        ModifiedRole,  ///< an open document with changes that are not saved
    };
    struct Entry {
        Group group = Open;
        QString name;
        QString place;
        QString path;
        QString kind;
        int tab = -1;  ///< of an open document
        bool modified = false;
    };
    /// A library to read
    struct Source {
        fs::path root;
        QString name;
        unsigned include = 0;  ///< DocumentFiles::Include
    };
    /// The most documents kept, over all libraries
    static constexpr size_t MAX_DOCUMENTS = 50000;
    /// The most rows of one group shown (more are there: one types on)
    static constexpr int MAX_SHOWN = 100;
    /// Of the recent ones while nothing is typed
    static constexpr int RECENT_AT_FIRST = 8;

    explicit QuickSwitchModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    int count() const { return static_cast<int>(rows.size()); }
    const Entry* at(int row) const;
    /// The row of a file or library shown (-1: none): the choice stays on it when more documents come
    Q_INVOKABLE int rowOf(const QString& path) const;
    Q_INVOKABLE QString pathAt(int row) const;
    Q_INVOKABLE bool isLibrary(int row) const { return at(row) && at(row)->group == Libraries; }

    const QString& query() const { return text; }
    void setQuery(const QString& q);
    /// Read as the fuzzy search's expression (FuzzyQuery.h), as in the library's search
    void setFuzzy(bool on);

    /// The open documents, the recent ones and the libraries (one that is open or recent is listed once)
    void setEntries(std::vector<Entry> list);
    void setDocuments(std::vector<Entry> list);
    bool reading() const { return isReading; }
    void setReading(bool on);

    /// The documents of these libraries (any thread; `stop`: give up)
    static std::vector<Entry> scan(const std::vector<Source>& libraries, const std::atomic<bool>& stop);

Q_SIGNALS:
    void countChanged();
    void queryChanged();
    void readingChanged();

private:
    /// An entry with what is searched, prepared once
    struct Listed {
        Entry entry;
        QString name;   ///< folded
        QString whole;  ///< the place and the name, folded
        bool twice = false;  ///< (a document that is listed above as open or recent)
    };
    static Listed listed(Entry e);
    void markTwice();
    void filter();
    /// How well it matches (smaller: better; -1: not)
    int rank(const Listed& l, const QStringList& words) const;

    std::vector<Listed> entries;    ///< open, recent, libraries
    std::vector<Listed> documents;  ///< of the libraries, in the order they were found
    std::vector<const Listed*> rows;
    QString text;
    bool fuzzy = false;
    bool isReading = false;
};

}  // namespace xqt
