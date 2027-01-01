/*
 * xournal-qt: an Obsidian vault (qt/docs/features/obsidian.md): a folder with ".obsidian" in it. What is different in
 * one is only there: where pictures go, how links to them and to notes are written, what of the text is hidden.
 * Nothing in ".obsidian" is ever written.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <memory>
#include <optional>
#include <string>

#include "filesystem.h"

namespace xqt {

class Vault {
public:
    /// The vault a file is in (the closest folder above it with ".obsidian"); nothing: none. A few looks at the disk.
    static std::optional<Vault> of(const fs::path& file);

    const fs::path& root() const { return folder; }
    /// Where a new attachment of `note` goes ("Default location for new attachments" in Obsidian's settings): the
    /// vault's folder, one of its folders, the note's folder or one below it.
    fs::path attachmentFolder(const fs::path& note) const;
    /// Where a new note goes that a link in `note` names ("Default location for new notes"), likewise.
    fs::path noteFolder(const fs::path& note) const;
    /// Links are written as [text](path) instead of [[path]] (Obsidian's setting).
    bool markdownLinks() const { return standardLinks; }
    /// A single line break in a note is a space, as Markdown has it (Obsidian's "Strict line breaks"; off: a line break).
    bool strictLineBreaks() const { return strictLines; }
    /// How a link names a file of the vault: its name; its path from the vault's folder if another file has the name.
    std::string linkName(const fs::path& file) const;

    /// A file by what a link says ("figure.png", "Attachments/figure.png"): that path from the vault's folder, else
    /// the file of that name whose folder ends so, the one with the shortest path. "": none. Any thread.
    /// The vault's files are listed once it is asked for and again when a file is not there (at most every
    /// RELIST_SECONDS); the lists of the last two vaults are kept, of at most MAX_FILES names.
    std::string find(const std::string& path) const;
    static constexpr int RELIST_SECONDS = 10;
    static constexpr size_t MAX_FILES = 100000;

private:
    struct Files;
    explicit Vault(fs::path root);

    fs::path folder;
    fs::path inVault(const fs::path& note, std::string path) const;

    std::string attachments;  ///< "attachmentFolderPath" as written
    std::string notes;        ///< the folder of new notes, written so
    bool standardLinks = false;
    bool strictLines = false;
    std::shared_ptr<Files> files;
};

}  // namespace xqt
