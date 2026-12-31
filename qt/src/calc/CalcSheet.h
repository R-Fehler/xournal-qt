/*
 * xournal-qt: the `calc` cells of one document, calculated from top to bottom (qt/docs/features/calc-cells.md). They have a
 * session of the engine of their own: nothing of the calculator's is in it. After a change only the first cell that is another
 * one and those below it are calculated again.
 *
 * GUI thread; the calculating is on the engine's.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include <QObject>
#include <QString>

#include "CalcCell.h"
#include "CalcEngine.h"

namespace xqt::calc {

class Session;

class Sheet: public QObject {
    Q_OBJECT
public:
    explicit Sheet(QObject* parent = nullptr);
    ~Sheet() override;

    struct Trouble {
        int line = 0;      ///< the first of its lines in the cell (from 0)
        int lines = 1;
        std::string code;  ///< Result::error, or "long"
        QString words;     ///< what is wrong, for the user
    };
    struct Cell {
        std::string code;
        std::string output;  ///< Markdown ("": nothing is calculated in it)
        std::vector<std::string> plots;  ///< the pictures (SVG) of its plot(…): where they belong `output` has plotPlace(i) on a line of its own
        std::vector<Trouble> troubles;
        std::vector<Trouble> notes;  ///< what may be meant otherwise, though it was calculated
        bool late = false;   ///< something in it took too long: another computer may have its result
        int decimals = DECIMALS;  ///< of results, after it
        std::map<std::string, Memory> values;          ///< there are after it
        std::map<std::string, OwnFunction> functions;
    };
    static std::string plotPlace(size_t index) { return "\x1aplot" + std::to_string(index) + "\x1a"; }
    /// The cells' code. Calculates what is new: calculated() when that is done (at once, if nothing is).
    void setCells(const std::vector<std::string>& codes);
    bool busy() const { return running; }
    /// Waits for what is still to be calculated, at most this long (ms). False: it goes on.
    bool finish(int ms);
    /// Those that are calculated, from the top
    const std::vector<Cell>& cells() const { return done; }

    /// What is defined after the first `count` cells, for another session: everything it had is replaced
    void give(size_t count, Session* to) const;
    /// …as plain numbers in SI units (Engine::numbers)
    std::map<std::string, std::vector<std::vector<double>>> numbers(size_t count) const;
    /// What is wrong with a line, in words
    static QString problemOf(const std::string& error, bool late = false);

Q_SIGNALS:
    void calculated();

private:
    /// The next line, or the end
    void next();
    /// The cell after those that are done, from its first line
    void beginCell();
    void endCell();
    /// The rows so far into the output
    void writeRows();
    Request request() const;
    void take(const Result& result);

    const int session;
    std::vector<std::string> wanted;
    std::vector<Cell> done;
    bool running = false;
    quint64 round = 0;  ///< an answer of an earlier one no longer counts

    // The cell being calculated
    Cell now;
    std::vector<CellLine> lines;
    std::vector<int> decimals;  ///< of each line's result
    size_t line = 0;
    std::vector<std::string> rows;
};

}  // namespace xqt::calc
