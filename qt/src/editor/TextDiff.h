/*
 * xournal-qt: in what two texts differ (qt/docs/features/text-changes.md): the lines, found by xdiff (git's), the words
 * in them, and which of the lines stand beside each other. No text field, no window.
 *
 * A text is the lines between its "\n", as QTextDocument counts its blocks: "a\n" has two, the second is empty.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QString>
#include <QStringList>
#include <string_view>
#include <utility>
#include <vector>

namespace xqt::diff {

/// Lines of the one text in place of lines of the other (from 0). None on one side: added, or removed before `newLine`.
struct Hunk {
    int oldLine = 0, oldCount = 0;
    int newLine = 0, newCount = 0;
    bool operator==(const Hunk&) const = default;
};
/// What was changed, from the top (both UTF-8). Nothing: they are the same.
std::vector<Hunk> lines(std::string_view before, std::string_view after);

/// A part of a text
struct Range {
    int start = 0, length = 0;
    bool operator==(const Range&) const = default;
};
struct Words {
    std::vector<Range> before, after;
};
/// The words that differ in two pieces of text (the lines of a hunk). A line that is another one nearly as a whole has
/// no marks: they would only be unrest. A break moved to another place between words is no difference.
Words words(const QString& before, const QString& after);

/// The lines of a hunk side by side: {line of `removed` or -1, line of `added` or -1}, in order. Lines that are alike are
/// beside each other.
std::vector<std::pair<int, int>> beside(const QStringList& removed, const QStringList& added);

}  // namespace xqt::diff
