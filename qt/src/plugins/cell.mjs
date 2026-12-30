// What a `js` cell of a Markdown text has besides JavaScript itself (qt/docs/features/calc-cells.md): print, and the plots (plot.mjs). Nothing of the
// app, no files, no network. What it gives is a list of plain values: the Markdown and the picture are made of it outside
// (CellScript.cpp), which checks it again.
import { plotting, isPlain } from "./plot.mjs"

const MOST_TEXT = 20000, MOST_ROWS = 500, MOST_COLUMNS = 30, MOST_PLOTS = 10

/// `sources`: the texts of D3's files, by name
export function make(global, sources) {
    let items = [], size = 0, plots = 0
    const texts = String, isArray = Array.isArray

    function add(length) {
        size += length
        if (size > MOST_TEXT) throw new RangeError("too much output: at most " + MOST_TEXT + " characters")
    }
    /// A number with at most ten digits: 0.1 + 0.2 is 0.3 (a large one with more: 12345678901.5 is not 12345678900)
    function numberText(v) { return Number.isInteger(v) || !isFinite(v) ? texts(v) : texts(Number(v.toPrecision(Math.abs(v) < 1e9 ? 10 : 15))) }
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

    const drawing = plotting(name => sources[name], function (plot) {
        if (++plots > MOST_PLOTS) throw new RangeError("too many plots: at most " + MOST_PLOTS)
        items.push(plot)
    })
    // (a value of a calc cell with one of these names is meant more likely than they are)
    const kinds = {}
    for (const name of Object.keys(drawing)) {
        global[name] = drawing[name]
        if (name !== "plot") kinds[name] = drawing[name]
    }

    const own = [], hidden = {}
    global.print = print
    global.console = { log: print, info: print, warn: print, error: print }
    return {
        /// The next cell begins, with these values (by name; not over what is there already)
        begin: function (values, functions) {
            for (const name of own) {
                delete global[name]
                if (kinds[name]) global[name] = kinds[name]
            }
            own.length = 0
            // (a function is there from the start of a script: not before the cell it is written in)
            for (const name of functions.hide) { hidden[name] = global[name]; global[name] = undefined }
            for (const name of functions.show) global[name] = hidden[name]
            for (const name of Object.keys(values)) {
                if (global[name] !== undefined && global[name] !== kinds[name]) continue  // (undefined: a var of a later cell)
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
