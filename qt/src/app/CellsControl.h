/*
 * xournal-qt: the calculating cells of the Markdown text being written in a window (qt/docs/features/calc-cells.md): `app.cells`.
 * It watches the text (on the pages, or as its source beside them), has its cells calculated a moment after a change, and writes
 * their results below them. Nothing is calculated or written in a text that is only looked at.
 *
 * In a document of pages the texts' cells go on from one to the next (CellTexts.h): the text being written is calculated with those
 * before it, and the others whose results change with it are changed in its undo step (MarkdownSession::changeOther).
 *
 * Which text is a cell and which its output is md::cells' to say; the calculating is calc::Sheet's.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include "CellTexts.h"
#include "MdCells.h"
#include "WindowContext.h"

namespace xqt {

class MarkdownEditor;
class SourceControl;
class SourceDocument;

namespace plugins {
class CellRunner;
struct CellRun;
}  // namespace plugins

namespace calc {
class Calculator;
class Session;
class Sheet;
}  // namespace calc

class CellsControl final: public QObject {
    Q_OBJECT
    /// Cells can be calculated (there is a calculator in this build)
    Q_PROPERTY(bool available READ available CONSTANT)
    /// A Markdown text is being written
    Q_PROPERTY(bool writing READ writing NOTIFY changed)
    /// The cell the cursor is in or in whose output ({}: none): {language, index, problem ("": none) and its line (from 1), changed
    /// (its output was changed by hand: it is left alone), low (the cursor is in the lower half of the view), note (what else there is to say: a word read
    /// as a unit though it has a value, or of the last run); of a `js` cell: running, outdated (its output is of older code)}
    Q_PROPERTY(QVariantMap cell READ cell NOTIFY changed)

public:
    /// `panel`: the text written in the panel beside the pages (null: none is). `panelPages`: its pages, which have its text then
    CellsControl(const WindowContext& window, SourceControl& sources, std::function<SourceDocument*()> panel, std::function<MarkdownSession*()> panelPages);
    ~CellsControl() override;

    static bool available();
    bool writing() const { return static_cast<bool>(text()); }
    QVariantMap cell() const { return shown; }
    /// Everything that is written has its results: before the text is saved
    void settle();
    /// The text, the cursor or where it is written may be another one.
    void look();
    /// The window shows documents for reading only
    void setLocked(bool on);
    /// Pictures of the text at this link were written again: show them
    void setPicturesChanged(std::function<void(const std::string&)> tell) { picturesChanged = std::move(tell); }
    /// The window's calculator, when it is asked for
    void setCalculator(std::function<QObject*()> get) { calculator = std::move(get); }

    /// Runs the `js` cell at the cursor, after those before it (their values are its own): never by itself, only when asked. Its output
    /// is written below it, and those of the ones before it that were outdated or had none.
    Q_INVOKABLE void run();
    /// The results that were changed by hand become ordinary text, and new ones are written above them.
    Q_INVOKABLE void writeAnew();
    /// The calculator gets what is defined up to the cell at the cursor: a copy, which the document never looks at again.
    Q_INVOKABLE bool openInCalculator();
    /// Calculations of the calculator's history (`ofPro`: places in Pro's) as lines for a cell: {lines, along: the lines ("F = 12 kN") of the values and functions
    /// they use and the text does not have at its cursor}
    Q_INVOKABLE QVariantMap linesOf(const QVariantList& entries, bool ofPro) const;
    /// Lines written in the cell at the cursor, or in a new one
    Q_INVOKABLE void insertLines(const QStringList& lines);

Q_SIGNALS:
    void changed();

private:
    /// Where the text is written: one of the two, or nothing
    struct Place {
        MarkdownEditor* page = nullptr;
        SourceDocument* source = nullptr;
        explicit operator bool() const { return page || source; }
        bool operator==(const Place&) const = default;
    };
    Place text() const;
    static std::string textOf(const Place& p);
    static size_t cursorOf(const Place& p);
    bool lowIn(const Place& p) const;
    void lookAtCursor();
    /// The text being written as it is on its pages (null: a file's source)
    MarkdownSession* pages() const;
    /// The other texts of the document that have cells, read again
    void readOthers();
    /// The cells above the text being written, then its own (`js` cells: what an output is of, md::cells::sourceSum)
    const std::vector<md::cells::Cell>& whole() const;
    /// The code of the `calc` cells: of the texts above and this one, or of `all`
    std::vector<std::string> codes(bool all) const;
    calc::Sheet& sheetNow();
    void calculate();
    /// What was calculated goes into the texts: this one, then the others
    void calculated();
    /// The results into the text. `now`: also those that would be waited with. False: they wait
    bool write(bool now);
    /// …and those of the other texts, if this one was changed
    void writeOthers();
    /// All results, waited for
    void bring();
    /// " It is defined further down.", if it is
    QString furtherDown(const std::string& name, size_t cell, int line) const;
    void applyBeside(const md::EditSet& edits);
    void apply(const md::format::Edit& edit);
    /// Changes of the text as one step of their own; the cursor stays with its words
    void applyStep(const md::EditSet& edits);
    void ran(const plugins::CellRun& result);
    /// The Markdown of a run of cell `index`, its plots saved (nullopt: they could not be, `error` says why)
    std::optional<std::string> outputOf(const plugins::CellRun& result, size_t number, size_t index, QString& error);

    WindowContext window;
    SourceControl& sources;
    std::function<SourceDocument*()> panel;
    std::function<MarkdownSession*()> panelPages;
    std::function<QObject*()> calculator;
    bool locked = false;

    Place place;
    QPointer<QObject> placeAlive;  ///< the source, or the view of the page
    std::string seen;              ///< the text
    std::vector<md::cells::Cell> cells;
    std::vector<CellText> texts;                 ///< of the document, with this one (its own cells are `cells`)
    std::vector<md::cells::Cell> above;          ///< the cells of those before it
    mutable std::vector<md::cells::Cell> joined;  ///< whole()
    bool hadSums = false;                         ///< it has `calc` cells, or had some since its writing began
    bool forAll = false;                          ///< the sheet has the cells of all texts
    bool writingNow = false;
    QTimer soon;
    QElapsedTimer sinceEdit;
    QVariantMap shown;
    std::unique_ptr<calc::Sheet> sheet;
    std::function<void(const std::string&)> picturesChanged;
    std::unique_ptr<plugins::CellRunner> runner;
    /// What runs, or ran last: where, and of which code
    struct Run {
        QPointer<QObject> where;
        std::vector<std::string> sums;  ///< of each `js` cell that runs (md::cells::sourceSum), the asked one is the last
        size_t above = 0;               ///< so many of them are in the texts before
        QString error;                  ///< "": none, of the cell with this number, at its line (from 1, 0: not known)
        int cell = -1;
        int line = 0;
        QString note;
    } last;
    std::map<QObject*, std::unique_ptr<calc::Session>> given;  ///< what the calculator got, by document
};

}  // namespace xqt
