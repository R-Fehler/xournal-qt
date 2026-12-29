/*
 * xournal-qt: Markdown in the source editor: its commands are the tools of the Markdown editors (MdFormat.h), its colours
 * those of a source on the page (MdRaw.h).
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include "SourceLanguage.h"

namespace xqt {

class MarkdownLanguage final: public SourceLanguage {
public:
    QString name() const override { return QStringLiteral("markdown"); }
    QString commentMark() const override { return QStringLiteral("<!--"); }
    QString commentEnd() const override { return QStringLiteral("-->"); }
    QString deeperAfter() const override { return {}; }
    /// Also "- [ ] " and "> "
    const QRegularExpression& items() const override;
    source::Pairs pairs() const override;
    QString link(const QString& address, const QString& text) const override;
    /// Also "strong", "emphasis", "raw", "formula" and every name of md::format::actionNamed ("link", "table", …)
    std::optional<source::Selection> run(const QString& command, QTextDocument& document,
                                         source::Selection selection) const override;
    std::vector<source::Landmark> outline(const QString& text) const override;
    SourceHighlighter* highlight(QTextDocument* document) const override;

protected:
    std::vector<source::CodeBlock> codeBlocks(const QString& text) const override;
};

}  // namespace xqt
