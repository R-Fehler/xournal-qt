/*
 * xournal-qt: a source's colours, line by line (each language's own subclass), and the text that errors and warnings
 * are about on a tinted ground. The marks are tied to the text: they move with what is typed before them, until the
 * next ones.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QHash>
#include <QSyntaxHighlighter>
#include <QTextCursor>
#include <QTimer>
#include <vector>

#include "SourceCode.h"

namespace xqt {

/// What is said about a part of the text.
struct SourceMark {
    int start = 0, end = 0;  ///< equal: about an empty place ("expected …"), the letter before it is marked
    bool error = true;       ///< else a warning
    int index = 0;           ///< whose it is (positionOf)
};

class SourceHighlighter: public QSyntaxHighlighter {
    Q_OBJECT
public:
    explicit SourceHighlighter(QTextDocument* document);

    void setMarks(const std::vector<SourceMark>& marks);
    /// The lines (from 0) that have a mark now: 2 an error, 1 a warning.
    QHash<int, int> markedLines() const;
    /// Where the mark with this index is now; -1: there is none
    int positionOf(int index) const;

protected:
    void highlightBlock(const QString& text) final;
    /// The colours of a line (setFormat, setCurrentBlockState); none here.
    virtual void colour(const QString& line);
    /// Colours that a line alone does not tell, for the whole text and on top of the others: found again a moment after
    /// it changed (a longer one after a pause, a very long one has none). From colourWhole() on.
    virtual std::vector<source::Span> spansOf(const QString& text) const;
    void colourWhole();

private:
    struct Mark {
        QTextCursor cursor;  ///< selects the text it is about
        bool error = true;
        int index = 0;
    };
    void updateSpans();
    std::vector<Mark> marks;
    QTimer later;
    QString coloured;  ///< the text the spans are of
};

}  // namespace xqt
