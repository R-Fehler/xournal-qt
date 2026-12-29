/*
 * xournal-qt: the texts of a window that are written as their source (qt/docs/features/source-editor.md; Typst's are
 * TypstControl's): `app.sources`.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QObject>

#include "MarkdownSource.h"
#include "WindowContext.h"

namespace xqt {

class SourceControl final: public QObject {
    Q_OBJECT
    /// The Markdown of a page or a box, written beside it (MarkdownPanel.qml)
    Q_PROPERTY(xqt::MarkdownSource* beside READ besideSource CONSTANT)

public:
    explicit SourceControl(QObject* parent = nullptr);

    MarkdownSource* besideSource() { return &beside; }

private:
    MarkdownSource beside;
};

}  // namespace xqt
