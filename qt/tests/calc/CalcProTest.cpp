/*
 * xournal-qt: the calculator's Pro line (qt/docs/features/calculator.md): the engine's own language.
 *
 * @license GNU GPLv2 or later
 */
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>
#include <gtest/gtest.h>

#include "CalcPro.h"
#include "Calculator.h"

using namespace xqt::calc;

namespace {

class CalcProTest: public ::testing::Test {
protected:
    void SetUp() override {
        c.setDecimal(".");
        c.act("reset");
        p = qobject_cast<ProLine*>(c.proLine());
    }
    /// XQT_CALC_TYPST=file: every formula as Typst, to be compiled
    void TearDown() override {
        QFile out(qEnvironmentVariable("XQT_CALC_TYPST"));
        if (out.fileName().isEmpty() || !out.open(QIODevice::Append)) {
            return;
        }
        for (int i = 0; i < p->entries().size(); ++i) {
            if (p->entries()[i].toMap()["problem"].toString().isEmpty()) {
                out.write((p->written(i, "typst") + "\n\n").toUtf8());
            }
        }
    }
    QVariantMap enter(const QString& text) {
        p->enter(text);
        EXPECT_TRUE(QTest::qWaitFor([&] { return !p->busy(); }, 15000)) << text.toStdString();
        return p->entries().isEmpty() ? QVariantMap() : p->entries().last().toMap();
    }
    /// The result as text with its = or ≈, or "! " and what is wrong
    std::string of(const QString& text) { return shown(text).toStdString(); }
    QString shown(const QString& text) {
        const QVariantMap e = enter(text);
        const QString problem = e["problem"].toString();
        const QString all = p->written(static_cast<int>(p->entries().size()) - 1, "text");
        return problem.isEmpty() ? all.mid(e["input"].toString().size() + 1) : "! " + problem;
    }
    std::string tex(const QString& text) { return enter(text)["result"].toString().toStdString(); }
    Calculator c;
    ProLine* p = nullptr;
};

}  // namespace

TEST_F(CalcProTest, numbersUnitsAndBases) {
    EXPECT_EQ(of("1+1"), "= 2");
    EXPECT_EQ(tex("1/3"), "= \\frac{1}{3} \\approx 0.3333333333");
    EXPECT_EQ(of("2^0.5"), "= sqrt(2) ≈ 1.414213562");
    EXPECT_EQ(tex("12 kN / (20 mm^2) to MPa"), "= 600\\,\\mathrm{MPa}");
    EXPECT_EQ(of("5 ft + 3 in to cm"), "= 160.02 cm");
    EXPECT_EQ(of("2 pi 5 cm to cm"), "≈ 31.41592654 cm");
    EXPECT_EQ(of("sqrt(6.25 m^2)"), "= 2.5 m");
    EXPECT_EQ(of("255 to hex"), "= 0xFF");
    EXPECT_EQ(of("-10 to bin"), "= -0b1010");
    EXPECT_EQ(of("0xFF + 1"), "= 256");
    EXPECT_EQ(of("0b1010"), "= 10");
    EXPECT_EQ(tex("360 to factors"), "= 2^{3}\\times 3^{2}\\times 5");
    EXPECT_EQ(tex("5+/-0.2"), "= 5.00\\pm 0.20");
    EXPECT_EQ(of("mean(1;2;3;4)"), "= 5/2 = 2.5");
    EXPECT_EQ(of("atan2(1, 1) - pi/4"), "= 0") << "a comma between the values, too";
}

TEST_F(CalcProTest, algebraAndCalculus) {
    EXPECT_EQ(tex("diff(x^3+2x)"), "= 3{x}^{2}+2");
    EXPECT_EQ(tex("integrate(x^2)"), "= \\frac{{x}^{3}}{3}+C");
    EXPECT_EQ(tex("x^2-5x+6=0"), "\\Rightarrow x=3\\;\\mathrm{or}\\;x=2");
    EXPECT_EQ(tex("factor(x^2-5x+6)"), "= \\begin{pmatrix}x-2&x-3\\end{pmatrix}");
    EXPECT_EQ(of("limit(sin(x)/x;0)"), "= 1") << "in radians";
    EXPECT_EQ(of("sin(30 deg)"), "= 1/2 = 0.5");
    EXPECT_EQ(of("solve(x^2=-4)"), "= [2i  -2i]") << "complex ones too";
    // Not the antiderivative where the integral has no value; numbers where there is no antiderivative
    EXPECT_TRUE(of("integrate(e^x;0;infinity)").starts_with("! No result found for the integral"));
    EXPECT_TRUE(of("integrate(e^(-x^4);0;infinity)").starts_with("≈ 0.90640247")) << of("integrate(e^(-x^4);0;infinity)");
    EXPECT_EQ(of("integrate(x^2;0;1)"), "= 1/3 ≈ 0.3333333333");
}

TEST_F(CalcProTest, howItWasUnderstood) {
    const auto as = [&](const QString& text) { return enter(text)["understood"].toString().toStdString(); };
    EXPECT_EQ(as("integrate(x^2)"), "\\int {x}^{2}\\,dx");
    EXPECT_EQ(as("integrate(x+1; 0; 2)"), "\\int_{0}^{2} \\left(x+1\\right)\\,dx");
    EXPECT_EQ(p->written(static_cast<int>(p->entries().size()) - 1, "typst").toStdString(), "$integral_(0)^(2) (x+1) thin dif x = 4$");
    EXPECT_EQ(as("integrate(y^2; 0; 1; y)"), "\\int_{0}^{1} {y}^{2}\\,dy");
    EXPECT_EQ(as("5+/-0.2"), "5\\pm 0.2");
    EXPECT_EQ(as("(5+/-0.2) * 3"), "3\\left(5\\pm 0.2\\right)");
    EXPECT_EQ(as("diff(x^3)"), "\\frac{d}{dx}\\left({x}^{3}\\right)");
    EXPECT_EQ(as("limit(sin(x)/x; 0)"), "\\lim_{x\\to 0} \\frac{\\sin\\left(x\\right)}{x}");
    EXPECT_EQ(as("normdist(1)"), "\\mathrm{normdist}\\left(1;\\,0;\\,1;\\,0\\right)") << "with what it takes when nothing is given";
    EXPECT_EQ(as("sin(30 deg)"), "\\sin\\left(30\\,{}^{\\circ}\\right)");
    EXPECT_EQ(as("mean(1; 2)"), "\\mathrm{mean}\\left(\\begin{pmatrix}1&2\\end{pmatrix}\\right)");
}

TEST_F(CalcProTest, matrices) {
    EXPECT_EQ(tex("[[1;2];[3;4]]*[5;6]"), "= \\begin{pmatrix}17\\\\39\\end{pmatrix}");
    EXPECT_EQ(tex("[1 2; 3 4]^-1"), "= \\begin{pmatrix}-2&1\\\\\\frac{3}{2}&-\\frac{1}{2}\\end{pmatrix}");
    EXPECT_EQ(of("det([1 2; 3 4])"), "= -2");
    EXPECT_EQ(of("ans^2"), "= 4");
    EXPECT_EQ(p->written(static_cast<int>(p->entries().size()) - 3, "typst").toStdString(), "$mat(1, 2; 3, 4)^(-1) = mat(-2, 1; frac(3, 2), -frac(1, 2))$");
}

TEST_F(CalcProTest, lettersWithAValue) {
    EXPECT_EQ(of("F := 12 kN"), "= 12 kN");
    EXPECT_EQ(of("A_1 := 20 mm^2"), "= 20 mm^2");
    const QVariantMap e = enter("F/A_1 to MPa");
    EXPECT_EQ(e["result"].toString(), "= 600\\,\\mathrm{MPa}");
    EXPECT_EQ(e["understood"].toString().toStdString(), "\\frac{F}{A_{1}}");
    // The keys know them, and the other way round
    c.paste("k = 3");
    c.act("equals");
    EXPECT_TRUE(QTest::qWaitFor([&] { return c.place() < 0; }, 8000));
    EXPECT_EQ(of("2k + 1"), "= 7");
    EXPECT_EQ(of("σ := 3 F"), "= 36 kN");
    // What cannot be kept
    EXPECT_TRUE(of("x := 5").starts_with("! To keep a value"));
    EXPECT_TRUE(of("length := 5").starts_with("! To keep a value"));
    EXPECT_TRUE(of("k := y + 1").starts_with("! Only a result without unknowns"));
    EXPECT_EQ(of("k"), "= 3");
}

TEST_F(CalcProTest, functionsOfTheUsers) {
    const auto names = [&] {
        QStringList out;
        for (const QVariant& d: p->defined()) {
            out << d.toMap()["insert"].toString();
        }
        return out.join(" ").toStdString();
    };
    EXPECT_EQ(enter("f(x) := x^2 + 1")["understood"].toString().toStdString(), "f\\left(x\\right)={x}^{2}+1");
    EXPECT_EQ(p->written(0, "text").toStdString(), "f(x) := x^2 + 1");
    EXPECT_EQ(of("f(3)"), "= 10");
    EXPECT_EQ(p->entries().last().toMap()["understood"].toString().toStdString(), "f\\left(3\\right)");
    EXPECT_EQ(p->written(1, "typst").toStdString(), "$f (3) = 10$");
    EXPECT_EQ(of("2f(1+1)^2"), "= 50") << "each value and the whole in brackets";
    EXPECT_EQ(tex("diff(f(x))"), "= 2x");
    EXPECT_EQ(of("integrate(f(x); 0; 3)"), "= 12");
    EXPECT_EQ(of("f(f(1))"), "= 5");
    // Several values, units, words; a letter in it has the value of now
    EXPECT_EQ(enter("surface(width; height) := width * height")["problem"].toString().toStdString(), "");
    EXPECT_EQ(of("surface(2 m, 30 cm)"), "= 0.6 m^2");
    enter("k := 2");
    enter("g(m) := k m + f(m)");
    EXPECT_EQ(of("g(3)"), "= 16") << "m is what it is given, no metre";
    enter("k := 3");
    EXPECT_EQ(of("g(3)"), "= 19");
    EXPECT_EQ(names(), "k f( g( surface(");
    // An uncertain value, and an integral without a value, are seen through it
    enter("h(t) := integrate(e^x; 0; t)");
    EXPECT_TRUE(of("h(infinity)").starts_with("! No result found for the integral"));
    EXPECT_EQ(tex("f(3+/-0.1)"), "= 10.00\\pm 0.60");
    // What cannot be one
    EXPECT_EQ(of("f(1; 2)"), "! It takes these values: f(x)");
    EXPECT_EQ(of("f()"), "! It takes these values: f(x)");
    EXPECT_EQ(of("f(x) := g(x)"), "! A function cannot use itself") << "nor through another";
    EXPECT_EQ(of("r(x) := r(x-1)"), "! A function cannot use itself");
    EXPECT_EQ(of("mean(x) := x"), "! mean already means something in Qalculate: choose another name");
    EXPECT_EQ(of("save(x) := x"), "! save already means something in Qalculate: choose another name");
    EXPECT_EQ(of("q(x) := load(x)"), "! load is not available here");
    EXPECT_EQ(of("q(x; x) := x").substr(0, 17), "! To keep a value");
    EXPECT_EQ(of("q(2) := 3").substr(0, 17), "! To keep a value");
    EXPECT_EQ(of("f(3)"), "= 10") << "as before";
    // Forgotten: never a unit in its place (k: kilo, g: gram)
    const auto forget = [&](const QString& name, int left) {
        p->forgetDefined(name);
        EXPECT_TRUE(QTest::qWaitFor([&] { return p->defined().size() == left; }, 8000)) << names();
    };
    forget("k", 4);
    EXPECT_EQ(of("g(3)"), "! k is needed by a function used here, but has been forgotten");
    enter("k := 1");
    EXPECT_EQ(of("g(3)"), "= 13");
    // One name, one meaning
    enter("f := 5");
    EXPECT_EQ(names(), "f k g( h( surface(");
    EXPECT_EQ(of("g(3)"), "! f is needed by a function used here, but has been forgotten");
    // Suggested, with what it is
    const QVariantList some = p->suggestions("su", 2);
    ASSERT_FALSE(some.isEmpty());
    EXPECT_EQ(some[0].toMap()["insert"], "surface(");
    EXPECT_EQ(p->signatureAt("surface(", 8), "surface(width; height) := width * height");
    forget("", 0);
    EXPECT_TRUE(of("surface(1; 2)").starts_with("! There is no function surface"));
}

TEST_F(CalcProTest, clearingTheResultsKeepsWhatIsDefined) {
    enter("k := 7");
    enter("k + 1");
    p->clear();
    EXPECT_TRUE(p->entries().isEmpty());
    EXPECT_TRUE(p->cleared());
    EXPECT_EQ(p->defined().size(), 1);
    p->undoClear();
    EXPECT_EQ(p->entries().size(), 2);
    EXPECT_FALSE(p->cleared());
    p->clear();
    EXPECT_EQ(of("k"), "= 7");
    EXPECT_FALSE(p->cleared()) << "a new result: the old ones are gone";
    EXPECT_EQ(p->entries().size(), 1);
}

TEST_F(CalcProTest, nothingReachesFilesOrTheEnginesOwnNames) {
    for (const char* bad: {"load(/etc/passwd)", "export([1;2];/tmp/xqt-never)", "command(ls)", "plot(x)", "save(5;pi)", "SAVE(5;pi)", "1 + (k:=5)"}) {
        EXPECT_TRUE(of(bad).starts_with("! ")) << bad;
    }
    EXPECT_FALSE(QFile::exists("/tmp/xqt-never"));
    EXPECT_EQ(of("foo(3)"), "! There is no function foo");
    EXPECT_EQ(of("2 pi(1+1)"), "= 4 pi ≈ 12.56637061");
    EXPECT_EQ(of("cos(pi)"), "= -1");
    EXPECT_TRUE(p->names("functions", "load").isEmpty() || p->names("functions", "load").first().toMap()["name"] != "load");
}

TEST_F(CalcProTest, systemsStatisticsAndDistributions) {
    EXPECT_EQ(of("multisolve([x+y=3, x-y=1]; [x, y])"), "= [2  1]");
    EXPECT_EQ(of("stdev(1; 2; 3; 4)"), "= sqrt(15) / 3 ≈ 1.290994449");
    EXPECT_EQ(of("normdist(1; 0; 1; 1)"), "≈ 0.8413447461");
    EXPECT_EQ(of("linearfit([1; 2; 3]; [2; 4; 6])"), "= 2x");
    EXPECT_EQ(of("[3; 4] mm * 2"), "= [(6 mm); (8 mm)]");
    EXPECT_EQ(of("cross([1; 0; 0]; [0; 1; 0])"), "= [0  0  1]");
    EXPECT_EQ(tex("dsolve(diff(y; x) = 2y)"), "= {e}^{2x}C");
    EXPECT_EQ(tex("integrate(e^(2x))"), "= \\frac{{e}^{2x}}{2}+C");
    EXPECT_EQ(tex("sqrt(8) + pi"), "= \\pi +2\\sqrt{2} \\approx 5.970019778");
}

TEST_F(CalcProTest, theDecimalComma) {
    c.setDecimal(",");
    EXPECT_EQ(of("3,5 + 1"), "= 9/2 = 4,5");
    EXPECT_EQ(of("mean(1,5; 2,5)"), "= 2");
}

TEST_F(CalcProTest, suggestionsAndTheListOfFunctions) {
    p->suggestions("in", 2);
    ASSERT_TRUE(QTest::qWaitFor([&] { return p->ready(); }, 15000));
    EXPECT_GT(p->names("functions", "").size(), 300);
    const QVariantList some = p->suggestions("2+integ", 7);
    ASSERT_FALSE(some.isEmpty());
    EXPECT_EQ(some[0].toMap()["name"], "integrate");
    const QVariantMap done = p->completed("2+integ", 7, "integrate(");
    EXPECT_EQ(done["text"], "2+integrate()");
    EXPECT_EQ(done["cursor"], 12);
    EXPECT_TRUE(p->signatureAt("2+integrate()", 12).startsWith("integrate(")) << p->signatureAt("2+integrate()", 12).toStdString();
    EXPECT_EQ(p->signatureAt("2+integrate()", 13), "");
    // By what it is called
    const QVariantList deviation = p->names("functions", "standard deviation");
    EXPECT_TRUE(std::any_of(deviation.begin(), deviation.end(), [](const QVariant& f) { return f.toMap()["name"] == "stdev"; }));
    enter("F_max := 5");
    ASSERT_FALSE(p->suggestions("F_", 2).isEmpty());
    EXPECT_EQ(p->suggestions("F_", 2)[0].toMap()["name"], "F_max");
}

TEST_F(CalcProTest, constantsAndUnitsAreSuggested) {
    QElapsedTimer clock;
    clock.start();
    p->suggestions("in", 2);
    ASSERT_TRUE(QTest::qWaitFor([&] { return p->ready(); }, 15000));
    std::printf("common units: known after %d ms\n", static_cast<int>(clock.elapsed()));
    const auto offered = [&](const QString& word) {
        QStringList out;
        for (const QVariant& s: p->suggestions(word, static_cast<int>(word.size()))) {
            out << s.toMap()["insert"].toString();
        }
        return out;
    };
    EXPECT_TRUE(offered("5 inch").contains("in")) << offered("inch").join(" ").toStdString();
    EXPECT_TRUE(offered("speed").contains("speed_of_light")) << offered("speed").join(" ").toStdString();
    EXPECT_TRUE(offered("plan").contains("planck")) << offered("plan").join(" ").toStdString();
    EXPECT_TRUE(offered("newt").contains("N")) << offered("newt").join(" ").toStdString();
    EXPECT_FALSE(offered("ps").contains("ps"));
    // The rare ones only when asked for
    EXPECT_FALSE(offered("cicero").contains("cicero"));
    const auto units = p->names("units", "").size();
    const auto constants = p->names("constants", "").size();
    p->setRare(true);
    EXPECT_TRUE(offered("cicer").contains("cicero")) << offered("cicer").join(" ").toStdString();
    EXPECT_GT(p->names("units", "").size(), units + 80);
    EXPECT_GT(p->names("constants", "").size(), constants + 40);
    p->setRare(false);
    std::printf("%d common units, %d constants\n", static_cast<int>(units), static_cast<int>(constants));
    // Each is what it says when it is written: alone, and behind a number
    for (const char* kind: {"units", "constants"}) {
        for (const QVariant& n: p->names(kind, "")) {
            const QString name = n.toMap()["insert"].toString();
            std::printf("%s: %s\n", kind, n.toMap()["detail"].toString().toStdString().c_str());
            const QVariantMap e = enter("2 " + name);
            EXPECT_EQ(e["problem"].toString().toStdString(), "") << name.toStdString();
        }
    }
    EXPECT_EQ(of("5 ft to in"), "= 60 in");
}

TEST_F(CalcProTest, keptOverARestart) {
    QTemporaryDir dir;
    const QString file = dir.filePath("calculator.json");
    {
        Calculator first;
        first.keepIn(file);
        first.setDecimal(".");
        auto* line = qobject_cast<ProLine*>(first.proLine());
        line->enter("B := [1 2; 3 4]");
        line->enter("f(x) := x^2 + det(B)");
        ASSERT_TRUE(QTest::qWaitFor([&] { return !line->busy(); }, 8000));
    }
    Calculator second;
    second.keepIn(file);
    second.setDecimal(".");
    auto* line = qobject_cast<ProLine*>(second.proLine());
    ASSERT_EQ(line->entries().size(), 2);
    EXPECT_EQ(line->defined().size(), 2);
    EXPECT_EQ(line->entries()[0].toMap()["input"], "B := [1 2; 3 4]");
    line->enter("det(B)");
    ASSERT_TRUE(QTest::qWaitFor([&] { return !line->busy(); }, 8000));
    EXPECT_EQ(line->written(2, "result"), "-2");
    line->enter("f(3)");
    ASSERT_TRUE(QTest::qWaitFor([&] { return !line->busy(); }, 8000));
    EXPECT_EQ(line->written(3, "result"), "7");
}
