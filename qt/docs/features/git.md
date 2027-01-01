# Git in the library

A library in a git repository shows what was changed, keeps versions of it (commits), and exchanges them with a server. It is
meant for texts (Typst, Markdown, code) and for one person with several devices. It is a **prototype**: the limits are below.

The app has git in it (libgit2): the program `git` is not needed, and the two can be used on the same repository. A library
may also be a folder inside a repository. Without a repository nothing of this is there but an entry in the menu.

## To begin
- **The library's folder becomes a repository**: library menu → "Version control…" → "Begin a repository here…". The files stay as they
  are; the folder gets a hidden `.git`.
- **It goes to a server later**: make an empty repository there (GitHub, GitLab, Codeberg, one's own), "Add a server…", its address,
  Sync. If the server's has a README or a licence already, both are put together.
- **Get one that exists**: library menu → "Get a repository…". It becomes a library in `Documents/Xournal_Libraries`.

## What was changed
- The button with the branch in the library's bar counts the files that are not committed, or shows `↑` with commits to send. On a
  phone it is in the library menu. Cards have a small **M**.
- It opens a sheet: the files, new (N), changed (M) or deleted (D), each with a tick, and a message that is filled in ("Update
  notes.typ and 2 more"). Only ticked files are committed. In a library that is a part of a repository, files outside of it are
  not ticked.
- A tap on a file shows what was changed in it, as in [all changes of a text](text-changes.md). The open text's own list has "Since
  the last commit", too.
- **Discard** brings a file back to the last commit; what was there goes to the trash, where there is one.
- **In the text**: the [bars beside it](text-changes.md) show each line that is not committed, with what the commit has there, to look at and to
  undo; in any repository, not only the library's.
- **Ignore** (the crossed eye at a new file): this file, all with its ending, or its folder is not shown and not committed any
  more. It is a line in the repository's `.gitignore`, which appears in the list as a change to commit, so it holds on the other devices, too. What is in git already stays
  in it. To take it back, delete the line. All files of a kind of note (`.xopp`, `.typ`, `.md`, `.txt`) are not offered: it would
  leave out what is written later.
- Open documents are saved before a commit, and before anything that changes the folder. Files that were changed by it are
  read again.

## History
- All commits, or those of one file (menu of its card → "History"). A filled dot is on the server, a ring is not.
- **A renamed file keeps its history**, and its older commits say what it was called ("as old.typ"). Git itself stores no renames,
  not with `git mv` either: they are found by the two files being alike (half of it or more), as `git log --follow` does. So
  a text may be renamed and changed in one commit. A `.xopp` or a PDF that was changed in the same commit looks like another file,
  since it is packed as a whole: commit the new name first, then go on writing. Folders are not followed.
- A commit shows its files, and each file what was changed. From there: **open** the file as it was, in a tab of its own, to read
  only; or **restore** it: it becomes a change that can be looked at, committed or discarded (from a renamed file's history: under the name
  it has now).
- **Revert**: a new commit that takes an old one back. **Undo the last commit** (menu): only one that was not sent; its changes stay
  in the files.
- **Branches**: switch, begin one. Merging two branches of one's own is left to other programs.

## Sync
One tap: commits the ticked files, gets what is new, puts both together, sends one's own commits. Nothing in the folder or on
the server changes without the tap. Each step alone is in the menu. It never overwrites the server's commits (no force push); if somebody else sends at
the same moment, it starts again, three times at most. Without a network the commit stays here and goes with the next Sync.

If a file with changes that are not committed (not ticked) is also new on the server, nothing is changed and the file is named.

**News**: when the library opens, and when the app comes back to the front (at most every 5 minutes), it asks the server what is new.
`↓` at the button, "2 to get" in the sheet and a note say so; the files stay as they are until one syncs. This is never in the way: it runs beside everything
else, and no network, or a login that is missing or refused, is not mentioned. It reads the keychain if the server wants a login,
but never asks for one. Off: "Look for news when the library opens" in the menu, or "Connect to the web: Off" in the settings.

## Changed here and on the server
Different places of a text are put together by themselves. Otherwise the sheet lists the files to choose:
- **A text, place by place**: mine, the server's, or both.
- **Any file as a whole** (`.xopp`, PDF, pictures): keep mine or the server's. "Compare" shows both beside each other.

Until everything is chosen nothing is sent, and the folder is as one left it: work can go on, also after the app was closed. A
file changed again in the meantime is asked about again. The version not chosen stays in the history.

## Login
User name and password, or a token. GitHub and Bitbucket take tokens only, others need one with a two-factor login; the
dialog has a link to where the known servers make them. The login
- is kept in the **system's keychain**, if the box for it is ticked (it is at first), once the server has taken it, and for all
  repositories of that server. A login inside an address is taken out of it and kept in the same way;
- is read from there only when a server asks for one, once while the app runs. If it cannot be read, or the server does not take it
  any more (an expired token), the dialog comes. "Stop" goes on without a keychain that waits for its own password;
- is never written unencrypted. Without a keychain, or with the box not ticked, it is kept until the app is closed;
- is taken out by "Forget the login" in the menu;
- goes to the repository's own server only, and only over https (or to this computer).

| System | Where it is |
| --- | --- |
| Linux | GNOME Keyring or another Secret Service (by libsecret), on KDE KWallet |
| Windows | the Credential Manager |
| macOS | the Keychain |
| Android | in the app's own settings, encrypted with a key of the Android Keystore. A new phone gets the settings but not the key: the login is asked for again |

It is called `xournal-qt` / `git https://<server>:443` there. It is not synced: each device has a login of its own.

An SSH address (`git@example.org:me/notes.git`) is used over https. The setting for web and citations (`networkAccess`) concerns
only the look for news: to sync is to ask for it.

Commits need a name and an e-mail: git's own settings, or what was entered once.

## Big files: Git LFS
Files that `.gitattributes` gives to Git LFS are kept as `git-lfs` does: a pointer in git, the file in `.git/lfs/objects` and in the
server's store. So both programs can be used. "Git LFS for PDFs and pictures", when a repository is begun or in the menu, writes
the `.gitattributes`; files committed before stay in git. Each version of a file is stored whole. A file that the server does not have
is a small text in the folder, and the app says so. Files of LFS go through the app piece by piece, whatever their size.

## What it does not do
- SSH, rebase, stash, tags, submodules, commits of single lines, syncing by itself.
- Accept a certificate the system does not know.
- Commit in a repository where another program has begun a merge or rebase: it says so and leaves it alone.
- Encrypted repositories (git-crypt): files of a filter it does not know are not committed.
- Go easy on memory with big files that are not in LFS: git itself has each of them in memory as a whole.

The cache in `.xournal_library/` is left out by a `.gitignore` of its own ([library.md](library.md)).

## On the device
Tried on Linux, against a test server on the same computer, only. To check:
- GitHub, GitLab and Codeberg with a token: get, Sync, LFS.
- Android: a repository in the shared storage (owner and rights of its files), get one, Sync, the sheet and its dialogs with
  the on-screen keyboard.
- The keychain: tried with GNOME Keyring only. KWallet; Windows; macOS, where an app without a Developer ID may be asked for
  permission after each update; Android, after a restart and on a new phone.
- Windows and macOS: line ends (`core.autocrlf`), names with umlauts (macOS), a file open in another program (Windows).

## Code
- `qt/src/git/` (`xqt-git`, [README](../../src/git/README.md)): `Repo`, `Network`, `lfs`. libgit2 1.9 is a pinned download
  (`qt/cmake/XqtLibgit2.cmake`); `-DXQT_GIT=OFF` builds the app without git (`app.git` is null).
- `qt/src/app/GitControl.*` (`app.git`): one worker thread, one step after the other, and one that looks for news; `AppGit.cpp` gives it the window.
- `qt/src/app/LoginStore.*`: the keychain behind an interface, by QtKeychain (`qt/3rdparty/qtkeychain`, `qt/cmake/XqtKeychain.cmake`). Only
  `main.cpp` sets the real one; tests have their own.
- `GitSheet.qml` with its pages `GitChanges`, `GitHistory`, `GitCommit`, `GitCompare`, `GitConflict`, and `GitDialogs.qml`.
- Choices of a conflict: `.git/xournal-qt-merge.json`. Old versions to read: the version cache, gone when the app closes.
- Tests: `-L git` (with `qt/tests/git/server.py`, git's own server behind a login and a store for LFS; compared with `git` and
  `git-lfs` where they are installed), `GitUiTest.*` (`-L ui`; `XQT_GIT_SHOTS=<folder>` for pictures). The real keychain only on request, best in a
  session and a home of its own:
  `HOME=$(mktemp -d) dbus-run-session -- sh -c 'echo -n pw | gnome-keyring-daemon --unlock --components=secrets; XQT_TEST_KEYCHAIN=1
  QT_QPA_PLATFORM=offscreen build-qt/xqt-ui-tests --gtest_filter=LoginStoreTest.*'`.
