import QtQuick
import QtQuick.Window

// What the clips of one lane play, drawn over their bodies: hits or notes, fades with their curve, glides. One canvas for the lane, somewhat wider
// than the view: scrolling only moves it, and zooming stretches it until it is redrawn a moment later.
Canvas {
    id: root
    property var clips: []
    property real px: 14            // pixels per bar
    property real viewX: 0          // the part of the lane in view
    property real viewW: 100
    property color tint: "white"
    property var previewOf: null    // (variant) => { steps, drums, notes, ... } or null (what is worked out from the notes is kept on it)
    property int rev: 0             // counts up when patterns changed
    property int lane: 0            // lanes take turns at redrawing while the view scrolls

    readonly property real margin: 480
    property real paintedPx: 14
    property real paintedFrom: 0    // first painted bar

    // all that is drawn stands on whole pixels of the screen: a hit is two or three of them wide, and between two it is a smear
    readonly property real dots: Screen.devicePixelRatio || 1
    function snap(v) { return Math.round(v * dots) / dots }
    x: snap(paintedFrom * px)
    antialiasing: false
    smooth: px !== paintedPx // (only while it is stretched)
    width: Math.max(1, Math.ceil(viewW) + 2 * margin)
    transform: Scale { xScale: root.px / root.paintedPx }
    renderStrategy: Canvas.Cooperative

    function place() {
        paintedPx = px
        paintedFrom = Math.floor(Math.max(0, viewX - margin * (0.6 + 0.1 * (lane % 8)))) / px
        requestPaint()
    }
    function check() { // near the edge of what is painted?
        const a = paintedFrom * px, b = a + width * px / paintedPx
        if ((viewX < a + 40 && paintedFrom > 0) || viewX + viewW > b - 40) place()
    }
    onViewXChanged: check()
    onViewWChanged: place()
    onHeightChanged: place()
    onPxChanged: { if (px / paintedPx < 0.5 || px / paintedPx > 2) place(); else settle.restart() }
    onClipsChanged: requestPaint()
    onTintChanged: requestPaint()
    onRevChanged: requestPaint()
    onAvailableChanged: if (available) place()
    Connections { target: Theme; function onLightChanged() { root.requestPaint() } }
    Timer { id: settle; interval: 70; onTriggered: root.place() }

    /** One round of the pattern as blocks that can be told apart at this zoom: [first step, last step, row or height, strength]. Hits closer
     *  than three pixels share a block, over 2, 4, 8 or 16 steps. */
    function tileOf(pv, step) {
        let cell = 1
        while (cell < 16 && cell * step < 3) cell *= 2
        if (pv.tileCell === cell) return pv.tile
        const blocks = {}, out = []
        for (let i = 0; i < pv.notes.length; ++i) {
            const n = pv.notes[i], at = Math.floor(n[0] / cell) * cell
            const end = Math.max(at + cell, pv.drums ? 0 : Math.ceil((n[0] + n[2]) / cell - 0.01) * cell)
            const key = at + ":" + n[1]
            if (blocks[key]) { blocks[key][3] += n[3]; blocks[key][1] = Math.max(blocks[key][1], end) }
            else out.push(blocks[key] = [at, end, n[1], n[3]])
        }
        for (const o of out) o[3] = Math.min(1, 0.62 + 0.38 * o[3] / Math.max(1, pv.drums ? cell / 2 : 1))
        pv.tile = out
        pv.tileCell = cell
        return out
    }
    /** The heights a pattern uses, from the bottom: the drums of a kit stand in rows of the same height. */
    function heightsOf(pv) {
        if (!pv.heights) pv.heights = pv.notes.map(n => n[1]).filter((h, i, all) => all.indexOf(h) === i).sort((a, b) => a - b)
        return pv.heights
    }
    /** How much goes on at each height: [y 0..1, share 0..1]. */
    function rowsOf(pv) {
        if (pv.rows) return pv.rows
        const sum = {}
        let most = 0
        for (let i = 0; i < pv.notes.length; ++i) { const k = Math.round(pv.notes[i][1] * 8); sum[k] = (sum[k] || 0) + (pv.drums ? 1 : pv.notes[i][2]); most = Math.max(most, sum[k]) }
        pv.rows = Object.keys(sum).map(k => [Number(k) / 8, sum[k] / most])
        return pv.rows
    }
    function gain(curve, u) { return curve === "slow" ? u * u : curve === "fast" ? 1 - (1 - u) * (1 - u) : u }

    onPaint: {
        const ctx = getContext("2d")
        ctx.reset()
        const p = paintedPx, from = paintedFrom * p, W = width, H = height, step = p / 16
        const top = 3, bottom = H - 3, tall = H >= 48
        const y0 = top + (tall ? 15 : 4), y1 = bottom - 4 // (taller lanes keep a line free for the name of the variation)
        const inkOf = (c) => Theme.light ? Qt.darker(c, 2.1) : Qt.tint(c, "#59ffffff")
        const laneInk = inkOf(tint)
        const cover = Qt.rgba(Theme.panel.r, Theme.panel.g, Theme.panel.b, 0.74)
        for (let ci = 0; ci < clips.length; ++ci) {
            const c = clips[ci]
            const x0 = snap(c.start * p) - from, x1 = snap((c.start + c.len) * p) - 1 - from
            if (x1 <= 0 || x0 >= W) continue
            const pv = previewOf ? previewOf(c.variant || null) : null
            const ink = c.color ? inkOf(Qt.color(c.color)) : laneInk
            ctx.fillStyle = ink
            if (pv && p < 5) { // too small for single hits: a line per drum or pitch, stronger where there is more
                const rows = rowsOf(pv), rh = Math.max(1, Math.min(3, Math.floor((y1 - y0) / 9)))
                for (let i = 0; i < rows.length; ++i) {
                    ctx.globalAlpha = 0.25 + 0.65 * rows[i][1]
                    ctx.fillRect(x0 + 2, snap(y1 - rh - rows[i][0] * (y1 - y0 - rh)), Math.max(1, x1 - x0 - 4), rh)
                }
            } else if (pv) {
                const tile = tileOf(pv, step), round = pv.steps, heights = heightsOf(pv), one = 1 / dots
                const rows = pv.drums || heights.length * 4 <= y1 - y0 // (the notes of a chord too, where there is room: a row each, or they melt together)
                const pitch = rows ? Math.min(9, Math.floor((y1 - y0) / Math.max(1, heights.length))) : 0
                const rowH = rows ? Math.max(2, Math.min(pv.drums ? 7 : 5, pitch - (pitch > 4 ? 2 : 1))) : tall ? 4 : 3
                const base = rows ? Math.floor((y0 + y1 + pitch * heights.length) / 2) : 0 // (a few rows stand in the middle)
                const lo = Math.max(x0 + 1, 0), hi = Math.min(x1 - 1, W)
                for (let k = Math.floor((lo + from) / step / round); (k * round) * step - from < hi; ++k)
                    for (let i = 0; i < tile.length; ++i) {
                        const n = tile[i]
                        const a = Math.max(lo, snap((k * round + n[0]) * step) - from), z = Math.min(hi, snap((k * round + n[1]) * step) - from)
                        if (z - a < 2 * one) continue
                        const w = pv.drums ? Math.min(6, Math.max(2 * one, z - a - one)) : Math.max(2 * one, z - a - one)
                        const y = rows ? base - pitch * (heights.indexOf(n[2]) + 1) + 1 : snap(y1 - rowH - n[2] * (y1 - y0 - rowH))
                        ctx.globalAlpha = n[3]
                        ctx.fillRect(a, y, w, rowH)
                    }
            }
            ctx.globalAlpha = 1
            for (const side of ["in", "out"]) { // fades: covered above the curve
                const bars = Math.min(c.len, (side === "in" ? c.fadeIn : c.fadeOut) || 0)
                if (!bars) continue
                const w = bars * p, xs = side === "in" ? x0 : x1 + 1, dir = side === "in" ? 1 : -1
                ctx.beginPath()
                ctx.moveTo(xs, bottom)
                for (let i = 1; i <= 16; ++i) ctx.lineTo(xs + dir * w * i / 16, bottom - (bottom - top) * gain(c.fadeCurve, i / 16))
                ctx.lineTo(xs, top)
                ctx.closePath()
                ctx.fillStyle = cover
                ctx.fill()
                ctx.beginPath()
                ctx.moveTo(xs, bottom)
                for (let i = 1; i <= 16; ++i) ctx.lineTo(xs + dir * w * i / 16, bottom - (bottom - top) * gain(c.fadeCurve, i / 16))
                ctx.strokeStyle = ink
                ctx.lineWidth = 1.5
                ctx.stroke()
            }
            const g = Math.min(c.len, c.glide || 0)
            if (g > 0) { // a glide: from the clip before into this one
                ctx.beginPath()
                ctx.moveTo(x0 + 1, bottom - 2)
                ctx.lineTo(x0 + g * p, top + 2)
                ctx.strokeStyle = Theme.text
                ctx.lineWidth = 1.5
                ctx.stroke()
                ctx.beginPath()
                ctx.arc(x0 + g * p, top + 3, 2.5, 0, 6.3)
                ctx.fillStyle = Theme.text
                ctx.fill()
            }
        }
    }
}
