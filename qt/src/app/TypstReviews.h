/*
 * xournal-qt: review copies of a Typst document (qt/docs/features/typst.md, "Review copies"). The .typ files stay what
 * counts; a review copy is its pages as they were, a PDF in the hidden folder ".review" next to the document's main
 * file, named by the document and the time ("main 2026-12-28 15.40.pdf"). It is made a PDF with notes: written on,
 * it is saved into itself without asking where, and its notes stay editable there (and are seen in other PDF apps).
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QDateTime>
#include <QString>
#include <map>
#include <vector>

#include "filesystem.h"

namespace xqt::typst::review {

/// One review copy
struct Copy {
    fs::path path;
    QDateTime made;   ///< from its name (else its file's time)
    bool notes = false;  ///< written on: saved since it was made
};

/// The texts a copy was made of, for the exact way between its pages and the source as it is now: by their names from
/// the main file's folder ("" the main file itself). Kept beside it, in "<name>.source".
using Sources = std::map<QString, QString>;

/// The folder of the review copies of the document whose main file is `main`
fs::path folderOf(const fs::path& main);
/// Whether `pdf` is a review copy (in a folder ".review", named by a document and a time): of the main file `main`
/// (which is not looked for)
bool isCopy(const fs::path& pdf, fs::path* main = nullptr);
/// The folder of the texts a copy was made of
fs::path sourcesOf(const fs::path& copy);
/// They, read again (empty: there are none)
Sources readSources(const fs::path& copy);
/// The name of a copy made at `when` that is free in `folder` ("main 2026-12-28 15.40.pdf", else "... (2).pdf")
fs::path freeName(const fs::path& folder, const fs::path& main, const QDateTime& when);
/// The review copies of `main`, the newest first
std::vector<Copy> list(const fs::path& main);
/// `pdf` (the pages as they are now) as a new review copy of `main`: its path, or empty with `error`
fs::path make(const fs::path& main, const fs::path& pdf, const Sources& sources, QString& error,
              const QDateTime& now = QDateTime::currentDateTime());
/// Resolved: the copy and its texts are held aside (in ".review/.resolved", out of the list) for an undo (restore),
/// then go to the system's bin (release). What was moved where.
std::vector<std::pair<fs::path, fs::path>> hold(const fs::path& copy);
/// What hold moved, back where it was
bool restore(const std::vector<std::pair<fs::path, fs::path>>& moved);
/// What is held aside for the copies in `folder` (a ".review"), to the bin (SystemApps; where there is none: deleted)
void release(const fs::path& folder);
/// A copy of the review copy `copy` in `folder`, by the same name (else "(2)"): its path, or empty with `error`
fs::path copyTo(const fs::path& copy, const fs::path& folder, QString& error);

}  // namespace xqt::typst::review
