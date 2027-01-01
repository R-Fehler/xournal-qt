# git: a repository without a window

Target `xqt-git` (`qt/cmake/XqtGit.cmake`; not there with `XQT_GIT=OFF`), over libgit2 (`qt/cmake/XqtLibgit2.cmake`, a pinned
download, static, without HTTPS and SSH of its own).

| Class | Job |
| --- | --- |
| `Repo` | what was changed, commits, old versions, branches, pull and push, conflicts and the choices for them |
| `Network` | requests through Qt Network that wait for their answer, libgit2's transport made of them, where the login may go |
| `lfs` | Git LFS: pointers, the files beside git, the filter for libgit2, upload and download |
| `Failure` | why something did not work, with the sentence to show |

**May depend on**: Qt Core and Network, libgit2. Not on the library, the session or the app.

**Threads**: every call may take long and is made on a worker thread, with a `Repo` and a `Network` made there (`GitControl` in the app
has one thread for it, and one that looks for news).

**Rules**: what fails leaves the folder as it was. A merge is made in memory first. Nothing is overwritten that is not committed.

**Tests**: `qt/tests/git` (label `git`). **Docs**: [git in the library](../../docs/features/git.md),
[ADR 0011](../../docs/decisions/0011-git-by-libgit2.md).
