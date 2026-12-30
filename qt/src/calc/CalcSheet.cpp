#include "CalcSheet.h"

#include <algorithm>

#include <QCoreApplication>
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
    ++round;
    lines.clear();
    line = 0;
    Engine::instance().goBack(session, static_cast<int>(same));
    running = true;
    now = {};
    if (same < wanted.size()) {
        now.code = wanted[same];
        lines = readCell(now.code);
        rows.clear();
    }
    next();
}

void Sheet::next() {
    if (done.size() >= wanted.size()) {
        running = false;
        Q_EMIT calculated();
        return;
    }
    if (line >= lines.size()) {
        now.output = cellOutput(rows);
        if (lines.empty() && !done.empty()) {
            now.values = done.back().values;
            now.functions = done.back().functions;
        }
        done.push_back(std::exchange(now, {}));
        Engine::instance().mark(session, static_cast<int>(done.size()));
        line = 0;
        lines.clear();
        rows.clear();
        if (done.size() < wanted.size()) {
            now.code = wanted[done.size()];
            lines = readCell(now.code);
        }
        next();
        return;
    }
    const CellLine& l = lines[line];
    Request r;
    r.pro = true;
    r.cell = true;
    r.session = session;
    r.expression = l.name.empty() ? l.expression : l.name + " := " + l.expression;
    const bool broken = !l.error.empty();
    if (broken) {
        r.forget.push_back(l.name.substr(0, l.name.find('(')));  // (nothing to calculate; an older value is not meant either)
    }
    Engine::instance().calculate(r, [self = QPointer<Sheet>(this), broken, asked = round](const Result& result) {
        QMetaObject::invokeMethod(
                qApp,
                [self, broken, asked, result] {
                    if (!self || asked != self->round) {
                        return;
                    }
                    Sheet& s = *self;
                    const CellLine& l = s.lines[s.line];
                    Result shown = result;
                    if (broken) {
                        shown.ok = false;
                        shown.problem = Result::Problem::NoResult;
                        shown.error = l.error;
                    }
                    s.rows.push_back(cellRow(l, shown));
                    if (!shown.ok) {
                        const bool late = shown.problem == Result::Problem::Timeout;
                        s.now.troubles.push_back({l.line, l.lines, shown.error, problemOf(shown.error, late)});
                        s.now.late = s.now.late || late;
                    }
                    if (result.told) {
                        s.now.values = result.memories;
                        s.now.functions = result.functions;
                    }
                    ++s.line;
                    s.next();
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
    if (error.starts_with("ambiguous:")) {
        return tr("%1 is a value of this document and a unit as well. For the value write 2 * %1, or give it another name").arg(what);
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
    if (error == "comma") {
        return tr("Numbers have a decimal point here (3.5), and between values stands a ;");
    }
    if (error == "bracket") {
        return tr("A bracket is not closed, or one too many");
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
