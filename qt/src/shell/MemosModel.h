/*
 * xournal-qt: the audio memos of the library (qt/docs/features/audio.md, "Memos"): recordings that belong to no page.
 * They are the .ogg files of the folders `Memos/`, at the top of the library or in any folder, named by the time they
 * were started ("2026-12-27 15.40.ogg"). A short text and links to documents are in a Markdown file of the same name
 * beside it, made when the first of them is written.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <map>
#include <vector>

#include <QAbstractListModel>
#include <QDateTime>
#include <QPointer>
#include <QTimer>
#include <QVariantList>

#include "filesystem.h"
#include "session/FileIo.h"

#include "TodoListsModel.h"

namespace xqt {

class LibraryModel;

class MemosModel final: public QAbstractListModel {
    Q_OBJECT
    /// Memos listed (not the folders' rows)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    /// Shown: it follows the files
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    /// Only those of the library's current folder and the folders below it (at the top: all)
    Q_PROPERTY(bool folderOnly READ folderOnly WRITE setFolderOnly NOTIFY folderOnlyChanged)
    /// The memo being recorded: not listed before it is done
    Q_PROPERTY(QString recordingFile READ recordingFile WRITE setRecordingFile NOTIFY recordingFileChanged)
public:
    static constexpr const char* FOLDER = "Memos";

    enum Roles {
        KindRole = Qt::UserRole + 1,  ///< "folder" (its name, where there are several) or "memo"
        PathRole,
        NameRole,  ///< the file's name without its extension; "folder": the folder
        WhenRole,  ///< when it was recorded (from its name, else the file's time)
        DurationRole,
        NoteRole,   ///< its text, without the links
        LinksRole,  ///< [{ title, target }]
        NotePathRole,  ///< the Markdown file beside it (also while it is not there)
    };
    /// `files`: how the Markdown file beside a memo is read and written (through its tab where it is open)
    MemosModel(LibraryModel* library, TodoListsModel::Files files, QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return memos; }
    bool active() const { return isActive; }
    void setActive(bool on);
    bool folderOnly() const { return onlyFolder; }
    void setFolderOnly(bool on);
    QString recordingFile() const { return recording; }
    void setRecordingFile(const QString& path);

    /// The file for a memo started now: in the current folder's Memos ("": no library). `root`: at the top of the
    /// library, whatever folder is shown.
    Q_INVOKABLE QString newFile(bool root = false) const;
    static fs::path newFileIn(const fs::path& folder, const QDateTime& when);
    static fs::path noteOf(const fs::path& memo);

    /// The row of this memo now (-1: gone); a menu or a dialog keeps the path, the rows may change below it
    Q_INVOKABLE int rowOf(const QString& path) const;
    /// The memo and its Markdown file get another name
    Q_INVOKABLE bool rename(int row, const QString& name);
    /// Its text ("": none); the links stay
    Q_INVOKABLE bool setNote(int row, const QString& text);
    Q_INVOKABLE bool link(int row, const QString& path);
    Q_INVOKABLE bool unlink(int row, const QString& target);
    /// To the trash, with its Markdown file
    Q_INVOKABLE bool remove(int row);
    Q_INVOKABLE void refresh();

Q_SIGNALS:
    void countChanged();
    void activeChanged();
    void folderOnlyChanged();
    void recordingFileChanged();

private:
    struct Row {
        bool folder = false;
        fs::path file;
        QString name;
        QDateTime when;
        qint64 durationMs = 0;
        QString note;
        std::vector<todolists::TaskLink> links;
        bool operator==(const Row& o) const;
    };
    /// What was read of a file, as long as it is the same
    struct Known {
        fileio::FileStamp stamp;
        qint64 durationMs = 0;
        std::string text;
    };
    const Row* at(int row) const;
    qint64 lengthOf(const fs::path& memo);
    std::string noteText(const fs::path& note);
    bool changeNote(const Row& row, const std::function<QString(const QString&)>& change);
    /// The library's folder new ones go to and whose memos are shown
    fs::path scope() const;

    QPointer<LibraryModel> library;
    TodoListsModel::Files access;
    std::vector<Row> rows;
    std::map<fs::path, Known> known;  ///< the files listed (emptied when the view is left)
    QTimer poll;
    QString recording;
    int memos = 0;
    bool isActive = false;
    bool onlyFolder = true;
};

}  // namespace xqt
