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
#include <vector>

#include "filesystem.h"

namespace xqt::typst::review {

/// One review copy
struct Copy {
    fs::path path;
    QDateTime made;   ///< from its name (else its file's time)
    bool notes = false;  ///< written on: saved since it was made
};

/// The folder of the review copies of the document whose main file is `main`
fs::path folderOf(const fs::path& main);
/// The name of a copy made at `when` that is free in `folder` ("main 2026-12-28 15.40.pdf", else "... (2).pdf")
fs::path freeName(const fs::path& folder, const fs::path& main, const QDateTime& when);
/// The review copies of `main`, the newest first
std::vector<Copy> list(const fs::path& main);
/// `pdf` (the pages as they are now) as a new review copy of `main`: its path, or empty with `error`
fs::path make(const fs::path& main, const fs::path& pdf, QString& error,
              const QDateTime& now = QDateTime::currentDateTime());
/// A copy of the review copy `copy` in `folder`, by the same name (else "(2)"): its path, or empty with `error`
fs::path copyTo(const fs::path& copy, const fs::path& folder, QString& error);

}  // namespace xqt::typst::review
