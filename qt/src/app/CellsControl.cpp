#include "CellsControl.h"

#include <algorithm>
#include <set>

#include <QQuickItem>

#include "canvas/CanvasView.h"
#include "canvas/ViewController.h"
#include "session/DocumentSession.h"
#include "session/TextFile.h"

#include "CellScript.h"
#include "CurrentDocument.h"
#include "MarkdownImages.h"
#include "MarkdownEditor.h"
#include "MarkdownSession.h"
#include "SourceControl.h"
#include "SourceDocument.h"

#ifdef XQT_HAVE_CALCULATOR
#include "Calculator.h"
#include "CalcCell.h"
#include "CalcEngine.h"
#include "CalcSession.h"
#include "CalcSheet.h"
#else
namespace xqt::calc {  // (the members' types)
class Sheet {};
class Session {};
}  // namespace xqt::calc
#endif

namespace xqt {

namespace {
constexpr int SOON = 350;       ///< the results follow after this (ms)
constexpr int MISTAKE = 1200;   ///< …a mistake in the line being written after this: it is not finished yet
constexpr int SETTLE = 1500;    ///< saving waits this long for them

/// How many `calc` cells there are among the first `count`
size_t sums(const std::vector<md::cells::Cell>& cells, size_t count) {
    return static_cast<size_t>(std::count_if(cells.begin(), cells.begin() + static_cast<std::ptrdiff_t>(count), [](const auto& c) { return c.language == "calc"; }));
}
}  // namespace

CellsControl::CellsControl(const WindowContext& window, SourceControl& sources, std::function<SourceDocument*()> panel,
                           std::function<MarkdownSession*()> panelPages):
        window(window), sources(sources), panel(std::move(panel)), panelPages(std::move(panelPages)) {
#ifdef XQT_HAVE_CALCULATOR
    soon.setSingleShot(true);
    connect(&soon, &QTimer::timeout, this, &CellsControl::calculate);
    // plot(…) in a cell is drawn as that of a script
    calc::Engine::setPlotter([](const calc::PlotAsk& ask, std::string& error) -> std::string {
        std::vector<plugins::PlotCurve> curves;
        for (const calc::PlotAsk::Curve& c: ask.curves) {
            curves.push_back({c.f, c.x, c.y, QString::fromStdString(c.label)});
        }
        QString why;
        const auto plot = plugins::plotOf(curves, ask.from, ask.to, QString::fromStdString(ask.xName), QString::fromStdString(ask.yName), why);
        error = why.toStdString();
        return plot ? plugins::svgOf(*plot) : std::string();
    });
#endif
    connect(&window.current, &CurrentDocument::changed, this, &CellsControl::look);
    connect(&window.current, &CurrentDocument::textEditingChanged, this, &CellsControl::look);
    connect(&window.current, &CurrentDocument::markdownCursorChanged, this, &CellsControl::look);
    connect(&window.current, &CurrentDocument::fileChanged, this, &CellsControl::look);
    connect(&sources, &SourceControl::currentChanged, this, &CellsControl::look);
    // Old outputs of `js` cells: looked for in a document that comes, and after its changes if it has such cells
    marksSoon.setSingleShot(true);
    connect(&marksSoon, &QTimer::timeout, this, &CellsControl::lookForStale);
    const auto again = [this] { marksSoon.start(SOON); };
    connect(&window.current, &CurrentDocument::changed, this, again);
    connect(&window.current, &CurrentDocument::fileChanged, this, again);
    connect(&window.current, &CurrentDocument::textEditingChanged, this, again);
    const auto ifSome = [this] {
        if (hasScripts) {
            marksSoon.start(SOON);
        }
    };
    connect(&window.current, &CurrentDocument::undoRedoChanged, this, ifSome);
    connect(&window.current, &CurrentDocument::pagesChanged, this, ifSome);
}

CellsControl::~CellsControl() = default;

bool CellsControl::available() {
#ifdef XQT_HAVE_CALCULATOR
    return true;
#else
    return false;
#endif
}

void CellsControl::setLocked(bool on) {
    if (locked != on) {
        if (on) {
            settle();
        }
        locked = on;
        look();
        lookForStale();
    }
}

// --- the text ------------------------------------------------------------------------------------------------------------

CellsControl::Place CellsControl::text() const {
    if (locked) {
        return {};
    }
    for (SourceDocument* d: {panel ? panel() : nullptr, sources.current()}) {
        if (d) {
            return d->editable() && d->language() == QLatin1String("markdown") ? Place{.source = d} : Place{};
        }
    }
    const CanvasView* view = window.view();
    MarkdownEditor* editor = view ? view->getMarkdownEditor() : nullptr;
    return editor && !editor->isPlain() ? Place{.page = editor} : Place{};
}

std::string CellsControl::textOf(const Place& p) { return p.source ? p.source->currentText().toStdString() : p.page ? p.page->text() : std::string(); }

size_t CellsControl::cursorOf(const Place& p) { return p.source ? p.source->cursorByte() : p.page ? p.page->cursorPosition() : 0; }

bool CellsControl::lowIn(const Place& p) const {
    CanvasView* view = p.page ? window.view() : nullptr;
    const auto page = view ? view->indexOf(&p.page->getPage()) : std::nullopt;
    if (!page) {
        return false;
    }
    const ViewController& v = view->getViewController();
    return view->pageViewRect(*page).top() + p.page->cursorRectOnPage().bottom() * v.zoom() > 0.55 * v.viewSize().height();
}

void CellsControl::applyBeside(const md::EditSet& edits) {
    if (place.source) {
        place.source->changeBeside(edits);
    } else if (place.page) {
        place.page->changeBeside(edits);
    }
}

void CellsControl::apply(const md::format::Edit& edit) {
    if (place.source) {
        place.source->change(edit);
    } else if (place.page) {
        place.page->applyEdit(edit);
    }
}

void CellsControl::look() {
    if (writingNow) {
        return;  // (its own change: write() goes on)
    }
    const Place now = text();
    const bool other = !(now == place) || (place && !placeAlive);
    if (other) {
        if (place && placeAlive) {
            // (one that is still there: its last results)
            disconnect(placeAlive, nullptr, this, nullptr);
            // (one in the panel is on its pages already: AppController::endMarkdown)
            if (place.source && place.source->editable() && place.source != sources.besideSource()) {
                settle();
            }
        }
        place = now;
        placeAlive = place.source ? static_cast<QObject*>(place.source) : place.page ? window.view() : nullptr;
        seen.clear();
        cells.clear();
        texts.clear();
        above.clear();
        joined.clear();
        hadSums = false;
        soon.stop();
        if (place.source) {
            connect(place.source, &SourceDocument::edited, this, &CellsControl::look);
            connect(place.source, &SourceDocument::cursorMoved, this, &CellsControl::look);
            connect(place.source, &SourceDocument::editableChanged, this, &CellsControl::look);
        } else if (place.page) {
            // (its last results before it is done)
            connect(window.view(), &CanvasView::markdownEnds, this, [this] {
                settle();
                place = {};
                placeAlive = nullptr;
                disconnect(sender(), nullptr, this, nullptr);
            });
        }
    }
    if (std::string t = textOf(place); other || t != seen) {
        seen = std::move(t);
        allProblem.clear();
        cells = place ? md::cells::find(seen) : std::vector<md::cells::Cell>();
        joined.clear();
        hasScripts = hasScripts || std::any_of(cells.begin(), cells.end(), [](const auto& c) { return c.language == "js"; });
        if (hasScripts) {
            marksSoon.start(SOON);
        }
        sinceEdit.start();
        if (texts.empty() && !cells.empty()) {
            readOthers();
        }
        hadSums = hadSums || std::any_of(cells.begin(), cells.end(), [](const auto& c) { return c.language == "calc"; });
        if (available() && hadSums) {
            soon.start(SOON);
        } else {
            soon.stop();
        }
    }
    lookAtCursor();
    if (other) {
        Q_EMIT changed();
    }
}

void CellsControl::lookAtCursor() {
    QVariantMap now;
    const size_t cursor = cursorOf(place);
    if (const auto at = md::cells::at(cells, cursor); place && at) {
        const md::cells::Cell& c = cells[*at];
        now = {{"language", QString::fromStdString(c.language)},
               {"index", static_cast<int>(*at)},
               {"problem", QString()},
               {"line", 0},
               {"changed", c.output == md::cells::Cell::Output::Changed},
               {"low", lowIn(place)}};
        if (c.language == "js") {
            const std::string sum = md::cells::sourceSum(whole(), above.size() + *at);
            const bool here = last.where && last.where == placeAlive && !last.sums.empty();
            now["running"] = (here && runner && runner->busy() && last.sums.back() == sum) || all;
            const auto isScript = [](const md::cells::Cell& one) { return one.language == "js"; };
            auto scripts = std::count_if(cells.begin(), cells.end(), isScript);
            for (const CellText& t: texts) {
                scripts += t.written ? 0 : std::count_if(t.cells.begin(), t.cells.end(), isScript);
            }
            now["several"] = scripts > 1;
            now["outdated"] = md::cells::outdated(whole(), above.size() + *at) || (window.session() && plotsDiffer(*window.session(), c));
            if (here && !last.error.isEmpty() && last.cell >= 0 && last.cell < static_cast<int>(last.sums.size())) {
                // (in the cell it is in; at the one that was asked for: that it is in an earlier one)
                if (last.sums[static_cast<size_t>(last.cell)] == sum) {
                    now["problem"] = last.error;
                    now["line"] = last.line;
                } else if (last.sums.back() == sum) {
                    now["problem"] = last.line > 0 ? tr("In a cell above, line %1: %2").arg(last.line).arg(last.error) : tr("In a cell above: %1").arg(last.error);
                }
            } else if (here && last.sums.back() == sum) {
                now["note"] = last.note;
            }
            if (now["problem"].toString().isEmpty() && !allProblem.isEmpty()) {
                now["problem"] = allProblem;
            }
        }
#ifdef XQT_HAVE_CALCULATOR
        if (c.language == "calc") {  // (as the text says now, not as the last results are)
            now["digits"] = md::cells::digitsOf(whole(), above.size() + *at).value_or(calc::DECIMALS);
        }
        const size_t number = sums(above, above.size()) + sums(cells, *at);
        if (c.language == "calc" && sheet && number < sheet->cells().size() && sheet->cells()[number].code == c.code) {
            // What is wrong in the line of the cursor, else the first thing
            const auto& all = sheet->cells()[number].troubles;
            const int line = md::cells::lineOf(seen, c, cursor);
            auto it = std::find_if(all.begin(), all.end(), [&](const auto& t) { return line >= t.line && line < t.line + t.lines; });
            it = it == all.end() ? all.begin() : it;
            if (it != all.end() && !(soon.isActive() && it->line == line)) {
                now["problem"] = it->words + (it->code.starts_with("missing:") ? furtherDown(it->code.substr(8), *at, it->line) : QString());
                now["line"] = it->line + 1;
            } else if (it == all.end() && !plotProblem.isEmpty() && !sheet->cells()[number].plots.empty()) {
                now["note"] = plotProblem;
            } else if (it == all.end()) {
                const auto& notes = sheet->cells()[number].notes;
                auto n = std::find_if(notes.begin(), notes.end(), [&](const auto& t) { return line >= t.line && line < t.line + t.lines; });
                n = n == notes.end() ? notes.begin() : n;
                if (n != notes.end()) {
                    now["note"] = tr("Line %1: %2").arg(n->line + 1).arg(n->words);
                }
            }
        } else if (c.language == "calc" && shown.value("index") == now["index"]) {
            // (being calculated: what was wrong stays until it is known)
            now["problem"] = shown.value("problem");
            now["line"] = shown.value("line");
            if (shown.contains("note")) {
                now["note"] = shown.value("note");
            }
        }
#endif
    }
    if (now != shown) {
        shown = now;
        Q_EMIT changed();
    }
}

// --- the results -----------------------------------------------------------------------------------------------------------

#ifdef XQT_HAVE_CALCULATOR
template <class Calculated>
std::optional<md::Replacement> CellsControl::written(const std::string& text, const md::cells::Cell& c, const Calculated& r) {
    if (r.plots.empty()) {
        return md::cells::write(text, c, r.output);
    }
    if (c.output == md::cells::Cell::Output::Changed) {
        return std::nullopt;
    }
    std::vector<const std::string*> shownIn{&text};
    for (const CellText& t: texts) {
        const std::string& one = t.written ? seen : t.text;
        if (one != text) {
            shownIn.push_back(&one);
        }
    }
    // Which pictures they are is said by their checksum, in the text and in the files: a text whose edit was undone gets its own again
    std::string all, body = r.output;
    for (const std::string& svg: r.plots) {
        all += svg;
    }
    const std::string ranAs = md::cells::checksum(all);
    const std::vector<std::string> old = plotsOf(c, shownIn);
    DocumentSession* document = window.session();
    for (size_t i = 0; i < r.plots.size(); ++i) {
        const std::string before = i < old.size() ? old[i] : std::string();
        std::optional<std::string> link;
        QString error;
        if (document && !before.empty() && MarkdownImages::plotRun(*document, before) == ranAs) {
            link = before;
        } else if (document) {
            link = MarkdownImages::savePlot(*document, r.plots[i], ranAs, before, error);
            if (link && *link == before) {
                showAgain(*link);
            }
        }
        const std::string place = calc::Sheet::plotPlace(i);
        const size_t at = body.find(place);
        if (link) {
            body.replace(at, place.size(), MarkdownImages::markdownFor(*link));
        } else {
            plotProblem = error;
            const size_t end = std::min(body.find_first_not_of('\n', at + place.size()), body.size());
            body.erase(at, end - at);
        }
    }
    while (body.ends_with('\n')) {
        body.pop_back();
    }
    return md::cells::write(text, c, body, plotProblem.isEmpty() ? ranAs : std::string());
}
#endif

void CellsControl::calculate() {
#ifdef XQT_HAVE_CALCULATOR
    if (!place || !placeAlive) {
        return;
    }
    if (place.page ? place.page->composing() : !place.source->property("composing").toString().isEmpty()) {
        soon.start(SOON);  // (an input method is at a word)
        return;
    }
    readOthers();
    forAll = false;
    sheetNow().setCells(codes(false));
#endif
}

void CellsControl::calculated() {
#ifdef XQT_HAVE_CALCULATOR
    if (forAll) {
        writeOthers();
        return;
    }
    if (write(false) && hadSums && std::any_of(texts.begin(), texts.end(), [](const CellText& t) { return !t.written; })) {
        // (those above it change nothing here, but may have no results yet)
        forAll = true;
        sheetNow().setCells(codes(true));
    }
#endif
}

MarkdownSession* CellsControl::pages() const {
    return place.page ? &place.page->pages() : place.source && place.source == sources.besideSource() && panelPages ? panelPages() : nullptr;
}

void CellsControl::readOthers() {
    MarkdownSession* p = pages();
    texts = p ? cellTexts(p->document(), p) : std::vector<CellText>();
    above.clear();
    joined.clear();
    for (const CellText& t: texts) {
        if (t.written) {
            break;
        }
        above.insert(above.end(), t.cells.begin(), t.cells.end());
    }
}

const std::vector<md::cells::Cell>& CellsControl::whole() const {
    if (above.empty()) {
        return cells;
    }
    if (joined.empty()) {
        joined = above;
        joined.insert(joined.end(), cells.begin(), cells.end());
    }
    return joined;
}

std::vector<std::string> CellsControl::codes(bool all) const {
    std::vector<std::string> out;
    const auto add = [&out](const std::vector<md::cells::Cell>& from) {
        for (const md::cells::Cell& c: from) {
            if (c.language == "calc") {
                out.push_back(c.code);
            }
        }
    };
    if (!all || texts.empty()) {
        add(above);
        add(cells);
        return out;
    }
    for (const CellText& t: texts) {
        add(t.written ? cells : t.cells);
    }
    return out;
}

calc::Sheet& CellsControl::sheetNow() {
    if (!sheet) {
        sheet = std::make_unique<calc::Sheet>();
#ifdef XQT_HAVE_CALCULATOR
        connect(sheet.get(), &calc::Sheet::calculated, this, &CellsControl::calculated);
#endif
    }
    return *sheet;
}

void CellsControl::writeOthers() {
#ifdef XQT_HAVE_CALCULATOR
    MarkdownSession* p = pages();
    if (!p || writingNow || textOf(place) != seen) {
        return;
    }
    if (place.source && p->text() != seen) {
        p->update(seen);  // (the panel's text goes to its pages a little later than it is typed)
    }
    if (!p->changed()) {
        return;  // (nothing was written here: nothing changes elsewhere)
    }
    const auto& done = sheet->cells();
    size_t number = 0;
    bool some = false;
    writingNow = true;
    for (const CellText& t: texts) {
        md::EditSet edits;
        for (const md::cells::Cell& c: t.written ? cells : t.cells) {
            if (c.language != "calc") {
                continue;
            }
            if (number >= done.size() || done[number].code != c.code) {
                number = done.size();
                break;
            }
            const calc::Sheet::Cell& r = done[number++];
            if (t.written || (r.late && c.output == md::cells::Cell::Output::Ours)) {
                continue;
            }
            if (auto edit = written(t.text, c, r)) {
                edits.push_back(std::move(*edit));
            }
        }
        if (!edits.empty()) {
            some = p->changeOther(t.target.page, t.target.pageText, t.target.box, md::applied(t.text, edits)) || some;
        }
    }
    writingNow = false;
    if (some) {
        readOthers();
    }
#endif
}

QString CellsControl::furtherDown(const std::string& name, size_t cell, int line) const {
#ifdef XQT_HAVE_CALCULATOR
    const auto defines = [&](const md::cells::Cell& c, int from) {
        const std::vector<calc::CellLine> all = c.language == "calc" ? calc::readCell(c.code) : std::vector<calc::CellLine>();
        return std::any_of(all.begin(), all.end(), [&](const calc::CellLine& l) { return l.line > from && l.name.substr(0, l.name.find('(')) == name; });
    };
    bool found = false, below = false;
    for (size_t i = cell; i < cells.size() && !found; ++i) {
        found = defines(cells[i], i == cell ? line : -1);
    }
    for (const CellText& t: texts) {
        for (const md::cells::Cell& c: t.cells) {
            found = found || (below && defines(c, -1));
        }
        below = below || t.written;
    }
    return found ? u' ' + tr("It is defined further down: cells are calculated from top to bottom") : QString();
#else
    Q_UNUSED(name)
    Q_UNUSED(cell)
    Q_UNUSED(line)
    return {};
#endif
}

bool CellsControl::write(bool now) {
#ifdef XQT_HAVE_CALCULATOR
    if (!place || !placeAlive || writingNow || textOf(place) != seen) {
        return false;
    }
    const auto& done = sheet->cells();
    const size_t cursor = cursorOf(place);
    md::EditSet edits;
    std::vector<std::pair<const md::cells::Cell*, const calc::Sheet::Cell*>> results;
    size_t number = sums(above, above.size());
    bool wait = false;
    for (const md::cells::Cell& c: cells) {
        if (c.language != "calc") {
            continue;
        }
        if (number >= done.size() || done[number].code != c.code) {
            break;  // (the text went on: they come again)
        }
        const calc::Sheet::Cell& r = done[number++];
        if (r.late && c.output == md::cells::Cell::Output::Ours) {
            continue;  // (a slower computer takes no result away)
        }
        if (!now && sinceEdit.elapsed() < MISTAKE && cursor >= c.begin && cursor <= c.end) {
            const int line = md::cells::lineOf(seen, c, cursor);
            wait = wait || std::any_of(r.troubles.begin(), r.troubles.end(), [&](const auto& t) { return line >= t.line && line < t.line + t.lines; });
        }
        results.emplace_back(&c, &r);
    }
    if (wait) {
        soon.start(MISTAKE - static_cast<int>(std::min<qint64>(sinceEdit.elapsed(), MISTAKE)) + 1);
        return false;
    }
    // A step that was undone could not be done again after a change of the source: they wait for the next edit, or until it is saved
    if (now || !place.source || !place.source->canRedo()) {
        plotProblem.clear();
        for (const auto& [cell, result]: results) {
            if (auto edit = written(seen, *cell, *result)) {
                edits.push_back(std::move(*edit));
            }
        }
    }
    if (!edits.empty()) {
        writingNow = true;
        applyBeside(edits);
        writingNow = false;
        seen = textOf(place);
        cells = md::cells::find(seen);
        joined.clear();
    }
    lookAtCursor();
    return true;
#else
    Q_UNUSED(now)
    return false;
#endif
}

void CellsControl::settle() {
    if (hadSums) {
        bring();
    }
}

void CellsControl::bring() {
#ifdef XQT_HAVE_CALCULATOR
    if (!place || !placeAlive || writingNow) {
        return;
    }
    if (std::string t = textOf(place); t != seen) {
        seen = std::move(t);
        cells = md::cells::find(seen);
    }
    soon.stop();
    readOthers();
    forAll = true;
    {
        const QSignalBlocker quiet(&sheetNow());
        sheet->setCells(codes(true));
        sheet->finish(SETTLE);
    }
    write(true);
    writeOthers();
#endif
}

void CellsControl::writeAnew() {
    const auto at = place ? md::cells::at(cells, cursorOf(place)) : std::nullopt;
    if (!at || cells[*at].output != md::cells::Cell::Output::Changed) {
        return;
    }
    const md::EditSet edits = md::cells::release(seen, cells[*at]);
    if (edits.empty()) {
        return;
    }
    const bool script = cells[*at].language == "js";
    applyStep(edits);
    look();
    script ? run() : settle();
}

void CellsControl::applyStep(const md::EditSet& edits) {
    if (edits.empty()) {
        return;
    }
    const size_t from = edits.front().at, to = edits.back().at + edits.back().removed.size();
    md::EditSet inside = edits;
    for (md::Replacement& e: inside) {
        e.at -= from;
    }
    const size_t cursor = md::movedBy(edits, cursorOf(place));
    apply({from, to, md::applied(seen.substr(from, to - from), inside), cursor, cursor});
}

// --- `js` cells -------------------------------------------------------------------------------------------------------------

void CellsControl::run() {
    if (!place || !placeAlive || (runner && runner->busy())) {
        return;
    }
    bring();  // (the values of the `calc` cells above)
    const auto at = md::cells::at(cells, cursorOf(place));
    if (!at || cells[*at].language != "js") {
        return;
    }
    last = {};
    allProblem.clear();
    last.where = placeAlive;
    std::vector<plugins::CellCode> codes;
    size_t calcs = 0;
    const std::vector<md::cells::Cell>& all = whole();
    for (size_t i = 0; i <= above.size() + *at; ++i) {
        if (all[i].language == "calc") {
            ++calcs;
            continue;
        }
        codes.push_back(codeOf(all[i], calcs));
        last.sums.push_back(md::cells::sourceSum(all, i));
        last.above += i < above.size() ? 1 : 0;
    }
    runnerNow().run(std::move(codes));
    lookAtCursor();
}

plugins::CellRunner& CellsControl::runnerNow() {
    if (!runner) {
        runner = std::make_unique<plugins::CellRunner>();
        connect(runner.get(), &plugins::CellRunner::done, this, [this](const plugins::CellRun& result) { all ? allRanWith(result) : ran(result); });
    }
    return *runner;
}

plugins::CellCode CellsControl::codeOf(const md::cells::Cell& cell, size_t calcs) const {
    plugins::CellCode code{QString::fromStdString(cell.code), {}};
#ifdef XQT_HAVE_CALCULATOR
    if (sheet && calcs > 0) {
        // (a number, a list, or a list of rows)
        for (const auto& [name, rows]: sheet->numbers(calcs)) {
            QVariantList list;
            for (const auto& row: rows) {
                QVariantList one(row.begin(), row.end());
                list.append(row.size() == 1 ? one.front() : QVariant(one));
            }
            code.values.insert(QString::fromStdString(name), list.size() == 1 ? list.front() : QVariant(list));
        }
    }
#else
    Q_UNUSED(calcs)
#endif
    return code;
}

std::vector<std::string> CellsControl::plotsOf(const md::cells::Cell& c, const std::vector<const std::string*>& texts) {
    std::vector<std::string> out;
    if (c.output == md::cells::Cell::Output::Ours) {
        for (const std::string& link: md::cells::pictures(c)) {
            int shown = 0;
            for (const std::string* t: texts) {
                for (size_t at = t->find(link); at != std::string::npos; at = t->find(link, at + 1)) {
                    ++shown;
                }
            }
            out.push_back(shown == 1 ? link : std::string());
        }
    }
    return out;
}

void CellsControl::showAgain(const std::string& picture) {
    if (picturesChanged) {
        QMetaObject::invokeMethod(this, [this, picture] { picturesChanged(picture); }, Qt::QueuedConnection);
    }
}

std::optional<std::string> CellsControl::outputOf(const std::vector<plugins::CellItem>& output, const md::cells::Cell& c, const std::string& ranAs,
                                                  const std::vector<const std::string*>& texts, QString& error) {
    const std::vector<std::string> old = plotsOf(c, texts);  // (the same files again)
    DocumentSession* document = window.session();
    size_t plot = 0;
    return plugins::markdownOf(output, [&](const plugins::CellPlot& p) -> std::optional<std::string> {
        const std::string before = plot < old.size() ? old[plot] : std::string();
        ++plot;
        const auto link = document ? MarkdownImages::savePlot(*document, plugins::svgOf(p), ranAs, before, error) : std::nullopt;
        if (!link) {
            return std::nullopt;
        }
        if (*link == before) {
            showAgain(*link);
        }
        return MarkdownImages::markdownFor(*link);  // (its title is in the picture: here it would be a caption too)
    });
}

void CellsControl::ran(const plugins::CellRun& result) {
    if (!place || !placeAlive || last.where != placeAlive) {
        last = {};  // (the text is no longer written here)
        lookAtCursor();
        return;
    }
    look();
    if (!result.error.isEmpty()) {
        // (what it gave before stays, and is outdated)
        last.error = result.error;
        last.cell = std::max(0, result.cell);
        last.line = result.line;
        lookAtCursor();
        return;
    }
    std::vector<const std::string*> shownIn{&seen};
    for (const CellText& t: texts) {
        if (!t.written) {
            shownIn.push_back(&t.text);
        }
    }
    md::EditSet edits;
    size_t number = last.above;  // (the outputs in the texts before are left as they are)
    for (size_t i = 0; i < cells.size() && number < last.sums.size(); ++i) {
        if (cells[i].language != "js") {
            continue;
        }
        const std::string sum = md::cells::sourceSum(whole(), above.size() + i);
        if (sum != last.sums[number]) {
            last.note = tr("The text was changed while it ran: run it again");
            // (said at the cell that was asked for, as it is now)
            for (size_t j = i, n = number; j < cells.size(); ++j) {
                if (cells[j].language == "js" && n++ + 1 == last.sums.size()) {
                    last.sums.back() = md::cells::sourceSum(whole(), above.size() + j);
                    break;
                }
            }
            edits.clear();
            break;
        }
        const bool asked = number + 1 == last.sums.size();
        if (cells[i].output != md::cells::Cell::Output::Changed && (asked || cells[i].output == md::cells::Cell::Output::None || md::cells::outdated(whole(), above.size() + i) ||
                                                                                 (window.session() && plotsDiffer(*window.session(), cells[i])))) {
            QString error;
            const auto body = outputOf(result.outputs[number], cells[i], sum, shownIn, error);
            if (!body) {
                last.error = error;
                last.cell = static_cast<int>(number);
                edits.clear();
                break;
            }
            if (asked && body->empty()) {
                last.note = tr("It printed nothing. print(value) writes a value here");
            }
            if (auto edit = md::cells::write(seen, cells[i], *body, sum)) {
                edits.push_back(std::move(*edit));
            }
        }
        ++number;
    }
    applyStep(edits);
    look();
    lookAtCursor();
    lookForStale();
}

// --- the calculator --------------------------------------------------------------------------------------------------------

bool CellsControl::openInCalculator() {
#ifdef XQT_HAVE_CALCULATOR
    const auto at = place ? md::cells::at(cells, cursorOf(place)) : std::nullopt;
    auto* c = calculator ? qobject_cast<calc::Calculator*>(calculator()) : nullptr;
    DocumentSession* document = window.session();
    if (!at || !c || !document) {
        return false;
    }
    settle();
    if (!sheet) {
        return false;
    }
    const QString name = QString::fromStdString(document->getFilePath().empty() ? (document->textFile() ? document->textFile()->path().filename().string() : std::string()) :
                                                                                  document->getFilePath().filename().string());
    std::unique_ptr<calc::Session>& session = given[document];
    if (!session) {
        session = std::make_unique<calc::Session>();
        connect(document, &QObject::destroyed, this, [this](QObject* gone) { given.erase(gone); });
    }
    session->setName(name.isEmpty() ? tr("This document") : name);
    sheet->give(sums(above, above.size()) + sums(cells, *at + 1), session.get());
    c->use(session.get());
    return true;
#else
    return false;
#endif
}

QVariantMap CellsControl::linesOf(const QVariantList& entries, bool ofPro) const {
#ifdef XQT_HAVE_CALCULATOR
    const auto* c = calculator ? qobject_cast<const calc::Calculator*>(calculator()) : nullptr;
    if (!c || !place) {
        return {};
    }
    std::vector<int> chosen;
    for (const QVariant& e: entries) {
        chosen.push_back(e.toInt());
    }
    std::sort(chosen.begin(), chosen.end());
    // What the text has at the cursor: the cells above it, and the lines above it in its own
    std::set<std::string> known;
    const size_t cursor = cursorOf(place);
    for (size_t i = 0; i < above.size() + cells.size(); ++i) {
        const bool before = i < above.size();
        const md::cells::Cell& cell = before ? above[i] : cells[i - above.size()];
        if (cell.language != "calc" || (!before && cell.begin > cursor)) {
            continue;
        }
        const bool here = !before && cursor < cell.codeEnd;
        const int line = here ? md::cells::lineOf(seen, cell, cursor) : 0;
        for (const calc::CellLine& l: calc::readCell(cell.code)) {
            if (!l.name.empty() && l.error.empty() && (!here || l.line <= line)) {
                known.insert(l.name.substr(0, l.name.find('(')));
            }
        }
    }
    const calc::CellLines lines = c->cellLines(chosen, known, ofPro);
    QStringList all, along;
    for (const std::string& l: lines.lines) {
        all.append(QString::fromStdString(l));
    }
    for (const std::string& l: lines.along) {
        along.append(QString::fromStdString(l));
    }
    return {{"lines", all}, {"along", along}};
#else
    Q_UNUSED(entries)
    Q_UNUSED(ofPro)
    return {};
#endif
}

void CellsControl::setDigits(int decimals) {
#ifdef XQT_HAVE_CALCULATOR
    const auto at = md::cells::at(cells, cursorOf(place));
    if (!place || !placeAlive || !at || cells[*at].language != "calc") {
        return;
    }
    if (const auto edit = md::cells::setDigits(seen, cells[*at].begin, std::clamp(decimals, 0, calc::MOST_DECIMALS))) {
        applyStep({*edit});
        look();
    }
#else
    Q_UNUSED(decimals)
#endif
}

void CellsControl::insertLines(const QStringList& lines) {
    if (!place || lines.isEmpty()) {
        return;
    }
    std::vector<std::string> all;
    for (const QString& l: lines) {
        all.push_back(l.toStdString());
    }
    apply(md::cells::insertLines(textOf(place), cursorOf(place), all));
    look();
}

}  // namespace xqt
