/*
 * xournal-qt: what a text file is written in, by its name (the source editor, and the lists of changes).
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QString>
#include <memory>

#include "editor/SourceLanguage.h"

namespace xqt {

/// A plain text file's: prose, or code by its extension
std::unique_ptr<SourceLanguage> plainLanguageOf(const QString& file);
/// … also Markdown and Typst
std::unique_ptr<SourceLanguage> languageOf(const QString& file);

}  // namespace xqt
