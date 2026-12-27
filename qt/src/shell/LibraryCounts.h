/*
 * xournal-qt: the numbers beside the sections of the library's sidebar (qt/docs/features/library.md, "The sidebar"):
 * the tags and the open to-dos of the whole library, and which of its special folders ("Stickers", "Memos") there are.
 *
 * They are the numbers their pages show: a list of tags and one of to-dos of its own, with the pages' default filters
 * (the pages' own ones, a search text or "only this folder", must not change them). Counted from the library's index,
 * only while the sidebar is shown (active).
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <memory>

#include <QObject>
#include <QPointer>

namespace xqt {

class LibraryModel;
class LibraryTagsModel;
class LibraryTodosModel;

class LibraryCounts: public QObject {  // (not final: QML derives from it)
    Q_OBJECT
    /// The library counted (LibraryModel)
    Q_PROPERTY(QObject* library READ libraryObject WRITE setLibraryObject NOTIFY libraryChanged)
    /// The To-dos page's list: which task lines are to-dos is its rule
    Q_PROPERTY(QObject* todos READ todosObject WRITE setTodosObject NOTIFY todosChanged)
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    /// Tags of the library's documents (0: none)
    Q_PROPERTY(int tags READ tags NOTIFY changed)
    /// To-dos not done
    Q_PROPERTY(int openTodos READ openTodos NOTIFY changed)
    /// There is a folder "Stickers" / "Memos" at the top of the library
    Q_PROPERTY(bool hasStickers READ hasStickers NOTIFY changed)
    Q_PROPERTY(bool hasMemos READ hasMemos NOTIFY changed)
public:
    /// The folder of the library's audio memos ("<library>/Memos": a fixed English name, as "Stickers")
    static constexpr const char* MEMOS_FOLDER = "Memos";

    explicit LibraryCounts(QObject* parent = nullptr);
    ~LibraryCounts() override;

    QObject* libraryObject() const;
    void setLibraryObject(QObject* o);
    QObject* todosObject() const;
    void setTodosObject(QObject* o);
    bool active() const { return isActive; }
    void setActive(bool on);
    int tags() const;
    int openTodos() const;
    bool hasStickers() const { return stickersThere; }
    bool hasMemos() const { return memosThere; }

Q_SIGNALS:
    void libraryChanged();
    void todosChanged();
    void activeChanged();
    void changed();

private:
    void lookForFolders();
    void followRules();

    QPointer<LibraryModel> library;
    QPointer<LibraryTodosModel> page;
    std::unique_ptr<LibraryTagsModel> tagList;
    std::unique_ptr<LibraryTodosModel> todoList;
    bool isActive = false;
    bool stickersThere = false;
    bool memosThere = false;
};

}  // namespace xqt
