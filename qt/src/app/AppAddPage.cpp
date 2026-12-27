/*
 * xournal-qt: "Add page" and which page it adds (qt/docs/features/add-page.md). A document may name the page to add
 * (Document::getAddPageChoice, saved in it): then a tap adds it at once; else the window asks (AddPageMenu.qml).
 *
 * @license GNU GPLv2 or later
 */
#include <algorithm>
#include <mutex>
#include <optional>
#include <shared_mutex>

#include "model/Document.h"
#include "model/PageType.h"
#include "canvas/CanvasView.h"
#include "control/pagetype/PageTypeHandler.h"
#include "session/AppContext.h"
#include "session/DocumentSession.h"
#include "shell/Stickers.h"

#include "AppController.h"

using namespace xqt;

namespace {
const QString SAME = QStringLiteral("same");
const QString TEMPLATE = QStringLiteral("template:");  // (then "library/" or "app/" and the path in that set)

/// The papers of the choice, by the names they are saved with
std::optional<PageTypeFormat> paperOf(const QString& choice) {
    return choice == QLatin1String("plain")    ? std::optional(PageTypeFormat::Plain)
           : choice == QLatin1String("ruled")  ? std::optional(PageTypeFormat::Ruled)
           : choice == QLatin1String("graph")  ? std::optional(PageTypeFormat::Graph)
           : choice == QLatin1String("dotted") ? std::optional(PageTypeFormat::Dotted)
                                               : std::nullopt;
}
}  // namespace

QString AppController::addPageChoice() const {
    if (!session()) {
        return {};
    }
    Document* doc = session()->getDocument();
    std::shared_lock lock(*doc);
    return QString::fromStdString(doc->getAddPageChoice());
}

void AppController::setAddPageChoice(const QString& choice) {
    Document* doc = session()->getDocument();
    std::unique_lock lock(*doc);
    doc->setAddPageChoice(choice.toStdString());
}

bool AppController::canAddPage() const {
    return session() && canvas() && !session()->isReadOnly() && !canvas()->isReadingOnly() && !textPagesFixed();
}

fs::path AppController::addPageTemplate(const QString& choice) const {
    if (!choice.startsWith(TEMPLATE)) {
        return {};
    }
    const QString place = choice.mid(TEMPLATE.size());
    const QString scope = place.section('/', 0, 0);
    const fs::path rel = fs::path(place.section('/', 1).toStdString()).lexically_normal();
    if ((scope != QLatin1String("library") && scope != QLatin1String("app")) || rel.empty() || rel.is_absolute() ||
        *rel.begin() == "..") {
        return {};  // (the choice comes with the file: only a template of the two sets)
    }
    const fs::path set = static_cast<StickersModel*>(templatesModel())->rootOf(scope);
    std::error_code ec;
    return !set.empty() && fs::is_regular_file(set / rel, ec) ? set / rel : fs::path();
}

bool AppController::addPage() {
    if (!textPagesFixed() && refuseWhileReading()) {
        return true;  // (nothing to ask)
    }
    if (!canAddPage()) {
        if (session() && !textPagesFixed()) {
            Q_EMIT pageActionDone(tr("No pages can be added here (the document is open for reading only)"), false);
        }
        return true;  // (nothing to ask)
    }
    const QString choice = addPageChoice();
    if (choice.isEmpty()) {
        return false;
    }
    if (choice.startsWith(TEMPLATE)) {
        const fs::path file = addPageTemplate(choice);
        if (file.empty()) {
            Q_EMIT pageActionDone(tr("This document's page template is not here: choose the page to add"), false);
            return false;
        }
        return insertTemplate(QString::fromStdString(file.string()));
    }
    return addPageOf(choice, true);
}

bool AppController::addPageOf(const QString& kind, bool fromNowOn) {
    if (textPagesFixed() || refuseWhileReading() || !canAddPage()) {
        return false;
    }
    const auto format = paperOf(kind);
    if (kind == SAME) {
        addPageAfterCurrent();
    } else if (format) {
        const auto& types = context().getPageTypes()->getPageTypes();
        const auto type = std::find_if(types.begin(), types.end(),
                                       [&](const auto& t) { return t->page.format == *format; });
        // The size and the paper of the current page (a page of the PDF, a picture: the paper of new pages)
        const QVariantMap now = currentPageFormat();
        const bool special = now.value("pdf").toBool();
        if (type == types.end() ||
            !insertPages(pageNumber(), static_cast<int>(type - types.begin()), -1, now.value("landscape").toBool(), 1,
                         special ? QColor() : now.value("paper").value<QColor>(),
                         special ? -1 : now.value("textured").toInt())) {
            return false;
        }
    } else {
        return false;
    }
    setAddPageChoice(fromNowOn ? kind : QString());
    return true;
}

bool AppController::addPageFromTemplate(const QString& path, bool fromNowOn) {
    if (textPagesFixed() || refuseWhileReading() || !canAddPage() || !insertTemplate(path)) {
        return false;
    }
    QString choice;
    for (const QString& scope: {QStringLiteral("library"), QStringLiteral("app")}) {
        const fs::path set = static_cast<StickersModel*>(templatesModel())->rootOf(scope);
        const fs::path rel = set.empty() ? fs::path() : fs::path(path.toStdString()).lexically_relative(set);
        if (fromNowOn && choice.isEmpty() && !rel.empty() && *rel.begin() != "..") {
            choice = TEMPLATE + scope + '/' + QString::fromStdString(rel.generic_string());
        }
    }
    setAddPageChoice(choice);
    return true;
}
