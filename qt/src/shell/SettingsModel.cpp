#include "SettingsModel.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <string_view>

#include <QColor>
#include <QScreen>
#include <QVariantMap>
#include <QWindow>

#include "control/ToolEnums.h"
#include "control/ToolHandler.h"
#include "control/pagetype/PageTypeHandler.h"
#include "control/settings/ButtonConfig.h"
#include "control/settings/PageTemplateSettings.h"
#include "control/settings/Settings.h"
#include "control/settings/SettingsEnums.h"
#include "control/tools/StrokeStabilizerEnum.h"
#include "render/PaperTexture.h"
#include "session/AppContext.h"
#include "session/DocumentMode.h"
#include "session/FuzzyQuery.h"
#include "session/WordMatch.h"
#include "shell/ImageMemory.h"

#include "CanvasMemory.h"
#include "CanvasView.h"
#include "CurtainLayer.h"
#include "HoverPointer.h"
#include "MdReferences.h"
#include "PenGestures.h"
#include "ScreenCalibration.h"
#include "Todos.h"

namespace xqt {

namespace {
struct PaperFormat {
    const char* name;
    double width, height;  ///< portrait, in points
    bool wide = false;     ///< meant to be landscape (choosing it turns the page)
};
/// Millimetres in points (upstream stores page sizes in points, 1/72 inch)
constexpr double mm(double v) { return v * 72.0 / 25.4; }
// ISO A0 (posters) down to A7 (flashcards), then the common formats of upstream's page format dialog (GtkPaperSize)
// in points, and a 16:9 slide as PowerPoint makes it (13.33 x 7.5 in): a plain page size in the .xopp, as upstream
// stores any other. The settings keep a size, not an index: the order can change.
constexpr std::array<PaperFormat, 11> PAPER_FORMATS{{{"A0", mm(841), mm(1189)},
                                                      {"A1", mm(594), mm(841)},
                                                      {"A2", mm(420), mm(594)},
                                                      {"A3", mm(297), mm(420)},
                                                      {"A4", mm(210), mm(297)},
                                                      {"A5", mm(148), mm(210)},
                                                      {"A6", mm(105), mm(148)},
                                                      {"A7", mm(74), mm(105)},
                                                      {"Letter", 612, 792},
                                                      {"Legal", 612, 1008},
                                                      {QT_TRANSLATE_NOOP("SettingsModel", "16:9 (presentation)"), 540, 960,
                                                       true}}};

/// How long touch waits once the pen is away ("touch" / "timeout"), in milliseconds. Upstream waits a second; with a
/// pen that tells when it is near, touch is ignored while it is anyway, so here it does not wait at all.
constexpr int DEFAULT_PALM_TIMEOUT_MS = 0;
/// Up to which height a pen that tells its height counts as near ("touch" / "nearHeight"), percent; 100: all of it.
constexpr int DEFAULT_NEAR_HEIGHT_PERCENT = 100;
}  // namespace

int SettingsModel::previewMemory(Settings& s) {
    int mb = static_cast<int>(ImageMemory::DEFAULT_PREVIEW_MB);
    s.getCustomElement("xournalQt").getInt("previewMemory", mb);
    return mb;
}

int SettingsModel::canvasMemory(Settings& s) {
    int mb = 0;  // (not set: follows the machine)
    s.getCustomElement("xournalQt").getInt("canvasMemory", mb);
    const int maxMb = static_cast<int>(CanvasMemory::maxLimit() / (1024 * 1024));
    return mb > 0 ? std::min(mb, maxMb) : static_cast<int>(CanvasMemory::defaultLimit() / (1024 * 1024));
}

void SettingsModel::applyCanvasMemory(Settings& s) {
    CanvasMemory::instance().setLimit(static_cast<qint64>(canvasMemory(s)) * 1024 * 1024);
}

int SettingsModel::fuzzyTypos(Settings& s) {
    int typos = wordmatch::DEFAULT_TYPOS;
    s.getCustomElement("xournalQt").getInt("fuzzyTypos", typos);
    return std::clamp(typos, 0, wordmatch::MAX_TYPOS);
}

void SettingsModel::applyFuzzyTypos(Settings& s) { FuzzyQuery::setTypoTolerance(fuzzyTypos(s)); }

namespace {
/// The names of references and captions (Settings → Markdown): the setting's key, and where it goes.
struct ReferenceName {
    const char* key;
    std::string& (*of)(md::refs::Names&);
};
constexpr ReferenceName REFERENCE_NAMES[] = {
        {"refFigure", [](md::refs::Names& n) -> std::string& { return n.figure.one; }},
        {"refFigures", [](md::refs::Names& n) -> std::string& { return n.figure.several; }},
        {"captionFigure", [](md::refs::Names& n) -> std::string& { return n.figureTitle; }},
        {"refTable", [](md::refs::Names& n) -> std::string& { return n.table.one; }},
        {"refTables", [](md::refs::Names& n) -> std::string& { return n.table.several; }},
        {"captionTable", [](md::refs::Names& n) -> std::string& { return n.tableTitle; }},
        {"refEquation", [](md::refs::Names& n) -> std::string& { return n.equation.one; }},
        {"refEquations", [](md::refs::Names& n) -> std::string& { return n.equation.several; }},
        {"refSection", [](md::refs::Names& n) -> std::string& { return n.section.one; }},
        {"refSections", [](md::refs::Names& n) -> std::string& { return n.section.several; }},
};
}  // namespace

void SettingsModel::applyReferenceNames(Settings& s) {
    md::refs::Names names;
    for (const ReferenceName& name: REFERENCE_NAMES) {
        std::string v;
        s.getCustomElement("xournalQt").getString(name.key, v);
        if (!v.empty()) {
            name.of(names) = v;
        }
    }
    md::refs::setNames(std::move(names));
}

bool SettingsModel::handWhenOpening(Settings& s) {
#ifdef Q_OS_ANDROID
    bool on = true;
#else
    bool on = false;
#endif
    s.getCustomElement("touch").getBool("handWhenOpening", on);
    return on;
}

int SettingsModel::systemMemory() const { return static_cast<int>(CanvasMemory::systemMemory() / (1024 * 1024)); }

void SettingsModel::applyPreviewMemory(Settings& s) {
    ImageMemory::setPreviewMemory(static_cast<qint64>(previewMemory(s)) * ImageMemory::MB);
}

PageType SettingsModel::paperType(PageType base, Color color, bool textured) {
    if (base.isSpecial()) {
        return base;
    }
    base.config = paper::withLineColors(paper::withTexture(base.config, textured), color);
    return base;
}

QSizeF SettingsModel::paperSize(int index) {
    if (index < 0 || index >= static_cast<int>(PAPER_FORMATS.size())) {
        return {};
    }
    return {PAPER_FORMATS[static_cast<size_t>(index)].width, PAPER_FORMATS[static_cast<size_t>(index)].height};
}

int SettingsModel::paperFormatOf(double width, double height) {
    const double w = std::min(width, height), h = std::max(width, height);
    for (size_t i = 0; i < PAPER_FORMATS.size(); ++i) {
        if (std::abs(PAPER_FORMATS[i].width - w) < 1 && std::abs(PAPER_FORMATS[i].height - h) < 1) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

SettingsModel::SettingsModel(AppContext& app, QObject* parent):
        QObject(parent), app(app), settings(*app.getSettings()) {
    Settings& s = settings;

    // --- pen ---
    add("pressureSensitivity", [&s] { return QVariant(static_cast<bool>(s.isPressureSensitivity())); },
        [&s](const QVariant& v) { s.setPressureSensitivity(v.toBool()); });
    add("minimumPressure", [&s] { return QVariant(s.getMinimumPressure()); },
        [&s](const QVariant& v) { s.setMinimumPressure(std::clamp(v.toDouble(), 0.01, 1.0)); });
    add("pressureMultiplier", [&s] { return QVariant(s.getPressureMultiplier()); },
        [&s](const QVariant& v) { s.setPressureMultiplier(std::clamp(v.toDouble(), 0.5, 4.0)); });
    add("pressureGuessing", [&s] { return QVariant(s.isPressureGuessingEnabled()); },
        [&s](const QVariant& v) { s.setPressureGuessingEnabled(v.toBool()); });
    // The laser pointer's ink starts to fade this long after the pen is lifted (ms; upstream's setting, 500 ms)
    add("laserPointerFadeOutTime", [&s] { return QVariant(static_cast<int>(s.getLaserPointerFadeOutTime())); },
        [&s](const QVariant& v) { s.setLaserPointerFadeOutTime(static_cast<unsigned int>(std::clamp(v.toInt(), 0, 60000))); });
    // The pen's gestures (qt/docs/features/pen-gestures.md): hold to straighten, and how long the pen rests for it (ms)
    add("holdToStraighten", [&s] { return QVariant(pengestures::holdToStraighten(s)); },
        [&s](const QVariant& v) { pengestures::setHoldToStraighten(s, v.toBool()); });
    add("holdToStraightenTime", [&s] { return QVariant(pengestures::holdTime(s)); },
        [&s](const QVariant& v) { pengestures::setHoldTime(s, v.toInt()); });
    add("scratchOut", [&s] { return QVariant(pengestures::scratchOut(s)); },
        [&s](const QVariant& v) { pengestures::setScratchOut(s, v.toBool()); });
    // Tool of the pen's eraser end / side button (upstream button "eraser") and of the first barrel button.
    auto buttonTool = [this](Button button) {
        return std::pair{[this, button] {
                             return QVariant(QString::fromUtf8(
                                     toolTypeToString(settings.getButtonConfig(button)->getAction()).data()));
                         },
                         [this, button](const QVariant& v) {
                             ButtonConfig* cfg = settings.getButtonConfig(button);
                             ButtonConfig replacement(toolTypeFromString(v.toString().toStdString()), Colors::black,
                                                      TOOL_SIZE_NONE, DRAWING_TYPE_DEFAULT, ERASER_TYPE_NONE);
                             replacement.device = cfg->device;
                             *cfg = replacement;
                             this->app.initButtonTools();  // the button needs its tool (else it does nothing)
                             settings.customSettingsChanged();
                         }};
    };
    auto [eraserGet, eraserSet] = buttonTool(BUTTON_ERASER);
    add("eraserButtonTool", eraserGet, eraserSet);
    auto [stylusGet, stylusSet] = buttonTool(BUTTON_STYLUS_ONE);
    add("stylusButtonTool", stylusGet, stylusSet);
    auto [stylus2Get, stylus2Set] = buttonTool(BUTTON_STYLUS_TWO);
    add("stylusButton2Tool", stylus2Get, stylus2Set);
    add("eraserMode",
        [&app] { return QVariant(QString::fromUtf8(eraserTypeToString(app.getToolHandler()->getEraserType()).data())); },
        [&app](const QVariant& v) {
            const EraserType type = eraserTypeFromString(v.toString().toStdString());
            if (type != ERASER_TYPE_NONE) {
                app.getToolHandler()->setEraserType(type);
            }
        });
    // The tool's pointer over the page: a small dot or the crosshair (qt/docs/features/hover-cursors.md)
    add("hoverPointer",
        [&s] {
            return QVariant(QString::fromLatin1(hover::pointerSetting(s) == hover::Pointer::Crosshair ? "crosshair"
                                                                                                     : "dot"));
        },
        [&s](const QVariant& v) {
            hover::setPointerSetting(s, v.toString() == QLatin1String("crosshair") ? hover::Pointer::Crosshair
                                                                                   : hover::Pointer::Dot);
        });

    // Version history (qt/docs/features/hybrid-pdf.md): new PDFs with notes keep their versions from their first save
    // (off)
    add("keepVersionsOfNewPdfs", [&s] { return QVariant(DocumentMode::keepVersionsOfNewPdfs(s)); },
        [&s](const QVariant& v) { DocumentMode::setKeepVersionsOfNewPdfs(s, v.toBool()); });
    // Open documents at the page they were left at (off: at their first page)
    add("resumeAtLastPage",
        [&s] {
            bool resume = false;
            s.getCustomElement("xournalQt").getBool("resumeAtLastPage", resume);
            return QVariant(resume);
        },
        [&s](const QVariant& v) {
            s.getCustomElement("xournalQt").setBool("resumeAtLastPage", v.toBool());
            s.customSettingsChanged();
        });
    // Files opened from outside the libraries are copied into the default one first (qt/docs/features/library.md, "Files
    // opened from elsewhere"; off: opened where they are)
    add("copyOpenedFiles",
        [&s] {
            bool copy = false;
            s.getCustomElement("xournalQt").getBool("copyOpenedFiles", copy);
            return QVariant(copy);
        },
        [&s](const QVariant& v) {
            s.getCustomElement("xournalQt").setBool("copyOpenedFiles", v.toBool());
            s.getCustomElement("xournalQt").setBool("copyOpenedFilesAsked", true);  // (decided: no question any more)
            s.customSettingsChanged();
        });
    // The question whether to copy them was answered, or the setting above was changed (AppOpenedCopies.cpp)
    add("copyOpenedFilesAsked",
        [&s] {
            bool asked = false;
            s.getCustomElement("xournalQt").getBool("copyOpenedFilesAsked", asked);
            return QVariant(asked);
        },
        [&s](const QVariant& v) {
            s.getCustomElement("xournalQt").setBool("copyOpenedFilesAsked", v.toBool());
            s.customSettingsChanged();
        });
    // A tapped link to another document (qt/docs/features/links.md): "ask" (the default: a popup offers the three), or
    // opened at once in a new "tab", as the "reference" or "here" (in place of the current document)
    add("linkOpening",
        [&s] {
            std::string v;
            s.getCustomElement("xournalQt").getString("linkOpening", v);
            return QVariant(v == "tab" || v == "reference" || v == "here" ? QString::fromStdString(v)
                                                                          : QStringLiteral("ask"));
        },
        [&s](const QVariant& v) {
            const QString how = v.toString();
            s.getCustomElement("xournalQt")
                    .setString("linkOpening", how == "tab" || how == "reference" || how == "here" ? how.toStdString()
                                                                                                 : std::string("ask"));
            s.customSettingsChanged();
        });
    // Looking up selected text (qt/docs/features/citations.md): ask before a web address opens (it is shown whole), the
    // translator ("google", "deepl", "bing" or an address with {text} and {lang}) and the language translated into
    // ("": the system's)
    add("webConfirm",
        [&s] {
            bool on = true;
            s.getCustomElement("xournalQt").getBool("webConfirm", on);
            return QVariant(on);
        },
        [&s](const QVariant& v) {
            s.getCustomElement("xournalQt").setBool("webConfirm", v.toBool());
            s.customSettingsChanged();
        });
    // arXiv's search and its PDFs (the app's own networking, opt-in): "ask" (not decided yet), "on", "off"
    add("networkAccess",
        [&s] {
            std::string v;
            s.getCustomElement("xournalQt").getString("networkAccess", v);
            return QVariant(v == "on" || v == "off" ? QString::fromStdString(v) : QStringLiteral("ask"));
        },
        [&s](const QVariant& v) {
            const QString how = v.toString();
            s.getCustomElement("xournalQt")
                    .setString("networkAccess", how == "on" || how == "off" ? how.toStdString() : std::string("ask"));
            s.customSettingsChanged();
        });
    // (webSearch: an engine's key or a custom address with {text}, cite::searchEngines)
    for (const auto& [key, fallback]: {std::pair{"translateService", "google"}, std::pair{"translateLanguage", ""},
                                       std::pair{"webSearch", "google"}}) {
        add(key,
            [&s, key = key, fallback = fallback] {
                std::string v = fallback;
                s.getCustomElement("xournalQt").getString(key, v);
                return QVariant(QString::fromStdString(v));
            },
            [&s, key = key](const QVariant& v) {
                s.getCustomElement("xournalQt").setString(key, v.toString().trimmed().toStdString());
                s.customSettingsChanged();
            });
    }
    // To-dos (qt/docs/features/todos.md): "Collect to-dos from" the lines with the marker ("marked", the default) or
    // every check box ("all"); the marker (default "todo:")
    add("todoSource",
        [&s] { return QVariant(todos::Rules::of(s).all ? QStringLiteral("all") : QStringLiteral("marked")); },
        [&s](const QVariant& v) {
            s.getCustomElement("xournalQt").setString("todoSource", v.toString() == QLatin1String("all") ? "all" : "marked");
            s.customSettingsChanged();
        });
    add("todoMarker", [&s] { return QVariant(todos::Rules::of(s).marker); },
        [&s](const QVariant& v) {
            s.getCustomElement("xournalQt").setString("todoMarker", v.toString().trimmed().toStdString());
            s.customSettingsChanged();
        });
    // Hybrid PDFs (qt/docs/features/hybrid-pdf.md): notes of an annotated PDF go into the PDF itself (off:
    // "name.notes.pdf"); whether that was explained; a .xopp for Xournal++ written next to a hybrid PDF on every save
    for (const char* key: {"hybridIntoPdf", "hybridIntoPdfExplained", "hybridExportXopp"}) {
        add(key,
            [&s, key] {
                bool on = false;
                s.getCustomElement("xournalQt").getBool(key, on);
                return QVariant(on);
            },
            [&s, key](const QVariant& v) {
                s.getCustomElement("xournalQt").setBool(key, v.toBool());
                s.customSettingsChanged();
            });
    }
    // A document saved as "name.xopp" is saved as a hybrid PDF: what happens to the .xopp ("ask" each time, the
    // default; "trash", "update": kept up to date for Xournal++, "keep": left as it is)
    add("hybridOldXopp",
        [&s] {
            std::string v;
            s.getCustomElement("xournalQt").getString("hybridOldXopp", v);
            return QVariant(v == "trash" || v == "update" || v == "keep" ? QString::fromStdString(v)
                                                                         : QStringLiteral("ask"));
        },
        [&s](const QVariant& v) {
            const QString choice = v.toString();
            s.getCustomElement("xournalQt")
                    .setString("hybridOldXopp",
                               choice == "trash" || choice == "update" || choice == "keep" ? choice.toStdString()
                                                                                           : std::string("ask"));
            s.customSettingsChanged();
        });
    // How documents are kept (DocumentMode.h): "xopp" (Xournal++ files: .xopp next to their PDFs) or "pdf" (PDF files:
    // every document one PDF with notes). Asked at the first start; while not chosen, "xopp".
    add("documentMode", [&s] { return QVariant(DocumentMode::nameOf(DocumentMode::effective(s))); },
        [&s](const QVariant& v) {
            if (const auto mode = DocumentMode::fromName(v.toString()); mode != DocumentMode::Mode::Unset) {
                DocumentMode::store(s, mode);
            }
        });
    // What a new text document is (qt/docs/features/md-pdf.md): "pdf" (a PDF text document) or "md" (a Markdown file);
    // while it is not chosen, as the way documents are kept says
    add("newTextDocuments",
        [&s] {
            return QVariant(DocumentMode::newTextDocuments(s) == DocumentMode::TextKind::Pdf ? QStringLiteral("pdf")
                                                                                               : QStringLiteral("md"));
        },
        [&s](const QVariant& v) {
            DocumentMode::setNewTextDocuments(
                    s, v.toString() == "pdf" ? DocumentMode::TextKind::Pdf : DocumentMode::TextKind::Markdown);
        });
    // Quick note (qt/docs/features/quick-note.md): "note" (the default: a new note in the library's Inbox, named by the
    // date and time) or "daily" (a line "- HH:MM " added to today's Inbox/<date>.md)
    add("quickNote",
        [&s] {
            std::string v;
            s.getCustomElement("xournalQt").getString("quickNote", v);
            return QVariant(v == "daily" ? QStringLiteral("daily") : QStringLiteral("note"));
        },
        [&s](const QVariant& v) {
            s.getCustomElement("xournalQt").setString("quickNote", v.toString() == "daily" ? "daily" : "note");
            s.customSettingsChanged();
        });
    add("canvasMemory", [&s] { return QVariant(canvasMemory(s)); },
        [&s](const QVariant& v) {
            const int maxMb = static_cast<int>(CanvasMemory::maxLimit() / (1024 * 1024));
            s.getCustomElement("xournalQt").setInt("canvasMemory", std::clamp(v.toInt(), std::min(256, maxMb), maxMb));
            s.customSettingsChanged();
            applyCanvasMemory(s);
        });
    add("previewMemory", [&s] { return QVariant(previewMemory(s)); },
        [&s](const QVariant& v) {
            s.getCustomElement("xournalQt").setInt("previewMemory", std::clamp(v.toInt(), 64, 1024));
            s.customSettingsChanged();
            applyPreviewMemory(s);
        });
    // The fuzzy search's typo tolerance (the toggle itself is the library model's: app.library.fuzzySearch)
    add("fuzzyTypos", [&s] { return QVariant(fuzzyTypos(s)); },
        [&s](const QVariant& v) {
            s.getCustomElement("xournalQt").setInt("fuzzyTypos", std::clamp(v.toInt(), 0, wordmatch::MAX_TYPOS));
            s.customSettingsChanged();
            applyFuzzyTypos(s);
        });
    // What Markdown calls a figure, a table, … ("": pandoc-crossref's name; qt/docs/features/md-references.md)
    for (const ReferenceName& name: REFERENCE_NAMES) {
        add(name.key,
            [&s, key = name.key] {
                std::string v;
                s.getCustomElement("xournalQt").getString(key, v);
                return QVariant(QString::fromStdString(v));
            },
            [this, &s, key = name.key](const QVariant& v) {
                s.getCustomElement("xournalQt").setString(key, v.toString().simplified().toStdString());
                s.customSettingsChanged();
                applyReferenceNames(s);
                Q_EMIT referenceNamesChanged();
            });
    }
    add("snapGrid", [&s] { return QVariant(s.isSnapGrid()); }, [&s](const QVariant& v) { s.setSnapGrid(v.toBool()); });

    // --- touch ---
    add("palmRejectionTimeout",
        [&s] {
            int ms = DEFAULT_PALM_TIMEOUT_MS;
            s.getCustomElement("touch").getInt("timeout", ms);
            return QVariant(ms);
        },
        [&s](const QVariant& v) {
            s.getCustomElement("touch").setInt("timeout", std::clamp(v.toInt(), 0, 5000));
            s.customSettingsChanged();
        });
    add("palmNearHeight",
        [&s] {
            int percent = DEFAULT_NEAR_HEIGHT_PERCENT;
            s.getCustomElement("touch").getInt("nearHeight", percent);
            return QVariant(percent);
        },
        [&s](const QVariant& v) {
            s.getCustomElement("touch").setInt("nearHeight", std::clamp(v.toInt(), 1, 100));
            s.customSettingsChanged();
        });
    add("zoomGestures", [&s] { return QVariant(s.isZoomGesturesEnabled()); },
        [&s](const QVariant& v) { s.setZoomGesturesEnabled(v.toBool()); });
    // Two fingers twisted (and the touchpad's rotate gesture) turn the canvas (qt/docs/features/canvas-rotation.md)
    add("rotateGesture",
        [&s] {
            bool on = true;
            s.getCustomElement("xournalQt").getBool("rotateGesture", on);  // (CanvasView::rotateGestureSetting)
            return QVariant(on);
        },
        [&s](const QVariant& v) {
            s.getCustomElement("xournalQt").setBool("rotateGesture", v.toBool());
            s.customSettingsChanged();
        });
    // One finger draws with the tool, two scroll and zoom (upstream's setting; also the tool bar's toggle)
    add("touchDrawing", [&s] { return QVariant(s.getTouchDrawingEnabled()); },
        [&s](const QVariant& v) { s.setTouchDrawingEnabled(v.toBool()); });
    add("handWhenOpening", [&s] { return QVariant(handWhenOpening(s)); },
        [&s](const QVariant& v) {
            s.getCustomElement("touch").setBool("handWhenOpening", v.toBool());
            s.customSettingsChanged();
        });

    // Bigger targets for fingers (AdaptiveLayout's touch profile): "auto" (on Android and iOS, and after a finger
    // touched the screen), "on" or "off"
    add("touchProfile",
        [&s] {
            std::string mode = "auto";
            s.getCustomElement("touch").getString("profile", mode);
            return QVariant(QString::fromStdString(mode == "on" || mode == "off" ? mode : "auto"));
        },
        [&s](const QVariant& v) {
            const QString mode = v.toString();
            s.getCustomElement("touch").setString("profile",
                                                  mode == "on" || mode == "off" ? mode.toStdString() : "auto");
            s.customSettingsChanged();
        });

    // --- display ---
    // The smallest zoom, percent of 100 % (ViewController::minZoom; a page or a row of pages that would not fit whole
    // goes lower all the same)
    add("smallestZoom", [&s] { return QVariant(CanvasView::smallestZoomSetting(s)); },
        [&s](const QVariant& v) {
            s.getCustomElement("xournalQt")
                    .setInt("smallestZoom", std::clamp(v.toInt(), ViewController::SMALLEST_ZOOM_MIN,
                                                       ViewController::SMALLEST_ZOOM_MAX));
            s.customSettingsChanged();
        });
    // The layout follows the window's size (qt/docs/features/adaptive-layout.md); off: the desktop layout at every size
    add("adaptiveLayout",
        [&s] {
            bool on = true;
            s.getCustomElement("xournalQt").getBool("adaptiveLayout", on);
            return QVariant(on);
        },
        [&s](const QVariant& v) {
            s.getCustomElement("xournalQt").setBool("adaptiveLayout", v.toBool());
            s.customSettingsChanged();
        });

    // Presenting with two screens: the slide on the audience's screen, the presenter's console on the other
    // (qt/docs/features/presenter-view.md; PresenterConsole reads these); swapped: the audience's screen is the primary
    // one; the space for notes shown to the audience too (off by default); the audience following the presenter's zoom
    // (off by default: the audience keeps the whole slide while the presenter zooms in to write); while presenting the
    // laser pointer leads the rail when the rail holds none (on by default)
    for (const char* key:
         {"presenterView", "presenterSwapScreens", "presenterShowNotes", "presenterFollowView", "presenterLaser"}) {
        const bool fallback = std::string_view(key) == "presenterView" || std::string_view(key) == "presenterLaser";
        add(key,
            [&s, key, fallback] {
                bool on = fallback;
                s.getCustomElement("xournalQt").getBool(key, on);
                return QVariant(on);
            },
            [&s, key](const QVariant& v) {
                s.getCustomElement("xournalQt").setBool(key, v.toBool());
                s.customSettingsChanged();
            });
    }

    // How dark the curtain and the spotlight are, in percent (qt/docs/features/curtain.md; 100: black)
    add("curtainOpacity", [&s] { return QVariant(CurtainLayer::opacitySetting(s)); },
        [&s](const QVariant& v) {
            s.getCustomElement("xournalQt").setInt("curtainOpacity",
                                                   std::clamp(v.toInt(), CurtainLayer::OPACITY_MIN, 100));
            s.customSettingsChanged();
        });

    // The replay's hint was shown once (qt/docs/features/timeline.md, "The play bar"): not again
    add("replayHintSeen",
        [&s] {
            bool seen = false;
            s.getCustomElement("xournalQt").getBool("replayHintSeen", seen);
            return QVariant(seen);
        },
        [&s](const QVariant& v) {
            s.getCustomElement("xournalQt").setBool("replayHintSeen", v.toBool());
            s.customSettingsChanged();
        });

    // The variant last used of each cycling tool button (qt/docs/features/adaptive-layout.md, "Cycling buttons"), as
    // "group=variant;…", e.g. "select=selectRegion;snip=snipLasso"
    add("toolVariants",
        [&s] {
            std::string v;
            s.getCustomElement("xournalQt").getString("toolVariants", v);
            return QVariant(QString::fromStdString(v));
        },
        [&s](const QVariant& v) {
            s.getCustomElement("xournalQt").setString("toolVariants", v.toString().toStdString());
            s.customSettingsChanged();
        });

    // The colors used last (the toolbox editor's "colors used lately"), newest first: "#rrggbb,…"
    add("recentColors",
        [&s] {
            std::string v;
            s.getCustomElement("xournalQt").getString("recentColors", v);
            return QVariant(QString::fromStdString(v));
        },
        [&s](const QVariant& v) {
            s.getCustomElement("xournalQt").setString("recentColors", v.toString().toStdString());
            s.customSettingsChanged();
        });

    // --- stabilizer (ranges as in upstream's settings dialog) ---
    add("stabilizerAveraging", [&s] { return QVariant(static_cast<int>(s.getStabilizerAveragingMethod())); },
        [&s](const QVariant& v) {
            const auto m = static_cast<StrokeStabilizer::AveragingMethod>(v.toInt());
            if (StrokeStabilizer::isValid(m)) {
                s.setStabilizerAveragingMethod(m);
            }
        });
    add("stabilizerPreprocessor", [&s] { return QVariant(static_cast<int>(s.getStabilizerPreprocessor())); },
        [&s](const QVariant& v) {
            const auto p = static_cast<StrokeStabilizer::Preprocessor>(v.toInt());
            if (StrokeStabilizer::isValid(p)) {
                s.setStabilizerPreprocessor(p);
            }
        });
    add("stabilizerBuffersize", [&s] { return QVariant(static_cast<int>(s.getStabilizerBuffersize())); },
        [&s](const QVariant& v) { s.setStabilizerBuffersize(static_cast<size_t>(std::clamp(v.toInt(), 2, 100))); });
    add("stabilizerSigma", [&s] { return QVariant(s.getStabilizerSigma()); },
        [&s](const QVariant& v) { s.setStabilizerSigma(std::clamp(v.toDouble(), 0.05, 5.0)); });
    add("stabilizerDeadzoneRadius", [&s] { return QVariant(s.getStabilizerDeadzoneRadius()); },
        [&s](const QVariant& v) { s.setStabilizerDeadzoneRadius(std::clamp(v.toDouble(), 0.1, 50.0)); });
    add("stabilizerDrag", [&s] { return QVariant(s.getStabilizerDrag()); },
        [&s](const QVariant& v) { s.setStabilizerDrag(std::clamp(v.toDouble(), 0.0, 1.0)); });
    add("stabilizerMass", [&s] { return QVariant(s.getStabilizerMass()); },
        [&s](const QVariant& v) { s.setStabilizerMass(std::clamp(v.toDouble(), 1.0, 30.0)); });
    add("stabilizerCuspDetection", [&s] { return QVariant(s.getStabilizerCuspDetection()); },
        [&s](const QVariant& v) { s.setStabilizerCuspDetection(v.toBool()); });
    add("stabilizerFinalizeStroke", [&s] { return QVariant(s.getStabilizerFinalizeStroke()); },
        [&s](const QVariant& v) { s.setStabilizerFinalizeStroke(v.toBool()); });

    // --- documents ---
    add("autosaveEnabled", [&s] { return QVariant(s.isAutosaveEnabled()); },
        [&s](const QVariant& v) { s.setAutosaveEnabled(v.toBool()); });
    add("autosaveMinutes", [&s] { return QVariant(s.getAutosaveTimeout()); },
        [&s](const QVariant& v) { s.setAutosaveTimeout(std::clamp(v.toInt(), 1, 60)); });
    add("defaultSaveName",
        [&s] {
            const std::u8string& n = s.getDefaultSaveName();
            return QVariant(QString::fromUtf8(reinterpret_cast<const char*>(n.data()), static_cast<qsizetype>(n.size())));
        },
        [&s](const QVariant& v) {
            const QByteArray utf8 = v.toString().trimmed().toUtf8();
            if (!utf8.isEmpty()) {
                s.setDefaultSaveName(std::u8string(reinterpret_cast<const char8_t*>(utf8.constData()),
                                                   static_cast<size_t>(utf8.size())));
            }
        });

    add("restoreSession",
        [&s] {
            bool restore = true;
            s.getCustomElement("xournalQt").getBool("restoreSession", restore);
            return QVariant(restore);
        },
        [&s](const QVariant& v) {
            s.getCustomElement("xournalQt").setBool("restoreSession", v.toBool());
            s.customSettingsChanged();
        });

    // --- new pages (upstream's page template) ---
    auto withTemplate = [&s](auto&& change) {
        PageTemplateSettings tpl = s.getPageTemplateSettings();
        change(tpl);
        s.setPageTemplateSettings(tpl);
    };
    add("pageBackground",
        [this] {
            const PageType current = settings.getPageTemplateSettings().getBackgroundType();
            const auto& types = this->app.getPageTypes()->getPageTypes();
            for (size_t i = 0; i < types.size(); ++i) {
                // (the paper's texture and ruling colors aside: qt/docs/features/dark-pages.md)
                if (types[i]->page.format == current.format &&
                    paper::baseConfig(types[i]->page.config) == paper::baseConfig(current.config)) {
                    return QVariant(static_cast<int>(i));
                }
            }
            return QVariant(-1);
        },
        [this, withTemplate](const QVariant& v) {
            const auto& types = this->app.getPageTypes()->getPageTypes();
            const int i = v.toInt();
            if (i >= 0 && i < static_cast<int>(types.size())) {
                withTemplate([&](PageTemplateSettings& tpl) {
                    tpl.setBackgroundType(paperType(types[static_cast<size_t>(i)]->page, tpl.getBackgroundColor(),
                                                    paper::textured(tpl.getBackgroundType().config)));
                });
            }
        });
    add("paperFormat",
        [&s] {
            const auto& tpl = s.getPageTemplateSettings();
            const double w = std::min(tpl.getPageWidth(), tpl.getPageHeight());
            const double h = std::max(tpl.getPageWidth(), tpl.getPageHeight());
            for (size_t i = 0; i < PAPER_FORMATS.size(); ++i) {
                if (std::abs(PAPER_FORMATS[i].width - w) < 1 && std::abs(PAPER_FORMATS[i].height - h) < 1) {
                    return QVariant(static_cast<int>(i));
                }
            }
            return QVariant(-1);
        },
        [withTemplate](const QVariant& v) {
            const int i = v.toInt();
            if (i < 0 || i >= static_cast<int>(PAPER_FORMATS.size())) {
                return;
            }
            withTemplate([&](PageTemplateSettings& tpl) {
                const PaperFormat& f = PAPER_FORMATS[static_cast<size_t>(i)];
                const bool landscape = f.wide || tpl.getPageWidth() > tpl.getPageHeight();
                tpl.setPageWidth(landscape ? f.height : f.width);
                tpl.setPageHeight(landscape ? f.width : f.height);
            });
        });
    add("landscape",
        [&s] { return QVariant(s.getPageTemplateSettings().getPageWidth() > s.getPageTemplateSettings().getPageHeight()); },
        [withTemplate](const QVariant& v) {
            withTemplate([&](PageTemplateSettings& tpl) {
                const double w = tpl.getPageWidth(), h = tpl.getPageHeight();
                if ((w > h) != v.toBool()) {
                    tpl.setPageWidth(h);
                    tpl.setPageHeight(w);
                }
            });
        });
    add("pageColor",
        [&s] { return QVariant(QColor::fromRgb(uint32_t(s.getPageTemplateSettings().getBackgroundColor()))); },
        [withTemplate](const QVariant& v) {
            const QColor c = v.value<QColor>();
            if (c.isValid()) {
                withTemplate([&](PageTemplateSettings& tpl) {
                    tpl.setBackgroundColor(Color(c.rgb() | 0xff000000u));
                    // (the ruling's colors follow the paper)
                    tpl.setBackgroundType(paperType(tpl.getBackgroundType(), tpl.getBackgroundColor(),
                                                    paper::textured(tpl.getBackgroundType().config)));
                });
            }
        });
    // Textured paper (qt/docs/features/dark-pages.md: the page type's xqt-texture)
    add("pageTexture", [&s] { return QVariant(paper::textured(s.getPageTemplateSettings().getBackgroundType().config)); },
        [withTemplate](const QVariant& v) {
            withTemplate([&](PageTemplateSettings& tpl) {
                tpl.setBackgroundType(paperType(tpl.getBackgroundType(), tpl.getBackgroundColor(), v.toBool()));
            });
        });
    add("copyLastPageSettings", [&s] { return QVariant(s.getPageTemplateSettings().isCopyLastPageSettings()); },
        [withTemplate](const QVariant& v) {
            withTemplate([&](PageTemplateSettings& tpl) { tpl.setCopyLastPageSettings(v.toBool()); });
        });
    add("copyLastPageSize", [&s] { return QVariant(s.getPageTemplateSettings().isCopyLastPageSize()); },
        [withTemplate](const QVariant& v) {
            withTemplate([&](PageTemplateSettings& tpl) { tpl.setCopyLastPageSize(v.toBool()); });
        });
}

void SettingsModel::add(const QString& key, std::function<QVariant()> get, std::function<void(const QVariant&)> set) {
    entries.emplace(key, Entry{std::move(get), std::move(set)});
}

QStringList SettingsModel::pageBackgrounds() const {
    QStringList names;
    for (const auto& info: app.getPageTypes()->getPageTypes()) {
        names << QString::fromStdString(info->name);
    }
    return names;
}

QStringList SettingsModel::pageBackgroundFormats() const {
    QStringList formats;
    for (const auto& info: app.getPageTypes()->getPageTypes()) {
        formats << QString::fromStdString(PageTypeHandler::getStringForPageTypeFormat(info->page.format));
    }
    return formats;
}

QStringList SettingsModel::paperFormats() const {
    QStringList names;
    for (const auto& f: PAPER_FORMATS) {
        names << tr(f.name);
    }
    return names;
}

QString SettingsModel::templatePaperSize() const {
    const auto& tpl = settings.getPageTemplateSettings();
    const auto inMm = [](double pt) { return QString::number(std::lround(pt * 25.4 / 72.0)); };
    //: A page size, width x height
    return tr("%1 × %2 mm").arg(inMm(tpl.getPageWidth()), inMm(tpl.getPageHeight()));
}

bool SettingsModel::paperIsWide(int index) const {
    return index >= 0 && index < static_cast<int>(PAPER_FORMATS.size()) && PAPER_FORMATS[static_cast<size_t>(index)].wide;
}

QStringList SettingsModel::keys() const {
    QStringList k;
    for (const auto& [key, e]: entries) {
        k << key;
    }
    return k;
}

QVariant SettingsModel::get(const QString& key) const {
    auto it = entries.find(key);
    if (it == entries.end()) {
        qWarning("SettingsModel: unknown key %s", qPrintable(key));
        return {};
    }
    return it->second.get();
}

bool SettingsModel::set(const QString& key, const QVariant& value) {
    auto it = entries.find(key);
    if (it == entries.end()) {
        qWarning("SettingsModel: unknown key %s", qPrintable(key));
        return false;
    }
    if (it->second.get() == value) {
        return true;
    }
    it->second.set(value);
    ++rev;
    Q_EMIT changed();
    Q_EMIT app.settingsChanged();
    return true;
}

namespace {
ScreenCalibration::Display displayOf(QWindow* window) {
    return window ? ScreenCalibration::displayOf(window->screen(), window->devicePixelRatio())
                  : ScreenCalibration::Display{};
}
}  // namespace

QVariantMap SettingsModel::screenCalibration(QWindow* window) const {
    const auto d = displayOf(window);
    const auto stored = ScreenCalibration::storedPpi(settings, d.key);
    const double ppi = ScreenCalibration::ppi(settings, d);
    return {{"key", d.key},
            {"name", d.name},
            {"dpr", d.dpr},
            {"reportedDpi", d.reportedDpi},
            {"reportedPlausible", ScreenCalibration::plausible(d.reportedDpi)},
            {"defaultDpi", ScreenCalibration::logicalDpi(ScreenCalibration::defaultPpi(d), d.dpr)},
            {"dpi", ScreenCalibration::logicalDpi(ppi, d.dpr)},
            {"ppi", ppi},
            {"calibrated", stored.has_value()}};
}

void SettingsModel::calibrateScreen(QWindow* window, double logicalDpi) {
    const auto d = displayOf(window);
    if (d.key.isEmpty() || !(logicalDpi > 0)) {
        return;
    }
    ScreenCalibration::store(settings, d.key, logicalDpi * d.dpr);
    ++rev;
    Q_EMIT changed();
    Q_EMIT app.settingsChanged();  // (the views take the new 100 %)
}

void SettingsModel::resetScreenCalibration(QWindow* window) {
    const auto d = displayOf(window);
    if (!ScreenCalibration::storedPpi(settings, d.key)) {
        return;
    }
    ScreenCalibration::forget(settings, d.key);
    ++rev;
    Q_EMIT changed();
    Q_EMIT app.settingsChanged();
}

namespace {
constexpr const char* LAYOUT_PREFIX = "layout/";
/// A size class or a part of the layout as a key: letters only
bool plainName(const QString& name) {
    return !name.isEmpty() && std::all_of(name.begin(), name.end(), [](QChar c) { return c.isLetter(); });
}
}  // namespace

QString SettingsModel::layoutChoice(const QString& sizeClass, const QString& what) const {
    if (!plainName(sizeClass) || !plainName(what)) {
        return {};
    }
    std::string v;
    settings.getCustomElement("xournalQt").getString(LAYOUT_PREFIX + (sizeClass + '/' + what).toStdString(), v);
    return v == "auto" ? QString() : QString::fromStdString(v);
}

void SettingsModel::setLayoutChoice(const QString& sizeClass, const QString& what, const QString& value) {
    const QString stored = value == "auto" ? QString() : value;
    if (!plainName(sizeClass) || !plainName(what) || layoutChoice(sizeClass, what) == stored) {
        return;
    }
    const std::string key = LAYOUT_PREFIX + (sizeClass + '/' + what).toStdString();
    SElement& custom = settings.getCustomElement("xournalQt");
    if (stored.isEmpty()) {
        custom.attributes().erase(key);
    } else {
        custom.setString(key, value.toStdString());
    }
    settings.customSettingsChanged();
    ++rev;
    Q_EMIT changed();
}

bool SettingsModel::hasLayoutChoices() const {
    const auto& attributes = settings.getCustomElement("xournalQt").attributes();
    return std::any_of(attributes.begin(), attributes.end(),
                       [](const auto& a) { return a.first.rfind(LAYOUT_PREFIX, 0) == 0; });
}

void SettingsModel::resetLayoutChoices() {
    if (!hasLayoutChoices()) {
        return;
    }
    auto& attributes = settings.getCustomElement("xournalQt").attributes();
    std::erase_if(attributes, [](const auto& a) { return a.first.rfind(LAYOUT_PREFIX, 0) == 0; });
    settings.customSettingsChanged();
    ++rev;
    Q_EMIT changed();
}

void SettingsModel::begin() {
    if (!open) {
        open = true;
        settings.transactionStart();
    }
}

void SettingsModel::end() {
    if (open) {
        open = false;
        app.getToolHandler()->saveState();  // the eraser mode is part of the tool state
        settings.transactionEnd();
    }
}

}  // namespace xqt
