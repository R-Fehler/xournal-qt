#include "CalcSheet.h"

#include <algorithm>
#include <utility>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QPointer>

#include "CalcPro.h"
#include "CalcSession.h"

namespace xqt::calc {

Sheet::Sheet(QObject* parent): QObject(parent), session(Engine::instance().newSession()) {
    Session::stopEngineWithApp();
}

Sheet::~Sheet() { Engine::instance().close(session); }

void Sheet::setCells(const std::vector<std::string>& codes) {
    if (codes == wanted) {
        if (!running) {
            Q_EMIT calculated();
        }
        return;
    }
    wanted = codes;
    size_t same = 0;
    while (same < done.size() && same < wanted.size() && done[same].code == wanted[same]) {
        ++same;
    }
    if (running && same == done.size() && same < wanted.size() && now.code == wanted[same]) {
        return;  // (the one it is at is still the next)
    }
    done.resize(same);
    running = true;
    beginCell();
    next();
}

void Sheet::beginCell() {
    ++round;
    Engine::instance().goBack(session, static_cast<int>(done.size()));
    now = {};
    rows.clear();
    lines.clear();
    decimals.clear();
    line = 0;
    if (done.size() < wanted.size()) {
        now.code = wanted[done.size()];
        lines = readCell(now.code);
        if (!done.empty()) {
            now.values = done.back().values;
            now.functions = done.back().functions;
            now.decimals = done.back().decimals;
        }
        // digits(4) is no calculation: it is for the lines below it
        std::vector<CellLine> all;
        std::swap(all, lines);
        for (CellLine& l: all) {
            const int digits = digitsLine(l);
            if (digits >= 0 && digits <= MOST_DECIMALS) {
                now.decimals = digits;
                continue;
            }
            if (digits > MOST_DECIMALS) {
                l.error = "places";
            } else if (l.name == "digits" || l.name.starts_with("digits(")) {
                l.error = "taken:digits";
            }
            lines.push_back(std::move(l));
            decimals.push_back(now.decimals);
        }
    }
}

bool Sheet::finish(int ms) {
    if (!running) {
        return true;
    }
    QElapsedTimer clock;
    clock.start();
    beginCell();  // (the line it is at may be calculated already, or not: y = y + 1)
    while (done.size() < wanted.size()) {
        if (line >= lines.size()) {
            endCell();
            continue;
        }
        const auto left = ms - clock.elapsed();
        const std::optional<Result> result = left > 0 ? Engine::instance().calculateWithin(request(), static_cast<int>(left)) : std::nullopt;
        if (!result) {
            beginCell();
            next();
            return false;
        }
        take(*result);
    }
    running = false;
    Q_EMIT calculated();
    return true;
}

Request Sheet::request() const {
    const CellLine& l = lines[line];
    Request r;
    r.pro = true;
    r.cell = true;
    r.session = session;
    r.decimals = decimals[line];
    r.expression = l.name.empty() ? l.expression : l.name + " := " + l.expression;
    if (!l.error.empty()) {
        r.forget.push_back(l.name.substr(0, l.name.find('(')));  // (nothing to calculate; an older value is not meant either)
    }
    return r;
}

void Sheet::take(const Result& result) {
    const CellLine& l = lines[line];
    Result shown = result;
    if (!l.error.empty()) {
        shown.ok = false;
        shown.problem = Result::Problem::NoResult;
        shown.error = l.error;
    }
    if (shown.ok && !shown.plot.empty()) {
        writeRows();
        now.output += (now.output.empty() ? "" : "\n\n") + plotPlace(now.plots.size());
        now.plots.push_back(std::move(shown.plot));
    } else if (!(l.name.empty() && (l.expression.starts_with("plot") || l.error == "places"))) {  // (a plot that failed leaves no row with a question mark)
        rows.push_back(cellRow(l, shown));
    }
    if (!shown.ok) {
        const bool late = shown.problem == Result::Problem::Timeout;
        now.troubles.push_back({l.line, l.lines, shown.error, problemOf(shown.error, late)});
        now.late = now.late || late;
    }
    if (shown.ok && !result.unitsNotValues.empty()) {
        QStringList names;
        for (const std::string& n: result.unitsNotValues) {
            names.append(QString::fromStdString(n));
        }
        const QString words = names.size() == 1 ? tr("%1 is read as the unit here. For your value write 3 * %1").arg(names.front()) :
                                                  tr("%1 are read as units here. For your value write 3 * %2").arg(names.join(QStringLiteral(", ")), names.front());
        now.notes.push_back({l.line, l.lines, "unit:" + result.unitsNotValues.front(), words});
    }
    if (shown.ok && result.constantIsZero) {
        now.notes.push_back({l.line, l.lines, "constant",
                             tr("The constant of integration C is not known: it is taken as 0 here. If a value is known: dsolve(diff(y; x) = …; 5; 2) is the one with y = 5 at x = 2")});
    }
    if (result.told) {
        now.values = result.memories;
        now.functions = result.functions;
    }
    ++line;
}

void Sheet::writeRows() {
    if (!rows.empty()) {
        now.output += (now.output.empty() ? "" : "\n\n") + cellOutput(rows);
        rows.clear();
    }
}

void Sheet::endCell() {
    writeRows();
    done.push_back(std::exchange(now, {}));
    Engine::instance().mark(session, static_cast<int>(done.size()));
    beginCell();
}

void Sheet::next() {
    while (done.size() < wanted.size() && line >= lines.size()) {
        endCell();
    }
    if (done.size() >= wanted.size()) {
        running = false;
        Q_EMIT calculated();
        return;
    }
    Engine::instance().calculate(request(), [self = QPointer<Sheet>(this), asked = round](const Result& result) {
        QMetaObject::invokeMethod(
                qApp,
                [self, asked, result] {
                    if (self && asked == self->round) {
                        self->take(result);
                        self->next();
                    }
                },
                Qt::QueuedConnection);
    });
}

void Sheet::give(size_t count, Session* to) const {
    Engine::instance().copy(session, static_cast<int>(std::min(count, done.size())), to->id(), [whose = QPointer<Session>(to)](const Result& result) {
        QMetaObject::invokeMethod(
                qApp,
                [whose, result] {
                    if (whose) {
                        whose->tell(result);
                    }
                },
                Qt::QueuedConnection);
    });
}

std::map<std::string, std::vector<std::vector<double>>> Sheet::numbers(size_t count) const {
    return Engine::instance().numbers(session, static_cast<int>(std::min(count, done.size())));
}

QString Sheet::problemOf(const std::string& error, bool late) {
    const QString e = QString::fromStdString(error);
    const QString what = e.mid(e.indexOf(u':') + 1).trimmed();
    if (error.starts_with("missing:")) {
        return tr("%1 has no value in this document. A value: %1 = 12 kN. A unit stands behind a number.").arg(what);
    }
    if (error.starts_with("notValue:")) {
        return tr("The result still contains %1, so it is no single value. Write it as a function: %2(%1) = …").arg(e.section(u':', 1, 1), e.section(u':', 2));
    }
    if (error.starts_with("unknown:")) {
        return tr("%1 is the unknown here, but has a value in this document. Give the value another name").arg(what);
    }
    if (error.starts_with("sign:")) {
        return tr("%1 has no meaning here").arg(what);
    }
    if (error.starts_with("product:")) {
        return tr("%1 is a value of this document, and a function too. For the value write %1 * (…)").arg(what);
    }
    if (error.starts_with("chance:")) {
        return tr("%1 gives something else each time: not in a document").arg(what);
    }
    if (error.starts_with("number:")) {
        return tr("Not clear which number this is: %1").arg(what);
    }
    if (error.starts_with("digits:")) {
        return tr("There is a sign missing before %1 (a number has no spaces in it)").arg(what);
    }
    if (error.starts_with("taken:")) {
        return tr("%1 already means something: choose another name").arg(what);
    }
    if (error.starts_with("plot:")) {
        return error == "plot:units"  ? tr("The values to plot have different units") :
               error == "plot:limits" ? tr("A plot goes from a smaller value to a larger one, both with the same unit: plot(M(x); x; 0 m; L)") :
               error == "plot:sizes"  ? tr("The two lists are not of the same length") :
               error == "plot:nothing" ? tr("There is nothing to draw: it has no values there. With units a plot needs its limits: plot(M(x); x; 0 m; L)") :
                                         tr("A plot is written plot(f(x)), plot(f(x); x; 0 m; L), plot([f(x); g(x)]; x; 0; 5) or plot(list)");
    }
    if (error == "blocked:plot") {
        return tr("plot(…) stands alone on its line");
    }
    if (error == "places") {
        return tr("The decimals of the results below are written digits(2), from 0 to %1").arg(MOST_DECIMALS);
    }
    if (error == "comma") {
        return tr("Numbers have a decimal point here (3.5), and between values stands a ;");
    }
    if (error == "bracket") {
        return tr("A bracket is not closed, or one too many");
    }
    if (error == "onelimit") {
        return tr("An integral needs both limits, or none");
    }
    if (error == "unfinished") {
        return tr("Something is missing at the end");
    }
    if (error == "assign") {
        return tr("A value is written F = 12 kN, a function f(x) = x^2. Names have the letters a to z, a Greek one, digits and _");
    }
    if (error == "empty") {
        return tr("Nothing stands behind the =");
    }
    Result r;
    r.error = error;
    r.problem = late ? Result::Problem::Timeout : Result::Problem::NoResult;
    return ProLine::problemOf(r);
}

}  // namespace xqt::calc
