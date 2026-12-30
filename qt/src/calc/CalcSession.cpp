#include "CalcSession.h"

#include <algorithm>
#include <utility>

#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>

#include "CalcSymbols.h"

namespace xqt::calc {

namespace {
QString text(const std::string& s) { return QString::fromStdString(s); }
QJsonArray saved(const Form& f) { return {text(f.tex), text(f.typst), text(f.text), f.rounded}; }
Form formFrom(const QJsonValue& v) {
    const QJsonArray a = v.toArray();
    return {a[0].toString().toStdString(), a[1].toString().toStdString(), a[2].toString().toStdString(), a[3].toBool()};
}
QJsonArray listOf(const std::vector<std::string>& from) {
    QJsonArray out;
    for (const std::string& s: from) {
        out.append(text(s));
    }
    return out;
}
std::vector<std::string> listFrom(const QJsonValue& from) {
    std::vector<std::string> out;
    for (const auto& v: from.toArray()) {
        out.push_back(v.toString().toStdString());
    }
    return out;
}
Angle angleFrom(const QString& name) {
    return name == QLatin1String("RAD") ? Angle::Radians : name == QLatin1String("GRA") ? Angle::Gradians : Angle::Degrees;
}
}  // namespace

QString angleName(Angle angle) {
    return angle == Angle::Degrees ? QStringLiteral("DEG") : angle == Angle::Radians ? QStringLiteral("RAD") : QStringLiteral("GRA");
}

Form Past::withSign() const {
    if (fromPro() || result.empty()) {
        return result;
    }
    const bool about = result.rounded && !solved;
    return {(solved ? "\\Rightarrow " : about ? "\\approx " : "= ") + result.tex, (solved ? "=> " : about ? "approx " : "= ") + result.typst,
            (solved ? "→ " : about ? "≈ " : "= ") + result.text, result.rounded};
}

QString Past::written(const QString& format, bool block) const {
    const bool isLatex = format == QLatin1String("latex");
    if (format == QLatin1String("result")) {
        return fromPro() ? value : text(result.text);
    }
    if (!isLatex && format != QLatin1String("typst")) {
        return qalculate;
    }
    const QString left = isLatex ? latex : typst;
    const Form signedResult = withSign();
    const QString right = text(isLatex ? signedResult.tex : signedResult.typst);
    const bool given = formula && !formula->target().empty();  // F = …
    // (F = … of Pro is F=… in LaTeX)
    const qsizetype side = given || right.isEmpty() ? left.indexOf(u'=') : -1;
    const auto linedUp = [&](QString s, qsizetype at) { return block && at >= 0 ? s.insert(at, u'&') : s; };
    if (right.isEmpty()) {
        return linedUp(left, side);
    }
    if (given && !solved) {
        // F = 12 kN: the result says nothing new
        const auto bare = [isLatex](QString t) {
            return t.remove(u' ').remove(QLatin1String("\\,")).remove(QLatin1String("thin")).remove(isLatex ? u'{' : u'(').remove(isLatex ? u'}' : u')');
        };
        if (right.startsWith(QLatin1String("= ")) && bare(left.mid(side + 1)) == bare(right.mid(2))) {
            return linedUp(left, side);
        }
    }
    QString line = left;
    const QString& values = isLatex ? latexValues : typstValues;
    if (!values.isEmpty()) {
        line += QLatin1String(" = ") + values;
    }
    line += u' ' + right;
    return linedUp(line, given ? side : left.size() + 1);
}

Session::Session(QString name, QObject* parent): QObject(parent), number(Engine::instance().newSession()), called(std::move(name)) { stopEngineWithApp(); }

void Session::stopEngineWithApp() {
    static const bool ends = [] {
        qAddPostRoutine([] { Engine::instance().stop(); });  // (with the app: before what is static is gone)
        return true;
    }();
    Q_UNUSED(ends)
}

Session::~Session() { Engine::instance().close(number); }

void Session::setName(const QString& name) {
    if (called != name) {
        called = name;
        Q_EMIT nameChanged();
    }
}

// --- What there is -------------------------------------------------------------------------------------------------------------

quint64 Session::add(Past one) {
    one.id = ++newest;
    before.clear();
    all.push_back(std::move(one));
    if (all.size() > MAX_PAST) {
        all.erase(all.begin());
    }
    save();
    const quint64 id = newest;
    Q_EMIT pastChanged();
    Q_EMIT added(id);
    return id;
}

void Session::remove(quint64 id) {
    if (std::erase_if(all, [id](const Past& e) { return e.id == id; }) > 0) {
        save();
        Q_EMIT pastChanged();
    }
}

void Session::showAs(quint64 id, const Form& result) {
    for (Past& e: all) {
        if (e.id == id) {
            e.result = result;
            save();
            Q_EMIT pastChanged();
            return;
        }
    }
}

void Session::clear() {
    if (!all.empty()) {
        before = std::exchange(all, {});
        save();
        Q_EMIT pastChanged();
    }
}

void Session::undoClear() {
    if (!before.empty()) {
        all = std::exchange(before, {});
        save();
        Q_EMIT pastChanged();
    }
}

std::map<std::string, Memory> Session::values() const {
    std::map<std::string, Memory> out = held;
    out.erase("Ans");
    out.erase("PreAns");
    return out;
}

void Session::tell(const Result& result) {
    if (result.told) {
        held = result.memories;
        own = result.functions;
        save();
        Q_EMIT valuesChanged();
    }
}

void Session::reset() {
    Engine::instance().reset(number);
    ++resets;
    all.clear();
    before.clear();
    held.clear();
    own.clear();
    save();
    Q_EMIT pastChanged();
    Q_EMIT valuesChanged();
}

// --- Kept over a restart -------------------------------------------------------------------------------------------------------

void Session::save() const {
    if (file.isEmpty()) {
        return;
    }
    QSaveFile out(file);
    if (out.open(QIODevice::WriteOnly)) {
        out.write(QJsonDocument(saved()).toJson(QJsonDocument::Compact));
        out.commit();
    }
}

QJsonObject Session::saved() const {
    QJsonObject memories;
    for (const auto& [name, m]: held) {
        memories[text(name)] = QJsonArray{text(m.expression), text(m.tex), text(m.typst)};
    }
    QJsonObject functions;
    for (const auto& [name, f]: own) {
        functions[text(name)] = QJsonObject{{"parameters", listOf(f.parameters)}, {"body", text(f.body)}, {"decimal", text(f.decimal)},
                                            {"uses", listOf(f.uses)}, {"shown", calc::saved(f.shown)}};
    }
    QJsonArray entries;
    for (const Past& e: all) {
        QJsonObject o{{"angle", angleName(e.angle)}, {"input", e.input}, {"tex", e.tex}, {"latex", e.latex}, {"typst", e.typst},
                      {"latexValues", e.latexValues}, {"typstValues", e.typstValues}, {"qalculate", e.qalculate}, {"solved", e.solved},
                      {"value", e.value}, {"problem", e.problem}, {"result", calc::saved(e.result)}};
        if (e.formula) {
            o["formula"] = text(e.formula->saved());
        }
        entries.append(o);
    }
    return {{"version", 3}, {"angle", angleName(angle)}, {"memories", memories}, {"functions", functions}, {"history", entries}};
}

std::shared_ptr<Session> Session::keptIn(const QString& path) {
    static std::map<QString, std::weak_ptr<Session>> open;
    if (auto there = open[path].lock()) {
        return there;
    }
    auto session = std::make_shared<Session>();
    session->file = path;
    QFile in(path);
    if (in.open(QIODevice::ReadOnly) && in.size() <= 4 * 1024 * 1024) {
        session->load(QJsonDocument::fromJson(in.readAll()).object());
    }
    open[path] = session;
    return session;
}

void Session::load(const QJsonObject& from) {
    const int version = from["version"].toInt();
    if (version < 1 || version > 3) {
        return;
    }
    angle = angleFrom(from["angle"].toString());
    held.clear();
    own.clear();
    all.clear();
    std::map<std::string, std::string> expressions;
    const QJsonObject memories = from["memories"].toObject();
    for (auto it = memories.begin(); it != memories.end(); ++it) {
        const QJsonArray m = it.value().toArray();
        const std::string name = it.key().toStdString();
        if (!letterNode(name) && name != "Ans" && name != "PreAns") {
            continue;
        }
        if (version == 1 && m[0].toString() == QLatin1String("0")) {
            continue;  // (there a letter without a value was 0)
        }
        held[name] = {m[0].toString().toStdString(), m[1].toString().toStdString(), m[2].toString().toStdString()};
        expressions[name] = held[name].expression;
    }
    const QJsonObject functions = from["functions"].toObject();
    for (auto it = functions.begin(); it != functions.end(); ++it) {
        const QJsonObject o = it.value().toObject();
        OwnFunction f{listFrom(o["parameters"]), o["body"].toString().toStdString(), o["decimal"].toString().toStdString(), listFrom(o["uses"]), formFrom(o["shown"])};
        if (!f.parameters.empty() && !f.body.empty()) {
            own[it.key().toStdString()] = std::move(f);
        }
    }
    if (!expressions.empty() || !own.empty()) {
        Engine::instance().restore(expressions, own, number);
    }
    const auto add = [this](Past e) {
        if (all.size() < MAX_PAST) {
            e.id = ++newest;
            all.push_back(std::move(e));
        }
    };
    // (Pro had a list of its own once)
    for (const auto& v: from["pro"].toArray()) {
        const QJsonObject o = v.toObject();
        Past e;
        e.input = o["input"].toString();
        const Form understood = formFrom(o["understood"]);
        e.tex = e.latex = text(understood.tex);
        e.typst = text(understood.typst);
        e.qalculate = e.input;
        e.result = formFrom(o["result"]);
        e.value = o["value"].toString();
        e.problem = o["problem"].toString();
        if (e.fromPro()) {
            add(std::move(e));
        }
    }
    for (const auto& v: from["history"].toArray()) {
        const QJsonObject o = v.toObject();
        Past e;
        Formula f;
        if (f.load(o["formula"].toString().toStdString())) {
            e.formula = std::move(f);
        }
        e.input = o["input"].toString();
        if (!e.formula && !e.fromPro()) {
            continue;
        }
        e.angle = o.contains("angle") ? angleFrom(o["angle"].toString()) : angle;
        e.tex = o["tex"].toString();
        e.latex = o["latex"].toString();
        e.typst = o["typst"].toString();
        e.latexValues = o["latexValues"].toString();
        e.typstValues = o["typstValues"].toString();
        e.qalculate = o["qalculate"].toString();
        e.solved = o["solved"].toBool();
        e.value = o["value"].toString();
        e.problem = o["problem"].toString();
        e.result = formFrom(o["result"]);
        e.result.rounded = e.result.rounded || o["rounded"].toBool();
        add(std::move(e));
    }
    Q_EMIT pastChanged();
    Q_EMIT valuesChanged();
}

}  // namespace xqt::calc
