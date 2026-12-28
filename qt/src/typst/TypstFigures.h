/*
 * xournal-qt: pictures as figures of a Typst document (qt/docs/features/typst.md, "Figures"). A picture is kept in the
 * document's folder, where Typst may read it: one from elsewhere is copied into its "figures" folder, and a pasted one
 * is saved there; the text names it from the document's folder ("/figures/x.png"), which works in included files too.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QDateTime>
#include <QImage>
#include <QString>
#include <optional>

#include "filesystem.h"

class QMimeData;

namespace xqt::typst::figures {

/// Whether Typst can show a file of this name as a picture
bool isPicture(const QString& name);
/// The picture `file` where the document in `folder` can read it (copied into folder/figures if it is not in the folder
/// already): its name for the text ("/figures/x.png"), or nullopt with `error`.
std::optional<QString> keep(const fs::path& folder, const fs::path& file, QString& error);
/// A pasted picture saved as folder/figures/pasted-<date and time>.png: its name for the text, or nullopt with `error`.
std::optional<QString> save(const fs::path& folder, const QImage& image, QString& error,
                            const QDateTime& now = QDateTime::currentDateTime());
/// What a paste has as pictures for the document in `folder` (copied picture files, or a picture without a text): their
/// names for the text; empty: none (the paste is text). nullopt with `error`: they could not be kept.
std::optional<std::vector<QString>> pasted(const fs::path& folder, const QMimeData* mime, QString& error);
/// The figure of a picture, as a snippet (SourceEdit::insertSnippet): the caption to fill in, a label from its name.
QString figureOf(const QString& picture);

}  // namespace xqt::typst::figures
