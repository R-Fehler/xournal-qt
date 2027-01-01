/*
 * xournal-qt: which file a [[wiki link]] means (qt/docs/features/links.md): its name is looked for beside the document
 * holding it, then among the documents of the library. One rule for following a link, for the backlinks and for the
 * links rewritten after a rename.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <functional>
#include <map>
#include <set>
#include <vector>

#include <QString>

#include "filesystem.h"

namespace xqt {

/// The documents of a library by their names, to look up many links.
class WikiFiles {
public:
    explicit WikiFiles(const std::vector<fs::path>& files);

    /// The file `path` (a wiki link without its "#…": "Plan", "Projects/Plan", "Plan.md") means in a document in
    /// `folder`; empty: none.
    fs::path find(const QString& path, const fs::path& folder) const;

    /// The same with other ways to ask for the files: `isFile` whether there is one, `named` those with this name
    /// (`byStem`: without their extension).
    static fs::path find(const QString& path, const fs::path& folder, const std::function<bool(const fs::path&)>& isFile,
                         const std::function<std::vector<fs::path>(const QString& name, bool byStem)>& named);

    /// How many folders lie between two paths (the closest of several files of one name is taken).
    static size_t distance(const fs::path& a, const fs::path& b);

private:
    std::set<fs::path> all;
    std::map<QString, std::vector<fs::path>> names, stems;  ///< case folded
};

}  // namespace xqt
