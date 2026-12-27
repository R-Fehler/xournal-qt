/*
 * xournal-qt: the library's to-do lists (qt/docs/features/todos.md, "The lists"): the Markdown file "To-dos/To-dos.md"
 * at the top of the library or in any folder of it. Its "##" headings are the lists, their task lines the to-dos; a
 * link in a task line leads to the document the to-do is for.
 *
 * This is the text side: what such a file holds, and each change of it as a new text (everything else in the file
 * stays as it is written). A task is named by its text as written and by how many before it have the same text
 * (LibraryIndex::Todo), a list by its place in the file.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <QString>
#include <QStringList>

#include "filesystem.h"

namespace xqt::todolists {

/// The folder and the file in it (fixed English names, as "Stickers")
constexpr const char* FOLDER = "To-dos";
constexpr const char* FILE_NAME = "To-dos.md";
/// The lists' file of a folder of the library
inline fs::path fileIn(const fs::path& folder) { return folder / FOLDER / FILE_NAME; }
/// Whether a file is one: every check box in it is a to-do, whatever the marker setting says
bool isListFile(const fs::path& file);

struct Task {
    QString text;        ///< as written after the check box
    int occurrence = 0;  ///< tasks before it in the file with the same text
    bool done = false;
    int depth = 0;       ///< below how many other tasks it is indented
    size_t begin = 0;    ///< its lines: [begin, end), with what is indented below it
    size_t end = 0;
};
/// A list: a "##" heading and the tasks up to the next one. The first one of a file has no name: what comes before
/// the first heading (it is always there, maybe empty).
struct List {
    QString name;
    size_t begin = 0;  ///< after its heading's line
    size_t end = 0;
    std::vector<Task> tasks;
};
std::vector<List> read(const std::string& markdown);

/// Which task
struct Id {
    QString text;
    int occurrence = 0;
};

// Each gives the new text; nothing when the task or the list is not there (any more).
std::optional<std::string> withTask(const std::string& markdown, int list, const QString& text);
std::optional<std::string> withList(const std::string& markdown, const QString& name);
std::optional<std::string> withListName(const std::string& markdown, int list, const QString& name);
/// A list and its heading taken away (only when no task is in it).
std::optional<std::string> withoutList(const std::string& markdown, int list);
std::optional<std::string> withText(const std::string& markdown, const Id& task, const QString& text);
std::optional<std::string> withDone(const std::string& markdown, const Id& task, bool done);
std::optional<std::string> withoutTask(const std::string& markdown, const Id& task);
/// The task (with what is indented below it) before `before` in the list, or at the list's end.
std::optional<std::string> withTaskAt(const std::string& markdown, const Id& task, int list,
                                      const std::optional<Id>& before);

// --- a task's text: what the to-do says, then the links to its documents ------------------------------------------

struct TaskLink {
    QString title;
    QString target;  ///< as written
};
/// The Markdown links in a task's text (not its pictures)
std::vector<TaskLink> linksOf(const QString& text);
/// The text without the links at its end (what the user edits; a due date stays)
QString bodyOf(const QString& text);
/// The same task with another body: the links at its end stay
QString withBody(const QString& text, const QString& body);
/// What the list shows: the body, a link in it by its title, without the due date
QString shownText(const QString& text);
QString withLink(const QString& text, const QString& markdownLink);
QString withoutLink(const QString& text, const QString& target);
/// The Markdown link to a document as it is written in the file `from`: its name, its path relative to that file
QString linkTo(const fs::path& document, const fs::path& from);

// --- the file -------------------------------------------------------------------------------------------------------

using Change = std::function<std::optional<std::string>(const std::string&)>;
/// Change a file that is not open: read and written as one step (FileWriteLock, atomically; a BOM and CRLF stay). A
/// file that is not there is made, with its folder. False: not done; `error` says why ("": the change had nothing to
/// change).
bool changeFile(const fs::path& file, const Change& change, std::string& error);

}  // namespace xqt::todolists
