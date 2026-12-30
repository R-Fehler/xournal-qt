#include "CellsControl.h"

#include <algorithm>
#include <set>

#include <QQuickItem>
#include <QRegularExpression>

#include "canvas/CanvasView.h"
#include "canvas/ViewController.h"
#include "session/DocumentSession.h"
#include "session/TextFile.h"

#include "CellScript.h"
#include "CurrentDocument.h"
#include "MarkdownImages.h"
#include "MarkdownEditor.h"
#include "SourceControl.h"
#include "SourceDocument.h"

#ifdef XQT_HAVE_CALCULATOR
#include "Calculator.h"
#include "CalcCell.h"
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
}  // namespace

CellsControl::CellsControl(const WindowContext& window, SourceControl& sources, std::function<SourceDocument*()> panel):
        window(window), sources(sources), panel(std::move(panel)) {
#ifdef XQT_HAVE_CALCULATOR
    soon.setSingleShot(true);
    connect(&soon, &QTimer::timeout, this, &CellsControl::calculate);
#endif
    connect(&window.current, &CurrentDocument::changed, this, &CellsControl::look);
    connect(&window.current, &CurrentDocument::textEditingChanged, this, &CellsControl::look);
    connect(&window.current, &CurrentDocument::markdownCursorChanged, this, &CellsControl::look);
    connect(&window.current, &CurrentDocument::fileChanged, this, &CellsControl::look);
    connect(&sources, &SourceControl::currentChanged, this, &CellsControl::look);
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
            if (place.source && place.source->editable()) {
                settle();
            }
        }
        place = now;
        placeAlive = place.source ? static_cast<QObject*>(place.source) : place.page ? window.view() : nullptr;
        seen.clear();
        cells.clear();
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
        cells = place ? md::cells::find(seen) : std::vector<md::cells::Cell>();
        sinceEdit.start();
        if (available() && std::any_of(cells.begin(), cells.end(), [](const auto& c) { return c.language == "calc"; })) {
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
            const std::string sum = md::cells::sourceSum(cells, *at);
            const bool here = last.where && last.where == placeAlive && !last.sums.empty();
            now["running"] = here && runner && runner->busy() && last.sums.back() == sum;
            now["outdated"] = md::cells::outdated(cells, *at);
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
        }
#ifdef XQT_HAVE_CALCULATOR
        const auto number = static_cast<size_t>(
                std::count_if(cells.begin(), cells.begin() + static_cast<std::ptrdiff_t>(*at), [](const auto& one) { return one.language == "calc"; }));
        if (c.language == "calc" && sheet && number < sheet->cells().size() && sheet->cells()[number].code == c.code) {
            // What is wrong in the line of the cursor, else the first thing
            const auto& all = sheet->cells()[number].troubles;
            const int line = md::cells::lineOf(seen, c, cursor);
            auto it = std::find_if(all.begin(), all.end(), [&](const auto& t) { return line >= t.line && line < t.line + t.lines; });
            it = it == all.end() ? all.begin() : it;
            if (it != all.end() && !(soon.isActive() && it->line == line)) {
                now["problem"] = it->words;
                now["line"] = it->line + 1;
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

void CellsControl::calculate() {
#ifdef XQT_HAVE_CALCULATOR
    if (!place || !placeAlive) {
        return;
    }
    if (place.page ? place.page->composing() : !place.source->property("composing").toString().isEmpty()) {
        soon.start(SOON);  // (an input method is at a word)
        return;
    }
    if (!sheet) {
        sheet = std::make_unique<calc::Sheet>();
        connect(sheet.get(), &calc::Sheet::calculated, this, [this] { write(false); });
    }
    std::vector<std::string> codes;
    for (const md::cells::Cell& c: cells) {
        if (c.language == "calc") {
            codes.push_back(c.code);
        }
    }
    sheet->setCells(codes);
#endif
}

void CellsControl::write(bool now) {
#ifdef XQT_HAVE_CALCULATOR
    if (!place || !placeAlive || writingNow || textOf(place) != seen) {
        return;
    }
    const auto& done = sheet->cells();
    const size_t cursor = cursorOf(place);
    md::EditSet edits;
    size_t number = 0;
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
        if (auto edit = md::cells::write(seen, c, r.output)) {
            edits.push_back(std::move(*edit));
        }
    }
    if (wait) {
        soon.start(MISTAKE - static_cast<int>(std::min<qint64>(sinceEdit.elapsed(), MISTAKE)) + 1);
        return;
    }
    // A step that was undone could not be done again after a change of the source: they wait for the next edit, or until it is saved
    if (!edits.empty() && (now || !place.source || !place.source->canRedo())) {
        writingNow = true;
        applyBeside(edits);
        writingNow = false;
        seen = textOf(place);
        cells = md::cells::find(seen);
    }
    lookAtCursor();
#else
    Q_UNUSED(now)
#endif
}

void CellsControl::settle() {
#ifdef XQT_HAVE_CALCULATOR
    if (!place || !placeAlive || writingNow || std::none_of(cells.begin(), cells.end(), [](const auto& c) { return c.language == "calc"; })) {
        return;
    }
    if (std::string t = textOf(place); t != seen) {
        seen = std::move(t);
        cells = md::cells::find(seen);
    }
    soon.stop();
    if (!sheet) {
        sheet = std::make_unique<calc::Sheet>();
        connect(sheet.get(), &calc::Sheet::calculated, this, [this] { write(false); });
    }
    std::vector<std::string> codes;
    for (const md::cells::Cell& c: cells) {
        if (c.language == "calc") {
            codes.push_back(c.code);
        }
    }
    {
        const QSignalBlocker quiet(sheet.get());
        sheet->setCells(codes);
        sheet->finish(SETTLE);
    }
    write(true);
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
    settle();  // (the values of the `calc` cells above)
    const auto at = md::cells::at(cells, cursorOf(place));
    if (!at || cells[*at].language != "js") {
        return;
    }
    last = {};
    last.where = placeAlive;
    std::vector<plugins::CellCode> codes;
    size_t calcs = 0;
    for (size_t i = 0; i <= *at; ++i) {
        if (cells[i].language == "calc") {
            ++calcs;
            continue;
        }
        plugins::CellCode code{QString::fromStdString(cells[i].code), {}};
#ifdef XQT_HAVE_CALCULATOR
        if (sheet && calcs > 0) {
            // (a number, a list, or a list of rows)
            for (const auto& [name, rows]: sheet->numbers(calcs)) {
                QVariantList all;
                for (const auto& row: rows) {
                    QVariantList one(row.begin(), row.end());
                    all.append(row.size() == 1 ? one.front() : QVariant(one));
                }
                code.values.insert(QString::fromStdString(name), all.size() == 1 ? all.front() : QVariant(all));
            }
        }
#endif
        codes.push_back(std::move(code));
        last.sums.push_back(md::cells::sourceSum(cells, i));
    }
    if (!runner) {
        runner = std::make_unique<plugins::CellRunner>();
        connect(runner.get(), &plugins::CellRunner::done, this, &CellsControl::ran);
    }
    runner->run(std::move(codes));
    lookAtCursor();
}

std::optional<std::string> CellsControl::outputOf(const plugins::CellRun& result, size_t number, size_t index, QString& error) {
    // The links of the plots it has now, in order: the same files again, unless something else shows them too
    static const QRegularExpression picture(QStringLiteral(R"(^!\[(?:[^\]\\]|\\.)*\]\((\S+)\)$)"), QRegularExpression::MultilineOption);
    std::vector<std::string> old;
    if (const md::cells::Cell& c = cells[index]; c.output == md::cells::Cell::Output::Ours) {
        for (auto it = picture.globalMatch(QString::fromStdString(c.body)); it.hasNext();) {
            const std::string link = it.next().captured(1).toStdString();
            const size_t first = seen.find(link);
            old.push_back(first != std::string::npos && seen.find(link, first + 1) == std::string::npos ? link : std::string());
        }
    }
    DocumentSession* document = window.session();
    size_t plot = 0;
    return plugins::markdownOf(result.outputs[number], [&](const plugins::CellPlot& p) -> std::optional<std::string> {
        const std::string before = plot < old.size() ? old[plot] : std::string();
        ++plot;
        const auto link = document ? MarkdownImages::savePlot(*document, plugins::svgOf(p), before, error) : std::nullopt;
        if (!link) {
            return std::nullopt;
        }
        if (*link == before && picturesChanged) {
            const std::string again = *link;
            QMetaObject::invokeMethod(this, [this, again] { picturesChanged(again); }, Qt::QueuedConnection);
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
    md::EditSet edits;
    size_t number = 0;
    for (size_t i = 0; i < cells.size() && number < last.sums.size(); ++i) {
        if (cells[i].language != "js") {
            continue;
        }
        const std::string sum = md::cells::sourceSum(cells, i);
        if (sum != last.sums[number]) {
            last.note = tr("The text was changed while it ran: run it again");
            edits.clear();
            break;
        }
        const bool asked = number + 1 == last.sums.size();
        if (cells[i].output != md::cells::Cell::Output::Changed && (asked || cells[i].output == md::cells::Cell::Output::None || md::cells::outdated(cells, i))) {
            QString error;
            const auto body = outputOf(result, number, i, error);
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
    const auto count = static_cast<size_t>(
            std::count_if(cells.begin(), cells.begin() + static_cast<std::ptrdiff_t>(*at) + 1, [](const auto& one) { return one.language == "calc"; }));
    sheet->give(count, session.get());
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
    for (const md::cells::Cell& cell: cells) {
        if (cell.language != "calc" || cell.begin > cursor) {
            continue;
        }
        const bool here = cursor < cell.codeEnd;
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
