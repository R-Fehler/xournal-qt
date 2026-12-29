/*
 * xournal-qt: Typst in the source editor (SourceLanguage.h): its commands and colours.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include "editor/SourceLanguage.h"

namespace xqt::typst {

class TypstLanguage final: public SourceLanguage {
public:
    QString name() const override;
    QString commentMark() const override;
    /// Also "strong", "emphasis", "raw", "formula", "heading" (a level deeper each time), "heading1" to
    /// "heading3", "paragraph", "bulletList", "numberedList", "table", "reference"
    std::optional<source::Selection> run(const QString& command, QTextDocument& document,
                                         source::Selection selection) const override;
    SourceHighlighter* highlight(QTextDocument* document) const override;
};

}  // namespace xqt::typst
