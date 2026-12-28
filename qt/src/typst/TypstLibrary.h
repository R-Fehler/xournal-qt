/*
 * xournal-qt: the app's Rust library, opened when it is needed (qt/rust/README.md,
 * qt/docs/decisions/0009-rust-library.md).
 *
 * The app is built without it: only its C header is used (qt/rust/include/xqt_rust.h). It is looked for in this order:
 * the file XQT_RUST_LIBRARY names (then nothing else is tried), "<app>/../lib/xournal-qt/", next to the program, and by
 * its name where the system looks. A library with another version of the C API is refused. Without it the app says so
 * where Typst is asked for, and nothing else changes.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QString>
#include <QStringList>
#include <memory>

#include "Typesetter.h"

namespace xqt::typst {

/// The functions of xqt_rust.h.
struct Functions;

/// The library (opened once per process); nullptr and `why` if it is not there or not the right one.
const Functions* library(QString* why = nullptr);
/// Where it was found ("": it was not), and its version of Typst ("0.15.1").
QString libraryPath();
QString typstVersion();

/// Where the library is looked for (`appDir`: the program's folder; `env`: XQT_RUST_LIBRARY).
QStringList libraryCandidates(const QString& appDir, const QString& env);
/// Open one of these files; nullptr and `why` (tests; library() keeps its own).
std::unique_ptr<Functions> openLibrary(const QStringList& candidates, QString* path, QString* why);

}  // namespace xqt::typst
