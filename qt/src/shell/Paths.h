/*
 * xournal-qt: a path as Qt's text and back, and whether one lies in a folder. For the .cpp files of the shell and the
 * app, which all need them.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QString>

#include "filesystem.h"

namespace xqt {

inline QString qstr(const fs::path& p) { return QString::fromStdString(p.string()); }
inline fs::path toPath(const QString& s) { return fs::path(s.toStdString()); }

/// `path` is `folder` or somewhere below it, by their names alone (links are not followed)
inline bool isWithin(const fs::path& path, const fs::path& folder) {
    const fs::path rel = path.lexically_normal().lexically_relative(folder.lexically_normal());
    return !rel.empty() && *rel.begin() != "..";
}

}  // namespace xqt
