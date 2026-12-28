/*
 * xournal-qt: where a place of a text is after the text was changed (qt/docs/features/typst.md, "Review"). The lines
 * of the two texts are matched (Myers' difference); a place in a line that stayed is in the same line, at the same
 * column; one in a changed line keeps its distance from the line's start or end, as far as they stayed the same; one in
 * lines that went goes to where they were.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QString>
#include <vector>

namespace xqt::typst {

class TextMap {
public:
    TextMap(const QString& before, const QString& after);
    /// A place (UTF-16) of `before` in `after`
    qsizetype toAfter(qsizetype position) const { return map(position, false); }
    /// A place of `after` in `before`
    qsizetype toBefore(qsizetype position) const { return map(position, true); }

private:
    struct Lines {
        QString text;
        std::vector<qsizetype> starts;  ///< of each line; one more: the end
        qsizetype length(size_t line) const;
        QStringView line(size_t i) const { return QStringView(text).mid(starts[i], length(i)); }
        size_t count() const { return starts.size() - 1; }
        size_t lineOf(qsizetype position) const;
    };
    static Lines split(const QString& text);
    qsizetype map(qsizetype position, bool backwards) const;

    Lines a, b;
    /// Matched lines (a's, b's), in order
    std::vector<std::pair<size_t, size_t>> same;
};

}  // namespace xqt::typst
