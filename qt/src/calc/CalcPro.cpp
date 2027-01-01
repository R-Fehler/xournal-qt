#include "CalcPro.h"

#include <algorithm>
#include <set>
#include <utility>

#include <QClipboard>
#include <QGuiApplication>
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
}  // namespace

void ProLine::setSession(Session* to) {
    if (session) {
        session->disconnect(this);
    }
    session = to;
    connect(session, &Session::pastChanged, this, &ProLine::changed);
    connect(session, &Session::valuesChanged, this, &ProLine::definedChanged);
    Q_EMIT changed();
    Q_EMIT definedChanged();
}

void ProLine::enter(const QString& text) {
    const QString input = text.simplified();
    if (input.isEmpty() || input.size() > 4000) {
        return;
    }
    Request r;
    r.pro = true;
    r.session = session->id();
    r.expression = input.toStdString();
    r.decimal = decimal ? decimal().toStdString() : ".";
    ++waiting;
    Q_EMIT changed();
    const QPointer<ProLine> self(this);
    Engine::instance().calculate(r, [self, input, whose = QPointer<Session>(session), epoch = session->epoch()](const Result& result) {
        QMetaObject::invokeMethod(
                qApp,
                [self, input, whose, epoch, result] {
                    if (!self) {
                        return;
                    }
                    --self->waiting;
                    if (!whose || epoch != whose->epoch()) {
                        Q_EMIT self->changed();
                        return;
                    }
                    Past e;
                    e.input = e.qalculate = input;
                    e.tex = e.latex = QString::fromStdString(result.understood.tex);
                    e.typst = QString::fromStdString(result.understood.typst);
                    e.formula = result.keys;
                    e.angle = result.keysInDegrees ? Angle::Degrees : Angle::Radians;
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
                    whose->tell(result);
                    whose->add(std::move(e));
                    Q_EMIT self->changed();
                },
                Qt::QueuedConnection);
    });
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
    if (error == QLatin1String("letters")) {
        return tr("The last result still has unknowns in it, or is an equation: the keys cannot go on with it");
    }
    return error == QLatin1String("ans")      ? tr("There is no result before this one") :
           error == QLatin1String("assign")   ? tr("To keep a value: F := 12 kN (one letter, also with an index: F_max, sigma). A function: f(x) := x^2") :
           error == QLatin1String("itself")   ? tr("A function cannot use itself") :
           error == QLatin1String("ansInside") ? tr("A function cannot use ans") :
           error.startsWith(QLatin1String("notValue:")) ? tr("The result still contains %1, so it is no single value. As a function of %1: %2(%1) := …").arg(error.section(u':', 1, 1), error.section(u':', 2)) :
           error == QLatin1String("unsolved") ? tr("No formula was found for this function") :
           error == QLatin1String("constant") ? tr("The constant C is not known, and the solution depends on it. Say a value: dsolve(diff(y; x) = …; 5; 2) is the one with y = 5 at x = 2") :
           error == QLatin1String("notValue") ? tr("Only a result without unknowns can be kept") :
           error == QLatin1String("onelimit") ? tr("An integral needs both limits, or none") :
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

std::vector<std::pair<const NameInfo*, QString>> namesFor(const std::vector<NameInfo>& known, const QString& word, bool withRare) {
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
    return byName;
}

QVariantList ProLine::suggestions(const QString& text, int cursor) {
    look();
    const int from = wordStart(text, cursor);
    const QString word = text.mid(from, cursor - from);
    if (word.isEmpty() || (cursor < text.size() && inWord(text[cursor]))) {
        return {};
    }
    QVariantList out;
    for (const auto& [n, f]: session->functions()) {
        if (const QString name = QString::fromStdString(n); name.startsWith(word)) {
            out.append(QVariantMap{{"insert", name + u'('}, {"name", name}, {"about", QString::fromStdString(f.shown.text)}});
        }
    }
    for (const auto& [n, value]: session->values()) {
        const QString name = QString::fromStdString(n);
        if (name.size() > word.size() && name.startsWith(word)) {
            out.append(QVariantMap{{"insert", name}, {"name", name}, {"about", tr("has a value")}});
        }
    }
    if (word.size() < 2) {
        return out;  // (one letter is mostly a unit or an unknown)
    }
    const auto byName = namesFor(known, word, withRare);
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
            if (const auto mine = session->functions().find(name); mine != session->functions().end()) {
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

QString ProLine::inputOf(const Past& e) const {
    if (e.fromPro() || !e.formula) {
        return e.input;
    }
    std::set<std::string> letters;
    for (const auto& [name, value]: session->memories()) {
        letters.insert(name);
    }
    return QString::fromStdString(e.formula->pro(e.angle == Angle::Degrees ? "deg" : e.angle == Angle::Radians ? "" : "gra", letters, e.solved));
}

QString ProLine::written(int entry, const QString& format) const {
    if (entry < 0 || entry >= static_cast<int>(session->past().size())) {
        return {};
    }
    const Past& e = session->past()[static_cast<size_t>(entry)];
    if (!e.problem.isEmpty()) {
        return e.input;
    }
    if (format == QLatin1String("latex") || format == QLatin1String("typst")) {
        return u'$' + e.written(format, false) + u'$';
    }
    return format == QLatin1String("result") ? e.written(format, false) : (inputOf(e) + u' ' + QString::fromStdString(e.withSign().text)).trimmed();
}

void ProLine::copy(int entry, const QString& format) const {
    if (const QString text = written(entry, format); !text.isEmpty()) {
        QGuiApplication::clipboard()->setText(text);
    }
}

void ProLine::forget(int entry) {
    if (entry >= 0 && entry < static_cast<int>(session->past().size())) {
        session->remove(session->past()[static_cast<size_t>(entry)].id);
    }
}

void ProLine::clear() { session->clear(); }

void ProLine::undoClear() { session->undoClear(); }

QVariantList ProLine::defined() const {
    QVariantList out;
    for (const auto& [n, value]: session->values()) {
        const QString name = QString::fromStdString(n);
        out.append(QVariantMap{{"name", name}, {"insert", name}, {"tex", QString::fromStdString(letterTex(n) + "=" + value.tex)}});
    }
    for (const auto& [n, f]: session->functions()) {
        const QString name = QString::fromStdString(n);
        out.append(QVariantMap{{"name", name}, {"insert", name + u'('}, {"tex", QString::fromStdString(f.shown.tex)}});
    }
    return out;
}

void ProLine::forgetDefined(const QString& name) {
    Request r;
    r.pro = true;
    r.session = session->id();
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
    Engine::instance().calculate(r, [whose = QPointer<Session>(session), epoch = session->epoch()](const Result& result) {
        QMetaObject::invokeMethod(
                qApp,
                [whose, epoch, result] {
                    if (whose && epoch == whose->epoch()) {
                        whose->tell(result);
                    }
                },
                Qt::QueuedConnection);
    });
}

QVariantList ProLine::entries() const {
    QVariantList out;
    for (const Past& e: session->past()) {
        out.append(QVariantMap{{"input", inputOf(e)}, {"understood", e.tex}, {"result", QString::fromStdString(e.withSign().tex)}, {"problem", e.problem}});
    }
    return out;
}

}  // namespace xqt::calc
