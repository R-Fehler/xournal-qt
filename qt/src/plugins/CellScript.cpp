#include "CellScript.h"

#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <mutex>
#include <thread>

#include <QJSEngine>
#include <QJSValue>
#include <QPointer>
#include <QRegularExpression>
#include <QVariantList>

#include "Watchdog.h"

namespace xqt::plugins {

namespace {
constexpr qsizetype MOST_TEXT = 20000;    ///< (as cell.mjs has it: checked again, as a script can change what it works with)
constexpr qsizetype MOST_POINTS = 20000;
constexpr size_t MOST_ITEMS = 2000;
constexpr double WIDTH = 480, HEIGHT = 300;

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
            const auto axis = [&](const char* name, const char* title) {
                const QVariantMap a = m.value(name).toMap();
                CellPlot::Axis to;
                to.name = m.value(title).toString();
                to.min = a.value("min").toDouble();
                to.max = a.value("max").toDouble();
                for (const QVariant& t: a.value("ticks").toList().mid(0, 100)) {
                    to.ticks.emplace_back(t.toMap().value("v").toDouble(), t.toMap().value("label").toString());
                }
                return to;
            };
            item.plot.title = plain(m.value("title").toString());
            item.plot.x = axis("x", "xName");
            item.plot.y = axis("y", "yName");
            qsizetype points = 0;
            for (const QVariant& c: m.value("curves").toList()) {
                const QVariantMap from = c.toMap();
                CellPlot::Curve curve;
                curve.name = from.value("name").toString();
                curve.dots = from.value("points").toBool();
                const QVariantList x = from.value("x").toList(), y = from.value("y").toList();
                points += x.size();
                for (qsizetype i = 0; i < std::min(x.size(), y.size()) && points <= MOST_POINTS; ++i) {
                    bool xGood = false, yGood = false;
                    const double a = x[i].toDouble(&xGood), b = y[i].toDouble(&yGood);
                    const bool good = xGood && yGood && !x[i].isNull() && !y[i].isNull() && std::isfinite(a) && std::isfinite(b);
                    curve.points.push_back(good ? std::optional(std::pair(a, b)) : std::nullopt);
                }
                item.plot.curves.push_back(std::move(curve));
            }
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
    QJSValue begin = make.call({js.globalObject()}).property(QStringLiteral("begin"));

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

std::string svgOf(const CellPlot& p) {
    static const char* const COLORS[] = {"#1a5fb4", "#c01c28", "#26a269", "#e66100", "#813d9c", "#202124"};
    const auto color = [](size_t i) { return QString::fromLatin1(COLORS[i % std::size(COLORS)]); };
    const auto text = [](double x, double y, const char* anchor, const QString& s, const QString& more = {}) {
        return QStringLiteral("<text x=\"%1\" y=\"%2\" text-anchor=\"%3\"%4>%5</text>\n").arg(number(x), number(y), QLatin1String(anchor), more, xml(s));
    };
    const auto line = [](double x1, double y1, double x2, double y2, const char* stroke) {
        return QStringLiteral("<line x1=\"%1\" y1=\"%2\" x2=\"%3\" y2=\"%4\" stroke=\"%5\" stroke-width=\"1\"/>\n")
                .arg(number(x1), number(y1), number(x2), number(y2), QLatin1String(stroke));
    };
    const bool named = std::any_of(p.curves.begin(), p.curves.end(), [](const auto& c) { return !c.name.isEmpty(); });
    qsizetype widest = 1;
    for (const auto& [v, label]: p.y.ticks) {
        widest = std::max(widest, label.size());
    }
    const double left = 20 + 7.0 * static_cast<double>(std::min<qsizetype>(widest, 12)) + (p.y.name.isEmpty() ? 0 : 18), right = WIDTH - 16;
    const double top = 14 + (p.title.isEmpty() ? 0 : 20) + (named ? 18 : 0), bottom = HEIGHT - 26 - (p.x.name.isEmpty() ? 0 : 18);
    const double xRange = p.x.max > p.x.min ? p.x.max - p.x.min : 1, yRange = p.y.max > p.y.min ? p.y.max - p.y.min : 1;
    const auto px = [&](double v) { return left + (v - p.x.min) / xRange * (right - left); };
    const auto py = [&](double v) { return bottom - (v - p.y.min) / yRange * (bottom - top); };

    QString out = QStringLiteral("<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"%1\" height=\"%2\" viewBox=\"0 0 %1 %2\" font-family=\"sans-serif\" "
                                 "font-size=\"12\" fill=\"#202124\">\n<rect width=\"%1\" height=\"%2\" fill=\"#ffffff\"/>\n")
                          .arg(WIDTH).arg(HEIGHT);
    if (!p.title.isEmpty()) {
        out += text((left + right) / 2, 20, "middle", p.title, QStringLiteral(" font-size=\"14\""));
    }
    for (const auto& [v, label]: p.x.ticks) {
        out += line(px(v), top, px(v), bottom, "#e3e5e8") + text(px(v), bottom + 16, "middle", label);
    }
    for (const auto& [v, label]: p.y.ticks) {
        out += line(left, py(v), right, py(v), "#e3e5e8") + text(left - 6, py(v) + 4, "end", label);
    }
    // The axes: at zero where that is in view, else at the edge
    out += line(left, py(std::clamp(0.0, p.y.min, std::max(p.y.min, p.y.max))), right, py(std::clamp(0.0, p.y.min, std::max(p.y.min, p.y.max))), "#5f6368");
    out += line(px(std::clamp(0.0, p.x.min, std::max(p.x.min, p.x.max))), top, px(std::clamp(0.0, p.x.min, std::max(p.x.min, p.x.max))), bottom, "#5f6368");
    if (!p.x.name.isEmpty()) {
        out += text((left + right) / 2, HEIGHT - 8, "middle", p.x.name);
    }
    if (!p.y.name.isEmpty()) {
        out += text(0, 0, "middle", p.y.name, QStringLiteral(" transform=\"translate(16 %1) rotate(-90)\"").arg(number((top + bottom) / 2)));
    }
    double nameAt = left;
    for (size_t i = 0; i < p.curves.size(); ++i) {
        const CellPlot::Curve& c = p.curves[i];
        if (c.dots) {
            for (const auto& q: c.points) {
                if (q) {
                    out += QStringLiteral("<circle cx=\"%1\" cy=\"%2\" r=\"2.5\" fill=\"%3\"/>\n").arg(number(px(q->first)), number(py(q->second)), color(i));
                }
            }
        } else {
            QString path;
            bool on = false;
            for (const auto& q: c.points) {
                if (q) {
                    path += (on ? QStringLiteral("L") : QStringLiteral("M")) + number(px(q->first)) + u' ' + number(py(q->second));
                }
                on = q.has_value();
            }
            out += QStringLiteral("<path d=\"%1\" fill=\"none\" stroke=\"%2\" stroke-width=\"1.8\" stroke-linejoin=\"round\"/>\n").arg(path, color(i));
        }
        if (!c.name.isEmpty()) {
            const double y = top - 8;
            out += c.dots ? QStringLiteral("<circle cx=\"%1\" cy=\"%2\" r=\"2.5\" fill=\"%3\"/>\n").arg(number(nameAt + 8), number(y - 4), color(i)) :
                            QStringLiteral("<path d=\"M%1 %2H%3\" fill=\"none\" stroke=\"%4\" stroke-width=\"1.8\"/>\n").arg(number(nameAt), number(y - 4), number(nameAt + 16), color(i));
            out += text(nameAt + 21, y, "start", c.name);
            nameAt += 38 + 6.8 * static_cast<double>(std::min<qsizetype>(c.name.size(), 200));
        }
    }
    out += QStringLiteral("</svg>\n");
    return out.toStdString();
}

}  // namespace xqt::plugins
