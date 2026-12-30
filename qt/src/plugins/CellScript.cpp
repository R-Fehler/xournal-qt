#include "CellScript.h"

#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <mutex>
#include <thread>

#include <QFile>
#include <QJSEngine>
#include <QJSValue>
#include <QPointer>
#include <QRegularExpression>
#include <QVariantList>

#include "Watchdog.h"

namespace xqt::plugins {

namespace {
constexpr qsizetype MOST_TEXT = 20000;    ///< (as cell.mjs has it: checked again, as a script can change what it works with)
constexpr qsizetype MOST_POINTS = 20000, MOST_CURVES = 12;
constexpr size_t MOST_ITEMS = 2000;

QString number(double v) { return QString::number(std::isfinite(v) ? v : 0, 'f', 1); }
QString xml(const QString& s) {
    QString out;
    for (const QChar c: s.left(200)) {
        if (c.unicode() >= 0x20 || c == u'\t') {
            out += c;
        }
    }
    return out.toHtmlEscaped();
}

/// What a document can hold: a file ends a text at a NUL, all behind it would be lost, and other control characters are no valid XML
QString plain(QString s) {
    for (qsizetype i = 0; i < s.size(); ++i) {
        const char16_t c = s[i].unicode();
        const bool pair = s[i].isHighSurrogate() && i + 1 < s.size() && s[i + 1].isLowSurrogate();
        if ((c < 0x20 && c != u'\t' && c != u'\n' && c != u'\r') || c == 0x7f || c >= 0xfffe || (s[i].isSurrogate() && !pair)) {
            s[i] = QChar(QChar::ReplacementCharacter);
        }
        i += pair ? 1 : 0;
    }
    return s;
}

/// Lists as lists of JavaScript's own, for which Array.isArray and plot are made
QJSValue valueOf(QJSEngine& js, const QVariant& v) {
    if (v.typeId() != QMetaType::QVariantList) {
        return js.toScriptValue(v);
    }
    const QVariantList list = v.toList();
    QJSValue out = js.newArray(static_cast<uint>(list.size()));
    for (qsizetype i = 0; i < list.size(); ++i) {
        out.setProperty(static_cast<quint32>(i), valueOf(js, list[i]));
    }
    return out;
}

/// The functions a cell declares, with their lines (from 1)
std::vector<std::pair<QString, int>> functionsOf(QJSEngine& js, const QString& code) {
    std::vector<std::pair<QString, int>> out;
    static const QRegularExpression declared(QStringLiteral("\\bfunction\\s*\\*?\\s*([\\w$]+)"), QRegularExpression::UseUnicodePropertiesOption);
    for (auto it = declared.globalMatch(code); it.hasNext();) {
        const auto m = it.next();
        const QString name = m.captured(1);
        // (not one inside another, nor what only looks like one in a text: beside such a `let` it would be a second)
        if (std::none_of(out.begin(), out.end(), [&](const auto& f) { return f.first == name; }) &&
            js.evaluate(QStringLiteral("(function () { let ") + name + u';' + code + QStringLiteral("\n})")).isError()) {
            out.emplace_back(name, static_cast<int>(code.left(m.capturedStart()).count(u'\n')) + 1);
        }
    }
    return out;
}

/// A plot, taken from plain values
CellPlot plotOf(const QVariantMap& m) {
    CellPlot out;
    const auto finite = [](const QVariant& v) -> std::optional<double> {
        bool good = false;
        const double d = v.toDouble(&good);
        return good && !v.isNull() && std::isfinite(d) ? std::optional(d) : std::nullopt;
    };
    const auto within = [&](const QVariant& v, double low, double high, double otherwise) { return std::clamp(finite(v).value_or(otherwise), low, high); };
    const auto axis = [&](const char* name, const char* title) {
        const QVariantMap a = m.value(name).toMap();
        CellPlot::Axis to;
        to.name = plain(m.value(title).toString());
        to.min = finite(a.value("min")).value_or(0);
        to.max = finite(a.value("max")).value_or(1);
        to.log = a.value("log").toBool() && to.min > 0 && to.max > 0;
        for (const QVariant& t: a.value("ticks").toList().mid(0, 200)) {
            if (const auto v = finite(t.toMap().value("v")); v && (!to.log || *v > 0)) {
                to.ticks.emplace_back(*v, plain(t.toMap().value("label").toString()));
            }
        }
        return to;
    };
    const auto places = [&](const char* name) {
        std::vector<double> all;
        for (const QVariant& v: m.value(name).toList().mid(0, 100)) {
            if (const auto d = finite(v)) {
                all.push_back(*d);
            }
        }
        return all;
    };
    out.title = plain(m.value("title").toString());
    out.x = axis("x", "xName");
    out.y = axis("y", "yName");
    out.width = within(m.value("width"), 100, 2000, out.width);
    out.height = within(m.value("height"), 100, 2000, out.height);
    out.grid = m.value("grid", true).toBool();
    out.legend = m.value("legend", true).toBool();
    out.equal = m.value("equal").toBool();
    out.level = places("level");
    out.upright = places("upright");
    static const QRegularExpression color(QStringLiteral("^#[0-9a-f]{6}$")), dash(QStringLiteral("^[0-9. ]{0,20}$"));
    qsizetype points = 0;
    for (const QVariant& c: m.value("curves").toList().mid(0, MOST_CURVES)) {
        const QVariantMap from = c.toMap();
        CellPlot::Curve curve;
        const QString kind = from.value("kind").toString();
        curve.kind = kind == "bar" ? CellPlot::Curve::Kind::Bars : kind == "fill_between" ? CellPlot::Curve::Kind::Band :
                     kind == "errorbar" ? CellPlot::Curve::Kind::Errors : CellPlot::Curve::Kind::Line;
        curve.name = plain(from.value("label").toString());
        if (const QString s = from.value("color").toString(); color.match(s).hasMatch()) {
            curve.color = s;
        }
        if (const QString s = from.value("dash").toString(); dash.match(s).hasMatch()) {
            curve.dash = s;
        }
        curve.line = from.value("line").toBool();
        curve.width = within(from.value("width"), 0.1, 40, curve.width);
        const QString marker = from.value("marker").toString();
        curve.marker = marker.size() == 1 && QStringLiteral(".os^vDx+*").contains(marker) ? marker[0] : QChar();
        curve.size = within(from.value("size"), 0.5, 80, curve.size);
        curve.alpha = within(from.value("alpha"), 0, 1, 1);
        const QVariantList x = from.value("x").toList(), y = from.value("y").toList();
        const std::array<QVariantList, 4> ends{from.value("x0").toList(), from.value("x1").toList(), from.value("y0").toList(), from.value("y1").toList()};
        points += x.size();
        for (qsizetype i = 0; i < std::min(x.size(), y.size()) && points <= 2 * MOST_POINTS; ++i) {
            const auto a = finite(x[i]), b = finite(y[i]);
            std::optional<std::pair<double, double>> point = a && b ? std::optional(std::pair(*a, *b)) : std::nullopt;
            if (curve.kind != CellPlot::Curve::Kind::Line) {
                std::array<double, 4> all{};
                for (size_t k = 0; k < all.size(); ++k) {
                    const auto v = i < ends[k].size() ? finite(ends[k][i]) : std::nullopt;
                    if (!v && (curve.kind != CellPlot::Curve::Kind::Band || k >= 2)) {
                        point.reset();  // (without its size it is none)
                    }
                    all[k] = v.value_or(0);
                }
                curve.extents.push_back(all);
            }
            curve.points.push_back(point);
        }
        out.curves.push_back(std::move(curve));
    }
    return out;
}

/// What the script gave, taken from plain values
std::vector<CellItem> itemsOf(const QVariantList& all, QString& problem) {
    std::vector<CellItem> out;
    qsizetype size = 0;
    for (const QVariant& v: all) {
        const QVariantMap m = v.toMap();
        const QString kind = m.value("kind").toString();
        CellItem item;
        if (kind == "text") {
            item.text = plain(m.value("text").toString());
            size += item.text.size();
        } else if (kind == "table") {
            item.kind = CellItem::Kind::Table;
            item.head = m.value("head").toStringList();
            for (QString& h: item.head) {
                h = plain(h);
                size += h.size();
            }
            for (const QVariant& r: m.value("rows").toList()) {
                QStringList row = r.toStringList();
                row.resize(item.head.size());
                for (QString& c: row) {
                    c = plain(c);
                    size += c.size();
                }
                item.rows.push_back(std::move(row));
            }
            for (const QVariant& n: m.value("numeric").toList()) {
                item.numeric.push_back(n.toBool());
            }
            item.numeric.resize(static_cast<size_t>(item.head.size()));
        } else if (kind == "plot") {
            item.kind = CellItem::Kind::Plot;
            item.plot = plotOf(m);
        } else {
            continue;
        }
        out.push_back(std::move(item));
        if (size > 2 * MOST_TEXT || out.size() > MOST_ITEMS) {
            problem = QStringLiteral("too much output");
            return {};
        }
    }
    return out;
}
}  // namespace

// --- a plot without a script ------------------------------------------------------------------------------------------------

/// The functions of a plot, for the engine
class PlotFunctions final: public QObject {
    Q_OBJECT
public:
    explicit PlotFunctions(const std::vector<PlotCurve>& curves): curves(curves) {}
    Q_INVOKABLE double at(int curve, double x) const { return curves[static_cast<size_t>(curve)].f(x); }

private:
    const std::vector<PlotCurve>& curves;
};

std::optional<CellPlot> plotOf(const std::vector<PlotCurve>& curves, double from, double to, const QString& xName, const QString& yName, QString& error) {
    PlotFunctions functions(curves);
    QJSEngine js;
    QJSEngine::setObjectOwnership(&functions, QJSEngine::CppOwnership);
    const QJSValue module = js.importModule(QStringLiteral(":/xqt-plugins/plot.mjs"));
    QJSValue draw = js.evaluate(QStringLiteral(
            "(function (plotting, functions, curves, from, to, names) { let out = null;"
            " plotting(() => '', p => { out = p }).plot(curves.map((c, i) => c.x ? {x: c.x.length ? c.x : undefined, y: c.y, label: c.name}"
            " : {y: x => functions.at(i, x), from: from, to: to, label: c.name}), names); return out; })"));
    QJSValue list = js.newArray(static_cast<uint>(curves.size()));
    for (size_t i = 0; i < curves.size(); ++i) {
        QJSValue one = js.newObject();
        one.setProperty(QStringLiteral("name"), curves[i].name);
        if (!curves[i].f) {
            const auto numbers = [&js](const std::vector<double>& all) {
                QJSValue out = js.newArray(static_cast<uint>(all.size()));
                for (size_t k = 0; k < all.size(); ++k) {
                    out.setProperty(static_cast<quint32>(k), all[k]);
                }
                return out;
            };
            one.setProperty(QStringLiteral("x"), numbers(curves[i].x));
            one.setProperty(QStringLiteral("y"), numbers(curves[i].y));
        }
        list.setProperty(static_cast<quint32>(i), one);
    }
    QJSValue names = js.newObject();
    names.setProperty(QStringLiteral("xlabel"), xName);
    names.setProperty(QStringLiteral("ylabel"), yName);
    const QJSValue result = draw.call({module.property(QStringLiteral("plotting")), js.newQObject(&functions), list, from, to, names});
    if (result.isError() || !result.isObject()) {
        error = result.toString();
        return std::nullopt;
    }
    return plotOf(result.toVariant().toMap());
}

// --- running ----------------------------------------------------------------------------------------------------------------

CellRun runCells(const std::vector<CellCode>& cells, std::chrono::milliseconds limit) {
    CellRun out;
    out.outputs.resize(cells.size());
    QJSEngine js;
    const QJSValue module = js.importModule(QStringLiteral(":/xqt-plugins/cell.mjs"));
    QJSValue make = module.property(QStringLiteral("make"));
    if (!make.isCallable()) {
        out.error = QStringLiteral("the app's part of it does not load: %1").arg(module.toString());
        return out;
    }
    QJSValue d3 = js.newObject();
    for (const char* name: {"array", "color", "format", "interpolate", "scale", "time", "time-format"}) {
        QFile file(QStringLiteral(":/xqt-plugins/d3/d3-%1.js").arg(QLatin1String(name)));
        if (file.open(QIODevice::ReadOnly)) {
            d3.setProperty(QLatin1String(name), QString::fromUtf8(file.readAll()));
        }
    }
    QJSValue begin = make.call({js.globalObject(), d3}).property(QStringLiteral("begin"));

    const QString stopped = QObject::tr("It took longer than %1 seconds and was stopped").arg(static_cast<double>(limit.count()) / 1000.0);
    // (from here on: with the right brackets in it a cell runs while it is only checked)
    Watchdog watchdog;
    watchdog.arm(&js, limit);

    // One script of all cells, as `let` and `const` are a script's own: between two of them the next one's values are put in
    QJSValue values = js.newArray(static_cast<uint>(cells.size()));
    QString all;
    QJSValue functions = js.newArray(static_cast<uint>(cells.size()));  // (for each cell: to hide when it begins, to show)
    std::vector<QString> declared;
    std::vector<int> starts;  // (the line before each cell's first)
    int lines = 0;
    QStringList later;
    for (size_t i = 0; i < cells.size(); ++i) {
        // Each is right by itself: a bracket is not closed by the next one
        const QJSValue one = js.evaluate(QStringLiteral("(function () {") + cells[i].code + QStringLiteral("\n})"), QStringLiteral("cell"));
        if (one.isError() || watchdog.fired()) {
            out.cell = static_cast<int>(i);
            if (watchdog.disarm()) {
                out.error = stopped;
                return out;
            }
            out.error = one.property(QStringLiteral("message")).toString();
            out.line = std::min(one.property(QStringLiteral("lineNumber")).toInt(), static_cast<int>(cells[i].code.count(u'\n')) + (cells[i].code.endsWith(u'\n') ? 0 : 1));
            return out;
        }
        values.setProperty(static_cast<quint32>(i), js.newObject());
        for (auto it = cells[i].values.begin(); it != cells[i].values.end(); ++it) {
            values.property(static_cast<quint32>(i)).setProperty(it.key(), valueOf(js, it.value()));
        }
        QStringList own;
        for (const auto& [name, line]: functionsOf(js, cells[i].code)) {
            // (the later one would be that of the cells before as well)
            if (std::find(declared.begin(), declared.end(), name) != declared.end()) {
                watchdog.disarm();
                out.cell = static_cast<int>(i);
                out.line = line;
                out.error = QStringLiteral("SyntaxError: Identifier %1 has already been declared").arg(name);
                return out;
            }
            declared.push_back(name);
            own << name;
        }
        QJSValue f = js.newObject();
        f.setProperty(QStringLiteral("hide"), js.newArray());
        f.setProperty(QStringLiteral("show"), i > 0 ? js.toScriptValue(own) : js.newArray());
        functions.setProperty(static_cast<quint32>(i), f);
        if (i > 0) {
            later << own;
        }
    }
    // Before the first line, as functions are there from the start of a script on
    all = later.isEmpty() ? QString() : QStringLiteral("__xqtNext(true);");
    functions.setProperty(QStringLiteral("later"), js.toScriptValue(later));
    QJSValue outputs = js.newArray(static_cast<uint>(cells.size()));
    QJSValue step = js.evaluate(QStringLiteral("(function (begin, values, outputs, functions) { let at = -1; return function (first) {"
                                               " if (first === true) { begin(values[0], {hide: functions.later, show: []}); return; }"
                                               " const before = begin(at + 1 < values.length ? values[at + 1] : {}, functions[at + 1] || {hide: [], show: []});"
                                               " if (at >= 0) outputs[at] = before; ++at; } })"))
                            .call({begin, values, outputs, functions});
    step.call();
    js.globalObject().setProperty(QStringLiteral("__xqtNext"), step);
    for (const CellCode& c: cells) {
        starts.push_back(lines);
        QString code = c.code;
        if (!code.endsWith(u'\n')) {
            code += u'\n';
        }
        code += QStringLiteral(";__xqtNext();\n");
        lines += static_cast<int>(code.count(u'\n'));
        all += code;
    }

    QStringList trace;  // ("name:line:column:file" of each call; also when what is thrown is no Error)
    const QJSValue result = js.evaluate(all, QStringLiteral("cells"), 1, &trace);
    const bool failed = result.isError() || !trace.isEmpty();
    // (what it gave is read while it is watched too: a value may have a function behind it)
    std::vector<QVariantList> given;
    if (!failed) {
        for (size_t i = 0; i < cells.size(); ++i) {
            given.push_back(outputs.property(static_cast<quint32>(i)).toVariant().toList());
        }
    }
    const bool late = watchdog.disarm();
    if (late || failed) {
        // (the line of the cell, not the one in print or plot; what goes too deep has none)
        int line = 0;
        static const QRegularExpression place(QStringLiteral(":(\\d+):-?\\d+:(?:file:)?cells$"));
        for (const QString& call: trace) {
            const auto m = place.match(call);
            if (m.hasMatch() && m.captured(1).toLongLong() > 0 && m.captured(1).toLongLong() <= lines) {
                line = m.captured(1).toInt();
                break;
            }
        }
        if (line == 0 && trace.isEmpty()) {
            line = result.property(QStringLiteral("lineNumber")).toInt();
        }
        size_t cell = 0;
        while (cell + 1 < starts.size() && line > starts[cell + 1]) {
            ++cell;
        }
        out.cell = static_cast<int>(cell);
        out.line = line > 0 ? line - starts[cell] : 0;
        out.error = late ? stopped :
                           (result.property(QStringLiteral("name")).toString() == QLatin1String("Error") ? result.property(QStringLiteral("message")).toString() : result.toString());
        if (late) {
            out.line = 0;
        }
        out.outputs.assign(cells.size(), {});
        return out;
    }
    for (size_t i = 0; i < cells.size(); ++i) {
        QString problem;
        out.outputs[i] = itemsOf(given[i], problem);
        if (!problem.isEmpty()) {
            out.error = problem;
            out.cell = static_cast<int>(i);
            out.outputs.assign(cells.size(), {});
            return out;
        }
    }
    return out;
}

struct CellRunner::Shared {
    std::mutex mutex;
    std::condition_variable ended;
    CellRunner* runner = nullptr;  ///< null: it is gone, nobody waits
    bool working = false;
};

CellRunner::~CellRunner() {
    if (shared) {
        std::unique_lock lock(shared->mutex);
        shared->runner = nullptr;
        // (an engine must not outlive the app; one that cannot be stopped keeps nobody waiting for long)
        shared->ended.wait_for(lock, std::chrono::seconds(3), [this] { return !shared->working; });
    }
}

void CellRunner::run(std::vector<CellCode> cells) {
    if (running) {
        return;
    }
    running = true;
    if (!shared) {
        shared = std::make_shared<Shared>();
        shared->runner = this;
    }
    shared->working = true;
    std::thread([cells = std::move(cells), to = shared] {
        CellRun result = runCells(cells);
        const std::lock_guard lock(to->mutex);
        if (CellRunner* r = to->runner) {
            QMetaObject::invokeMethod(r, [r, result = std::move(result)] {
                r->running = false;
                Q_EMIT r->done(result);
            }, Qt::QueuedConnection);
        }
        to->working = false;
        to->ended.notify_all();
    }).detach();
}

// --- what is written -------------------------------------------------------------------------------------------------------

std::optional<std::string> markdownOf(const std::vector<CellItem>& items, const std::function<std::optional<std::string>(const CellPlot&)>& picture) {
    std::string out;
    const auto block = [&](const std::string& s) { out += (out.empty() ? "" : "\n\n") + s; };
    const auto cellText = [](QString s) {
        s.replace(u'\n', u' ').replace(u'\r', u' ');
        QString escaped;
        for (const QChar c: s) {
            if (QStringLiteral("\\`*_[]<>|~$&#{}@:").contains(c)) {
                escaped += u'\\';
            }
            escaped += c;
        }
        return escaped;
    };
    for (size_t i = 0; i < items.size(); ++i) {
        const CellItem& item = items[i];
        if (item.kind == CellItem::Kind::Text) {
            // Texts one after the other are one block of code: as they are, whatever is in them
            QString text = item.text;
            for (; i + 1 < items.size() && items[i + 1].kind == CellItem::Kind::Text; ++i) {
                text += u'\n' + items[i + 1].text;
            }
            text.replace(QStringLiteral("\r\n"), QStringLiteral("\n")).replace(u'\r', u'\n');
            qsizetype longest = 2, now = 0;
            for (const QChar c: text) {
                now = c == u'`' ? now + 1 : 0;
                longest = std::max(longest, now);
            }
            const std::string fence(static_cast<size_t>(longest) + 1, '`');
            block(fence + "\n" + text.toStdString() + "\n" + fence);
        } else if (item.kind == CellItem::Kind::Table) {
            QString t = QStringLiteral("|");
            for (const QString& h: item.head) {
                t += u' ' + cellText(h) + QStringLiteral(" |");
            }
            t += QStringLiteral("\n|");
            for (const bool numeric: item.numeric) {
                t += numeric ? QStringLiteral(" ---: |") : QStringLiteral(" --- |");
            }
            for (const QStringList& row: item.rows) {
                t += QStringLiteral("\n|");
                for (const QString& c: row) {
                    t += u' ' + cellText(c) + QStringLiteral(" |");
                }
            }
            block(t.toStdString());
        } else {
            const auto line = picture(item.plot);
            if (!line) {
                return std::nullopt;
            }
            block(*line);
        }
    }
    return out;
}

namespace {
using Point = std::pair<double, double>;
struct Box {
    double left = 0, top = 0, right = 0, bottom = 0;
    bool has(const Point& q) const { return q.first >= left - 0.01 && q.first <= right + 0.01 && q.second >= top - 0.01 && q.second <= bottom + 0.01; }
};

/// The part of a line inside the box (not every program that shows an SVG knows clip paths)
std::optional<std::pair<Point, Point>> inside(const Box& box, const Point& a, const Point& b) {
    const double dx = b.first - a.first, dy = b.second - a.second;
    double from = 0, to = 1;
    for (const auto& [p, q]: {std::pair(-dx, a.first - box.left), std::pair(dx, box.right - a.first), std::pair(-dy, a.second - box.top), std::pair(dy, box.bottom - a.second)}) {
        if (p == 0) {
            if (q < 0) {
                return std::nullopt;
            }
        } else if (p < 0) {
            from = std::max(from, q / p);
        } else {
            to = std::min(to, q / p);
        }
    }
    if (from > to) {
        return std::nullopt;
    }
    return std::pair(Point{a.first + from * dx, a.second + from * dy}, Point{a.first + to * dx, a.second + to * dy});
}
/// …and that of an area
std::vector<Point> inside(const Box& box, std::vector<Point> area) {
    for (int side = 0; side < 4; ++side) {
        const auto depth = [&](const Point& p) {
            return side == 0 ? p.first - box.left : side == 1 ? box.right - p.first : side == 2 ? p.second - box.top : box.bottom - p.second;
        };
        std::vector<Point> kept;
        for (size_t i = 0; i < area.size(); ++i) {
            const Point &a = area[i], &b = area[(i + 1) % area.size()];
            const double da = depth(a), db = depth(b);
            if (da >= 0) {
                kept.push_back(a);
            }
            if ((da < 0) != (db < 0)) {
                const double t = da / (da - db);
                kept.emplace_back(a.first + t * (b.first - a.first), a.second + t * (b.second - a.second));
            }
        }
        area = std::move(kept);
    }
    return area;
}

QString markerAt(QChar marker, double x, double y, double size, const CellPlot::Curve& c) {
    const QString color = QStringLiteral("\"%1\"%2").arg(c.color, c.alpha < 1 ? QStringLiteral(" opacity=\"%1\"").arg(number(c.alpha)) : QString());
    const double r = size / 2;
    if (marker == u'x' || marker == u'+' || marker == u'*') {
        QString d;
        const auto stroke = [&](double dx, double dy) { d += QStringLiteral("M%1 %2L%3 %4").arg(number(x - dx), number(y - dy), number(x + dx), number(y + dy)); };
        if (marker != u'x') {
            stroke(r, 0);
            stroke(0, r);
        }
        if (marker != u'+') {
            stroke(0.75 * r, 0.75 * r);
            stroke(0.75 * r, -0.75 * r);
        }
        return QStringLiteral("<path d=\"%1\" fill=\"none\" stroke-width=\"1.4\" stroke=%2/>\n").arg(d, color);
    }
    std::vector<Point> corners;
    if (marker == u's') {
        corners = {{-r, -r}, {r, -r}, {r, r}, {-r, r}};
    } else if (marker == u'D') {
        corners = {{0, -1.2 * r}, {1.2 * r, 0}, {0, 1.2 * r}, {-1.2 * r, 0}};
    } else if (marker == u'^') {
        corners = {{0, -1.1 * r}, {1.1 * r, 0.9 * r}, {-1.1 * r, 0.9 * r}};
    } else if (marker == u'v') {
        corners = {{0, 1.1 * r}, {1.1 * r, -0.9 * r}, {-1.1 * r, -0.9 * r}};
    }
    if (corners.empty()) {
        return QStringLiteral("<circle cx=\"%1\" cy=\"%2\" r=\"%3\" fill=%4/>\n").arg(number(x), number(y), number(marker == u'.' ? r / 2 : r), color);
    }
    QString d;
    for (const auto& [dx, dy]: corners) {
        d += (d.isEmpty() ? u'M' : u'L') + number(x + dx) + u' ' + number(y + dy);
    }
    return QStringLiteral("<path d=\"%1Z\" fill=%2/>\n").arg(d, color);
}
}  // namespace

std::string svgOf(const CellPlot& p) {
    using Kind = CellPlot::Curve::Kind;
    const auto text = [](double x, double y, const char* anchor, const QString& s, const QString& more = {}) {
        return QStringLiteral("<text x=\"%1\" y=\"%2\" text-anchor=\"%3\"%4>%5</text>\n").arg(number(x), number(y), QLatin1String(anchor), more, xml(s));
    };
    const auto line = [](double x1, double y1, double x2, double y2, const char* stroke, const char* more = "") {
        return QStringLiteral("<line x1=\"%1\" y1=\"%2\" x2=\"%3\" y2=\"%4\" stroke=\"%5\" stroke-width=\"1\"%6/>\n")
                .arg(number(x1), number(y1), number(x2), number(y2), QLatin1String(stroke), QLatin1String(more));
    };
    qsizetype widest = 1;
    for (const auto& [v, label]: p.y.ticks) {
        widest = std::max(widest, label.size());
    }
    Box box;
    box.left = 20 + 7.0 * static_cast<double>(std::min<qsizetype>(widest, 12)) + (p.y.name.isEmpty() ? 0 : 18);
    box.right = p.width - 16;
    box.bottom = p.height - 26 - (p.x.name.isEmpty() ? 0 : 18);

    // The names of the curves are above the plot, in as many rows as they need
    std::vector<std::pair<Point, size_t>> names;
    double row = 0, at = box.left;
    for (size_t i = 0; p.legend && i < p.curves.size(); ++i) {
        if (!p.curves[i].name.isEmpty()) {
            const double wide = 38 + 6.8 * static_cast<double>(std::min<qsizetype>(p.curves[i].name.size(), 200));
            if (at > box.left && at + wide > p.width) {
                at = box.left;
                row += 16;
            }
            names.push_back({{at, row}, i});
            at += wide;
        }
    }
    const double namesTop = 14 + (p.title.isEmpty() ? 0 : 20);
    box.top = std::min(namesTop + (names.empty() ? 0 : 18 + row), box.bottom - 20);

    const auto share = [](const CellPlot::Axis& a, double v) {
        const auto t = [&](double n) { return a.log ? std::log10(n) : n; };
        return t(a.max) > t(a.min) ? (t(v) - t(a.min)) / (t(a.max) - t(a.min)) : 0.5;
    };
    if (p.equal && p.x.max > p.x.min && p.y.max > p.y.min) {
        const double unit = std::min((box.right - box.left) / (p.x.max - p.x.min), (box.bottom - box.top) / (p.y.max - p.y.min));
        const double wide = unit * (p.x.max - p.x.min), high = unit * (p.y.max - p.y.min);
        box.left += (box.right - box.left - wide) / 2;
        box.right = box.left + wide;
        box.top += (box.bottom - box.top - high) / 2;
        box.bottom = box.top + high;
    }
    // (far outside is far enough; what a logarithmic axis does not have is below it)
    const auto place = [&](const CellPlot::Axis& a, double v) { return a.log && v <= 0 ? -100.0 : std::clamp(share(a, v), -100.0, 100.0); };
    const auto px = [&](double v) { return box.left + place(p.x, v) * (box.right - box.left); };
    const auto py = [&](double v) { return box.bottom - place(p.y, v) * (box.bottom - box.top); };

    QString out = QStringLiteral("<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"%1\" height=\"%2\" viewBox=\"0 0 %1 %2\" font-family=\"sans-serif\" "
                                 "font-size=\"12\" fill=\"#202124\">\n<rect width=\"%1\" height=\"%2\" fill=\"#ffffff\"/>\n")
                          .arg(number(p.width), number(p.height));
    if (!p.title.isEmpty()) {
        out += text((box.left + box.right) / 2, 20, "middle", p.title, QStringLiteral(" font-size=\"14\""));
    }
    for (const auto& [v, label]: p.x.ticks) {
        if (p.grid) {
            out += line(px(v), box.top, px(v), box.bottom, label.isEmpty() ? "#f1f3f4" : "#e3e5e8");
        }
        out += label.isEmpty() ? QString() : text(px(v), box.bottom + 16, "middle", label);
    }
    for (const auto& [v, label]: p.y.ticks) {
        if (p.grid) {
            out += line(box.left, py(v), box.right, py(v), label.isEmpty() ? "#f1f3f4" : "#e3e5e8");
        }
        out += label.isEmpty() ? QString() : text(box.left - 6, py(v) + 4, "end", label);
    }

    const auto style = [](const CellPlot::Curve& c) {
        return QStringLiteral("fill=\"none\" stroke=\"%1\" stroke-width=\"%2\" stroke-linejoin=\"round\"%3%4")
                .arg(c.color, number(c.width), c.dash.isEmpty() ? QString() : QStringLiteral(" stroke-dasharray=\"%1\"").arg(c.dash),
                     c.alpha < 1 ? QStringLiteral(" stroke-opacity=\"%1\"").arg(number(c.alpha)) : QString());
    };
    const auto area = [&](std::vector<Point> corners, const CellPlot::Curve& c) {
        corners = inside(box, std::move(corners));
        QString d;
        for (const auto& [x, y]: corners) {
            d += (d.isEmpty() ? u'M' : u'L') + number(x) + u' ' + number(y);
        }
        return corners.size() < 3 ? QString() : QStringLiteral("<path d=\"%1Z\" fill=\"%2\"%3/>\n").arg(d, c.color, c.alpha < 1 ? QStringLiteral(" fill-opacity=\"%1\"").arg(number(c.alpha)) : QString());
    };
    // Areas below the axes, lines and dots above them
    for (const CellPlot::Curve& c: p.curves) {
        if (c.kind == Kind::Bars) {
            for (size_t i = 0; i < c.points.size(); ++i) {
                if (c.points[i]) {
                    // (a hair between them, when there is room)
                    const double a = px(c.extents[i][0]), b = px(c.extents[i][1]), gap = b - a > 6 ? 0.5 : 0, y0 = py(c.extents[i][2]), y1 = py(c.extents[i][3]);
                    out += area({{a + gap, y0}, {b - gap, y0}, {b - gap, y1}, {a + gap, y1}}, c);
                }
            }
        } else if (c.kind == Kind::Band) {
            std::vector<Point> above, below;
            for (size_t i = 0; i <= c.points.size(); ++i) {
                if (i < c.points.size() && c.points[i]) {
                    above.emplace_back(px(c.points[i]->first), py(c.extents[i][3]));
                    below.emplace_back(px(c.points[i]->first), py(c.extents[i][2]));
                } else if (!above.empty()) {
                    above.insert(above.end(), below.rbegin(), below.rend());
                    out += area(std::move(above), c);
                    above.clear();
                    below.clear();
                }
            }
        }
    }
    // The axes: at zero where that is in view, else at the edge
    const double xAxis = p.y.log ? box.bottom : py(std::clamp(0.0, p.y.min, std::max(p.y.min, p.y.max)));
    const bool bars = std::any_of(p.curves.begin(), p.curves.end(), [](const auto& c) { return c.kind == Kind::Bars; });  // (not through one)
    const double yAxis = p.x.log || bars ? box.left : px(std::clamp(0.0, p.x.min, std::max(p.x.min, p.x.max)));
    out += line(box.left, xAxis, box.right, xAxis, "#5f6368") + line(yAxis, box.top, yAxis, box.bottom, "#5f6368");
    for (const double v: p.level) {
        if (const double y = py(v); y >= box.top - 0.01 && y <= box.bottom + 0.01) {
            out += line(box.left, y, box.right, y, "#202124", " stroke-dasharray=\"6 4\"");
        }
    }
    for (const double v: p.upright) {
        if (const double x = px(v); x >= box.left - 0.01 && x <= box.right + 0.01) {
            out += line(x, box.top, x, box.bottom, "#202124", " stroke-dasharray=\"6 4\"");
        }
    }
    if (!p.x.name.isEmpty()) {
        out += text((box.left + box.right) / 2, p.height - 8, "middle", p.x.name);
    }
    if (!p.y.name.isEmpty()) {
        out += text(0, 0, "middle", p.y.name, QStringLiteral(" transform=\"translate(16 %1) rotate(-90)\"").arg(number((box.top + box.bottom) / 2)));
    }

    for (const CellPlot::Curve& c: p.curves) {
        if (c.kind == Kind::Bars || c.kind == Kind::Band) {
            continue;
        }
        const auto drawable = [&](const std::optional<Point>& q) { return q && !(p.x.log && q->first <= 0) && !(p.y.log && q->second <= 0); };
        if (c.kind == Kind::Errors) {
            QString d;
            const auto stroke = [&](const Point& a, const Point& b) {
                if (const auto s = inside(box, a, b)) {
                    d += QStringLiteral("M%1 %2L%3 %4").arg(number(s->first.first), number(s->first.second), number(s->second.first), number(s->second.second));
                }
            };
            for (size_t i = 0; i < c.points.size(); ++i) {
                if (!drawable(c.points[i])) {
                    continue;
                }
                const double x = px(c.points[i]->first), y = py(c.points[i]->second);
                const auto& [x0, x1, y0, y1] = c.extents[i];
                if (y1 > y0) {
                    stroke({x, py(y0)}, {x, py(y1)});
                    for (const double end: {py(y0), py(y1)}) {
                        stroke({x - 3, end}, {x + 3, end});
                    }
                }
                if (x1 > x0) {
                    stroke({px(x0), y}, {px(x1), y});
                    for (const double end: {px(x0), px(x1)}) {
                        stroke({end, y - 3}, {end, y + 3});
                    }
                }
            }
            if (!d.isEmpty()) {
                out += QStringLiteral("<path d=\"%1\" fill=\"none\" stroke=\"%2\" stroke-width=\"1.2\"%3/>\n").arg(d, c.color, c.alpha < 1 ? QStringLiteral(" stroke-opacity=\"%1\"").arg(number(c.alpha)) : QString());
            }
        }
        if (c.line) {
            QString path;
            std::optional<Point> before, end;  // (the point before; where the drawn line ends)
            for (const auto& q: c.points) {
                if (!drawable(q)) {
                    before.reset();
                    end.reset();
                    continue;
                }
                const Point now{px(q->first), py(q->second)};
                if (before) {
                    if (const auto s = inside(box, *before, now)) {
                        if (!end || *end != s->first) {
                            path += u'M' + number(s->first.first) + u' ' + number(s->first.second);
                        }
                        path += u'L' + number(s->second.first) + u' ' + number(s->second.second);
                        end = s->second;
                    } else {
                        end.reset();
                    }
                }
                before = now;
            }
            if (!path.isEmpty()) {
                out += QStringLiteral("<path d=\"%1\" %2/>\n").arg(path, style(c));
            }
        }
        if (!c.marker.isNull()) {
            for (const auto& q: c.points) {
                if (drawable(q)) {
                    if (const Point at{px(q->first), py(q->second)}; box.has(at)) {
                        out += markerAt(c.marker, at.first, at.second, c.size, c);
                    }
                }
            }
        }
    }
    for (const auto& [where, i]: names) {
        const CellPlot::Curve& c = p.curves[i];
        const double x = where.first, y = namesTop + 10 + where.second;
        if (c.kind == Kind::Bars || c.kind == Kind::Band) {
            out += QStringLiteral("<rect x=\"%1\" y=\"%2\" width=\"14\" height=\"9\" fill=\"%3\"%4/>\n").arg(number(x + 1), number(y - 8.5), c.color, c.alpha < 1 ? QStringLiteral(" fill-opacity=\"%1\"").arg(number(c.alpha)) : QString());
        } else {
            if (c.line) {
                out += QStringLiteral("<path d=\"M%1 %2H%3\" %4/>\n").arg(number(x), number(y - 4), number(x + 16), style(c));
            }
            if (!c.marker.isNull()) {
                out += markerAt(c.marker, x + 8, y - 4, std::clamp(c.size, 5.0, 9.0), c);
            }
        }
        out += text(x + 21, y, "start", c.name);
    }
    out += QStringLiteral("</svg>\n");
    return out.toStdString();
}

}  // namespace xqt::plugins

#include "CellScript.moc"
