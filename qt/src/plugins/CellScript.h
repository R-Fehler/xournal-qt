/*
 * xournal-qt: runs the `js` cells of a Markdown text (qt/docs/features/calc-cells.md). A fresh QJSEngine each time, with nothing of
 * the app, no files and no network; its output is what the code gives to print() and plot(). It works on a thread of its own, as
 * a long call inside the engine (a sort) cannot be interrupted; the user interface goes on meanwhile.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <chrono>
#include <functional>
#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <QMetaType>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace xqt::plugins {

struct CellPlot {
    struct Curve {
        enum class Kind { Line, Bars, Band, Errors } kind = Kind::Line;
        std::vector<std::optional<std::pair<double, double>>> points;  ///< nothing: a gap
        /// Of each point x0, x1, y0, y1: a bar's box, the band's y0 and y1, the ends of the error bars ({}: for a line)
        std::vector<std::array<double, 4>> extents;
        QString name;
        QString color = QStringLiteral("#1a5fb4");  ///< #rrggbb
        bool line = true;       ///< its points are joined
        QString dash;           ///< of that line, as SVG has it ("": it is solid)
        double width = 1.8;
        QChar marker;           ///< one of . o s ^ v D x + * (null: none)
        double size = 5;
        double alpha = 1;
    };
    struct Axis {
        QString name;
        double min = 0, max = 1;
        std::vector<std::pair<double, QString>> ticks;  ///< ("": only a line of the grid)
        bool log = false;
    };
    QString title;
    std::vector<Curve> curves;
    Axis x, y;
    double width = 480, height = 300;
    bool grid = true, legend = true;
    bool equal = false;                  ///< one unit is as long on both axes
    std::vector<double> level, upright;  ///< lines right across, at a y and at an x
};
/// The picture, as SVG
std::string svgOf(const CellPlot& plot);

/// A plot of functions or numbers, as plot() of a script makes it. Nothing: `error` says why.
struct PlotCurve {
    std::function<double(double)> f;  ///< (null: it is x and y; no x: they are counted)
    std::vector<double> x, y;
    QString name;
};
std::optional<CellPlot> plotOf(const std::vector<PlotCurve>& curves, double from, double to, const QString& xName, const QString& yName, QString& error);

struct CellItem {
    enum class Kind { Text, Table, Plot } kind = Kind::Text;
    QString text;
    QStringList head;  ///< of a table
    std::vector<QStringList> rows;
    std::vector<bool> numeric;  ///< its columns of numbers
    CellPlot plot;
};
/// As Markdown. `picture`: what is written for a plot (an image line), nullopt: it could not be saved, and there is no Markdown.
std::optional<std::string> markdownOf(const std::vector<CellItem>& items, const std::function<std::optional<std::string>(const CellPlot&)>& picture);

struct CellCode {
    QString code;
    QVariantMap values;  ///< what `calc` cells above it define: numbers and lists of numbers
};
struct CellRun {
    std::vector<std::vector<CellItem>> outputs;  ///< of each cell ({} after an error)
    QString error;                               ///< "": all went well
    int cell = -1;                               ///< …in which cell and line of it (from 1; 0: not known)
    int line = 0;
};
/// Runs the cells one after the other in one engine, all together at most `limit`. Waits for it.
CellRun runCells(const std::vector<CellCode>& cells, std::chrono::milliseconds limit = std::chrono::seconds(2));

/// …on its own thread, one run at a time.
class CellRunner final: public QObject {
    Q_OBJECT
public:
    explicit CellRunner(QObject* parent = nullptr): QObject(parent) {}
    ~CellRunner() override;
    bool busy() const { return running; }
    void run(std::vector<CellCode> cells);

Q_SIGNALS:
    void done(const xqt::plugins::CellRun& result);

private:
    bool running = false;
    struct Shared;
    std::shared_ptr<Shared> shared;
};

}  // namespace xqt::plugins
