#include "LibraryCounts.h"

#include "LibraryModel.h"
#include "LibraryTags.h"
#include "LibraryTodos.h"
#include "Stickers.h"

namespace xqt {

LibraryCounts::LibraryCounts(QObject* parent): QObject(parent) {}
LibraryCounts::~LibraryCounts() = default;

QObject* LibraryCounts::libraryObject() const { return library; }
QObject* LibraryCounts::todosObject() const { return page; }

void LibraryCounts::setLibraryObject(QObject* o) {
    auto* l = qobject_cast<LibraryModel*>(o);
    if (l == library) {
        return;
    }
    if (library) {
        library->disconnect(this);
    }
    library = l;
    tagList.reset();
    todoList.reset();
    if (library) {
        tagList = std::make_unique<LibraryTagsModel>(library);
        todoList = std::make_unique<LibraryTodosModel>(library);
        followRules();
        connect(tagList.get(), &LibraryTagsModel::countChanged, this, &LibraryCounts::changed);
        connect(todoList.get(), &LibraryTodosModel::countChanged, this, &LibraryCounts::changed);
        connect(library, &LibraryModel::libraryChanged, this, &LibraryCounts::lookForFolders);
        connect(library, &LibraryModel::filesChanged, this, &LibraryCounts::lookForFolders);
        tagList->setActive(isActive);
        todoList->setActive(isActive);
    }
    Q_EMIT libraryChanged();
    lookForFolders();
    Q_EMIT changed();
}

void LibraryCounts::setTodosObject(QObject* o) {
    auto* p = qobject_cast<LibraryTodosModel*>(o);
    if (p == page) {
        return;
    }
    if (page) {
        page->disconnect(this);
    }
    page = p;
    if (page) {
        connect(page, &LibraryTodosModel::rulesChanged, this, &LibraryCounts::followRules);
        followRules();
    }
    Q_EMIT todosChanged();
}

void LibraryCounts::followRules() {
    if (page && todoList) {
        todoList->setRules({page->collectAll(), page->marker()});
    }
}

void LibraryCounts::setActive(bool on) {
    if (on == isActive) {
        return;
    }
    isActive = on;
    if (tagList) {
        tagList->setActive(on);
    }
    if (todoList) {
        todoList->setActive(on);
    }
    Q_EMIT activeChanged();
    lookForFolders();
}

int LibraryCounts::tags() const { return tagList ? tagList->total() : 0; }
int LibraryCounts::openTodos() const { return todoList ? todoList->count() : 0; }

void LibraryCounts::lookForFolders() {
    if (!isActive) {
        return;  // (looked for when it is shown)
    }
    auto there = [this](const char* name) {
        std::error_code ec;
        return library && library->library() && fs::is_directory(library->library()->root() / name, ec);
    };
    const bool stickers = there(stickers::FOLDER), memos = there(MEMOS_FOLDER);
    if (stickers != stickersThere || memos != memosThere) {
        stickersThere = stickers;
        memosThere = memos;
        Q_EMIT changed();
    }
}

}  // namespace xqt
