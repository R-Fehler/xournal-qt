# D3 (vendored, some of its modules)

Calculations for the plots of cells (`qt/src/plugins/plot.mjs`): bins of histograms (`d3-array`), ticks of logarithmic axes
(`d3-scale`) and the names of colours (`d3-color`). The other modules are what `d3-scale` needs. The drawing is our own.

- Upstream: https://github.com/d3, the files `dist/d3-<name>.min.js` of d3-array 2.12.1, d3-color 2.0.0, d3-format 2.0.0,
  d3-interpolate 2.0.1, d3-scale 3.3.0, d3-time 2.1.1, d3-time-format 3.0.0. Unchanged, only without `.min` in the name.
- Not the newest: from the next major versions on they need more of JavaScript than Qt's engine has.
- License: BSD 3-Clause (`LICENSE`).
- Each file is read only when a plot needs it, as a CommonJS module: scripts see nothing of it.

To update one: replace the file, run `xqt-plugins-tests`.
