/*
 * xournal-qt: Markdown in the source editor (qt/docs/features/source-editor.md): it suggests emoji after ":" and two letters,
 * and the labels of the text after "@".
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include "SourceDocument.h"

namespace xqt {

class MarkdownSource final: public SourceDocument {
    Q_OBJECT
public:
    /// A text without a document (a box or a page's text, which the panel beside it keeps)
    explicit MarkdownSource(QObject* parent);
    /// A .md file
    MarkdownSource(DocumentSession& session, QObject* parent);

    void suggest(int position, bool asked) override;
    QVariantMap signatureAt(int position) const override;
};

}  // namespace xqt
