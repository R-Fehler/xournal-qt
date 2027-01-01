/*
 * xournal-qt: pictures brought into a Markdown text (qt/docs/features/md-images.md, "Adding images"): pasted, dropped
 * or picked, they are saved where the document keeps its pictures ("name.assets/" next to a .md; the app cache of a PDF
 * text document) and linked as "name.assets/file".
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <optional>
#include <string>

#include <QDateTime>
#include <QImage>
#include <QString>

#include "filesystem.h"

class QMimeData;

namespace xqt {
class DocumentSession;
}

namespace xqt::MarkdownImages {

/// Where a document keeps its pictures, and how links to them start ("name.assets/").
struct Place {
    fs::path folder;
    std::string prefix;
};
/// A .md in an Obsidian vault: the folder its settings say, which other notes use too (Vault.h).
/// nullopt: the document keeps none (e.g. Markdown in a notes document not saved yet).
std::optional<Place> placeOf(const DocumentSession& session);

/// A name for a pasted picture that is free in the folder: "image-YYYY-MM-DD-HHMMSS.png" (Typora's), "…-2.png" if
/// taken.
std::string newName(const fs::path& folder, const std::string& extension, const QDateTime& now);
/// A name for a file brought in: its own name (made safe), "name (2).ext" if another file has it.
std::string freeName(const fs::path& folder, const std::string& name);
/// The link to a file of the folder as written in Markdown: the prefix and the name, with what Markdown or a web
/// address would read otherwise ("a b.png": "a%20b.png") %-encoded.
std::string linkFor(const Place& place, const std::string& name);
/// A picture's file name by its extension (png, jpg, jpeg, gif, webp, svg, bmp).
bool isPictureName(const QString& name);

/// The Markdown of a picture: "![alt](link)".
std::string markdownFor(const std::string& link, const std::string& alt = {});
/// The Markdown of a picture just added to this document (`link`: from addPictureFile, savePicture): in an Obsidian
/// vault "![[name]]" as Obsidian writes it, which stays right when the note moves, unless its settings say otherwise.
std::string markdownIn(const DocumentSession& session, const std::string& link, const std::string& alt = {});

/// Save a picture (the clipboard's) as a PNG: its link, or nullopt with `error`.
std::optional<std::string> savePicture(const DocumentSession& session, const QImage& image, QString& error,
                                       const QDateTime& now = QDateTime::currentDateTime());
/// The picture of a plot (a `js` cell's, qt/docs/features/calc-cells.md), as "plot.svg" or the next free name ("plot-2.svg"). `old`: the link of
/// the one it replaces, which is written over if that is a plot of the app's as it wrote it, by the checksum in the file; anything
/// else stays, and the new one gets a name of its own. `ranAs`: the checksum of the code it is of (md::cells::sourceSum), kept in the
/// file. Its link, or nullopt with `error`.
std::optional<std::string> savePlot(const DocumentSession& session, const std::string& svg, const std::string& ranAs, const std::string& old,
                                    QString& error);
/// The `ranAs` of the plot at this link ("": it is none of the app's, is not there, or does not say)
std::string plotRun(const DocumentSession& session, const std::string& link);
/// Copy a picture file there (`source`: what QFile opens, `name`: its file name): its link, or nullopt with `error`.
/// A file that is in the folder already is linked as it is.
std::optional<std::string> addPictureFile(const DocumentSession& session, const QString& source, const QString& name,
                                          QString& error);

/// What a paste of `mime` into the Markdown of the document inserts when it holds pictures: their Markdown (saved
/// already), one per line; nullopt when it is no picture (then its text is pasted), an empty string with `error`
/// when it could not be saved. Pictures are copied files of pictures, or a picture without text (a copied text that
/// also carries a picture, as a spreadsheet's cells do, stays text).
std::optional<std::string> pastedPictures(const DocumentSession& session, const QMimeData* mime, QString& error);

}  // namespace xqt::MarkdownImages
