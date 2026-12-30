// The plots of `js` and `calc` cells (qt/docs/features/calc-cells.md), with Matplotlib's words: what a call means, the ranges, the
// ticks. A plot is plain values; CellScript.cpp checks them again and draws the picture. Bins, ticks of logarithmic axes and the
// names of colours are D3's (qt/3rdparty/d3), the curves of functions the function plotter's.
import { niceStep, ticks, roundOut } from "./ticks.mjs"
import { sampleFunction, fitRange } from "./sample.mjs"

const MOST_POINTS = 20000, MOST_CURVES = 12, MOST_CALLS = 30000
const isArray = Array.isArray, texts = String
const COLORS = ["#1a5fb4", "#c01c28", "#26a269", "#e66100", "#813d9c", "#202124"]
const LETTERS = { b: "#1a5fb4", r: "#c01c28", g: "#26a269", k: "#202124", w: "#ffffff", c: "#0891b2", m: "#a21caf", y: "#b58900" }
const DASHES = { "-": "", solid: "", "--": "6 4", dashed: "6 4", ":": "1.5 3", dotted: "1.5 3", "-.": "7 3 1.5 3", dashdot: "7 3 1.5 3" }
const MARKERS = [".", "o", "s", "^", "v", "D", "x", "+", "*"]
const NONE = ["", " ", "none", "None"]
const OF_CURVE = ["label", "name", "color", "linestyle", "linewidth", "marker", "markersize", "alpha", "points", "fmt", "xerr", "yerr", "width"]
const OF_PLOT = ["title", "xlabel", "ylabel", "xlim", "ylim", "xscale", "yscale", "grid", "legend", "figsize", "aspect", "axhline", "axvline"]
const KINDS = ["plot", "scatter", "bar", "errorbar", "fill_between"]
const SHORT = { ls: "linestyle", lw: "linewidth", c: "color", ms: "markersize" }

export function isPlain(v) { return v !== null && typeof v === "object" && !isArray(v) && !(v instanceof Date) && !(v instanceof Error) }

/// `load`: the text of one of D3's files, by its name ("array"). `add`: gets each plot.
export function plotting(load, add) {
    const d3 = {}, loaded = {}
    const Fn = Function
    function need(name) {
        if (loaded[name]) return d3
        loaded[name] = true
        const others = { interpolate: ["color"], time: [], "time-format": ["time"], scale: ["array", "interpolate", "format", "time", "time-format"] }
        for (const o of others[name] || []) need(o)
        new Fn("exports", "module", "require", load(name))(d3, {}, () => d3)
        return d3
    }

    function fail(text) { throw new RangeError("plot: " + text) }
    function finite(v) { return typeof v === "number" && isFinite(v) }
    function numbers(v, what) {
        if (!isArray(v)) throw new TypeError("plot: " + what + " is not a list of numbers")
        if (v.length > MOST_POINTS) throw new RangeError("too many points: at most " + MOST_POINTS)
        // (what is no number, or missing, is a gap)
        return Array.from(v, x => finite(x) ? x : null)
    }
    function positive(v, what) {
        if (!finite(v) || v <= 0) fail(what + " is not a number above 0")
        return v
    }
    function colorOf(c) {
        const t = texts(c).trim()
        if (LETTERS[t]) return LETTERS[t]
        if (/^C\d$/.test(t)) return COLORS[Number(t[1]) % COLORS.length]
        if (/^#[0-9a-fA-F]{6}$/.test(t)) return t.toLowerCase()
        const known = need("color").color(t.replace(/^tab:/, ""))
        if (!known) fail("no colour \"" + t + "\"")
        return known.formatHex()
    }
    /// "r--o": colour, line and marker in one, in any order
    function format(fmt) {
        const out = {}
        let rest = texts(fmt)
        for (const line of ["--", "-.", "-", ":"]) {
            const at = rest.indexOf(line)
            if (at >= 0) { out.linestyle = line; rest = rest.slice(0, at) + rest.slice(at + line.length); break }
        }
        const color = /C\d/.exec(rest)
        if (color) { out.color = color[0]; rest = rest.replace(color[0], "") }
        for (const c of rest) {
            if (MARKERS.indexOf(c) >= 0 && out.marker === undefined) out.marker = c
            else if (LETTERS[c] && out.color === undefined) out.color = c
            else fail("\"" + fmt + "\" is no format like \"r--o\"")
        }
        if (out.marker !== undefined && out.linestyle === undefined) out.linestyle = "none"
        return out
    }
    function checked(options, allowed) {
        const out = {}
        for (const k of Object.keys(options)) {
            const key = SHORT[k] || k
            if (allowed.indexOf(key) < 0) fail("no option \"" + k + "\"; there are " + allowed.join(", "))
            if (options[k] !== undefined && options[k] !== null) out[key] = options[k]
        }
        return out
    }

    /// How a curve looks. `o`: its options; `all`: those of the plot, for what it does not say itself
    function styled(kind, o, all, taken) {
        const own = o.fmt === undefined ? {} : format(o.fmt)
        const say = name => o[name] !== undefined ? o[name] : own[name] !== undefined ? own[name] : all[name]
        const label = o.label !== undefined ? o.label : o.name !== undefined ? o.name : all.label !== undefined ? all.label : all.name
        const dots = kind === "scatter" || kind === "errorbar" || say("points") === true
        let line = say("linestyle"), marker = say("marker")
        if (line === undefined) line = dots ? "none" : "-"
        if (marker === undefined) marker = dots ? "o" : "none"
        line = texts(line)
        marker = texts(marker)
        const drawn = NONE.indexOf(line) < 0
        if (drawn && DASHES[line] === undefined) fail("no linestyle \"" + line + "\"; there are -, --, :, -. and none")
        if (NONE.indexOf(marker) >= 0) marker = ""
        else if (MARKERS.indexOf(marker) < 0) fail("no marker \"" + marker + "\"; there are " + MARKERS.join(" "))
        const color = say("color"), alpha = say("alpha"), width = say("linewidth"), size = say("markersize")
        if (alpha !== undefined && !(finite(alpha) && alpha >= 0 && alpha <= 1)) fail("alpha is not a number from 0 to 1")
        return {
            kind: kind, label: label === undefined ? "" : texts(label), color: color === undefined ? COLORS[taken.colors++ % COLORS.length] : colorOf(color),
            line: drawn, dash: drawn ? DASHES[line] : "", width: width === undefined ? 1.8 : Math.min(40, positive(width, "linewidth") * 4 / 3),
            marker: marker, size: size === undefined ? 0 : Math.min(80, positive(size, "markersize") * 4 / 3),
            alpha: alpha === undefined ? (kind === "fill_between" ? 0.3 : 1) : alpha
        }
    }
    /// ± of each point: a number, a list, or [below, above]
    function errors(e, n, what) {
        if (e === undefined) return null
        const list = v => finite(v) ? Array(n).fill(v) : numbers(v, what)
        const two = isArray(e) && e.length === 2 && isArray(e[0]) && isArray(e[1])
        const low = list(two ? e[0] : e), high = list(two ? e[1] : e)
        if (low.length !== n || high.length !== n) fail(low.length + " values of " + what + ", but " + n + " points")
        if (low.concat(high).some(v => v !== null && v < 0)) fail(what + " is below 0")
        return [low, high]
    }

    /// One curve: {kind, x, y, …} → its points, or its function
    function curveOf(c, all, taken) {
        const kind = c.kind === undefined ? "plot" : texts(c.kind)
        if (KINDS.indexOf(kind) < 0) fail("no kind \"" + kind + "\"; there are " + KINDS.join(", "))
        const given = {}
        for (const k of Object.keys(c)) if (["kind", "x", "y", "y2", "from", "to"].indexOf(k) < 0) given[k] = c[k]
        const o = checked(given, OF_CURVE)
        const out = styled(kind, o, all, taken)
        const say = name => o[name] !== undefined ? o[name] : all[name]
        if (typeof c.y === "function") {
            if ((c.from === undefined) !== (c.to === undefined) || (c.from !== undefined && !(finite(c.from) && finite(c.to) && c.to > c.from))) {
                throw new TypeError("plot(f, from, to): from where to where?")
            }
            if (kind !== "plot") fail("a function is only drawn as a line")
            out.f = c.y
            out.from = c.from
            out.to = c.to
            return out
        }
        out.y = numbers(c.y, "y")
        const n = out.y.length
        if (isArray(c.x) && c.x.length > 0 && c.x.every(v => typeof v === "string")) {
            if (n > 100) fail("too many names on the x axis: at most 100")
            out.names = c.x.map(texts)
            out.x = c.x.map((_, i) => i)
        } else out.x = c.x === undefined ? out.y.map((_, i) => i) : numbers(c.x, "x")
        if (out.x.length !== n) throw new RangeError("plot: " + out.x.length + " values of x, but " + n + " of y")
        const by = (a, b, sign) => a === null || b === null ? null : a + sign * b
        if (kind === "bar") {
            let gap = Infinity
            const places = out.x.filter(v => v !== null).sort((a, b) => a - b)
            for (let i = 1; i < places.length; ++i) if (places[i] > places[i - 1]) gap = Math.min(gap, places[i] - places[i - 1])
            const wide = say("width")
            const half = isArray(wide) ? numbers(wide, "width").map(v => v / 2) : Array(n).fill((wide === undefined ? 0.8 * (gap === Infinity ? 1 : gap) : positive(wide, "width")) / 2)
            if (half.length !== n) fail(half.length + " values of width, but " + n + " bars")
            out.x0 = out.x.map((v, i) => by(v, half[i], -1))
            out.x1 = out.x.map((v, i) => by(v, half[i], 1))
            out.y0 = out.y.map(() => 0)
            out.y1 = out.y
        } else if (kind === "fill_between") {
            out.y1 = out.y
            out.y0 = c.y2 === undefined ? out.y.map(() => 0) : finite(c.y2) ? out.y.map(() => c.y2) : numbers(c.y2, "y2")
            if (out.y0.length !== n) fail(out.y0.length + " values of y2, but " + n + " of y")
        }
        const yerr = errors(say("yerr"), n, "yerr"), xerr = errors(say("xerr"), n, "xerr")
        if ((yerr || xerr) && (kind === "plot" || kind === "scatter" || kind === "errorbar")) {
            out.kind = "errorbar"
            out.x0 = out.x.map((v, i) => xerr ? by(v, xerr[0][i], -1) : v)
            out.x1 = out.x.map((v, i) => xerr ? by(v, xerr[1][i], 1) : v)
            out.y0 = out.y.map((v, i) => yerr ? by(v, yerr[0][i], -1) : v)
            out.y1 = out.y.map((v, i) => yerr ? by(v, yerr[1][i], 1) : v)
        } else if (kind === "errorbar") out.kind = "scatter"
        return out
    }

    /// As many digits as tell a tick from the next one
    function tickText(v, step) {
        if (Math.abs(v) < step * 1e-6) return "0"
        const place = n => Math.floor(Math.log10(n) + 1e-9)
        const rounded = Number(v.toPrecision(Math.max(1, Math.min(15, place(Math.abs(v)) - place(step) + 1))))
        return Math.abs(v) >= 1e6 || Math.abs(v) < 1e-4 ? rounded.toExponential().replace("e+", "e") : texts(rounded)
    }
    /// `fixed`: the range is as it was asked for. `rounded`: out to the next ticks
    function axis(min, max, length, gap, rounded, fixed, log) {
        if (log) {
            if (!fixed && !(max > min * (1 + 1e-9))) { min /= 2; max *= 2 }
            const scale = need("scale").scaleLog().domain([min, max])
            if (rounded && !fixed) scale.nice()
            const d = scale.domain(), decades = Math.log10(d[1] / d[0])
            const all = scale.ticks(Math.max(2, Math.floor(length / gap)))
            // Labels: the powers of ten (D3 leaves some out when there are many), in a short range every tick with room for it
            let last = -Infinity
            const out = []
            for (const v of all) {
                const p = Math.log10(v), whole = Math.abs(p - Math.round(p)) < 1e-9
                const at = (p - Math.log10(d[0])) / decades * length
                let label = ""
                if (decades >= 2 ? whole : at - last >= gap * 0.8) {
                    label = tickText(v, v / (decades >= 2 ? 1 : 100))
                    last = at
                }
                out.push({ v: v, label: label })
            }
            return { min: d[0], max: d[1], ticks: out, log: true }
        }
        if (!fixed) {
            const most = Math.max(Math.abs(min), Math.abs(max))
            // (what differs by less than numbers can tell is one value)
            if (!(max - min > most * 1e-11) || !(max - min > 1e-290)) { const by = most > 1e-290 ? most / 2 : 1; min -= by; max += by }
        }
        if (!isFinite((max - min) * 2)) fail("the numbers are too large")
        const step = niceStep(max - min, length, gap)
        if (rounded && !fixed) [min, max] = roundOut(min, max, step)
        return { min: min, max: max, ticks: ticks(min, max, step).map(t => ({ v: t.v, label: tickText(t.v, step) })), log: false }
    }
    function limits(v, what, log) {
        if (v === undefined) return null
        if (!isArray(v) || v.length !== 2 || !finite(v[0]) || !finite(v[1]) || !(v[1] > v[0])) fail(what + " is not [from, to]")
        if (log && v[0] <= 0) fail(what + " begins at " + v[0] + ", but a logarithmic axis has only what is above 0")
        if (!(v[1] - v[0] > Math.max(Math.abs(v[0]), Math.abs(v[1])) * 1e-11)) fail(what + " is too narrow")
        return v
    }
    function lines(v, what) {
        if (v === undefined) return []
        const out = numbers(isArray(v) ? v : [v], what).filter(n => n !== null)
        if (out.length > 100) fail("too many lines")
        return out
    }

    /// The curves, all in one picture
    function draw(list, given) {
        const extra = {}, rest = {}
        for (const k of Object.keys(given)) {
            // (x and y: the names of the axes, from before there was xlabel)
            const key = k === "x" ? "xlabel" : k === "y" ? "ylabel" : k
            if (OF_PLOT.indexOf(key) >= 0) rest[key] = given[k]
            else extra[k] = given[k]
        }
        for (const k of Object.keys(extra)) if (OF_CURVE.indexOf(SHORT[k] || k) < 0) fail("no option \"" + k + "\"; there are " + OF_PLOT.concat(OF_CURVE).join(", "))
        const o = checked(rest, OF_PLOT), all = checked(extra, OF_CURVE)
        if (all.fmt !== undefined) { const f = format(all.fmt); for (const k of Object.keys(f)) if (all[k] === undefined) all[k] = f[k] }
        if (list.length > MOST_CURVES) throw new RangeError("too many curves: at most " + MOST_CURVES)
        const taken = { colors: 0 }  // (a curve with a colour of its own takes none of these)
        const curves = list.map(c => curveOf(c, all, taken))

        const scale = (v, what) => {
            if (v !== undefined && v !== "log" && v !== "linear") fail(what + " is \"log\" or \"linear\"")
            return v === "log"
        }
        const xLog = scale(o.xscale, "xscale"), yLog = scale(o.yscale, "yscale")
        const xlim = limits(o.xlim, "xlim", xLog), ylim = limits(o.ylim, "ylim", yLog)
        const level = lines(o.axhline, "axhline"), upright = lines(o.axvline, "axvline")
        let size = o.figsize
        if (size === undefined) size = [5, 3.125]
        if (!isArray(size) || size.length !== 2 || !size.every(v => finite(v) && v >= 1.5 && v <= 20)) fail("figsize is [width, height] in inches, from 1.5 to 20")
        if (o.aspect !== undefined && o.aspect !== "equal" && o.aspect !== "auto") fail("aspect is \"equal\" or \"auto\"")
        if (o.aspect === "equal" && (xLog || yLog)) fail("aspect \"equal\" needs axes that are not logarithmic")
        const width = size[0] * 96 - 80, height = size[1] * 96 - 70

        const usable = (v, log) => v !== null && v !== undefined && (!log || v > 0)
        let points = 0
        const x = [Infinity, -Infinity], y = [Infinity, -Infinity]
        const wider = (box, v, log) => { if (usable(v, log)) { if (v < box[0]) box[0] = v; if (v > box[1]) box[1] = v } }
        for (const c of curves) {
            if (c.f) { if (c.from !== undefined) { wider(x, c.from, xLog); wider(x, c.to, xLog) } continue }
            points += c.x.length
            for (let i = 0; i < c.x.length; ++i) {
                if (!usable(c.x[i], xLog) || c.y[i] === null) continue
                if (c.kind !== "bar" && c.kind !== "fill_between" && !usable(c.y[i], yLog)) continue
                for (const v of [c.x[i], c.x0 && c.x0[i], c.x1 && c.x1[i]]) wider(x, v, xLog)
                if (xlim && (c.x[i] < xlim[0] || c.x[i] > xlim[1])) continue  // (the height is that of what is seen)
                for (const v of [c.y[i], c.y0 && c.y0[i], c.y1 && c.y1[i]]) wider(y, v, yLog)
            }
        }
        if (points > MOST_POINTS) throw new RangeError("too many points: at most " + MOST_POINTS)
        for (const v of upright) wider(x, v, xLog)
        // A function without limits: over what the others have, else −10 to 10
        if (xlim) { x[0] = xlim[0]; x[1] = xlim[1] }
        else if (!(x[0] < x[1]) && curves.some(c => c.f)) { x[0] = xLog ? 0.1 : -10; x[1] = xLog ? 100 : 10 }
        const T = v => xLog ? Math.log10(v) : v, back = v => xLog ? Math.pow(10, v) : v
        let calls = 0
        const watched = f => v => { ++calls; const r = f(v); return typeof r === "number" ? r : NaN }
        for (const c of curves) {
            if (!c.f) continue
            c.from = Math.max(c.from === undefined ? x[0] : c.from, x[0])
            c.to = Math.min(c.to === undefined ? x[1] : c.to, x[1])
            if (!(c.to > c.from)) { c.none = true; continue }
            const f = watched(c.f)
            // In what is drawn evenly: on a logarithmic axis its logarithm
            c.g = u => { const v = f(back(u)); return yLog ? (v > 0 ? Math.log10(v) : NaN) : v }
            if (ylim) continue
            const low = [Infinity, -Infinity], values = []
            const a = T(c.from), b = T(c.to)
            for (let i = 0; i <= 400; ++i) { const v = c.g(a + (b - a) * i / 400); values.push(v); if (isFinite(v)) wider(low, v, false) }
            if (!(low[0] <= low[1])) continue
            // (a pole does not say how high the plot is)
            let k = 0
            const fit = fitRange([() => values[k++]], 0, 1)
            if (fit && (fit[1] - fit[0]) < (low[1] - low[0])) { low[0] = Math.max(low[0], fit[0]); low[1] = Math.min(low[1], fit[1]) }
            wider(y, yLog ? Math.pow(10, low[0]) : low[0], yLog)
            wider(y, yLog ? Math.pow(10, low[1]) : low[1], yLog)
        }
        for (const v of level) wider(y, v, yLog)
        if (ylim) { y[0] = ylim[0]; y[1] = ylim[1] }
        if (!(x[0] <= x[1]) || !(y[0] <= y[1])) fail(xLog || yLog ? "there is nothing to draw (a logarithmic axis has only what is above 0)" : "there is nothing to draw")
        // Dots, bars and error bars do not end at the frame
        if (!xlim && curves.some(c => c.marker || c.x0) && x[1] > x[0]) {
            const by = (T(x[1]) - T(x[0])) * 0.04
            x[0] = back(T(x[0]) - by)
            x[1] = back(T(x[1]) + by)
        }
        const xAxis = axis(x[0], x[1], width, 55, false, !!xlim, xLog), yAxis = axis(y[0], y[1], height, 30, true, !!ylim, yLog)
        const names = curves.filter(c => c.names)[0]
        if (names) {
            if (!xlim && !names.x0) { xAxis.min = Math.min(xAxis.min, -0.3); xAxis.max = Math.max(xAxis.max, names.names.length - 0.7) }
            xAxis.ticks = names.names.map((t, i) => ({ v: i, label: t })).filter(t => t.v >= xAxis.min && t.v <= xAxis.max)
        }

        for (const c of curves) {
            if (!c.f) continue
            c.x = []
            c.y = []
            const Y = v => yLog ? Math.log10(v) : v
            const view = { x0: T(c.from), x1: T(c.to), y0: Y(yAxis.min), y1: Y(yAxis.max), left: 0, top: 0, width: width, height: height }
            const add = (u, v) => { c.x.push(u === null ? null : back(u)); c.y.push(u === null ? null : yLog ? Math.pow(10, v) : v) }
            if (!c.none) {
                const until = calls + MOST_CALLS
                let found = null
                try {
                    found = sampleFunction(u => { if (calls > until) throw sampleFunction; return c.g(u) }, view, { maxDepth: 10 })
                } catch (e) {
                    if (e !== sampleFunction) throw e
                }
                if (found && found.reduce((n, l) => n + l.length / 2 + 1, 0) < MOST_POINTS / 2) {
                    for (const l of found) {
                        if (c.x.length > 0) add(null)
                        for (let i = 0; i < l.length; i += 2) {
                            add(view.x0 + l[i] / width * (view.x1 - view.x0), view.y1 - l[i + 1] / height * (view.y1 - view.y0))
                        }
                    }
                } else {  // (it is noise: no more points make it a line)
                    for (let i = 0; i <= 1000; ++i) { const u = view.x0 + (view.x1 - view.x0) * i / 1000, v = c.g(u); isFinite(v) ? add(u, v) : add(null) }
                }
            }
            points += c.x.length
            delete c.f
            delete c.g
        }
        if (points > MOST_POINTS * 2) throw new RangeError("too many points: at most " + MOST_POINTS)
        for (const c of curves) if (c.size === 0) c.size = c.x.length > 1000 ? 2 : c.x.length > 300 ? 3.4 : 5
        add({
            kind: "plot", curves: curves, title: texts(o.title === undefined ? "" : o.title),
            xName: texts(o.xlabel === undefined ? "" : o.xlabel), yName: texts(o.ylabel === undefined ? "" : o.ylabel), x: xAxis, y: yAxis,
            width: size[0] * 96, height: size[1] * 96, grid: o.grid !== false, legend: o.legend !== false, equal: o.aspect === "equal", level: level, upright: upright
        })
    }

    /// What stands before the options: plot(x, y, "r--", {…}) → [[x, y], {…, fmt: "r--"}]
    function split(given) {
        const options = {}
        if (given.length > 1 && isPlain(given[given.length - 1])) { const last = given.pop(); for (const k of Object.keys(last)) options[k] = last[k] }
        if (given.length > 1 && typeof given[given.length - 1] === "string") options.fmt = given.pop()
        return [given, options]
    }
    function put(options, more) { for (const k of Object.keys(more)) if (options[k] === undefined) options[k] = more[k]; return options }

    /// plot(y) · plot(x, y) · plot([[x, y], …]) · plot(f) · plot(f, from, to) · plot([f, g], from, to) · plot([{x, y, label, …}, …]); then a format, options
    function plot(...all) {
        const [given, options] = split(all)
        const what = given[0]
        if (typeof what === "function") return draw([{ y: what, from: given[1], to: given[2] }], options)
        if (isArray(what) && what.length > 0 && what.every(f => typeof f === "function")) return draw(what.map(f => ({ y: f, from: given[1], to: given[2] })), options)
        if (isPlain(what) || (isArray(what) && what.length > 0 && what.every(isPlain))) return draw(isArray(what) ? what : [what], options)
        if (isArray(what) && what.length > 0 && what.every(isArray)) return draw([{ x: what.map(p => p[0]), y: what.map(p => p[1]) }], options)
        return draw([given.length > 1 ? { x: what, y: given[1] } : { y: what }], options)
    }
    function of(kind) {
        return function (...all) {
            const [given, options] = split(all)
            const what = given[0]
            if (given.length < 2 && isArray(what) && what.length > 0 && what.every(isArray)) return draw([{ kind: kind, x: what.map(p => p[0]), y: what.map(p => p[1]) }], options)
            return draw([given.length > 1 ? { kind: kind, x: what, y: given[1], y2: given[2] } : { kind: kind, y: what }], options)
        }
    }
    function hist(...all) {
        const [given, options] = split(all)
        const data = numbers(given[0], "the data").filter(v => v !== null)
        if (data.length === 0) fail("there is nothing to draw")
        const bin = need("array").bin(), bins = options.bins, density = options.density === true
        let low = data.reduce((a, b) => Math.min(a, b)), high = data.reduce((a, b) => Math.max(a, b))
        const range = limits(options.range, "range", false)
        if (range) { low = range[0]; high = range[1] }
        const flat = !(high > low)
        if (flat) { low -= 0.5; high += 0.5 }
        if (isArray(bins)) {
            const edges = numbers(bins, "bins")
            if (edges.length < 2 || edges.length > 1001 || edges.some((v, i) => v === null || (i > 0 && !(v > edges[i - 1])))) fail("bins are not rising numbers")
            bin.domain([edges[0], edges[edges.length - 1]]).thresholds(edges.slice(1, -1))
        } else if (bins !== undefined) {
            if (!Number.isInteger(bins) || bins < 1 || bins > 1000) fail("bins is a whole number from 1 to 1000, or a list of edges")
            bin.domain([low, high]).thresholds(Array.from({ length: bins - 1 }, (_, i) => low + (high - low) * (i + 1) / bins))
        } else if (flat) bin.domain([low, high]).thresholds([])
        else if (range) bin.domain([low, high])
        const found = bin(data).filter(b => b.x1 > b.x0)
        const count = found.reduce((n, b) => n + b.length, 0)
        for (const k of ["bins", "density", "range"]) delete options[k]
        return draw([{ kind: "bar", x: found.map(b => (b.x0 + b.x1) / 2), y: found.map(b => density ? b.length / Math.max(1, count) / (b.x1 - b.x0) : b.length), width: found.map(b => b.x1 - b.x0) }], options)
    }
    const log = more => (...all) => {
        const [given, options] = split(all)
        return plot(...given, ...(given.length === 1 && given[0] === undefined ? [undefined] : []), put(options, more))
    }
    return {
        plot: plot, scatter: of("scatter"), bar: of("bar"), errorbar: of("errorbar"), fill_between: of("fill_between"), hist: hist,
        semilogx: log({ xscale: "log" }), semilogy: log({ yscale: "log" }), loglog: log({ xscale: "log", yscale: "log" })
    }
}
