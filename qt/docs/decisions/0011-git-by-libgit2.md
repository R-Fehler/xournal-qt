# ADR-0011: Git in the app by libgit2, the network by Qt

- Status: **Proposed**. Built as a prototype for the author to try ([features/git.md](../features/git.md)).

## Context
Notes in PDFs and `.xopp` are mostly synced by cloud folders, but Typst, Markdown and code often by git, and PDFs beside them by Git
LFS. It should work on Android and, later, iOS, where no program `git` can be started.

## Decision
- **libgit2**, compiled in, a pinned download. Its licence (GPL 2 with a linking exception) fits.
- **Requests go through Qt Network** and not through libgit2's own HTTPS: no OpenSSL to build for each platform, and the system's
  certificates and proxy. No SSH at first: it would need libssh2, a crypto library and keys kept in the app.
- **Git LFS is our own**, a filter for libgit2 and the server's JSON interface: there is no C library for it, and it is small.
- **Logins in the system's keychain**, by QtKeychain (vendored, BSD): one interface for all platforms. Never in a file of our own; what
  cannot be read is asked for again.
- **Merges are made in memory**, and a conflict changes nothing in the folder. Git's usual way, markers in the files, would break a
  document that is open or synced elsewhere, and leaves a phone without a way out.
- **Only what one person needs to sync**: the rest is left to git's own programs, which can be used on the same repository.

## What it costs
One more library in every build (about 1 MB), and a module to keep. What libgit2 does not do is not there: hooks, other programs'
filters, `git maintenance`.

## Considered
- **The program `git`**: has every login and filter of the user, but is not on phones.
- **JGit** (Android only), **gitoxide** (Rust; pushing is not finished).
- **git-lfs** itself: a program in Go, not to be embedded, not for iOS.
