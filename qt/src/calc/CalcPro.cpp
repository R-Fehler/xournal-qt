#include "CalcPro.h"

#include <algorithm>
#include <utility>

#include <QClipboard>
#include <QGuiApplication>
#include <QJsonObject>
#include <QPointer>
#include <QRegularExpression>
#include <QStringList>

#include "CalcSymbols.h"

namespace xqt::calc {

namespace {
bool inWord(QChar c) { return c.isLetterOrNumber() || c == u'_'; }
int wordStart(const QString& text, int cursor) {
    int i = std::min<int>(cursor, static_cast<int>(text.size()));
    while (i > 0 && inWord(text[i - 1])) {
        --i;
    }
    // (2sin: the word is sin)
    while (i < cursor && i < text.size() && text[i].isDigit()) {
        ++i;
    }
    return i;
}
QJsonArray saved(const Form& f) { return {QString::fromStdString(f.tex), QString::fromStdString(f.typst), QString::fromStdString(f.text)}; }
Form formFrom(const QJsonArray& a) { return {a[0].toString().toStdString(), a[1].toString().toStdString(), a[2].toString().toStdString(), false}; }
}  // namespace

ProLine::ProLine(QObject* parent): QObject(parent) {}

void ProLine::enter(const QString& text) {
    const QString input = text.simplified();
    if (input.isEmpty() || input.size() > 4000) {
        return;
    }
    Request r;
    r.pro = true;
    r.expression = input.toStdString();
    r.decimal = decimal ? decimal().toStdString() : ".";
    ++waiting;
    Q_EMIT changed();
    const QPointer<ProLine> self(this);
    Engine::instance().calculate(r, [self, input](const Result& result) {
        QMetaObject::invokeMethod(
                qApp,
                [self, input, result] {
                    if (!self) {
                        return;
                    }
                    --self->waiting;
                    Entry e;
                    e.input = input;
                    e.understood = result.understood;
                    if (!result.ok) {
                        e.problem = problemOf(result);
                    } else {
                        const auto add = [&](const Form& f, bool rounded) {
                            if (f.empty()) {
                                return;
                            }
                            const bool first = e.result.empty();
                            if (result.statement) {
                                e.result = {"\\Rightarrow " + f.tex, "=> " + f.typst, "→ " + f.text, false};
                                return;
                            }
                            e.result.tex += (first ? "" : " ") + std::string(rounded ? "\\approx " : "= ") + f.tex;
                            e.result.typst += (first ? "" : " ") + std::string(rounded ? "approx " : "= ") + f.typst;
                            e.result.text += (first ? "" : " ") + std::string(rounded ? "≈ " : "= ") + f.text;
                        };
                        add(result.exact, false);
                        add(result.decimal, result.decimal.rounded);
                        e.value = QString::fromStdString(result.decimal.empty() ? result.exact.text : result.decimal.text);
                    }
                    self->before.clear();
                    self->all.push_back(std::move(e));
                    if (self->all.size() > MAX_ENTRIES) {
                        self->all.erase(self->all.begin());
                    }
                    Q_EMIT self->changed();
                    self->tell(result);
                    Q_EMIT self->toSave();
                },
                Qt::QueuedConnection);
    });
}

void ProLine::tell(const Result& result) {
    if (!result.memories.empty()) {
        functions = result.functions;
        Q_EMIT memoriesChanged(result.memories);
        Q_EMIT definedChanged();
    }
}

QString ProLine::problemOf(const Result& result) {
    const QString error = QString::fromStdString(result.error);
    if (error == QLatin1String("long")) {
        return tr("That gets too long");
    }
    if (result.problem == Result::Problem::Timeout) {
        return tr("Takes too long");
    }
    if (error.startsWith(QLatin1String("blocked:"))) {
        return tr("%1 is not available here").arg(error.mid(8));
    }
    if (error.startsWith(QLatin1String("function:"))) {
        return tr("There is no function %1").arg(error.mid(9));
    }
    if (error.startsWith(QLatin1String("gone:"))) {
        return tr("%1 is needed by a function used here, but has been forgotten").arg(error.mid(5));
    }
    if (error.startsWith(QLatin1String("values:"))) {
        return tr("It takes these values: %1").arg(error.mid(7));
    }
    if (error.startsWith(QLatin1String("taken:"))) {
        return tr("%1 already means something in Qalculate: choose another name").arg(error.mid(6));
    }
    if (error.startsWith(QLatin1String("engine:"))) {
        return error.mid(7);
    }
    return error == QLatin1String("ans")      ? tr("There is no result before this one") :
           error == QLatin1String("assign")   ? tr("To keep a value: F := 12 kN (one letter, also with an index: F_max, sigma). A function: f(x) := x^2") :
           error == QLatin1String("itself")   ? tr("A function cannot use itself") :
           error == QLatin1String("ansInside") ? tr("A function cannot use ans") :
           error == QLatin1String("notValue") ? tr("Only a result without unknowns can be kept") :
           error == QLatin1String("integral") ? tr("No result found for the integral: it may be infinite, or too hard to calculate here") :
                                                tr("No result found");
}

void ProLine::look() {
    if (looking || !known.empty()) {
        return;
    }
    looking = true;
    const QPointer<ProLine> self(this);
    Engine::instance().names([self](const std::vector<NameInfo>& names) {
        QMetaObject::invokeMethod(
                qApp,
                [self, names] {
                    if (self) {
                        self->known = names;
                        Q_EMIT self->namesChanged();
                    }
                },
                Qt::QueuedConnection);
    });
}

QVariantList ProLine::suggestions(const QString& text, int cursor) {
    look();
    const int from = wordStart(text, cursor);
    const QString word = text.mid(from, cursor - from);
    if (word.isEmpty() || (cursor < text.size() && inWord(text[cursor]))) {
        return {};
    }
    QVariantList out;
    for (const auto& [n, f]: functions) {
        if (const QString name = QString::fromStdString(n); name.startsWith(word)) {
            out.append(QVariantMap{{"insert", name + u'('}, {"name", name}, {"about", QString::fromStdString(f.shown.text)}});
        }
    }
    if (values) {
        for (const auto& [n, value]: values()) {
            const QString name = QString::fromStdString(n);
            if (name.size() > word.size() && name.startsWith(word)) {
                out.append(QVariantMap{{"insert", name}, {"name", name}, {"about", tr("has a value")}});
            }
        }
    }
    if (word.size() < 2) {
        return out;  // (one letter is mostly a unit or an unknown)
    }
    // By a name first, then by a word of the title: "deviation" finds stdev, "inch" in, "speed" speed_of_light
    std::vector<std::pair<const NameInfo*, QString>> byName;
    std::vector<std::pair<const NameInfo*, QString>> byTitle;
    for (const NameInfo& f: known) {
        if ((!f.common && !withRare)) {
            continue;
        }
        const bool function = f.kind == NameInfo::Kind::Function;
        const QString name = QString::fromStdString(f.name);
        if (!function && name == word) {
            continue;  // (it is written already)
        }
        // (the case matters for a short unit: Pa is not pa)
        const auto begins = [&](const QString& n) { return n.startsWith(word, function || word.size() > 2 ? Qt::CaseInsensitive : Qt::CaseSensitive); };
        const auto other = std::find_if(f.others.begin(), f.others.end(), [&](const std::string& n) { return n.size() > 2 && begins(QString::fromStdString(n)); });
        if (begins(name)) {
            byName.emplace_back(&f, name);
        } else if (other != f.others.end()) {
            byName.emplace_back(&f, function ? QString::fromStdString(*other) : name);
        } else if (word.size() >= 4 && (u' ' + QString::fromStdString(f.title)).contains(u' ' + word, Qt::CaseInsensitive)) {
            byTitle.emplace_back(&f, name);
        }
    }
    std::stable_sort(byName.begin(), byName.end(), [](const auto& a, const auto& b) { return a.second.size() < b.second.size(); });
    byName.insert(byName.end(), byTitle.begin(), byTitle.end());
    for (const auto& [f, name]: byName) {
        if (out.size() >= 12) {
            break;
        }
        const QString title = QString::fromStdString(f->title);
        out.append(QVariantMap{{"insert", f->kind == NameInfo::Kind::Function ? name + u'(' : name}, {"name", name},
                               {"about", f->kind == NameInfo::Kind::Function ? title :
                                         f->kind == NameInfo::Kind::Unit     ? tr("Unit: %1").arg(title) :
                                                                               tr("Constant: %1").arg(title)}});
    }
    return out;
}

QVariantMap ProLine::completed(const QString& text, int cursor, const QString& name) const {
    const int from = wordStart(text, cursor);
    QString out = text.left(from) + name;
    const int at = static_cast<int>(out.size());
    QString rest = text.mid(cursor);
    if (name.endsWith(u'(')) {
        rest = rest.startsWith(u'(') ? rest.mid(1) : u')' + rest;
    }
    return {{"text", out + rest}, {"cursor", at}};
}

QString ProLine::signatureAt(const QString& text, int cursor) {
    look();
    int depth = 0;
    for (int i = std::min<int>(cursor, static_cast<int>(text.size())) - 1; i >= 0; --i) {
        if (text[i] == u')') {
            ++depth;
        } else if (text[i] == u'(' && depth-- == 0) {
            const int from = wordStart(text, i);
            const std::string name = text.mid(from, i - from).toStdString();
            if (const auto mine = functions.find(name); mine != functions.end()) {
                return QString::fromStdString(mine->second.shown.text);
            }
            const auto f = std::find_if(known.begin(), known.end(), [&](const NameInfo& k) {
                return k.kind == NameInfo::Kind::Function && (k.name == name || std::find(k.others.begin(), k.others.end(), name) != k.others.end());
            });
            if (f != known.end()) {
                return QString::fromStdString(name + "(" + f->arguments + ")");
            }
            depth = 0;  // (a plain bracket: the function may be around it)
        }
    }
    return {};
}

void ProLine::setRare(bool on) {
    if (withRare != on) {
        withRare = on;
        Q_EMIT namesChanged();
    }
}

QVariantList ProLine::names(const QString& kind, const QString& search) {
    look();
    const auto wanted = kind == QLatin1String("units")     ? NameInfo::Kind::Unit :
                        kind == QLatin1String("constants") ? NameInfo::Kind::Constant :
                                                             NameInfo::Kind::Function;
    const QStringList words = search.split(u' ', Qt::SkipEmptyParts);
    QVariantList out;
    for (const NameInfo& f: known) {
        if (f.kind != wanted || (!f.common && !withRare)) {
            continue;
        }
        QString where = QString::fromStdString(f.name + " " + f.title + " " + f.category);
        for (const std::string& n: f.others) {
            where += u' ' + QString::fromStdString(n);
        }
        if (!std::all_of(words.begin(), words.end(), [&](const QString& w) { return where.contains(w, Qt::CaseInsensitive); })) {
            continue;
        }
        const QString name = QString::fromStdString(f.name);
        const QString detail = QString::fromStdString(f.arguments);
        const bool function = wanted == NameInfo::Kind::Function;
        out.append(QVariantMap{{"name", name}, {"insert", function ? name + QStringLiteral("(") : name}, {"title", QString::fromStdString(f.title)},
                               {"category", QString::fromStdString(f.category)},
                               {"detail", function          ? name + u'(' + detail + u')' :
                                          detail.isEmpty()  ? name :
                                          wanted == NameInfo::Kind::Unit ? QStringLiteral("1 ") + name + QStringLiteral(" = ") + detail :
                                                                           name + QStringLiteral(" = ") + detail},
                               {"about", QString::fromStdString(f.about)}});
    }
    return out;
}

QString ProLine::written(int entry, const QString& format) const {
    if (entry < 0 || entry >= static_cast<int>(all.size())) {
        return {};
    }
    const Entry& e = all[static_cast<size_t>(entry)];
    if (!e.problem.isEmpty()) {
        return e.input;
    }
    if (format == QLatin1String("latex")) {
        return QString::fromStdString("$" + e.understood.tex + (e.result.empty() ? "" : " " + e.result.tex) + "$");
    }
    if (format == QLatin1String("typst")) {
        return QString::fromStdString("$" + e.understood.typst + (e.result.empty() ? "" : " " + e.result.typst) + "$");
    }
    return format == QLatin1String("result") ? e.value : (e.input + u' ' + QString::fromStdString(e.result.text)).trimmed();
}

void ProLine::copy(int entry, const QString& format) const {
    if (const QString text = written(entry, format); !text.isEmpty()) {
        QGuiApplication::clipboard()->setText(text);
    }
}

void ProLine::forget(int entry) {
    if (entry >= 0 && entry < static_cast<int>(all.size())) {
        all.erase(all.begin() + entry);
        Q_EMIT changed();
        Q_EMIT toSave();
    }
}

void ProLine::clear() {
    if (!all.empty()) {
        before = std::exchange(all, {});
        Q_EMIT changed();
        Q_EMIT toSave();
    }
}

void ProLine::undoClear() {
    if (!before.empty()) {
        all = std::exchange(before, {});
        Q_EMIT changed();
        Q_EMIT toSave();
    }
}

void ProLine::reset() {
    all.clear();
    before.clear();
    functions.clear();
    Q_EMIT changed();
    Q_EMIT definedChanged();
    Q_EMIT toSave();
}

QVariantList ProLine::defined() const {
    QVariantList out;
    if (values) {
        for (const auto& [n, value]: values()) {
            const QString name = QString::fromStdString(n);
            out.append(QVariantMap{{"name", name}, {"insert", name}, {"tex", QString::fromStdString(letterTex(n) + "=" + value.tex)}});
        }
    }
    for (const auto& [n, f]: functions) {
        const QString name = QString::fromStdString(n);
        out.append(QVariantMap{{"name", name}, {"insert", name + u'('}, {"tex", QString::fromStdString(f.shown.tex)}});
    }
    return out;
}

void ProLine::forgetDefined(const QString& name) {
    Request r;
    r.pro = true;
    r.decimal = decimal ? decimal().toStdString() : ".";
    if (!name.isEmpty()) {
        r.forget.push_back(name.toStdString());
    } else {
        for (const QVariant& one: defined()) {
            r.forget.push_back(one.toMap()["name"].toString().toStdString());
        }
    }
    if (r.forget.empty()) {
        return;
    }
    const QPointer<ProLine> self(this);
    Engine::instance().calculate(r, [self](const Result& result) {
        QMetaObject::invokeMethod(
                qApp,
                [self, result] {
                    if (self) {
                        self->tell(result);
                        Q_EMIT self->toSave();
                    }
                },
                Qt::QueuedConnection);
    });
}

QVariantList ProLine::entries() const {
    QVariantList out;
    for (const Entry& e: all) {
        out.append(QVariantMap{{"input", e.input}, {"understood", QString::fromStdString(e.understood.tex)}, {"result", QString::fromStdString(e.result.tex)}, {"problem", e.problem}});
    }
    return out;
}

QJsonArray ProLine::saved() const {
    QJsonArray out;
    for (const Entry& e: all) {
        out.append(QJsonObject{{"input", e.input}, {"understood", calc::saved(e.understood)}, {"result", calc::saved(e.result)}, {"value", e.value}, {"problem", e.problem}});
    }
    return out;
}

QJsonObject ProLine::savedFunctions() const {
    const auto list = [](const std::vector<std::string>& from) {
        QJsonArray out;
        for (const std::string& s: from) {
            out.append(QString::fromStdString(s));
        }
        return out;
    };
    QJsonObject out;
    for (const auto& [name, f]: functions) {
        out[QString::fromStdString(name)] = QJsonObject{{"parameters", list(f.parameters)}, {"body", QString::fromStdString(f.body)},
                                                        {"decimal", QString::fromStdString(f.decimal)}, {"uses", list(f.uses)}, {"shown", calc::saved(f.shown)}};
    }
    return out;
}

std::map<std::string, OwnFunction> ProLine::loadFunctions(const QJsonObject& from) {
    const auto list = [](const QJsonValue& from) {
        std::vector<std::string> out;
        for (const auto& v: from.toArray()) {
            out.push_back(v.toString().toStdString());
        }
        return out;
    };
    functions.clear();
    for (auto it = from.begin(); it != from.end(); ++it) {
        const QJsonObject o = it.value().toObject();
        OwnFunction f{list(o["parameters"]), o["body"].toString().toStdString(), o["decimal"].toString().toStdString(), list(o["uses"]), formFrom(o["shown"].toArray())};
        if (!f.parameters.empty() && !f.body.empty()) {
            functions[it.key().toStdString()] = std::move(f);
        }
    }
    Q_EMIT definedChanged();
    return functions;
}

void ProLine::load(const QJsonArray& from) {
    all.clear();
    for (const auto& v: from) {
        const QJsonObject o = v.toObject();
        if (all.size() < MAX_ENTRIES && !o["input"].toString().isEmpty()) {
            all.push_back({o["input"].toString(), formFrom(o["understood"].toArray()), formFrom(o["result"].toArray()), o["value"].toString(), o["problem"].toString()});
        }
    }
    Q_EMIT changed();
}

}  // namespace xqt::calc
