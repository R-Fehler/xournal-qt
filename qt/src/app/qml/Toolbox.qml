// The toolbox (qt/docs/features/toolbox.md): the user's own tools in a rail docked to a side of the canvas (right by
// default; left, top or bottom by choice, per window size), like pens lying sorted in a box on the table. One element
// in the window, in full screen and on phones (the dock: the same rail at the bottom edge). The same element is the top
// bar (`bar: "top"`, qt/top-bar): the other list of the one arrangement, sideways, without a grip.
//   head   undo, redo (pinned; the top bar: only where no rail is shown); presenting, the laser pointer when the rail
//          holds none (qt/docs/features/presenter-view.md)
//   middle the bar's items as the arrangement has them (ToolboxModel): the user's tools, dividers, groups, and the app's
//          own tools and commands (hand, select, …; open, save, …: the window's buttons, lent to the bar); it scrolls
//   tail   "+" (the catalog: a new tool, or an item not placed), ⋯ (full screen: what the top bar holds there); a
//          phone's dock: the page number ("+" at the end of its items there); the top bar: what Main puts there (the
//          buttons of the moment, ⋮) (pinned)
// Each mode of the document (ink, text on the page, read only) has its own two bars (`mode`; ToolboxModel::barOfMode):
// switching modes shows the other set, which fades in ("hide, don't grey out": the author, 2027-01).
// An item is carried between the two bars (`peer`): held until it lifts, over the other bar it shows a drop line there;
// let go away from both, it leaves the bars (a tool is removed, an app item goes back into the catalog).
// The middle scrolls when its items do not fit (qt/rail-scroll; before, sections folded into stacks): the same order on
// every screen, nothing folded. When it scrolls, it ends through the middle of a cell (half of the next one shows) and
// fades at the end that has more; a tool taken by a key or elsewhere is scrolled into view; where it was scrolled to is
// remembered per window class.
// A tap on a tool picks it up (AppController::applyToolEntry); a tap on the one in hand opens its editor; a drag at once
// scrolls; a long press or a right click: its menu; held, then moved: it is carried to another place; the wheel and the
// touch pad scroll, over a tool too (they never change a width: that is the editor's).
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import "Popups.js" as Popups
import "DevicePixels.js" as DevicePixels

Rectangle {
    id: box
    objectName: isTop ? "topBar" : "toolbox"
    /// The list of the arrangement it shows: "rail" (beside the page) or "top" (the top bar)
    property string bar: "rail"
    readonly property bool isTop: bar === "top"
    /// The document's mode whose set it shows: "ink", "text", "read" (win.modes.docMode)
    property string mode: "ink"
    /// The bar's name in the arrangement ("rail", "read.top", …)
    readonly property string barKey: store.barOfMode(mode, bar)
    // The other set: nothing carried or listed of the one before, scrolled to its own place, and it fades in
    onModeChanged: {
        endDrag()
        groupFlyout.close()
        commandTap.fire()
        lastTapKey = ""
        Qt.callLater(restoreScroll)
        if (visible) modeFade.restart()
    }
    NumberAnimation { id: modeFade; objectName: box.named("toolboxModeFade"); target: middle; property: "opacity"; from: 0; to: 1; duration: 180 }
    /// The other bar (an item carried over it goes there)
    property Item peer: null
    /// Undo and redo at its head (the rail: always; the top bar: only where no rail is shown)
    property bool headShown: !isTop
    /// "+" at the end of its items, scrolling with them (the phone's dock: its room goes to the tools)
    property bool addInline: false
    /// The name of one of its parts: the rail's as before, the top bar's of its own ("toolboxMiddle" → "topBarMiddle")
    function named(n) {
        if (!isTop) return n
        if (n.indexOf("toolbox") === 0) return "topBar" + n.substring(7)
        if (n.indexOf("rail") === 0) return "top" + n.substring(4)
        if (n.indexOf("tool") === 0) return "top" + n.substring(4)
        return n
    }
    /// The edge it is docked to: "left", "right", "top", "bottom"
    property string edge: "right"
    readonly property bool vertical: edge === "left" || edge === "right"
    /// Floating over the page (full screen): rounded, a little off the edge
    property bool floating: false
    /// ⋯ at its end (full screen: present, leave full screen, search, settings)
    property bool moreShown: false
    /// The phone's dock (qt/docs/features/toolbox.md, "On a phone"): undo, redo, the same items scrolling sideways, "+"
    /// at their end, and the page number
    property bool compact: false
    /// The window's buttons of the app's items by name (Main.qml's toolArea.slots): those on the rail are lent to it
    property var appButtons: ({})
    /// It is shown: the buttons of its app items are its own (the command bar leaves them out)
    property bool lending: false
    /// A small window's bar (win.layout.smallBars): smaller cells, less room around them and at its lines
    property bool small: win.layout.smallBars
    /// The size of a tool's cell: a finger's target in the touch profile; in a small window 40, the least there is
    property real cell: small ? 40 : win.adaptive.touchProfile ? win.adaptive.minTarget : 44
    /// Its thickness across the edge
    readonly property real thickness: cell + (small ? 4 : 8)
    /// The room a line between items takes along it
    readonly property real lineRoom: small ? 5 : 9
    /// Room at its ends that is not its own (a navigation bar under a rail's end, a cut-out)
    property real startInset: 0
    property real endInset: 0
    /// Where the page is, seen from a button (the entry in hand lifts towards it)
    readonly property string towardsPage: edge === "right" ? "left" : edge === "left" ? "right" : edge === "top" ? "down" : "up"
    /// The arrangement of the tools (ToolboxModel)
    readonly property var store: app.toolbox

    signal editRequested(var entry, Item button)
    /// A long press or a right click on an item (a tool entry, an app item): its menu
    signal menuRequested(var entry, Item button, point pos)
    /// The ◢ of an app item whose own long press is one action (present without controls, Save as…): a menu that names
    /// it (ToolboxMenus.appOptionsMenu), so the corner never runs anything by itself
    signal optionsMenuRequested(Item appButton, Item cell)
    signal addRequested(Item button)
    signal moreRequested(Item button)
    /// The phone's dock: the page number (all pages)
    signal pagesRequested()
    /// Its grip dragged: to another edge of the window (the window highlights the edge it would go to)
    signal gripMoved(point scenePos)
    signal gripDropped(point scenePos)
    /// A tool carried onto another made a group (`before`: the arrangement to go back to, "Grouped · Undo")
    signal grouped(string groupId, string before)
    /// An item carried away from both bars left them (`before`: the arrangement to go back to, "Removed · Undo")
    signal removed(var entry, string before)

    color: isTop ? "transparent" : "#ffffff"
    radius: floating ? 14 : 0
    border.width: floating ? 1 : 0
    border.color: "#d5d8dc"
    /// A line's thickness: a whole number of device pixels (one at 100 % to 175 %, two at 200 %;
    /// qt/docs/features/hidpi.md)
    readonly property real hair: DevicePixels.whole(1, Screen.devicePixelRatio)
    // The line towards the pages (docked)
    Rectangle {
        visible: !box.floating && !box.isTop
        color: "#d5d8dc"
        x: box.edge === "left" ? parent.width - box.hair : 0
        y: box.edge === "top" ? parent.height - box.hair : 0
        width: box.vertical ? box.hair : parent.width
        height: box.vertical ? parent.height : box.hair
    }

    // --- presenting: the laser pointer at hand (qt/docs/features/presenter-view.md) -------------------------------------
    /// The rail holds a laser pointer (also in a group): presenting adds none then
    readonly property bool railHasLaser: {
        if (isTop) return false
        const list = barList
        for (let i = 0; i < list.length; ++i) {
            const e = list[i]
            if (e.type === "laser") return true
            if (e.group === true) {
                const m = store.members(e.id)
                for (let j = 0; j < m.length; ++j) if (m[j].type === "laser") return true
            }
        }
        return false
    }
    /// While presenting, the laser pointer leads the rail (after undo and redo, pinned) when the rail holds none of
    /// its own; "Not while presenting" (its menu, Settings → Pen → Presenting) leaves it out
    readonly property bool presentLaserShown: !isTop && !compact && app.presenting && !railHasLaser
                                              && (app.settings.revision, app.settings.get("presenterLaser") !== false)
    readonly property bool laserInHand: app.tool === "laserPointerPen" || app.tool === "laserPointerHighlighter"
    /// The laser pointer used last (an entry on the top bar, …), else the laser pen
    function takeLaser() {
        const id = store.recentOfType("laser")
        if (id === "" || !app.applyToolEntry(id)) app.selectTool("laserPointerPen")
    }

    // --- what is shown ----------------------------------------------------------------------------------------------
    /// The app item's button (null: none, or not offered here: a text document)
    function appButton(name) {
        const b = appButtons[name]
        return b && b.offered !== false ? b : null
    }
    /// The rail's items as the arrangement has them: {kind: "entry" | "app" | "group" | "divider", key, id, entry, name}
    /// The bar's list in the arrangement
    readonly property var barList: (store.revision, store.items(barKey))
    readonly property var itemsNow: {
        const out = []
        const list = barList
        for (let i = 0; i < list.length; ++i) {
            const e = list[i]
            if (e.divider === true) {
                // (none first, none two in a row once the app items not offered here are left out)
                if (out.length > 0 && out[out.length - 1].kind !== "divider") out.push({ kind: "divider", key: e.id, id: e.id })
            } else if (e.app !== undefined) {
                if (appButton(e.app)) out.push({ kind: "app", key: e.id, id: e.id, entry: e, name: e.app })
            } else if (e.group === true) {
                if (groupMembers(e.id).length > 0) out.push({ kind: "group", key: e.id, id: e.id, entry: e })
            } else {
                out.push({ kind: "entry", key: e.id, id: e.id, entry: e })
            }
        }
        while (out.length > 0 && out[out.length - 1].kind === "divider") out.pop()
        return out
    }

    /// What the rail shows: `itemsNow`, taken only when what is where changes (an entry, an app item, a divider), not
    /// when a tool's color or width does. A new list makes the Repeater build every button anew, and a popup beside one
    /// (its editor) lost its place: it went to the window's corner (2026-10-05). The buttons read their entries from the
    /// store (`entryOf`).
    property var items: []
    property string itemsSignature: ""
    onItemsNowChanged: syncItems()
    Component.onCompleted: { syncItems(); Qt.callLater(restoreScroll) }
    function syncItems() {
        const sig = itemsNow.map(function(it) { return it.kind + ":" + it.key }).join("|")
        if (sig === itemsSignature) return
        itemsSignature = sig
        items = itemsNow
    }
    /// An entry as the store has it now (the items keep the ids)
    function entryOf(e) { return (store.revision, e && e.id ? store.entry(e.id) : ({})) }
    /// The button that shows an item now (null: none)
    function buttonFor(id) {
        const kids = middleGrid.children
        for (let i = 0; i < kids.length; ++i) {
            const it = kids[i].entryItem
            if (it && kids[i].item && (it.id === id || (it.kind === "group" && store.groupOf(id) === it.id)))
                return kids[i].item
        }
        return null
    }

    // --- groups the user makes (a tool carried onto another, held there until it shows a ring) -----------------------
    /// A group's members that are offered here (an app item whose button the window offers)
    function groupMembers(gid) {
        return (store.revision, store.members(gid)).filter(function(m) { return m.app === undefined || appButton(m.app) !== null })
    }
    /// The member a group shows: the one used last
    function groupShown(gid) {
        const ms = groupMembers(gid)
        const id = (store.revision, store.shownOf(gid))
        for (let i = 0; i < ms.length; ++i) if (ms[i].id === id) return ms[i]
        return ms.length > 0 ? ms[0] : ({})
    }
    /// A member is the tool in hand (an app item: its button is checked, and it is a tool)
    function memberInHand(m) {
        if (!m) return false
        if (m.app !== undefined) {
            const b = appButton(m.app)
            return (app.tool, app.snip, b !== null && b.checked === true && isTool(m.app))
        }
        return inHand(m)
    }
    /// Takes a member: a tool entry with all it holds, an app item by its button's tap
    function takeMember(m) {
        if (!m || !m.id) return
        if (m.app !== undefined) {
            const b = appButton(m.app)
            if (b) b.clicked()
        } else {
            app.applyToolEntry(m.id)
        }
        store.use(m.id)
    }
    /// A tap on a group: the member it shows. With one of its members in hand: the next one (two or three members), or
    /// its list (more than three; the author: "A tap should open the group list if more than 3 tools in the group")
    function tapGroup(gid, button) {
        const ms = groupMembers(gid)
        if (ms.length === 0) return
        // A group with a command in it (open, share, Zen, the finger switch, …): its list, always; nothing runs by
        // accident (qt/top-bar)
        if (ms.some(isCommand)) {
            openGroup(gid, button)
            return
        }
        let at = -1
        for (let i = 0; i < ms.length; ++i) if (memberInHand(ms[i])) at = i
        if (at < 0) takeMember(groupShown(gid))
        else if (ms.length <= 3) takeMember(ms[(at + 1) % ms.length])
        else openGroup(gid, button)
    }
    /// The group's list beside its button: its members (a tap takes one, the one in hand: its editor; held: its menu;
    /// held and moved: carried out of the group)
    function openGroup(gid, button) {
        groupFlyout.gid = gid
        groupFlyout.owner = button
        groupFlyout.open()
    }
    /// An app tool of a group taken another way (a key, the sheet): the group shows it
    function noteAppUse() {
        const list = barList
        for (let i = 0; i < list.length; ++i) {
            if (list[i].group !== true) continue
            const ms = list[i].members
            for (let j = 0; j < ms.length; ++j) if (ms[j].app !== undefined && memberInHand(ms[j])) store.use(ms[j].id)
        }
    }
    /// The name of a group: "A group of 4 tools"
    function groupName(gid) { return qsTr("A group of %n tools", "", groupMembers(gid).length) }

    // --- the lengths: the middle scrolls when its items do not fit ----------------------------------------------------
    readonly property real length: vertical ? height : width
    /// Where the middle begins along the rail (after the grip, the head and its line; without a head, after the grip or
    /// the inset)
    readonly property real middleStart: headShown ? (vertical ? headGrid.y + headGrid.height : headGrid.x + headGrid.width) + lineRoom
                                                  : (grip.visible ? (vertical ? grip.y + grip.height : grip.x + grip.width)
                                                                  : startInset) + 4
    /// What the rail takes along its length besides the middle (none of it depends on the rail's length)
    readonly property real overhead: middleStart + lineRoom + (vertical ? tailGrid.height : tailGrid.width) + 4 + endInset
    /// The room of the middle as laid out now
    readonly property real middleRoom: length - overhead
    /// The length the middle's items take (and a little room after the last, for the mark of a place there)
    readonly property real contentLength: itemsLength(items) + (addInline ? cell : 0) + 4
    function itemsLength(list) {
        let n = 0
        for (let i = 0; i < list.length; ++i) n += list[i].kind === "divider" ? lineRoom : cell
        return n
    }
    /// The middle's length in `room`: all of it when everything fits; else cut through the middle of a cell, so that
    /// half of the next one shows (there is more). A room for less than a cell and a half (a phone held sideways):
    /// all of it, a whole cell in sight before the cut.
    function cutFor(room) {
        if (contentLength <= room + 0.5 || room < cell * 1.5) return Math.max(0, room)
        let at = 0, best = room
        for (let i = 0; i < items.length; ++i) {
            if (items[i].kind !== "divider" && at + cell / 2 <= room) best = at + cell / 2
            at += items[i].kind === "divider" ? lineRoom : cell
        }
        if (addInline && at + cell / 2 <= room) best = at + cell / 2
        return best
    }
    readonly property real viewLength: cutFor(middleRoom)
    /// It scrolls: its items do not fit
    readonly property bool scrolls: contentLength > middleRoom + 0.5
    /// Its length with every item in sight (a floating rail is no longer than that)
    readonly property real naturalLength: overhead + contentLength
    /// The middles of its buttons along it (a row it sits in ends through one of them: a text document's format bar)
    function cutPoints() {
        const out = []
        const kids = middleGrid.children
        for (let i = 0; i < kids.length; ++i) {
            const k = kids[i]
            if (!k.visible || (vertical ? k.height : k.width) < 20) continue
            out.push(vertical ? middle.y + k.y + k.height / 2 - middle.contentY : middle.x + k.x + k.width / 2 - middle.contentX)
        }
        const tail = tailGrid.children
        for (let i = 0; i < tail.length; ++i) {
            const k = tail[i]
            if (!k.visible || (vertical ? k.height : k.width) < 20) continue
            out.push(vertical ? tailGrid.y + k.y + k.height / 2 : tailGrid.x + k.x + k.width / 2)
        }
        return out
    }
    /// The length it takes when it may have `available` (floating: as long as its items, or cut through a cell)
    function lengthFor(available) {
        return naturalLength <= available ? naturalLength : overhead + cutFor(available - overhead)
    }

    // --- scrolling -------------------------------------------------------------------------------------------------
    /// Where the middle is scrolled to (along the rail)
    readonly property real scrollPos: vertical ? middle.contentY : middle.contentX
    function scrollTo(pos) {
        const size = vertical ? middle.height : middle.width
        const content = vertical ? middle.contentHeight : middle.contentWidth
        const p = Math.max(0, Math.min(content - size, pos))
        if (vertical) middle.contentY = p
        else middle.contentX = p
    }
    function scrollBy(d) { scrollTo(scrollPos + d) }
    /// Scrolls an item of the middle into sight (with half a cell beyond it, clear of the fade)
    function reveal(item) {
        if (!item || !scrolls) return
        let p0 = item
        while (p0 && p0 !== middleGrid) p0 = p0.parent
        if (!p0) return  // (a button of the group's list)
        const p = item.mapToItem(middleGrid, 0, 0)
        const start = vertical ? p.y : p.x
        const end = start + (vertical ? item.height : item.width)
        const size = vertical ? middle.height : middle.width
        const margin = Math.min(cell / 2, Math.max(0, (size - (end - start)) / 2))
        if (start - margin < scrollPos) scrollTo(start - margin)
        else if (end + margin > scrollPos + size) scrollTo(end + margin - size)
    }
    /// The button of the tool in hand on the rail (null: none here)
    function inHandButton() {
        const kids = middleGrid.children
        for (let i = 0; i < kids.length; ++i) {
            const it = kids[i].entryItem
            if (!it || !kids[i].item) continue
            if (it.kind === "entry" && inHand(entryOf(it.entry))) return kids[i].item
            if (it.kind === "group" && groupMembers(it.id).some(memberInHand)) return kids[i].item
            if (it.kind === "app") {
                const b = appButton(it.name)
                if (b && b.checked && isTool(it.name)) return kids[i].item
            }
        }
        return null
    }
    /// An app item that is a tool in hand (not a switch or a command)
    function isTool(name) { return ["hand", "select", "snip", "pdfText", "geometry"].indexOf(name) >= 0 }
    /// A member that does something when tapped rather than being taken in hand: an app item that is not such a tool
    function isCommand(m) { return !!m && m.app !== undefined && !isTool(m.app) }
    function revealInHand() { reveal(inHandButton()) }
    // A tool taken by a key, the sheet, a menu or the rail itself: in sight
    Connections {
        target: app
        function onToolChanged() { Qt.callLater(box.revealInHand); Qt.callLater(box.noteAppUse) }
        function onSnipChanged() { Qt.callLater(box.revealInHand) }
    }
    Connections {
        target: box.store
        function onActiveChanged() { Qt.callLater(box.revealInHand) }
    }
    // Where it was scrolled to, per window class (a rail of a desktop window and the phone's dock each their own)
    readonly property string sizeClass: win.adaptive.layoutClass
    onSizeClassChanged: Qt.callLater(restoreScroll)
    // (within the contents still, and the tool in hand in sight: a window made smaller, the keyboard, the insets)
    onViewLengthChanged: { scrollBy(0); Qt.callLater(revealInHand) }
    /// (the tool in hand in sight still: it matters more than the place of before)
    readonly property string scrollKey: (isTop ? "topBarScroll" : "toolboxScroll")
                                        + (mode === "text" ? "Text" : mode === "read" ? "Read" : "")
    function restoreScroll() {
        const v = parseFloat(win.layoutChoice(scrollKey))
        scrollTo(isNaN(v) ? 0 : v)
        revealInHand()
    }
    Timer {
        id: rememberScroll
        interval: 600
        onTriggered: {
            if (middle.moving) return restart()
            win.chooseLayout(box.scrollKey, box.scrollPos > 0.5 ? String(Math.round(box.scrollPos)) : "")
        }
    }
    onScrollPosChanged: if (scrolls) rememberScroll.restart()

    // --- what an entry does ----------------------------------------------------------------------------------------
    /// Its name: "Pen · Body", "Highlighter · Key terms", "Arrow", "Eraser (whiteout)", an app item's label, …
    function entryName(e) {
        if (e && e.group === true) return groupName(e.id)
        if (e && e.app !== undefined) {
            const b = appButtons[e.app]
            return b ? (b.label !== undefined && b.label !== "" ? b.label : b.name || e.app) : e.app
        }
        if (!e || !e.type) return ""
        const role = e.role ? roleName(e.role) : ""
        const kinds = {
            "pen": qsTr("Pen"), "highlighter": qsTr("Highlighter"), "text": qsTr("Text box"),
            "sticky": qsTr("Sticky note"), "laser": e.base === "highlighter" ? qsTr("Laser highlighter") : qsTr("Laser pointer")
        }
        if (e.type === "eraser")
            return e.variant === "whiteout" ? qsTr("Eraser (whiteout)") : e.variant === "deleteStroke"
                   ? qsTr("Eraser (whole strokes)") : qsTr("Eraser")
        if (e.type === "shape") {
            const v = win.toolGroups.variant("shape", e.variant)
            return role !== "" ? v.name + " · " + role : v.name
        }
        if (e.type === "snip") return win.toolGroups.variant("snip", e.variant === "lasso" ? "snipLasso" : "snipRect").name
        const kind = kinds[e.type] || e.type
        return role !== "" ? kind + " · " + role : kind
    }
    function roleName(key) {
        const palettes = app.colorPalettes
        for (let i = 0; i < palettes.length; ++i) {
            const roles = palettes[i].roles
            for (let j = 0; j < roles.length; ++j) if (roles[j].key === key) return roles[j].name
        }
        return key
    }
    /// The entry is the tool in hand (the active entry, and the tool is still its tool)
    /// (a snip is never the active entry: it is in hand while it is armed with its shape)
    function inHand(e) {
        return (app.tool, app.drawingType, app.snip, app.settings.revision, store.revision,
                !!e && e.type !== undefined && (e.type === "snip" || store.active === e.id) && app.entryInHand(e))
    }
    // --- options (qt/docs/features/toolbox.md, "Options"): the ◢ in an item's corner, a tap there opens them ---------
    /// An app item's button has options of its own (a list of its variants, a dialog: its `ownHold`)
    function appHasOptions(b) { return b !== null && b !== undefined && b.ownHold === true }
    // --- a second tap soon after the first: the options (qt/docs/features/toolbox.md, "Options") -------------------
    // With a finger or the pen the ◢ need not be hit: two taps on the item open its options (the author, 2026-12-22:
    // "when using touch or pen i want that submenu to not require hitting the triangle but instead having it open when
    // double tapping with a sensible time delay that feels good. it should not make rotating tools feel sluggish"). The
    // first tap acts at once as always (it takes the tool, cycles); only a second one within DOUBLE_TAP_MS opens the
    // options instead of acting again. Not the mouse (its corner is exact). A command with options (Image, Sticker,
    // Present, Save, …) can't act at once and be undone: by touch its first tap waits DOUBLE_TAP_MS (commandTap).
    readonly property int doubleTapMs: 350
    /// The member of a group in hand before the first of two taps on it (put back by the second)
    property var beforeFirstTap: null
    function groupInHand(gid) {
        const ms = groupMembers(gid)
        for (let i = 0; i < ms.length; ++i) if (memberInHand(ms[i])) return ms[i]
        return null
    }
    property string lastTapKey: ""
    /// A command's first tap by touch, waiting DOUBLE_TAP_MS for a second one (which opens its options instead)
    Timer {
        id: commandTap
        objectName: "commandTapTimer"
        interval: box.doubleTapMs
        property string key: ""
        property var run: null
        /// Run the waiting tap now (another item was tapped meanwhile), or when the wait is over
        function fire() {
            stop()
            const f = run
            run = null
            key = ""
            if (f) f()
        }
        onTriggered: fire()
    }
    property double lastTapAt: 0
    /// Is this tap (`touch`: a finger's or the pen's) the second one on `key` soon after the first? A tap that is not
    /// counts as a first one (`armed` false: the first tap opened something already, a second one is no double)
    function secondTap(key, touch, armed) {
        const now = Date.now()
        const again = touch && key === lastTapKey && now - lastTapAt <= doubleTapMs
        lastTapKey = touch && !again && armed !== false ? key : ""
        lastTapAt = now
        return again
    }
    /// The ◢ of a tool entry: on a snip always (a tap cycles its shape, so its editor needs the corner), on another
    /// tool when it is in hand (the corner says what a second tap does: its options). Not on each pen of the bar.
    function entryShowsOptions(e) { return !!e && e.type !== undefined && (e.type === "snip" || inHand(e)) }
    /// Its options: a tool's editor, a group's list, an app button's own (its variants, its dialog)
    function openOptions(e, button) {
        if (!e) return
        if (e.group === true) {
            openGroup(e.id, button)
        } else if (e.app !== undefined) {
            const b = appButton(e.app)
            if (!appHasOptions(b)) return
            // (a button whose hold is a list opens it; one whose hold is one action: named in a menu first)
            if (b.holdText !== undefined) optionsMenuRequested(b, button)
            else b.pressAndHold()
        } else {
            editRequested(e, button)
        }
    }
    function tap(e, button) {
        if (e && e.type === "snip") cycleSnip(e)
        else if (inHand(e)) editRequested(e, button)
        else app.applyToolEntry(e.id)
    }
    /// A snip (a cycling tool, ToolGroups' "snip"): a tap snips with its shape; a tap while it is armed takes the
    /// other shape, which the entry keeps (its editor: Edit… in its menu)
    function cycleSnip(e) {
        if (inHand(e)) store.update(e.id, { variant: e.variant === "lasso" ? "rect" : "lasso" })
        app.applyToolEntry(e.id)
    }
    /// Held (or right-clicked): its menu; a member in the group's list: the list closes, the menu opens at the group
    function held(e, button, pos) {
        if (groupFlyout.opened && e.app === undefined) {
            const owner = groupFlyout.owner
            groupFlyout.close()
            menuRequested(e, owner, Qt.point(owner.width / 2, owner.height / 2))
            return
        }
        menuRequested(e, button, pos)
    }

    // --- carrying: an item held, then moved to another place (qt/docs/features/toolbox.md, "Carrying") ---------------------------
    /// The item being carried ("": none), where it would go on this bar (an index among its items; -1: not here), and
    /// the mark of that place (along the bar, in the items' coordinates)
    property string dragId: ""
    property var dragEntry: ({})
    property int dropIndex: -1
    property real dropMark: -1
    /// Where the carried one is drawn (its centre, in the scene): along the bar it is over, else under the pointer
    property point dragPoint
    /// The bar it would go to (this one, the other one), or none: it is away from both and leaves the bars
    property Item dropBar: null
    readonly property bool dragAway: dragId !== "" && dropBar === null
    /// The item the carried one is held over ("": none) and, once it was held there long enough (about 0.6 s), the one
    /// that shows a ring: let go there, the two are a group
    property string hoverId: ""
    property string ringId: ""
    Timer {
        id: dwell
        interval: 600
        onTriggered: box.ringId = box.hoverId
    }
    function hoverOver(id) {
        if (id === hoverId) return
        hoverId = id
        ringId = ""
        if (id !== "") dwell.restart()
        else dwell.stop()
    }
    /// How far a point of the scene lies from the bar across it (0: over it); Infinity beyond its ends or where it is not
    /// shown
    function reach(scenePos) {
        if (!visible || width <= 0 || height <= 0) return Infinity
        const p = box.mapFromItem(null, scenePos.x, scenePos.y)
        const along = vertical ? p.y : p.x, size = vertical ? height : width
        if (along < -cell / 2 || along > size + cell / 2) return Infinity
        const across = vertical ? p.x : p.y, thick = vertical ? width : height
        return across < 0 ? -across : across > thick ? across - thick : 0
    }
    /// The centre line of the bar at a point of the scene (the carried one is drawn on it)
    function onLine(scenePos) {
        const p = box.mapFromItem(null, scenePos.x, scenePos.y)
        const half = cell / 2
        const q = vertical ? Qt.point(width / 2, Math.max(half, Math.min(height - half, p.y)))
                           : Qt.point(Math.max(half, Math.min(width - half, p.x)), height / 2)
        return box.mapToItem(null, q.x, q.y)
    }
    /// The carried item moved: over this bar, over the other one, or away from both (more than a cell and a half off)
    function dragTo(e, scenePos) {
        dragId = e.id
        dragEntry = e
        const own = reach(scenePos)
        const other = peer ? peer.reach(scenePos) : Infinity
        if (Math.min(own, other) > cell * 1.5) {
            dropBar = null
            dragPoint = scenePos
            clearDrop()
            if (peer) peer.clearDrop()
            return
        }
        const target = other < own ? peer : box
        dropBar = target
        dragPoint = target.onLine(scenePos)
        if (target !== box) clearDrop()
        else if (peer) peer.clearDrop()
        target.dragOver(e, scenePos)
    }
    /// The carried item (from either bar) over this bar: the place it would go, or the item it would group with
    function dragOver(e, scenePos) {
        // Near an end of a bar that scrolls: it scrolls along
        const m = middle.mapFromItem(null, scenePos.x, scenePos.y)
        const pos = vertical ? m.y : m.x, size = vertical ? middle.height : middle.width
        if (scrolls) {
            if (pos < cell / 2) scrollBy(-cell / 3)
            else if (pos > size - cell / 2) scrollBy(cell / 3)
        }
        const p = middleGrid.mapFromItem(null, scenePos.x, scenePos.y)
        const along = vertical ? p.y : p.x
        // Over the middle of another item (not a divider, not itself or its own group): it may become a group
        let over = ""
        const kids = middleGrid.children
        for (let i = 0; i < kids.length; ++i) {
            const k = kids[i]
            if (!k.entryItem || !k.visible || k.entryItem.kind === "divider") continue
            const start = vertical ? k.y : k.x
            const extent = vertical ? k.height : k.width
            if (along > start + extent * 0.2 && along < start + extent * 0.8) over = k.entryItem.id
        }
        if (over === e.id || (over !== "" && store.groupOf(e.id) === over)) over = ""
        hoverOver(over)
        let best = -1, mark = 0
        for (let i = 0; i < kids.length; ++i) {
            const k = kids[i]
            if (!k.entryItem || !k.visible) continue
            const start = vertical ? k.y : k.x
            const extent = vertical ? k.height : k.width
            if (along < start + extent / 2) {
                best = store.indexOf(k.entryItem.id)
                mark = start
                break
            }
            mark = start + extent
        }
        dropIndex = best >= 0 ? best : barList.length
        dropMark = mark
    }
    /// Nothing marked on this bar
    function clearDrop() {
        dropIndex = -1
        dropMark = -1
        hoverOver("")
    }
    function dropAt(e, scenePos) {
        dragTo(e, scenePos)
        const target = dropBar
        if (target === null) {
            leaveBars(e)
        } else {
            target.dropHere(e)
        }
        endDrag()
        groupFlyout.close()
    }
    /// Let go over this bar: a group with the item that shows a ring, else in the marked place
    function dropHere(e) {
        if (ringId !== "") {
            const before = store.snapshot()
            const g = store.group(e.id, ringId)
            if (g !== "") grouped(g, before)
        } else if (dropIndex >= 0) {
            store.moveTo(e.id, barKey, dropIndex)
        }
        clearDrop()
    }
    /// Let go away from both bars: it leaves them (a tool is removed, an app item goes into the catalog; a group with
    /// its members); the last eraser stays where it is
    function leaveBars(e) {
        if (!store.canRemove(e.id)) return
        const before = store.snapshot()
        const entry = store.entry(e.id)
        if (store.remove(e.id)) removed(entry, before)
    }
    function endDrag() {
        dragId = ""
        dropBar = null
        clearDrop()
        if (peer) peer.clearDrop()
    }

    // --- the app's buttons, lent to the rail ---------------------------------------------------------------------------
    /// The buttons of the app items on the rail while it is shown (the command bar leaves them out)
    readonly property var fixedButtons: {
        if (!lending) return []
        const out = []
        const list = barList
        for (let i = 0; i < list.length; ++i) {
            const e = list[i]
            const names = e.app !== undefined ? [e.app]
                          : e.group === true ? e.members.filter(function(m) { return m.app !== undefined })
                                                        .map(function(m) { return m.app }) : []
            names.forEach(function(n) { if (appButtons[n]) out.push(appButtons[n]) })
        }
        return out
    }
    /// The buttons lent now (given back when they leave the list)
    property var placedFixed: []
    onFixedButtonsChanged: {
        for (let i = 0; i < placedFixed.length; ++i) {
            if (fixedButtons.indexOf(placedFixed[i]) < 0) release(placedFixed[i])
        }
        placedFixed = fixedButtons.slice()
    }
    /// A button given back (the toolbox is not shown, or it left the rail): its own size again; its owner (the command
    /// bar) puts it where it belongs
    function release(b) {
        for (let p = b.parent; p; p = p.parent) {
            if (p === box) {
                b.parent = bank
                b.width = Qt.binding(function() { return b.implicitWidth })
                b.height = Qt.binding(function() { return b.implicitHeight })
                return
            }
        }
        // (not here any more: the other bar has it, and its size)
    }
    /// Takes a button into a cell of the rail
    function lend(b, cellItem) {
        if (!b || !lending) return
        b.parent = cellItem
        b.x = 0
        b.y = 0
        // (bound: the bar's cells change size with it, the top bar's in a text document's format bar)
        b.width = Qt.binding(function() { return box.cell })
        b.height = Qt.binding(function() { return box.cell })
    }
    onLendingChanged: if (lending) Qt.callLater(lendAll)
    /// (shown again: the cells take their buttons back from the command bar)
    function lendAll() {
        const kids = middleGrid.children
        for (let i = 0; i < kids.length; ++i) {
            if (kids[i].item && kids[i].item.lendButton) kids[i].item.lendButton()
        }
    }
    // (a button that left a cell going away, until the command bar takes it)
    Item { id: bank; visible: false }

    // --- the layout ---------------------------------------------------------------------------------------------------
    // The grip (a dotted cap at its start): the only place that moves the rail itself, to another edge
    Item {
        id: grip
        objectName: box.named("toolboxGrip")
        visible: !box.compact && !box.isTop  // (a phone's dock stays where it is; the top bar is where it is)
        x: box.vertical ? 0 : box.startInset
        y: box.vertical ? box.startInset : 0
        width: box.vertical ? box.width : 14
        height: box.vertical ? 14 : box.height
        Grid {
            anchors.centerIn: parent
            columns: box.vertical ? 3 : 2
            spacing: 3
            Repeater {
                model: 6
                delegate: Rectangle {
                    width: 3; height: 3; radius: 1.5
                    color: gripDrag.active || gripHover.hovered ? Material.accentColor : "#b4b8bd"
                }
            }
        }
        HoverHandler { id: gripHover; cursorShape: Qt.SizeAllCursor }
        DragHandler {
            id: gripDrag
            target: null
            onCentroidChanged: if (active) box.gripMoved(grip.mapToItem(null, centroid.position.x, centroid.position.y))
            property point last
            onActiveChanged: {
                if (active) return
                box.gripDropped(last)
            }
            onTranslationChanged: last = grip.mapToItem(null, centroid.position.x, centroid.position.y)
        }
        ToolTip.visible: gripHover.hovered && !gripDrag.active
        ToolTip.text: qsTr("Drag to another edge")
        ToolTip.delay: 600
    }
    Grid {
        id: headGrid
        objectName: box.named("toolboxHead")
        columns: box.vertical ? 1 : -1
        rows: box.vertical ? -1 : 1
        spacing: 0
        x: box.vertical ? (box.width - box.cell) / 2 : (grip.visible ? grip.x + grip.width : box.startInset + 4)
        y: box.vertical ? (grip.visible ? grip.y + grip.height : box.startInset + 4) : (box.height - box.cell) / 2
        IconButton {
            objectName: box.isTop ? "toolUndoButton" : "toolboxUndoButton"
            visible: box.headShown
            width: box.cell; height: box.cell
            icon.width: 22; icon.height: 22
            iconName: "xopp-edit-undo"
            label: qsTr("Undo")
            tip: win.withKeys(qsTr("Undo"), "undo")
            enabled: app.canUndo
            onClicked: app.undo()
        }
        IconButton {
            objectName: box.isTop ? "toolRedoButton" : "toolboxRedoButton"
            visible: box.headShown
            width: box.cell; height: box.cell
            icon.width: 22; icon.height: 22
            iconName: "xopp-edit-redo"
            label: qsTr("Redo")
            tip: win.withKeys(qsTr("Redo"), "redo")
            enabled: app.canRedo
            onClicked: app.redo()
        }
        // Presenting: the laser pointer (the rail holds none of its own)
        IconButton {
            id: presentLaser
            objectName: box.named("toolboxPresentLaser")
            visible: box.presentLaserShown
            width: box.cell; height: box.cell
            icon.width: 24; icon.height: 24
            iconName: "xopp-laser-pointer"
            checked: box.laserInHand
            label: qsTr("Laser pointer")
            tip: qsTr("Laser pointer (while presenting; hold for its menu)")
            ownHold: true
            onClicked: box.takeLaser()
            onPressAndHold: presentLaserMenu.openMenu(undefined, presentLaser)
            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: presentLaserMenu.openMenu(undefined, presentLaser)
            }
            AdaptiveMenu {
                id: presentLaserMenu
                objectName: box.named("toolboxPresentLaserMenu")
                title: qsTr("Laser pointer")
                // (a laser pointer of its own on the rail, kept also when not presenting: this one goes then)
                AdaptiveMenuItem {
                    objectName: "presentLaserKeep"
                    offered: box.store.typesOf(box.mode).indexOf("laser") >= 0
                    text: qsTr("Keep it on the rail")
                    onTriggered: {
                        const id = box.store.add(box.store.prefill("laser"), -1, box.barKey)
                        if (id !== "") app.applyToolEntry(id)
                    }
                }
                AdaptiveMenuItem {
                    objectName: "presentLaserOff"
                    text: qsTr("Not while presenting")
                    onTriggered: app.settings.set("presenterLaser", false)
                }
            }
        }
    }
    Rectangle {  // (between the head and the tools)
        visible: box.headShown
        color: "#e3e5e8"
        x: box.vertical ? 10 : headGrid.x + headGrid.width + Math.floor(box.lineRoom / 2)
        y: box.vertical ? headGrid.y + headGrid.height + Math.floor(box.lineRoom / 2) : 10
        width: box.vertical ? box.width - 20 : box.hair
        height: box.vertical ? box.hair : box.height - 20
    }

    Flickable {
        id: middle
        objectName: box.named("toolboxMiddle")
        x: box.vertical ? 0 : box.middleStart
        y: box.vertical ? box.middleStart : 0
        width: box.vertical ? box.width : box.viewLength
        height: box.vertical ? box.viewLength : box.height
        contentWidth: box.vertical ? width : box.contentLength
        contentHeight: box.vertical ? box.contentLength : height
        flickableDirection: box.vertical ? Flickable.VerticalFlick : Flickable.HorizontalFlick
        boundsBehavior: Flickable.StopAtBounds
        interactive: box.scrolls
        clip: true
        Grid {
            id: middleGrid
            objectName: box.named("toolboxTools")
            columns: box.vertical ? 1 : -1
            rows: box.vertical ? -1 : 1
            x: box.vertical ? (box.width - box.cell) / 2 : 0
            y: box.vertical ? 0 : (box.height - box.cell) / 2
            spacing: 0
            Repeater {
                model: box.items
                delegate: Loader {
                    required property var modelData
                    sourceComponent: modelData.kind === "divider" ? dividerComponent
                                     : modelData.kind === "app" ? appComponent
                                     : modelData.kind === "group" ? groupComponent : entryComponent
                    property var entryItem: modelData
                }
            }
            // "+" at the end of the items (the phone's dock: no room is pinned for it)
            IconButton {
                id: addInlineButton
                objectName: box.named("toolboxAddInline")
                visible: box.addInline
                width: box.cell; height: box.cell
                icon.width: 22; icon.height: 22
                iconName: "xqt-plus"
                label: qsTr("Add")
                tip: addButton.tip
                onClicked: box.addRequested(addInlineButton)
            }
        }
        // The mouse wheel and the touch pad scroll it, over its tools too (a sideways rail: the wheel's up and down
        // too), by the same steps along any rail (the Flickable's own wheel did not reach past the tools' cells)
        WheelHandler {
            enabled: box.scrolls
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: function(event) {
                const d = event.angleDelta.y !== 0 ? event.angleDelta.y : event.angleDelta.x
                box.scrollBy(-d / 2)
            }
        }
    }
    // The fades at the ends that have more
    Rectangle {
        objectName: box.named("toolboxFadeStart")
        visible: box.scrolls && box.scrollPos > 0.5
        x: middle.x
        y: middle.y
        width: box.vertical ? middle.width : 18
        height: box.vertical ? 18 : middle.height
        gradient: Gradient {
            orientation: box.vertical ? Gradient.Vertical : Gradient.Horizontal
            GradientStop { position: 0; color: box.color }
            GradientStop { position: 1; color: Qt.rgba(1, 1, 1, 0) }
        }
    }
    Rectangle {
        objectName: box.named("toolboxFadeEnd")
        visible: box.scrolls && box.scrollPos < box.contentLength - box.viewLength - 0.5
        x: box.vertical ? middle.x : middle.x + middle.width - width
        y: box.vertical ? middle.y + middle.height - height : middle.y
        width: box.vertical ? middle.width : 18
        height: box.vertical ? 18 : middle.height
        gradient: Gradient {
            orientation: box.vertical ? Gradient.Vertical : Gradient.Horizontal
            GradientStop { position: 0; color: Qt.rgba(1, 1, 1, 0) }
            GradientStop { position: 1; color: box.color }
        }
    }

    // The carried tool: along the bar it is over (this one or the other), else under the pointer, marked as leaving
    // the bars; drawn over everything (it may be carried from one bar to the other)
    ToolEntryButton {
        id: dragGhost
        objectName: box.named("toolDragGhost")
        parent: Overlay.overlay
        visible: box.dragId !== ""
        enabled: false
        z: 1000
        cell: box.cell
        entry: box.dragEntry
        appIcon: box.dragEntry && box.dragEntry.app !== undefined && box.appButtons[box.dragEntry.app]
                 ? box.appButtons[box.dragEntry.app].iconName : ""
        dragging: true
        inkColor: (app.colorPalette, box.store.revision, box.dragId !== "" && box.dragEntry.type !== undefined
                   ? app.toolEntryColor(box.dragEntry) : "#303030")
        readonly property point at: parent ? parent.mapFromItem(null, box.dragPoint.x, box.dragPoint.y) : Qt.point(0, 0)
        x: at.x - width / 2
        y: at.y - height / 2
        opacity: box.dragAway ? 0.75 : 1
        // Away from both bars: let go, it leaves them
        Label {
            objectName: box.named("toolDragAway")
            visible: box.dragAway && box.store.canRemove(box.dragId)
            anchors.top: parent.bottom
            anchors.topMargin: 6
            anchors.horizontalCenter: parent.horizontalCenter
            text: box.dragEntry && box.dragEntry.app !== undefined ? qsTr("Off the bars") : qsTr("Remove")
            font.pixelSize: 12
            color: "#ffffff"
            padding: 4
            leftPadding: 8
            rightPadding: 8
            background: Rectangle { radius: 8; color: "#c62828" }
        }
    }
    Rectangle {
        objectName: box.named("toolDropMark")
        visible: box.dropIndex >= 0 && box.ringId === ""
        z: 9
        color: Material.accentColor
        radius: 2
        readonly property point at: middleGrid.mapToItem(box, box.vertical ? 0 : box.dropMark, box.vertical ? box.dropMark : 0)
        x: box.vertical ? 6 : at.x - 2
        y: box.vertical ? at.y - 2 : 6
        width: box.vertical ? box.width - 12 : 4
        height: box.vertical ? 4 : box.height - 12
    }

    Grid {
        id: tailGrid
        objectName: box.named("toolboxTail")
        columns: box.vertical ? 1 : -1
        rows: box.vertical ? -1 : 1
        x: box.vertical ? (box.width - box.cell) / 2 : box.width - width - 4 - box.endInset
        y: box.vertical ? box.height - height - 4 - box.endInset : (box.height - box.cell) / 2
        // (the top bar: the buttons of the moment before "+": the emoji while writing, edit as notes, open externally)
        Row {
            id: leadingTail
            visible: children.length > 0
            spacing: 0
        }
        IconButton {
            id: addButton
            objectName: box.named("toolboxAddButton")
            visible: !box.addInline
            width: box.cell; height: visible ? box.cell : 0
            icon.width: 22; icon.height: 22
            iconName: "xqt-plus"
            label: qsTr("Add")
            tip: box.isTop ? qsTr("Add to the top bar: a new tool, or a tool or command that is on neither bar")
                           : qsTr("Add to the rail: a new tool (a pen, highlighter, shape, eraser, …), or a tool or command that is on neither bar")
            onClicked: box.addRequested(addButton)
        }
        // (the top bar: ⋮, pinned at the very end)
        Row {
            id: trailingTail
            visible: children.length > 0
            spacing: 0
        }
        IconButton {
            id: moreButton
            objectName: box.named("toolboxMoreButton")
            visible: box.moreShown
            width: box.cell; height: visible ? box.cell : 0
            icon.width: 22; icon.height: 22
            iconName: "xqt-more"
            label: qsTr("More")
            tip: qsTr("More (what the top bar holds, present, search, settings, leave full screen)")
            onClicked: box.moreRequested(moreButton)
        }
        // The phone's dock: the page number (held sideways: in the app bar, the room goes to the tools)
        ToolButton {
            objectName: box.named("toolboxPageButton")
            visible: box.compact && !box.vertical && !app.homeVisible && !win.layout.dockPills  // (else: DockPills)
            width: box.cell + 8; height: box.cell
            focusPolicy: Qt.NoFocus
            text: app.pageNumber + "/" + app.pageCount
            font.pixelSize: 13
            Accessible.name: qsTr("All pages")
            onClicked: box.pagesRequested()
        }
    }
    /// Where Main puts the top bar's buttons of the moment (before "+") and ⋮ (after it)
    property alias leadingTail: leadingTail
    property alias trailingTail: trailingTail

    Component {
        id: dividerComponent
        Item {
            width: box.vertical ? box.cell : box.lineRoom
            height: box.vertical ? box.lineRoom : box.cell
            Rectangle {
                anchors.centerIn: parent
                width: box.vertical ? box.cell - 16 : box.hair
                height: box.vertical ? box.hair : box.cell - 16
                color: "#d5d8dc"
            }
        }
    }
    Component {
        id: entryComponent
        ToolEntryButton {
            readonly property var e: parent ? box.entryOf(parent.entryItem.entry) : ({})
            objectName: "toolEntry_" + (e ? e.id : "")
            cell: box.cell
            entry: e
            name: box.entryName(e)
            inkColor: (app.colorPalette, store.revision, app.toolEntryColor(e))
            inHand: box.inHand(e)
            ringed: box.ringId !== "" && box.ringId === e.id
            towardsPage: box.towardsPage
            /// (a member in the group's list: its taps are the list's)
            readonly property bool inList: parent ? parent.inList === true : false
            optionsShown: !inList && box.entryShowsOptions(e)
            onOptionsRequested: box.openOptions(e, this)
            onClicked: {
                if (inList) {
                    const owner = groupFlyout.owner
                    groupFlyout.close()
                    if (box.inHand(e)) box.editRequested(e, owner)
                    else box.takeMember(e)
                    return
                }
                // Two taps: its options (a tool's editor). (A tap on the tool in hand opens them already: no double.)
                if (box.secondTap(e.id, touchTap, e.type === "snip" || !box.inHand(e))) {
                    box.openOptions(e, this)
                    return
                }
                box.tap(e, this)
                box.reveal(this)
            }
            onHeld: function(pos) { box.held(e, this, pos) }
            onSecondaryClicked: function(pos) { box.held(e, this, pos) }
            onDragMoved: function(pos) { box.dragTo(e, pos) }
            onDropped: function(pos) { box.dropAt(e, pos) }
            onDragCanceled: box.endDrag()
        }
    }
    // An app item: the window's own button, lent to the rail, under the rail's gestures (a tap is its tap; held: the
    // rail's menu for it; held and moved: carried)
    Component {
        id: appComponent
        Item {
            id: appCell
            readonly property var it: parent ? parent.entryItem : null
            readonly property string name: it ? it.name : ""
            readonly property Item button: name !== "" ? box.appButton(name) : null
            objectName: box.named("railApp_") + name
            width: box.cell
            height: box.cell
            /// Carried: its place stays faint; held: lifted
            readonly property bool carried: box.dragId !== "" && it !== null && box.dragId === it.id
            opacity: carried ? 0.3 : 1
            scale: carryArea.armed && !carried ? 1.15 : 1
            readonly property bool inList: parent ? parent.inList === true : false
            Rectangle {  // (held over by a carried tool long enough: let go, a group)
                objectName: "toolRing"
                visible: box.ringId !== "" && appCell.it !== null && box.ringId === appCell.it.id
                anchors.fill: parent
                anchors.margins: -2
                z: 2
                radius: 12
                color: "transparent"
                border.width: 2.5
                border.color: Material.accentColor
            }
            Behavior on scale { NumberAnimation { duration: 120 } }
            OptionsMark {
                id: appOptions
                shown: box.appHasOptions(appCell.button)  // (in a group's list too: a member's own options)
                strong: appCell.button !== null && appCell.button.checked === true
            }
            function lendButton() { box.lend(button, appCell) }
            onButtonChanged: lendButton()
            Component.onCompleted: lendButton()
            Component.onDestruction: if (button && button.parent === appCell) box.release(button)
            MouseArea {
                id: carryArea
                anchors.fill: parent
                z: 1
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                pressAndHoldInterval: 400
                property bool armed: false
                property bool moving: false
                property point start
                // (held: the rail may not take the drag for scrolling any more)
                preventStealing: armed
                onPressed: function(mouse) {
                    armed = false
                    moving = false
                    start = Qt.point(mouse.x, mouse.y)
                    if (appCell.button && mouse.button === Qt.LeftButton) appCell.button.down = true
                }
                onPressAndHold: function(mouse) {
                    if (mouse.button === Qt.RightButton) return
                    armed = true
                    // (its name above the finger while held, as the window's buttons show it)
                    if (appCell.button && appCell.button.heldLabel !== undefined) appCell.button.heldLabel = true
                }
                function quiet() { if (appCell.button && appCell.button.heldLabel === true) appCell.button.heldLabel = false }
                onPositionChanged: function(mouse) {
                    if (!armed) return
                    if (!moving && Math.hypot(mouse.x - start.x, mouse.y - start.y) < 8) return
                    quiet()
                    moving = true
                    box.dragTo(appCell.it.entry, mapToItem(null, mouse.x, mouse.y))
                }
                onReleased: function(mouse) {
                    quiet()
                    if (appCell.button) appCell.button.down = undefined
                    if (moving) box.dropAt(appCell.it.entry, mapToItem(null, mouse.x, mouse.y))
                    else if (armed) box.menuRequested(appCell.it.entry, appCell, Qt.point(mouse.x, mouse.y))
                    armed = false
                    moving = false
                }
                onCanceled: {
                    quiet()
                    if (appCell.button) appCell.button.down = undefined
                    if (moving) box.endDrag()
                    armed = false
                    moving = false
                }
                onClicked: function(mouse) {
                    if (mouse.button === Qt.RightButton) box.menuRequested(appCell.it.entry, appCell, Qt.point(mouse.x, mouse.y))
                    else if (!armed && appOptions.hits(mouse.x, mouse.y)) box.openOptions(appCell.it.entry, appCell)
                    else if (!armed && appCell.button) {
                        const b = appCell.button
                        const touch = mouse.source !== Qt.MouseEventNotSynthesized
                        const tool = box.isTool(appCell.name)
                        // In a group's list, the tool in hand: its options (as a pen in hand: its editor), so a member's
                        // own options are reached inside a group (2026-12-22: "can we use that to solve the nested
                        // grouping triangle menu problem?")
                        if (appCell.inList && tool && box.memberInHand(appCell.it.entry) && box.appHasOptions(b)) {
                            box.openOptions(appCell.it.entry, appCell)  // (over the list: it closes once one is chosen)
                            return
                        }
                        // On a bar: two taps on an app tool (select, the setsquare, …): its options
                        if (!appCell.inList && tool && box.appHasOptions(b)
                                && box.secondTap(appCell.it.id, touch, true)) {
                            box.openOptions(appCell.it.entry, appCell)
                            return
                        }
                        const cell = appCell, inList = appCell.inList, id = appCell.it.id
                        const run = function() {
                            b.clicked()
                            if (inList) {
                                box.store.use(id)
                                // (the list closes, unless the button opened a list of its own: the stickers, …)
                                Qt.callLater(function() { if (!Popups.hasOpenPopup(b)) groupFlyout.close() })
                            } else if (cell) {
                                box.reveal(cell)
                            }
                        }
                        // A command with options (Image, Sticker, Present, Save, …) by touch: it waits for a second
                        // tap, which opens its options instead (2026-12-22: "the file dialog is instantly opening on
                        // first tap"); the mouse has the exact corner, so it runs at once
                        if (!tool && touch && box.appHasOptions(b)) {
                            if (commandTap.running && commandTap.key === id) {
                                commandTap.stop()
                                commandTap.run = null
                                box.openOptions(appCell.it.entry, appCell)
                            } else {
                                commandTap.fire()
                                commandTap.key = id
                                commandTap.run = run
                                commandTap.restart()
                            }
                            return
                        }
                        commandTap.fire()
                        run()
                    }
                }
            }
        }
    }
    // A group the user made: the member used last, with dots for how many it holds (qt/docs/features/toolbox.md,
    // "Groups")
    Component {
        id: groupComponent
        ToolEntryButton {
            id: face
            readonly property string gid: parent ? parent.entryItem.id : ""
            readonly property var members: box.groupMembers(gid)
            readonly property var shownMember: box.groupShown(gid)
            readonly property bool isApp: shownMember.app !== undefined
            objectName: box.named("railGroup_") + gid
            cell: box.cell
            entry: shownMember
            appIcon: isApp && box.appButton(shownMember.app) ? box.appButton(shownMember.app).iconName : ""
            stackCount: members.length
            name: box.entryName(shownMember) + " " + qsTr("(a group of %n: hold for its menu)", "", members.length)
            inkColor: (app.colorPalette, store.revision, isApp ? "#303030" : app.toolEntryColor(shownMember))
            inHand: (app.tool, app.snip, box.memberInHand(shownMember))
            ringed: box.ringId !== "" && box.ringId === gid
            towardsPage: box.towardsPage
            onClicked: {
                // Two taps: its list (whose tool in hand opens its own options with a tap). The first tap took or
                // cycled at once as always; the second puts back what was in hand before it, so two taps change no
                // tool (and the list's tool in hand is the one that was)
                if (box.secondTap("group:" + gid, touchTap, true)) {
                    if (box.beforeFirstTap && !box.memberInHand(box.beforeFirstTap)) box.takeMember(box.beforeFirstTap)
                    box.beforeFirstTap = null
                    box.openGroup(gid, this)
                    return
                }
                box.beforeFirstTap = box.groupInHand(gid)
                box.tapGroup(gid, this)
                if (groupFlyout.opened) box.lastTapKey = ""  // (the list opened already: no second tap for it)
                box.reveal(this)
            }
            // (its ◢: the list, also where a tap cycles through two or three members)
            optionsShown: members.length > 0
            onOptionsRequested: box.openOptions(box.store.entry(gid), this)
            onHeld: function(pos) { box.menuRequested(box.store.entry(gid), this, pos) }
            onSecondaryClicked: function(pos) { box.menuRequested(box.store.entry(gid), this, pos) }
            // (carried as a whole: to another place, or onto another item)
            readonly property var carriedAs: Object.assign({}, shownMember, { id: gid })
            onDragMoved: function(pos) { box.dragTo(carriedAs, pos) }
            onDropped: function(pos) { box.dropAt(carriedAs, pos) }
            onDragCanceled: box.endDrag()
        }
    }
    // A group's list: its members, beside the group (towards the page)
    Popup {
        id: groupFlyout
        objectName: box.named("toolGroupFlyout")
        property string gid: ""
        property Item owner: null
        parent: owner
        x: !owner ? 0 : box.edge === "right" ? -width - 8 : box.edge === "left" ? owner.width + 8 : 0
        y: !owner ? 0 : box.edge === "bottom" ? -height - 8 : box.edge === "top" ? owner.height + 8 : 0
        padding: 4
        margins: 8
        focus: true  // (Esc closes it)
        background: Rectangle { radius: 12; color: "#ffffff"; border.width: 1; border.color: "#d5d8dc" }
        Grid {
            id: groupGrid
            columns: box.vertical ? 1 : -1
            rows: box.vertical ? -1 : 1
            Repeater {
                model: groupFlyout.visible && groupFlyout.gid !== "" ? box.groupMembers(groupFlyout.gid) : []
                delegate: Loader {
                    required property var modelData
                    readonly property bool inList: true
                    property var entryItem: modelData.app !== undefined
                                            ? { kind: "app", key: modelData.id, id: modelData.id, entry: modelData, name: modelData.app }
                                            : { kind: "entry", key: modelData.id, id: modelData.id, entry: modelData }
                    sourceComponent: modelData.app !== undefined ? appComponent : entryComponent
                }
            }
        }
        // (a tool taken another way while it is open: back to the page, unless a button opened a list of its own)
        Connections {
            target: app
            enabled: groupFlyout.opened && box.dragId === ""
            function onToolChanged() { if (!Popups.hasOpenPopupIn(groupGrid)) groupFlyout.close() }
        }
    }
}
