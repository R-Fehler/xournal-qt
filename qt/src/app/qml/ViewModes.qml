// xournal-qt: the window's view modes (Main.qml's state, `win.modes`; qt/docs/features/zen.md,
// qt/docs/features/adaptive-layout.md): the chrome (full or compact), full screen and the window's state, presenting,
// Zen, read only and Read, the replay. The window's root keeps what the tests read and write as aliases and forwarders
// (fullScreenMode, zen, setZen, …).
import QtQuick
import QtQuick.Window

Item {
    id: modes
    visible: false

    // The chrome: "full" (tab strip, command bar, the docked toolbox, sidebar; in the phone classes the app bar and the
    // tool dock) or "compact" (full screen's: the tab dots, the floating toolbox, the view pill). Full screen (F11,
    // fullScreenMode) is the compact chrome in a full-screen window. Apart from it: the window's state
    // (windowFullScreen), presenting (black, page by page), Zen (nothing around the page) and read only.
    readonly property string chromeMode: fullScreenMode ? "compact" : "full"
    /// The full chrome is shown (not in Zen)
    readonly property bool fullChrome: chromeMode === "full" && !zenShown
    /// Nothing over the page but the page: Zen (presenting without controls too), or the replay
    readonly property bool hudHidden: zenShown || (replaying && !app.homeVisible)

    // --- Zen and read only (qt/docs/features/zen.md) ---------------------------------------------------------------------------
    /// Zen turned on by hand (⋮ → View → Zen, its keys, the command bar's button, Read)
    property bool zenByHand: false
    /// Zen of itself: a tiny window (under 360 px either way: split screen, a pop-up window), unless it was left there
    /// by hand (remembered for the class: layout/tiny/zen "off")
    readonly property bool zenAuto: win.adaptive.layoutClass === "tiny" && win.layoutChoice("zen") !== "off"
    /// Zen: everything around the page hidden (the toolbox, the command bar, the tab strip, the sidebar's arrow, the
    /// pills); its only mark is the dot in the lower left corner (zenDot), whose pill brings the controls back. The
    /// pen keeps writing. Presenting has its own: presenting without controls (presentClean).
    readonly property bool zen: app.presenting ? presentClean : (zenByHand || zenAuto)
    /// Zen as it shows: not on the home screen
    readonly property bool zenShown: zen && !app.homeVisible
    function setZen(on) {
        if (!on) readStarted = false
        if (app.presenting) {
            presentClean = on
            return
        }
        if (win.adaptive.layoutClass === "tiny") {
            // (left by hand: remembered for tiny windows; on again: automatic again)
            win.chooseLayout("zen", on ? "" : "off")
            if (!on) zenByHand = false
            return
        }
        zenByHand = on
    }
    /// Read only (the mode switcher, Read): the page cannot be written on, the
    /// pen and the fingers scroll, PDF text can still be selected and copied; the edges turn the pages. Anywhere, with
    /// or without Zen and full screen; off again when the home screen is shown.
    property bool readOnly: false
    /// Where read only can be on: a document that can be written in (also a .md or .txt; a code file is shown for reading
    /// anyway)
    readonly property bool readOnlyOffered: !app.homeVisible && !replaying && (!win.textDoc || app.textEditable)
    onReadOnlyOfferedChanged: if (!readOnlyOffered) readOnly = false
    /// Read only is on (DocumentCanvas.readingOnly; the edges turn the pages, readingTapFields)
    readonly property bool readOnlyOn: readOnly && readOnlyOffered
    /// Read (Ctrl+Alt+R, ⋮ → View → Read): Zen and read only, in full screen (a tiny window stays a window). The keys
    /// again end it: read only off, and Zen and full screen where Read turned them on; Esc leaves Zen too. "Show
    /// controls" leaves only Zen.
    property bool readStarted: false
    property bool readEnteredFullScreen: false
    property bool readEnteredZen: false
    function startReading() {
        if (!readOnlyOffered) return
        readEnteredFullScreen = !fullScreenMode && win.adaptive.layoutClass !== "tiny"
        readEnteredZen = !zenShown
        if (readEnteredFullScreen) fullScreenMode = true
        setZen(true)
        readOnly = true
        readStarted = true
    }
    function stopReading() {
        readOnly = false
        if (readEnteredZen) setZen(false)
        if (readEnteredFullScreen && !app.presenting) fullScreenMode = false
        readStarted = readEnteredFullScreen = readEnteredZen = false
    }
    function toggleReading() { readStarted && readOnlyOn ? stopReading() : startReading() }

    // --- a source and its pages (SourceViewButton.qml; a Typst file, a .md whose source is shown) ------------------------------
    /// "both" side by side, the "source" alone or the "pages" alone, for as long as the window is open. Only where there is
    /// room for both; else it is one of them at a time anyway.
    property string sourceView: "both"
    readonly property bool sourceViewOffered: !app.homeVisible && !app.presenting && !replaying
                                              && ((typstPanel.offered && typstPanel.wide) || (textPanel.visible && textPanel.markdown && textPanel.wide))
    /// (a .md without its source is the formatted text: "Markdown source" is the button for that)
    readonly property string shownSourceView: sourceView === "pages" && !typstPanel.offered ? "both" : sourceView
    function nextSourceView() {
        // (Review is about the frozen pages: never the source alone)
        if (shownSourceView === "both") return app.typst.reviewing ? "pages" : "source"
        return shownSourceView === "source" && typstPanel.offered ? "pages" : "both"
    }
    function cycleSourceView() {
        if (sourceViewOffered) sourceView = nextSourceView()
    }
    readonly property bool reviewingNow: app.typst.reviewing
    onReviewingNowChanged: if (sourceView === (reviewingNow ? "source" : "pages")) sourceView = "both"

    // --- the document's mode (qt/docs/features/zen.md, "The mode switcher"; the author, 2026-12-17: "a prominent mode
    // switcher between: normal mode (ink mode), markdown on page mode (text mode) and readonly mode") ---------------------
    /// Where it can be switched: not on the home screen, not in a replay, not in a file that is only shown
    readonly property bool docModeOffered: readOnlyOffered
    /// "ink" (the pen and the tools), "text" (Markdown written on the page, formatted while typing) or "read" (read
    /// only: nothing changes, the edges turn the pages). A text file has no ink: text or read
    /// A Typst file, or a review copy of one with its source open (qt/docs/features/typst.md, "Review"): its own
    /// modes, "write" (the source and the pages now), "review" (the pages of a review copy, frozen, to write on; the
    /// source beside them) and "read"
    readonly property bool typstModes: app.typst.current !== null
    readonly property string docMode: typstModes ? (readOnlyOn ? "read" : app.typst.reviewing ? "review" : "write")
                                      : readOnlyOn || (win.textDoc && !app.textEditable) ? "read"
                                      : win.textDoc || app.markdownOnPage ? "text" : "ink"
    /// The tool set of the mode (ToolboxModel: ink, text, read): Typst's write has that of text, its review that of ink
    readonly property string toolMode: docMode === "write" ? "text" : docMode === "review" ? "ink" : docMode
    function setDocMode(m) {
        if (!docModeOffered || m === docMode) return
        if (typstModes) {
            readOnly = m === "read"
            if (m === "review") app.typst.enterReview()
            else if (m === "write" && app.typst.reviewing) app.typst.showSource()
            return
        }
        if (m === "read") {
            if (app.markdownOnPage) app.endMarkdownOnPage()
            readOnly = true
            return
        }
        readOnly = false
        if (win.textDoc) return
        if (m === "text") app.writeMarkdownOnPage()
        else if (app.markdownOnPage) app.endMarkdownOnPage()
    }
    // Read only locks the document for the whole window: the controller refuses what would change it, and the tools that
    // write (qt/docs/features/zen.md, "Read only"). The mode switcher is the way back (Read ends with its own keys).
    Binding { target: app; property: "readingMode"; value: modes.readOnlyOn }
    onReadOnlyOnChanged: {
        // (what is written beside the page is kept, as on the page)
        if (readOnlyOn && markdownPanel.visible) markdownPanel.close(true)
    }
    /// ink → text → read → ink, in a text file text → read → text (the switcher, the Zen dot held)
    function cycleDocMode() {
        if (typstModes) {
            setDocMode(docMode === "write" ? "review" : docMode === "review" ? "read" : "write")
            return
        }
        setDocMode(docMode === "ink" ? "text" : docMode === "text" ? "read" : win.textDoc ? "text" : "ink")
    }
    /// Its color: a light hue for a pill's background, a strong one for a mark (ink warm, text blue, read none)
    /// (Typst: write as text, blue; review as ink on paper, warm)
    function docModeTint(m) {
        return m === "ink" || m === "review" ? "#f2fdeceb" : m === "text" || m === "write" ? "#f2e4eefc" : "#f2fafafa"
    }
    function docModeColor(m) {
        return m === "ink" || m === "review" ? "#d6342c" : m === "text" || m === "write" ? "#1d5fd1" : "#5f6368"
    }
    /// (its edge on a pill: the strong color, half see-through; read only: the pill's usual edge)
    function docModeEdge(m) {
        return m === "ink" || m === "review" ? "#73d6342c" : m === "text" || m === "write" ? "#731d5fd1" : "#40000000"
    }
    function docModeName(m) {
        return m === "ink" ? qsTr("Ink") : m === "text" ? qsTr("Text on the page") : m === "write" ? qsTr("Write")
             : m === "review" ? qsTr("Review") : qsTr("Read only")
    }
    /// The document's timeline is replayed (qt/docs/features/timeline.md): the page as of a moment and the play bar at
    /// the bottom, read-only; no tools (as reading), the play bar's keys. The command bar and the phone's dock are put
    /// away meanwhile.
    readonly property bool replaying: app.timeline.active

    // --- full screen and the window's state ----------------------------------------------------------------------------
    /// Full screen (F11): the compact chrome - no tab strip, command bar or page sidebar; the toolbox floats over the
    /// page. The page / zoom pill stays - in a full-screen window (windowFullScreen).
    property bool fullScreenMode: false
    onFullScreenModeChanged: {
        if (!fullScreenMode) app.presenting = false  // (presenting is full screen)
        windowFullScreen = fullScreenMode
    }
    /// The window's state: full screen or not (showFullScreen). Full screen (fullScreenMode) sets it; on its own it
    /// changes nothing else.
    property bool windowFullScreen: false
    /// The window's state outside full screen (maximized or not), followed all the time rather than read when full
    /// screen starts: the platform may report the state late or in steps, and leaving full screen goes back to it
    property int windowedVisibility: app.startMaximized ? Window.Maximized : Window.Windowed
    property bool leavingFullScreen: false
    property bool remaximized: false
    Connections {
        target: win
        function onVisibilityChanged() {
            const v = win.visibility
            if (modes.leavingFullScreen) {
                // The way back may pass through other states (the timer ends this). A compositor may also give back
                // the size from before it was maximized when full screen ends, even after it reported maximized: then
                // ask for maximized once more.
                if (v === Window.Windowed && modes.windowedVisibility === Window.Maximized && !modes.remaximized) {
                    modes.remaximized = true
                    app.logWindow("maximized again (the compositor gave back the normal size)")
                    win.showMaximized()
                }
            } else if (!modes.windowFullScreen && (v === Window.Windowed || v === Window.Maximized)) {
                modes.windowedVisibility = v
            }
        }
    }
    Timer {  // ends the way back from full screen (a compositor may take a moment and several steps)
        id: leavingFullScreenTimer
        interval: 1500
        onTriggered: {
            modes.leavingFullScreen = false
            // settled: the state it is in now is the window's state
            if (!modes.windowFullScreen && (win.visibility === Window.Windowed || win.visibility === Window.Maximized))
                modes.windowedVisibility = win.visibility
        }
    }
    onWindowFullScreenChanged: {
        if (windowFullScreen) {
            leavingFullScreenTimer.stop()
            leavingFullScreen = false
            app.logWindow("full screen")
            win.showFullScreen()
        } else {
            leavingFullScreen = true
            remaximized = false
            leavingFullScreenTimer.restart()
            app.logWindow("leave full screen to " + (windowedVisibility === Window.Maximized ? "maximized" : "normal"))
            if (windowedVisibility === Window.Maximized) win.showMaximized()
            else win.showNormal()
        }
    }

    // --- presenting (qt/docs/features/presenter-view.md) ------------------------------------------------------------------------
    /// Present from the current page: full screen, a page fills it. `clean`: without controls (below). With two
    /// screens this window becomes the presenter's console on one of them (off the audience's screen first) and the
    /// audience's window shows the slide on the other.
    function startPresenting(clean) {
        if (app.homeVisible) return
        presentClean = clean === true
        if (app.presenter.available) app.presenter.placeConsole(win)
        fullScreenMode = true
        app.presenting = true
    }
    /// Presenting without controls (Ctrl+F5, or holding the presentation button): presenting in Zen - only the page
    /// shows, no floating toolbox, no other overlay; the Zen dot in the lower left corner (its "Show controls") or
    /// Ctrl+F5 brings them back, Ctrl+F5 hides them again. Every presentation starts as it is asked for: F5 with the
    /// controls (and no dot).
    property bool presentClean: false
    /// Presenting with two screens: this window is the console (presenting as on one screen: the page with its space
    /// for notes, the toolbox; the pill with the time, the next page and all pages), the audience's window shows the
    /// slide
    readonly property bool presenterConsole: app.presenting && app.presenter.active

    Connections {
        target: app
        function onHomeVisibleChanged() {
            if (!app.homeVisible) return
            modes.fullScreenMode = false
            modes.zenByHand = false
            modes.readStarted = false
        }
        // (a new document or a quick note is made to be written)
        function onNewDocumentStarted() { modes.readOnly = false }
        function onPresentingChanged() { if (!app.presenting) modes.presentClean = false }
    }
}
