// A document written with its selection in it: "|" the caret, "<" the anchor.
#pragma once

#include <QTextDocument>
#include <algorithm>

#include "editor/SourceEdit.h"

namespace xqt::test {
struct MarkedText {
    QTextDocument doc;
    source::Selection set(const QString& marked) {
        // "|" the caret, "<" the anchor
        QString text = marked;
        const qsizetype caret = text.indexOf(u'|');
        const qsizetype anchor = text.indexOf(u'<');
        const auto before = [&](qsizetype at, qsizetype other) { return at - (other >= 0 && other < at ? 1 : 0); };
        const source::Selection s{static_cast<int>(before(anchor < 0 ? caret : anchor, anchor < 0 ? -1 : caret)),
                                static_cast<int>(before(caret, anchor))};
        text.remove(u'|').remove(u'<');
        doc.setPlainText(text);
        return s;
    }
    QString shown(const source::Selection& s) const {
        QString text = doc.toPlainText();
        if (s.anchor == s.caret) {
            return text.insert(s.caret, u'|');
        }
        const bool forward = s.anchor < s.caret;
        text.insert(std::max(s.anchor, s.caret), forward ? u'|' : u'<');
        return text.insert(std::min(s.anchor, s.caret), forward ? u'<' : u'|');
    }
};
}  // namespace xqt::test
