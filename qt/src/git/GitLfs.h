/*
 * xournal-qt: Git LFS (qt/docs/features/git.md, "Big files"): a file that .gitattributes gives to it is in git as a short
 * text, its pointer; the file itself is beside git, in .git/lfs/objects, and on the server in a store of its own. The same
 * files as git-lfs writes, so both can be used on a repository.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QByteArray>
#include <QByteArrayView>
#include <QString>
#include <QUrl>
#include <optional>
#include <vector>

struct git_repository;

namespace xqt::git {

class Network;

namespace lfs {

struct Pointer {
    QByteArray oid;  ///< SHA-256 of the file, in hex
    qint64 size = 0;
    bool operator==(const Pointer&) const = default;
};
/// A pointer is never longer
constexpr qsizetype LONGEST = 1024;
std::optional<Pointer> read(QByteArrayView text);
QByteArray write(const Pointer& pointer);

/// The file of a pointer in this repository (also if it is not there)
QString fileOf(git_repository* repository, const Pointer& pointer);
bool has(git_repository* repository, const Pointer& pointer);

/// libgit2 makes pointers of the files and files of the pointers from now on. One whose file is not there stays a pointer.
void registerFilter();

/// Where the files are on the server of this repository
QUrl serverOf(git_repository* repository, const QUrl& remote);
/// Gets the files that are not here. Returns how many the server does not have. Throws a Failure.
int download(git_repository* repository, Network& network, const QUrl& server, const std::vector<Pointer>& files);
/// Gives the server those it does not have. Throws a Failure.
void upload(git_repository* repository, Network& network, const QUrl& server, const std::vector<Pointer>& files);

}  // namespace lfs
}  // namespace xqt::git
