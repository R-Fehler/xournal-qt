#include "TabManager.h"

#include <algorithm>
#include <shared_mutex>

#include <QFileInfo>
#include <QRectF>

#include "CanvasPage.h"
#include "CanvasView.h"
#include "DocumentFiles.h"
#include "DocumentPlaces.h"
#include "DocumentCovers.h"
#include "session/VersionCache.h"
#include "PageSketches.h"
#include "SessionRegistry.h"
#include "model/Document.h"
#include "model/XojPage.h"
#include "undo/UndoRedoHandler.h"
#include "session/DocumentSearch.h"
#include "session/DocumentSession.h"

namespace xqt {

void TabManager::searchChanged(const DocumentSession* s, bool finished) {
    if (finished) {
        searchPending.erase(s);
        tabDataChanged(s, {SearchHitsRole, SearchRunningRole, HitPagesRole, SearchMatchRole});
        return;
    }
    searchPending.insert(s);
    if (!searchRefresh.isActive()) {
        searchRefresh.start();
    }
}

TabManager::TabManager(AppContext& app, QObject* parent): QAbstractListModel(parent), app(app) {
    connect(this, &TabManager::currentIndexChanged, this, &TabManager::noteUsed);
    searchRefresh.setSingleShot(true);
    searchRefresh.setInterval(150);
    connect(&searchRefresh, &QTimer::timeout, this, [this] {
        for (const DocumentSession* s: std::exchange(searchPending, {})) {
            tabDataChanged(s, {SearchHitsRole, SearchRunningRole, HitPagesRole, SearchMatchRole});
        }
    });
    connect(&PageSketches::instance(), &PageSketches::changed, this, [this](qulonglong id) {
        for (const auto& t: tabs) {
            if (SessionRegistry::idOf(t.session.get()) == id) {
                tabDataChanged(t.session.get(), {SketchRole});
                t.view->standInsChanged();
                if (t.selfView) {
                    t.selfView->standInsChanged();
                }
            }
        }
    });
}

namespace {
/// Where a document was left, saved or not (to open it there again, if wanted - see DocumentPlaces); a PDF without a
/// .xopp as well. A new document has no file yet: nothing to keep.
void rememberPlace(const DocumentSession* s) {
    if (const fs::path file = s ? s->documentFile() : fs::path(); !file.empty()) {
        const fs::path key = DocumentPlaces::keyOf(file);
        DocumentPlaces::setLastPage(key, static_cast<int>(s->getCurrentPageNo()));
        DocumentPlaces::setRead(key);
    }
}
}  // namespace

TabManager::~TabManager() {
    searchRefresh.stop();
    searchPending.clear();
    beginResetModel();
    for (auto& t: tabs) {
        rememberPlace(t.session.get());
        SessionRegistry::remove(t.session.get());
        t.selfView.reset();
        t.view.reset();  // the view refers to the session
        t.session.reset();
    }
    tabs.clear();
    endResetModel();
}

int TabManager::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : count(); }

QVariant TabManager::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= count()) {
        return {};
    }
    const DocumentSession* s = tabs[static_cast<size_t>(index.row())].session.get();
    switch (role) {
        case Qt::DisplayRole:
        case TitleRole:
            return QString::fromStdString(s->getDisplayName());
        case ModifiedRole:
            return s->isModified();
        case SavingRole:
            return s->isSaving();
        case ReferenceRole:
            return current >= 0 && current < count() && tabs[static_cast<size_t>(current)].reference == s;
        case FilePathRole:
            return QString::fromStdString(s->getFilePath().string());
        case LocationRole:
            return QString::fromStdString(s->documentFile().string());
        case CurrentRole:
            return index.row() == current;
        case ThumbnailRole:
            // On its title page and saved as it is: the library's stored cover (nothing to draw)
            // (also a PDF that has no .xopp yet)
            if (const fs::path file = s->documentFile(); !file.empty() && !s->isModified()) {
                const DocumentItem item = DocumentFiles::itemOf(file, DocumentFiles::TextFiles);
                if (item.valid() && s->getCurrentPageNo() ==
                                            static_cast<size_t>(DocumentPlaces::titlePage(DocumentPlaces::keyOf(item)))) {
                    return DocumentCovers::url(item);
                }
            }
            // Else the tab's current page as it is now (for the tab overview), see ThumbnailProvider.
            return QString("image://thumbnail/%1/%2/%3")
                    .arg(SessionRegistry::idOf(s))
                    .arg(s->getCurrentPageNo())
                    .arg(s->pageRevision(s->getCurrentPageNo()));
        case PageCountRole:
            return static_cast<int>(s->getDocument()->getPageCount());
        case SketchRole:
            return PageSketches::instance().url(SessionRegistry::idOf(s), s->pageId(s->getCurrentPageNo()));
        case SearchHitsRole:
            return s->search().hitCount();
        case SearchRunningRole:
            return s->search().isRunning();
        case SearchMatchRole:
            return s->search().matches(QString::fromStdString(s->getDisplayName()));
        case HitPagesRole: {
            // As the page grid marks them (PagesModel), grouped by page
            QVariantList pages;
            // Their places are asked for the first pages only (the rest is marked when it was placed anyway)
            const DocumentSearch& search = s->search();
            Document* doc = s->getDocument();
            std::shared_lock lock(*doc);
            int asked = 0;
            // (a fuzzy search: the pages on which its expression holds)
            for (const DocumentSearch::PageHits& hit: search.matchingPages(QString::fromStdString(s->getDisplayName()))) {
                const size_t page = hit.page;
                const PageRef p = page < doc->getPageCount() ? doc->getPage(page) : PageRef();
                const double w = p ? p->getWidth() : 1, h = p ? p->getHeight() : 1.414;
                QVariantList rects;
                if (const auto* places = search.placesOn(page, asked++ < PLACED_HIT_PAGES)) {
                    const auto n = static_cast<std::ptrdiff_t>(places->size());
                    const auto step = std::max<std::ptrdiff_t>(1, (n + MAX_PAGE_HITS - 1) / MAX_PAGE_HITS);
                    for (std::ptrdiff_t r = 0; r < n; r += step) {
                        const QRectF& rect = (*places)[static_cast<size_t>(r)].rect;
                        rects.append(QRectF(rect.x() / w, rect.y() / h, rect.width() / w, rect.height() / h));
                    }
                }
                pages.append(QVariantMap{
                        {"page", static_cast<int>(page)},
                        {"count", hit.count},
                        {"aspect", h / w},
                        {"thumbnail", QString("image://thumbnail/%1/%2/%3")
                                              .arg(SessionRegistry::idOf(s))
                                              .arg(page)
                                              .arg(s->pageRevision(page))},
                        {"rects", rects}});
            }
            return pages;
        }
        default:
            return {};
    }
}

QHash<int, QByteArray> TabManager::roleNames() const {
    return {{TitleRole, "title"},         {ModifiedRole, "modified"},     {FilePathRole, "filePath"},
            {CurrentRole, "current"},     {ThumbnailRole, "thumbnail"}, {PageCountRole, "pageCount"},
            {SearchHitsRole, "searchHits"}, {SearchRunningRole, "searchRunning"}, {HitPagesRole, "hitPages"},
            {SketchRole, "sketch"},       {SavingRole, "saving"},       {SearchMatchRole, "searchMatch"},
            {ReferenceRole, "isReference"}, {LocationRole, "location"}};
}

double TabManager::tallestPageAspect() const {
    double tallest = 0;
    for (const Tab& t: tabs) {
        Document* doc = t.session->getDocument();
        std::shared_lock lock(*doc);
        const size_t page = t.session->getCurrentPageNo();
        if (page < doc->getPageCount()) {
            const PageRef p = doc->getPage(page);
            if (p && p->getWidth() > 0) {
                tallest = std::max(tallest, p->getHeight() / p->getWidth());
            }
        }
    }
    return tallest > 0 ? std::clamp(tallest, 0.5, 1.6) : 1.414;
}

bool TabManager::anySaving() const {
    return std::any_of(tabs.begin(), tabs.end(), [](const Tab& t) { return t.session->isSaving(); });
}

int TabManager::rowOf(const DocumentSession* s) const {
    for (size_t i = 0; i < tabs.size(); ++i) {
        if (tabs[i].session.get() == s) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void TabManager::tabDataChanged(const DocumentSession* s, const QList<int>& roles) {
    if (int row = rowOf(s); row >= 0) {
        Q_EMIT dataChanged(index(row), index(row), roles);
    }
}

int TabManager::addTab(std::unique_ptr<DocumentSession> session) {
    Tab tab;
    tab.view = std::make_unique<CanvasView>(*session);
    if (session->hasFilePath()) {
        tab.versionPin = VersionCache::instance().pin(session->getFilePath());
    }
    tab.session = std::move(session);
    return insertTab(std::move(tab));
}

int TabManager::addTabBehind(std::unique_ptr<DocumentSession> session) {
    if (tabs.empty()) {
        return addTab(std::move(session));
    }
    Tab tab;
    tab.view = std::make_unique<CanvasView>(*session);
    if (session->hasFilePath()) {
        tab.versionPin = VersionCache::instance().pin(session->getFilePath());
    }
    tab.session = std::move(session);
    listenTo(tab);
    const int row = count();
    beginInsertRows(QModelIndex(), row, row);
    tabs.push_back(std::move(tab));
    endInsertRows();
    Q_EMIT countChanged();
    Q_EMIT dataChanged(index(row), index(row), {CurrentRole});  // (what it keeps of its rendered pages: CanvasMemory)
    return row;
}

void TabManager::listenTo(Tab& tab) {
    DocumentSession* s = tab.session.get();
    connect(s, &DocumentSession::modifiedChanged, this, [this, s] { tabDataChanged(s, {ModifiedRole, ThumbnailRole}); });
    connect(s, &DocumentSession::pdfPagesFailed, this, &TabManager::pdfPagesFailed);
    connect(s, &DocumentSession::savingChanged, this, [this, s] {
        tabDataChanged(s, {SavingRole});
        Q_EMIT savingChanged();
    });
    connect(s, &DocumentSession::filePathChanged, this,
            [this, s] { tabDataChanged(s, {TitleRole, FilePathRole, LocationRole, ThumbnailRole}); });
    const quint64 id = SessionRegistry::add(s);
    tab.view->setLinkSource([this, s](const md::obsidian::TypedLink& typed) {
        return linkSource ? linkSource(*s, typed) : std::vector<LinkSuggestion>();
    });
    // Pages not rendered yet show their stand-in on the canvas
    tab.view->setStandInSource([id, s](size_t page) { return PageSketches::instance().standIn(id, s->pageId(page)); });
    auto thumbnailChanged = [this, s] { tabDataChanged(s, {ThumbnailRole, PageCountRole, SketchRole}); };
    connect(s, &DocumentSession::pageRevisionsChanged, this, thumbnailChanged);
    connect(&s->search(), &DocumentSearch::changed, this, [this, s] { searchChanged(s, false); });
    connect(&s->search(), &DocumentSearch::finished, this, [this, s] { searchChanged(s, true); });
    connect(s, &DocumentSession::currentPageChanged, this, thumbnailChanged);
}

int TabManager::insertTab(Tab tab) {
    const int row = tabs.empty() ? 0 : current + 1;
    listenTo(tab);
    beginInsertRows(QModelIndex(), row, row);
    tabs.insert(tabs.begin() + row, std::move(tab));
    endInsertRows();
    Q_EMIT countChanged();
    const int old = current;
    current = row;
    backgroundChanged(old >= row ? old + 1 : old);
    Q_EMIT currentIndexChanged();
    Q_EMIT currentTabChanged();
    return row;
}

std::unique_ptr<TabManager::Tab> TabManager::takeTab(int index) {
    if (index < 0 || index >= count()) {
        return nullptr;
    }
    // It reports to its new list from now on
    DocumentSession* s = tabs[static_cast<size_t>(index)].session.get();
    disconnect(s, nullptr, this, nullptr);
    disconnect(&s->search(), nullptr, this, nullptr);
    searchPending.erase(s);

    forgetUsed(s);
    std::unique_ptr<Tab> tab;
    beginRemoveRows(QModelIndex(), index, index);
    tab = std::make_unique<Tab>(std::move(tabs[static_cast<size_t>(index)]));
    tabs.erase(tabs.begin() + index);
    endRemoveRows();
    const bool hadReference = std::exchange(tab->reference, nullptr) != nullptr;  // (it stays in this window)
    tab->selfView.reset();  // (its own document beside it: the split closes as well)
    Q_EMIT countChanged();
    const int old = current;
    if (current > index || current >= count()) {
        current = std::min(current - (current > index ? 1 : 0), count() - 1);
    }
    forgetReferencesTo(s);
    backgroundChanged(old);
    Q_EMIT currentIndexChanged();
    if (hadReference) {
        Q_EMIT referencesChanged();
    }
    Q_EMIT currentTabChanged();
    Q_EMIT savingChanged();
    return tab;
}

int TabManager::adoptTab(std::unique_ptr<Tab> tab) {
    if (!tab || !tab->session) {
        return -1;
    }
    return insertTab(std::move(*tab));
}

void TabManager::closeTab(int index) {
    if (index < 0 || index >= count()) {
        return;
    }
    const bool wasCurrent = index == current;
    forgetUsed(tabs[static_cast<size_t>(index)].session.get());
    rememberPlace(tabs[static_cast<size_t>(index)].session.get());
    searchPending.erase(tabs[static_cast<size_t>(index)].session.get());
    beginRemoveRows(QModelIndex(), index, index);
    Tab tab = std::move(tabs[static_cast<size_t>(index)]);
    tabs.erase(tabs.begin() + index);
    endRemoveRows();
    if (index < current || (wasCurrent && current == count())) {
        --current;
    }
    if (tabs.empty()) {
        current = -1;
    }
    forgetReferencesTo(tab.session.get());  // (its split closes)
    Q_EMIT countChanged();
    Q_EMIT currentIndexChanged();
    if (wasCurrent) {
        backgroundChanged(-1);
        Q_EMIT currentTabChanged();
    }
    // Destroy after the UI switched away from it (and after running thumbnail renders of it finished). A save that
    // runs is finished first (the UI waits for it before it closes a tab; this is the last resort), then its autosave
    // is not needed any more.
    SessionRegistry::remove(tab.session.get());
    disconnect(tab.session.get(), nullptr, this, nullptr);
    tab.session->waitForSaves();
    tab.session->deleteAutosaveFile();
    tab.selfView.reset();
    tab.view.reset();
    tab.session.reset();
    Q_EMIT savingChanged();
}

void TabManager::moveTab(int from, int to) {
    if (from < 0 || from >= count() || to < 0 || to >= count() || from == to) {
        return;
    }
    beginMoveRows(QModelIndex(), from, from, QModelIndex(), to > from ? to + 1 : to);
    Tab tab = std::move(tabs[static_cast<size_t>(from)]);
    tabs.erase(tabs.begin() + from);
    tabs.insert(tabs.begin() + to, std::move(tab));
    endMoveRows();
    if (current == from) {
        current = to;
    } else if (from < current && to >= current) {
        --current;
    } else if (from > current && to <= current) {
        ++current;
    }
    Q_EMIT currentIndexChanged();
}

void TabManager::setCurrentIndex(int index) {
    if (index < 0 || index >= count() || index == current) {
        return;
    }
    const int old = current;
    current = index;
    backgroundChanged(old);
    Q_EMIT currentIndexChanged();
    Q_EMIT currentTabChanged();
}

void TabManager::noteUsed() {
    const DocumentSession* s = session(current);
    if (!s || (!used.empty() && used.front() == s)) {
        return;
    }
    std::erase(used, s);
    used.insert(used.begin(), s);
}

void TabManager::forgetUsed(const DocumentSession* s) {
    std::erase(used, s);
}

std::vector<int> TabManager::usedOrder() const {
    std::vector<int> order;
    for (const DocumentSession* s: used) {
        if (const int row = rowOf(s); row >= 0) {
            order.push_back(row);
        }
    }
    // (tabs never shown yet, e.g. opened together in the background: after the used ones, in their order)
    for (int i = 0; i < count(); ++i) {
        if (std::find(order.begin(), order.end(), i) == order.end()) {
            order.push_back(i);
        }
    }
    return order;
}

int TabManager::previousUsed() const {
    const auto order = usedOrder();
    return order.size() > 1 && order.front() == current ? order[1] : -1;
}

void TabManager::backgroundChanged(int oldCurrent) {
    // (what the tab in the background keeps of its rendered pages: CanvasMemory)
    if (oldCurrent >= 0 && oldCurrent < count() && oldCurrent != current) {
        Q_EMIT dataChanged(index(oldCurrent), index(oldCurrent), {CurrentRole});
    }
    if (current >= 0) {
        Q_EMIT dataChanged(index(current), index(current), {CurrentRole});
    }
    referenceMarksChanged();  // (each tab has its own reference)
}

void TabManager::referenceMarksChanged() {
    if (count() > 0) {
        Q_EMIT dataChanged(index(0), index(count() - 1), {ReferenceRole});
    }
}

int TabManager::referenceOf(int index) const {
    if (index < 0 || index >= count()) {
        return -1;
    }
    const DocumentSession* ref = tabs[static_cast<size_t>(index)].reference;
    return ref ? rowOf(ref) : -1;
}

void TabManager::setReference(int index, int reference) {
    if (index < 0 || index >= count() || reference >= count()) {
        return;
    }
    Tab& tab = tabs[static_cast<size_t>(index)];
    DocumentSession* ref = reference >= 0 ? tabs[static_cast<size_t>(reference)].session.get() : nullptr;
    if (tab.reference == ref) {
        return;
    }
    tab.reference = ref;
    tab.referenceEditable = false;  // (another reference: for reading at first)
    std::unique_ptr<CanvasView> goes = std::move(tab.selfView);
    if (ref == tab.session.get()) {
        // A second view of the same document (its own page, zoom and selection), where the tab's view is
        tab.selfView = std::make_unique<CanvasView>(*tab.session);
        const quint64 id = SessionRegistry::idOf(ref);
        tab.selfView->setStandInSource(
                [id, ref](size_t page) { return PageSketches::instance().standIn(id, ref->pageId(page)); });
        tab.selfView->getViewController().scrollToPage(tab.view->currentPageNo());  // (once it has a size)
    }
    referenceMarksChanged();
    Q_EMIT referencesChanged();
    goes.reset();  // (after the window let go of it)
}

CanvasView* TabManager::referenceView(int index) const {
    if (index < 0 || index >= count()) {
        return nullptr;
    }
    const Tab& tab = tabs[static_cast<size_t>(index)];
    if (tab.selfView) {
        return tab.selfView.get();
    }
    return view(referenceOf(index));
}

bool TabManager::isSelfReference(int index) const {
    return index >= 0 && index < count() && tabs[static_cast<size_t>(index)].selfView != nullptr;
}

void TabManager::swapReference() {
    if (isSelfReference(current)) {
        // The same document on both sides: the views exchange their places (Back returns on each side)
        Tab& tab = tabs[static_cast<size_t>(current)];
        tab.view->swapPlacesWith(*tab.selfView);
        return;
    }
    const int ref = referenceOf(current);
    if (ref < 0) {
        return;
    }
    // The pair is the same, the other way round (and the other tab no longer shows it beside itself twice)
    tabs[static_cast<size_t>(ref)].reference = tabs[static_cast<size_t>(current)].session.get();
    tabs[static_cast<size_t>(ref)].referenceEditable = false;  // (the notes shown for reading at first)
    tabs[static_cast<size_t>(ref)].selfView.reset();           // (it showed itself beside it: not any more)
    tabs[static_cast<size_t>(current)].reference = nullptr;
    tabs[static_cast<size_t>(current)].referenceEditable = false;
    const int old = current;
    current = ref;
    backgroundChanged(old);
    Q_EMIT referencesChanged();
    Q_EMIT currentIndexChanged();
    Q_EMIT currentTabChanged();
}

bool TabManager::referenceEditable(int index) const {
    return index >= 0 && index < count() && tabs[static_cast<size_t>(index)].reference &&
           tabs[static_cast<size_t>(index)].referenceEditable;
}

void TabManager::setReferenceEditable(int index, bool on) {
    if (index >= 0 && index < count() && tabs[static_cast<size_t>(index)].reference &&
        std::exchange(tabs[static_cast<size_t>(index)].referenceEditable, on) != on) {
        Q_EMIT referencesChanged();
    }
}

void TabManager::forgetReferencesTo(const DocumentSession* s) {
    bool changed = false;
    for (Tab& t: tabs) {
        if (t.reference == s) {
            t.reference = nullptr;
            t.referenceEditable = false;
            t.selfView.reset();
            changed = true;
        }
    }
    if (changed) {
        referenceMarksChanged();
        Q_EMIT referencesChanged();
    }
}

int TabManager::indexOfFile(const fs::path& path) const {
    for (size_t i = 0; i < tabs.size(); ++i) {
        fs::path p = tabs[i].session->getFilePath();
        if (p.empty()) {
            p = tabs[i].session->shownFile();  // (a Markdown file shown, an image to write on)
        }
        if (p.empty()) {
            continue;
        }
        std::error_code ec;
        if (fs::equivalent(p, path, ec)) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

bool TabManager::isPristine(int index) const {
    const DocumentSession* s = session(index);
    return s && !s->hasFilePath() && s->shownFile().empty() && !s->isModified() && !s->getUndoRedoHandler()->canUndo() &&
           !s->getUndoRedoHandler()->canRedo() && s->getDocument()->getPdfFilepath().empty();
}

DocumentSession* TabManager::session(int index) const {
    return index >= 0 && index < count() ? tabs[static_cast<size_t>(index)].session.get() : nullptr;
}

CanvasView* TabManager::view(int index) const {
    return index >= 0 && index < count() ? tabs[static_cast<size_t>(index)].view.get() : nullptr;
}

}  // namespace xqt
