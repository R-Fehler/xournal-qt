// xournal-qt: where the window's chrome goes (Main.qml's state, `win.layout`; qt/docs/features/adaptive-layout.md,
// qt/docs/features/toolbox.md): the page sidebar (beside the page or a drawer), the controls' room over the canvas, the
// source panel, the phone chrome (app bar and dock), the command bar and the toolbox's edge. It reads the window's
// items it lays out (canvas, sideTools, toolboxRow, …) through Main's context. The window's root keeps what the tests
// read as aliases and forwarders (sidebarShown, showSidebar, toolboxEdge, chooseToolboxEdge, …).
import QtQuick

Item {
    id: layout
    visible: false

    // --- the sidebar (WindowSidebar.qml: the library's and a document's) ----------------------------------------------
    // Beside the page, or the library's cards, when there is room for it (the page keeps ~900 px; not in portrait or on a
    // phone), unless it was hidden or shown by hand in this size class; the same for both. Without room, its button opens it as a drawer over the page, which
    // closes when a page is picked or the page is tapped.
    readonly property string sidebarChoice: win.layoutChoice("sidebar")
    readonly property bool sidebarDocked: sidebarFits
                                          && (sidebarChoice === "shown" || (sidebarChoice === "" && win.adaptive.roomForSidebar))
    /// The home screen needs room for two cards and its header beside it (a page is only shown smaller)
    readonly property bool sidebarFits: !app.homeVisible || win.width - dockedWidth >= 480
    /// It takes room from the canvas (also while the home screen lies over it: the page stays as it is)
    readonly property bool sidebarBesidePage: win.modes.fullChrome && sidebarDocked
    property bool sidebarDrawerOpen: false
    readonly property bool sidebarShown: sidebarDocked || sidebarDrawerOpen
    onSidebarDockedChanged: closeDrawerNow()
    readonly property string layoutClass: win.adaptive.layoutClass
    onLayoutClassChanged: closeDrawerNow()  // (a drawer is for the moment, in the size it was opened in)
    Connections {
        target: app
        function onHomeVisibleChanged() { layout.closeDrawerNow() }
    }
    /// The drawer slides in from the left and out again (0: out of sight, 1: in place); beside the page there is no
    /// slide. Only a tap (the arrow, the dimmed page, a page picked, Esc, the back key) slides it; a change of the size
    /// class takes it away at once.
    property real drawerSlide: 0
    NumberAnimation {
        id: drawerSlideAnimation
        target: layout
        property: "drawerSlide"
        duration: 180
        easing.type: Easing.OutCubic
    }
    function slideDrawer(open) {
        drawerSlideAnimation.stop()
        drawerSlideAnimation.to = open ? 1 : 0
        drawerSlideAnimation.start()
    }
    function closeDrawerNow() {
        sidebarDrawerOpen = false
        drawerSlideAnimation.stop()
        drawerSlide = 0
    }
    /// A finger pulls the drawer in (SidebarSwipe.qml; `share`: how far, 0 to 1), and lets it go
    function pullDrawer(share) {
        drawerSlideAnimation.stop()
        drawerSlide = Math.max(0, Math.min(1, share))
    }
    function releaseDrawer(open) {
        if (open && win.adaptive.roomForSidebar && sidebarFits) {  // (there is room: it stays there)
            closeDrawerNow()
            showSidebar(true)
        } else {
            sidebarDrawerOpen = open
            slideDrawer(open)
        }
    }
    /// The width it has by itself beside the page: a deep folder's names have room in its Library tab, and at 1280 px
    /// each half of a split page keeps 480 px (a narrower one folds the reference's pill: ReferenceSplit.qml)
    readonly property real dockedAuto: 256
    /// As a drawer: 320 px (it lies over the page); on a phone up to 85 % of the window (larger thumbnails), 260 px when
    /// the phone is held sideways (a page's thumbnail stays shorter than the window)
    readonly property real drawerAuto: !win.adaptive.phone ? Math.min(320, Math.round(win.width * 0.85))
                                       : layoutClass === "phoneShort" ? 260 : Math.min(360, Math.round(win.width * 0.85))
    /// Dragged by hand (SidebarArrow.qml, SidebarEdge.qml), remembered per size class (layout/<class>/sidebarWidth) for
    /// both places; 0: by itself. Not on a phone: the drawer has nearly all of its width.
    readonly property real sidebarWidthChosen: win.adaptive.phone ? 0 : (parseFloat(win.layoutChoice("sidebarWidth")) || 0)
    /// While it is dragged: the width under the finger (0: not dragged)
    property real sidebarWidthLive: 0
    readonly property real sidebarWidthByHand: sidebarWidthLive > 0 ? sidebarWidthLive : sidebarWidthChosen
    readonly property real sidebarWidthMin: 200
    readonly property real dockedWidth: sidebarWidthByHand > 0 ? withinWidths(sidebarWidthByHand, 0.5) : dockedAuto
    readonly property real drawerWidth: sidebarWidthByHand > 0 ? withinWidths(sidebarWidthByHand, 0.8) : drawerAuto
    /// 200 to 520 px, at most this share of the window (beside the page half of it: the page keeps the rest)
    function withinWidths(w, share) {
        return Math.round(Math.max(sidebarWidthMin, Math.min(w, 520, win.width * share)))
    }
    readonly property real sidebarAuto: sidebarDocked ? dockedAuto : drawerAuto
    property real sidebarDragStart: 0
    function beginSidebarDrag() {
        sidebarDragStart = sidebarDocked ? dockedWidth : drawerWidth
        sidebarWidthLive = sidebarDragStart
    }
    /// `by`: how far from where the drag began. Near the width it has by itself it takes that one.
    function dragSidebar(by) {
        const w = withinWidths(sidebarDragStart + by, sidebarDocked ? 0.5 : 0.8)
        sidebarWidthLive = Math.abs(w - sidebarAuto) <= 6 ? sidebarAuto : w
    }
    function endSidebarDrag() {
        if (sidebarWidthLive > 0)
            win.chooseLayout("sidebarWidth", sidebarWidthLive === sidebarAuto ? "" : String(sidebarWidthLive))
        sidebarWidthLive = 0
    }
    /// The Pages button: hides the sidebar (remembered for this size class), or shows it again - beside the page where
    /// there is room, else as a drawer (for the moment, not remembered)
    function showSidebar(shown) {
        if (shown) {
            if (sidebarDocked) return
            if (win.adaptive.roomForSidebar && sidebarFits) {
                win.chooseLayout("sidebar", "")  // (it was hidden by hand: automatic again)
            } else {
                sidebarDrawerOpen = true
                slideDrawer(true)
            }
        } else {
            if (sidebarDrawerOpen) slideDrawer(false)
            sidebarDrawerOpen = false
            if (sidebarDocked) win.chooseLayout("sidebar", win.adaptive.roomForSidebar ? "hidden" : "")
        }
    }
    /// The drawer's pin: keep the sidebar beside the page in this size class, although room is short
    function dockSidebar() {
        closeDrawerNow()
        win.chooseLayout("sidebar", win.adaptive.roomForSidebar ? "" : "shown")
    }

    // --- the controls over the canvas --------------------------------------------------------------------------------
    /// The bottom of the canvas where controls may go over it (above the navigation bar and the keyboard), and its
    /// sides (clear of a cut-out): the pills over the page keep inside them
    readonly property real canvasControlsBottom: Math.min(canvas.y + canvas.height, win.insets.controlsBottom)
    readonly property real canvasControlsLeft: Math.max(canvas.x, win.insets.controlsLeft)
    readonly property real canvasControlsRight: Math.min(canvas.x + canvas.width, win.insets.controlsRight)
    readonly property real canvasControlsTop: Math.max(canvas.y, win.insets.controlsTop)
    /// A pill at the canvas's bottom edge (`lowY`: where it would sit) goes above the pills it would meet there
    /// (`others`, from the bottom up): the view pill keeps the lower right corner
    function clearOfPills(item, lowY, others) {
        let y = lowY
        for (let i = 0; i < others.length; ++i) {
            const o = others[i]
            if (o && o.visible && item.x - 8 < o.x + o.width && item.x + item.width + 8 > o.x
                    && y - 8 < o.y + o.height && y + item.height + 8 > o.y)
                y = o.y - item.height - 12
        }
        return y
    }
    /// The recording and playback pills: at the top of the canvas, in the middle (below the toolbox where it floats at
    /// the top, in the middle too: full screen, presenting)
    readonly property real audioPillsTop: toolboxPane.visible && toolboxPane.floating && toolboxPane.edge === "top"
                                          ? Math.max(canvasControlsTop, toolboxPane.y + toolboxPane.height - 4)
                                          : canvasControlsTop

    // --- the source panel: the Markdown source beside or below the page
    // (qt/docs/features/adaptive-layout.md, "Panels")
    /// The panel open now, or null
    readonly property Item sourcePanel: markdownPanel.visible ? markdownPanel : null
    /// Below the page (the page above, its source below, a divider between them) in a portrait tablet or phone, and in
    /// any portrait window too narrow for a panel beside the page; else beside it, at the right (a desktop, narrow or
    /// wide, a phone held sideways). "Adapt the layout" off: beside it, as before.
    readonly property bool sourceAtBottom: {
        const c = win.adaptive.layoutClass
        if (c === "tabletPortrait" || c === "phonePortrait") return true
        if (c !== "desktopNarrow" && c !== "tiny") return false
        return win.contentItem.height > win.width - sideTools.width
    }
    /// Beside the page: 38 % of the window, 360 to 600 px, never more than half of it (a small window keeps its page)
    readonly property real sourceSideWidth: {
        const room = win.width - sideTools.width - (dockRail ? phoneDock.width : 0)
        // (the page keeps 480 px beside the sidebar and the panel, where the panel can give way)
        const besidePage = room - (sidebarDocked ? dockedWidth : 0) - 480
        return Math.round(Math.min(600, Math.max(Math.min(360, room * 0.5), Math.min(win.width * 0.38, besidePage))))
    }
    /// Below the page: the page's share of the height, dragged at the divider and remembered per size class
    /// (layout/<class>/sourceSplit); half on a tablet, 40 % on a phone (the source gets the bottom 60 %)
    readonly property real sourcePageShare: {
        const v = parseFloat(win.layoutChoice("sourceSplit"))
        return v >= 0.2 && v <= 0.8 ? v : (win.adaptive.phone ? 0.4 : 0.5)
    }
    /// While the divider is dragged: the share under the finger (-1: not dragged)
    property real sourceShareLive: -1
    readonly property real sourceBottomHeight: Math.round(win.contentItem.height
                                                          * (1 - (sourceShareLive >= 0 ? sourceShareLive : sourcePageShare)))

    // --- the phone chrome (qt/docs/features/adaptive-layout.md, "The phone chrome") ----------------------------------
    /// A phone class (by the layout class: "Adapt the layout" off keeps the desktop layout at every size)
    readonly property bool phoneLayout: win.adaptive.phoneLayout
    /// The full chrome of a phone: the app bar at the top (the library, the title, the tab count, ⋮) instead of the tab
    /// strip, and the tool dock at the bottom instead of the command bar and the view pill
    readonly property bool phoneChrome: phoneLayout && win.modes.fullChrome
    /// The app bar: the phone chrome, and the home screen of a phone class in any chrome (the way back to the documents)
    readonly property bool appBarShown: phoneLayout && (win.modes.fullChrome || app.homeVisible)
    /// The dock is a rail at the right side where the window is held sideways (a phone in landscape, or a tiny window
    /// in landscape); in phone portrait always at the bottom
    readonly property bool dockVertical: win.adaptive.orientation === "landscape" && win.adaptive.layoutClass !== "phonePortrait"
    /// (not while the soft keyboard is open: the format bar takes its place above the keyboard)
    readonly property bool dockShown: phoneChrome && !app.homeVisible && !win.insets.keyboardOpen && !win.modes.replaying
    /// The dock beside the page (a rail): what sits at the window's right edge ends at it
    readonly property bool dockRail: dockShown && dockVertical

    // --- small bars (qt/docs/features/adaptive-layout.md, "Smaller bars in a small window") ---------------------------
    /// A phone held sideways and a small window (under 840 px wide, or tiny): the rail, the dock and the top bar take cells
    /// of 40 px (never less: a finger still hits them) and half the room around them, so the page keeps more. A phone
    /// upright keeps its cells: its bars lie across its narrow side, the page's height is not what is short there.
    readonly property bool smallBars: {
        const c = win.adaptive.layoutClass
        return c === "phoneShort" || c === "tiny" || (c === "desktopNarrow" && win.adaptive.widthClass !== "expanded")
    }

    /// ⋮ and the buttons of the moment at the top bar's end, as large as its cells (48 in a text document's format bar)
    readonly property real barEndButton: smallBars && !toolsInFormatBar ? 40 : 48

    // --- the command bar (qt/docs/features/toolbox.md, "The command bar") --------------------------------------------
    // One row at the top: the commands (the tools are in the toolbox).
    /// A text document's command bar is merged into its format bar: one row, ⋮ at its end; undo and redo lead it
    readonly property bool toolsInFormatBar: win.textDoc && formatBar.shown && win.modes.fullChrome && !app.toolbarHidden
                                             && !phoneChrome
    /// No command bar: in the compact chrome or Zen, or when it was put away. (The phone chrome has its dock
    /// instead, and nothing to put away.)
    readonly property bool noToolbar: !win.modes.fullChrome || (app.toolbarHidden && !phoneChrome)
    /// The top bar is shown (at the top, in a text document's format bar, in a phone's app bar)
    readonly property bool topBarShown: !app.homeVisible && !noToolbar && !win.modes.replaying
    /// Where undo and redo are, one place at a time (qt/docs/features/adaptive-layout.md, "One place for each action"):
    /// "toolbox" (its head, while it is shown), "formatBar" (a text document's format bar holding the commands),
    /// "toolBar" (leading the command bar while it is shown: a text document), "viewPill" (no bar shown: the compact
    /// chrome, Zen, the bar put away; in the phone chrome the dock has its own)
    /// ("": nowhere, the document is only read)
    readonly property string undoPlace: win.modes.docMode === "read" ? ""
                                      : toolboxShown ? "toolbox"
                                      : textToolsOnKeyboard ? "keyboard"
                                      : toolsInFormatBar ? "formatBar"
                                      : !noToolbar && !phoneChrome ? "toolBar" : "viewPill"

    // --- the formatting of Markdown written on a page (qt/docs/features/md-editor.md, "Formatting bar") ---------------
    /// It is the toolbox's text set (its rail, the phone's dock); on a phone, while the soft keyboard is open, the format
    /// bar right above the keyboard instead, within reach of the thumbs
    readonly property bool textToolsOnKeyboard: phoneLayout && win.insets.keyboardOpen && app.markdownOnPage

    // --- the toolbox (qt/docs/features/toolbox.md) -------------------------------------------------------------------
    /// The document has tools for it: not a text file while it is written (it has no ink, its formatting is in its format
    /// bar); read only gives it reading's tools as any other
    readonly property bool toolboxFits: !win.textDoc || win.modes.readOnlyOn
    /// Its edge chosen by hand in this size class (⋮ → View → Toolbox position): "left", "right", "top", "bottom"
    readonly property string toolboxChoice: {
        const c = win.layoutChoice("toolbox")
        return ["left", "right", "top", "bottom"].indexOf(c) >= 0 ? c : ""
    }
    /// The automatic edge: the right (the author's choice: beside the page, out of the way of the writing hand's
    /// wrist for most and of the page sidebar at the left), a phone upright at the bottom
    readonly property string toolboxAuto: win.adaptive.layoutClass === "phonePortrait" ? "bottom" : "right"
    readonly property string toolboxEdge: toolboxChoice !== "" ? toolboxChoice : toolboxAuto
    readonly property bool toolboxVertical: toolboxEdge === "left" || toolboxEdge === "right"
    function chooseToolboxEdge(edge) { win.chooseLayout("toolbox", edge === toolboxAuto ? "" : edge) }
    /// Docked beside the page, taking its strip: the toolbox in the full chrome of a desktop or a tablet (a text
    /// document has no ink tools: its format bar holds undo and redo)
    readonly property bool toolboxDocked: win.modes.fullChrome && !phoneLayout && !app.homeVisible && toolboxFits
                                          && !win.modes.replaying
    /// Floating over the page, a little off its edge: the compact chrome (full screen, presenting with the tools), on
    /// a phone too
    readonly property bool toolboxFloating: win.modes.chromeMode === "compact" && !app.homeVisible && toolboxFits
                                            && !win.modes.hudHidden && !textToolsOnKeyboard
    /// In the phone's dock (at the bottom, or the rail at the right held sideways): its first tools, "My tools"
    readonly property bool toolboxInDock: dockShown && toolboxFits && !win.modes.replaying
    /// A phone held upright with its tools in the dock: undo, redo and the page number float over the page's lower
    /// corners as pills (DockPills.qml); the dock's whole width goes to the tools
    readonly property bool dockPills: toolboxInDock && !dockVertical
    /// The toolbox is shown (docked, or floating in full screen and on phones)
    readonly property bool toolboxShown: toolboxDocked || toolboxFloating || toolboxInDock
    /// The strip it takes at the top or the bottom (0: none, or at a side)
    readonly property real toolboxTop: toolboxDocked && toolboxEdge === "top" ? toolboxRow.height : 0
    readonly property real toolboxBottom: toolboxDocked && toolboxEdge === "bottom" ? toolboxRow.height : 0
    /// The side the docked toolbox takes ("left", "right"; "": none, or at the top or the bottom)
    readonly property string sideEdge: toolboxDocked && toolboxVertical ? toolboxEdge : ""
    /// While the toolbox's grip is dragged: the edge it would go to ("": none)
    property string toolboxEdgeTarget: ""
    /// The edge of the window's content nearest to a point of the scene
    function edgeAt(scenePos) {
        const p = win.contentItem.mapFromItem(null, scenePos.x, scenePos.y)
        const w = win.contentItem.width, h = win.contentItem.height
        const d = { "left": p.x, "right": w - p.x, "top": p.y, "bottom": h - p.y }
        let best = "right"
        for (const k in d) if (d[k] < d[best]) best = k
        return best
    }
}
