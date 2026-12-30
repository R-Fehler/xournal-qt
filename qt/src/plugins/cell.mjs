// What a `js` cell of a Markdown text has besides JavaScript itself (qt/docs/features/calc-cells.md): print, plot. Nothing of the
// app, no files, no network. What it gives is a list of plain values: the Markdown and the picture are made of it outside
// (CellScript.cpp), which checks it again.
import { niceStep, ticks, roundOut } from "./ticks.mjs"

const MOST_TEXT = 20000, MOST_ROWS = 500, MOST_COLUMNS = 30, MOST_POINTS = 20000, MOST_PLOTS = 10

export function make(global) {
    let items = [], size = 0, plots = 0
    const texts = String, isArray = Array.isArray

    function add(length) {
        size += length
        if (size > MOST_TEXT) throw new RangeError("too much output: at most " + MOST_TEXT + " characters")
    }
    /// A number with at most ten digits: 0.1 + 0.2 is 0.3 (a large one with more: 12345678901.5 is not 12345678900)
    function numberText(v) { return Number.isInteger(v) || !isFinite(v) ? texts(v) : texts(Number(v.toPrecision(Math.abs(v) < 1e9 ? 10 : 15))) }
    function isPlain(v) { return v !== null && typeof v === "object" && !isArray(v) && !(v instanceof Date) && !(v instanceof Error) }
    function show(v, inside, depth) {
        if (typeof v === "number") return numberText(v)
        if (typeof v === "string") return inside ? JSON.stringify(v) : v
        if (typeof v === "function") return "function " + v.name
        if (depth > 4) return "…"
        if (isArray(v)) return "[" + v.slice(0, 1000).map(x => show(x, true, depth + 1)).join(", ") + (v.length > 1000 ? ", …" : "") + "]"
        if (v instanceof Set) return "Set " + show(Array.from(v), true, depth)
        if (v instanceof Map) return "Map " + show(Array.from(v), true, depth)
        if (v instanceof RegExp) return texts(v)
        if (isPlain(v)) return "{" + Object.keys(v).slice(0, 200).map(k => k + ": " + show(v[k], true, depth + 1)).join(", ") + "}"
        return texts(v)
    }
    function isTable(v) {
        if (!isArray(v) || !(v.length > 0)) return false
        const row = isArray(v[0]) ? isArray : isPlain
        for (let i = 0; i < v.length; ++i) if (!row(v[i])) return false  // (one that is missing is none)
        return v.some(r => (isArray(r) ? r : Object.keys(r)).length > 0)
    }
    function table(rows) {
        if (rows.length > MOST_ROWS) throw new RangeError("too many rows for a table: at most " + MOST_ROWS)
        let head = [], cells
        if (isArray(rows[0])) {
            // (a first row of names is the head)
            const named = rows.length > 1 && rows[0].length > 0 && rows[0].every(x => typeof x === "string") && !rows[1].every(x => typeof x === "string")
            const width = Math.max(...rows.map(r => r.length))
            if (width > MOST_COLUMNS) throw new RangeError("too many columns for a table: at most " + MOST_COLUMNS)
            head = Array.from({ length: width }, (_, i) => named && i < rows[0].length ? rows[0][i] : "")
            cells = (named ? rows.slice(1) : rows).map(r => Array.from({ length: width }, (_, i) => r[i]))
        } else {
            for (const r of rows) for (const k of Object.keys(r)) if (head.indexOf(k) < 0) head.push(k)
            cells = rows.map(r => head.map(k => r[k]))
        }
        if (head.length > MOST_COLUMNS) throw new RangeError("too many columns for a table: at most " + MOST_COLUMNS)
        const numeric = head.map((_, i) => cells.every(r => typeof r[i] === "number" || r[i] === undefined || r[i] === null))
        const written = cells.map(r => r.map(x => x === undefined || x === null ? "" : show(x, false, 0)))
        add(written.reduce((n, r) => n + r.reduce((m, x) => m + x.length + 3, 0), head.join().length))
        items.push({ kind: "table", head: head, rows: written, numeric: numeric })
    }
    function print(...values) {
        if (values.length === 1 && isTable(values[0])) return table(values[0])
        const text = values.map(v => show(v, false, 0)).join(" ")
        add(text.length + 1)
        items.push({ kind: "text", text: text })
    }

    function numbers(v, what) {
        if (!isArray(v)) throw new TypeError("plot: " + what + " is not a list of numbers")
        if (v.length > MOST_POINTS) throw new RangeError("too many points: at most " + MOST_POINTS)
        // (what is no number, or missing, is a gap)
        return Array.from(v, x => typeof x === "number" && isFinite(x) ? x : null)
    }
    function curve(x, y, options) {
        y = numbers(y, "y")
        x = x === undefined ? y.map((_, i) => i) : numbers(x, "x")
        if (x.length !== y.length) throw new RangeError("plot: " + x.length + " values of x, but " + y.length + " of y")
        return { x: x, y: y, name: options.name === undefined ? "" : texts(options.name), points: options.points === true }
    }
    function sampled(f, from, to, options) {
        if (typeof from !== "number" || typeof to !== "number" || !(to > from)) throw new TypeError("plot(f, from, to): from where to where?")
        const x = Array.from({ length: 401 }, (_, i) => from + (to - from) * i / 400)
        return curve(x, x.map(v => f(v)), options)
    }
    /// plot(y) · plot(x, y) · plot(f, from, to) · plot([{x, y, name, points}, …]); then options: {title, x, y, points, name}
    function plot(...given) {
        if (++plots > MOST_PLOTS) throw new RangeError("too many plots: at most " + MOST_PLOTS)
        const options = given.length > 1 && isPlain(given[given.length - 1]) ? given.pop() : {}
        const what = given[0]
        let curves
        if (typeof what === "function") curves = [sampled(what, given[1], given[2], options)]
        else if (isPlain(what) || (isArray(what) && what.length > 0 && what.every(isPlain))) {
            curves = (isArray(what) ? what : [what]).map(c => curve(c.x, c.y, { name: c.name, points: c.points === undefined ? options.points : c.points }))
        } else if (isArray(what) && what.length > 0 && what.every(isArray)) curves = [curve(what.map(p => p[0]), what.map(p => p[1]), options)]
        else if (given.length > 1) curves = [curve(what, given[1], options)]
        else curves = [curve(undefined, what, options)]
        if (curves.length > 12) throw new RangeError("too many curves: at most 12")
        let box = null, count = 0
        for (const c of curves) {
            count += c.x.length
            for (let i = 0; i < c.x.length; ++i) {
                const a = c.x[i], b = c.y[i]
                if (a === null || b === null) continue
                if (box === null) box = [a, a, b, b]
                if (a < box[0]) box[0] = a
                if (a > box[1]) box[1] = a
                if (b < box[2]) box[2] = b
                if (b > box[3]) box[3] = b
            }
        }
        if (count > MOST_POINTS) throw new RangeError("too many points: at most " + MOST_POINTS)
        if (box === null) throw new RangeError("plot: there is nothing to draw")
        /// As many digits as tell a tick from the next one
        function tickText(v, step) {
            if (Math.abs(v) < step * 1e-6) return "0"
            const place = n => Math.floor(Math.log10(n) + 1e-9)
            const rounded = Number(v.toPrecision(Math.max(1, Math.min(15, place(Math.abs(v)) - place(step) + 1))))
            return Math.abs(v) >= 1e6 || Math.abs(v) < 1e-4 ? rounded.toExponential().replace("e+", "e") : texts(rounded)
        }
        function axis(min, max, length, gap, rounded) {
            const most = Math.max(Math.abs(min), Math.abs(max))
            // (what differs by less than numbers can tell is one value)
            if (!(max - min > most * 1e-11) || !(max - min > 1e-290)) { const by = most > 1e-290 ? most / 2 : 1; min -= by; max += by }
            if (!isFinite((max - min) * 2)) throw new RangeError("plot: the numbers are too large")
            const step = niceStep(max - min, length, gap)
            if (rounded) [min, max] = roundOut(min, max, step)
            return { min: min, max: max, ticks: ticks(min, max, step).map(t => ({ v: t.v, label: tickText(t.v, step) })) }
        }
        items.push({
            kind: "plot", curves: curves, title: texts(options.title === undefined ? "" : options.title),
            xName: texts(options.x === undefined ? "" : options.x), yName: texts(options.y === undefined ? "" : options.y),
            x: axis(box[0], box[1], 400, 55, false), y: axis(box[2], box[3], 230, 30, true)
        })
    }

    const own = [], hidden = {}
    global.print = print
    global.plot = plot
    global.console = { log: print, info: print, warn: print, error: print }
    return {
        /// The next cell begins, with these values (by name; not over what is there already)
        begin: function (values, functions) {
            for (const name of own) delete global[name]
            own.length = 0
            // (a function is there from the start of a script: not before the cell it is written in)
            for (const name of functions.hide) { hidden[name] = global[name]; global[name] = undefined }
            for (const name of functions.show) global[name] = hidden[name]
            for (const name of Object.keys(values)) {
                if (global[name] !== undefined) continue  // (undefined: a var of a later cell)
                Object.defineProperty(global, name, { value: values[name], writable: true, configurable: true, enumerable: true })
                own.push(name)
            }
            const before = items
            items = []
            size = 0
            plots = 0
            return before
        }
    }
}
