// Tidy cables: each one runs down out of its jack, along a lane of its own in the gap under the row, and up into the
// other jack; between two rows it climbs in the gap beside a module, so knobs stay in sight. Used by Rack.qml and
// tests/routes.test.ts (plain JavaScript, no Qt).

const FIRST = 10       // from the bottom of a panel to its first lane
const STEP = 5         // between lanes
const LANES = 12       // what fits the gap between two rows; beyond that lanes are shared
const CORNER = 7

/**
 * modules: [{id, x, y, w, h}], cables: [{id, a: {m, x, y}, b: {m, x, y}}] in rack units.
 * Returns {cable id: {points: [[x, y], ...], path: "M...", mid: [x, y]}}.
 */
export function routeCables(modules, cables) {
    const by = {}
    for (const m of modules) by[m.id] = m
    const lanes = {}       // channel -> segments that want a lane in it
    const risers = {}      // module -> how many cables climb beside it
    const want = (y, x1, x2) => {
        const s = { y, from: Math.min(x1, x2), to: Math.max(x1, x2), lane: 0 }
        const key = Math.round(y / 24)
        if (!lanes[key]) lanes[key] = []
        lanes[key].push(s)
        return s
    }
    const plans = []
    for (const c of cables) {
        const ma = by[c.a.m], mb = by[c.b.m]
        if (!ma || !mb) continue
        const under = (m) => m.y + m.h + FIRST
        if (Math.abs(ma.y - mb.y) < ma.h / 2) plans.push({ c, one: want(Math.max(under(ma), under(mb)), c.a.x, c.b.x) })
        else {
            const aAbove = ma.y < mb.y
            const up = aAbove ? c.a : c.b, low = aAbove ? c.b : c.a
            const mu = aAbove ? ma : mb, ml = aAbove ? mb : ma
            const k = risers[ml.id] = (risers[ml.id] || 0) + 1
            const x = ml.x - 12 + ((k % 5) - 2) * 4
            plans.push({ c, aAbove, up, low, x, top: want(under(mu), up.x, x), base: want(under(ml), x, low.x) })
        }
    }
    // each segment takes the first lane that is free where it runs
    for (const key in lanes) {
        const ends = []
        for (const s of lanes[key].sort((p, q) => p.from - q.from || p.to - q.to)) {
            let k = 0
            while (k < ends.length && ends[k] > s.from - 6) ++k
            ends[k] = s.to
            s.lane = k % LANES
        }
    }
    const yOf = (s) => s.y + s.lane * STEP
    const out = {}
    for (const p of plans) {
        const { a, b } = p.c
        let pts
        if (p.one) pts = [[a.x, a.y], [a.x, yOf(p.one)], [b.x, yOf(p.one)], [b.x, b.y]]
        else {
            pts = [[p.up.x, p.up.y], [p.up.x, yOf(p.top)], [p.x, yOf(p.top)], [p.x, yOf(p.base)], [p.low.x, yOf(p.base)], [p.low.x, p.low.y]]
            if (!p.aAbove) pts.reverse()
        }
        out[p.c.id] = { points: pts, path: rounded(pts), mid: middle(pts) }
    }
    return out
}

/** A hanging cable: the two control points of its curve, straight under the jacks; the longer the cable, the deeper it sags. */
export function hang(x1, y1, x2, y2) {
    const sag = 18 + Math.min(130, Math.hypot(x2 - x1, y2 - y1) * 0.2), dx = (x2 - x1) * 0.12
    return [x1 + dx, y1 + sag + Math.max(0, y2 - y1) * 0.35, x2 - dx, y2 + sag + Math.max(0, y1 - y2) * 0.35]
}

/** An SVG path along the points with round corners. */
export function rounded(pts) {
    let d = "M" + pts[0][0] + " " + pts[0][1]
    for (let i = 1; i < pts.length - 1; ++i) {
        const [px, py] = pts[i - 1], [x, y] = pts[i], [nx, ny] = pts[i + 1]
        const before = Math.hypot(x - px, y - py), after = Math.hypot(nx - x, ny - y)
        const r = Math.min(CORNER, before / 2, after / 2)
        if (r < 0.5) { d += "L" + x + " " + y; continue }
        d += "L" + (x - (x - px) / before * r) + " " + (y - (y - py) / before * r)
            + "Q" + x + " " + y + " " + (x + (nx - x) / after * r) + " " + (y + (ny - y) / after * r)
    }
    const last = pts[pts.length - 1]
    return d + "L" + last[0] + " " + last[1]
}

/** The middle of the longest stretch (where a click is sure to hit this cable). */
function middle(pts) {
    let best = 0, at = pts[0]
    for (let i = 1; i < pts.length; ++i) {
        const len = Math.hypot(pts[i][0] - pts[i - 1][0], pts[i][1] - pts[i - 1][1])
        if (len > best) { best = len; at = [(pts[i][0] + pts[i - 1][0]) / 2, (pts[i][1] + pts[i - 1][1]) / 2] }
    }
    return at
}

/** Distance from a point to the line through the points. */
export function distanceTo(pts, x, y) {
    let best = 1e9
    for (let i = 1; i < pts.length; ++i) {
        const [ax, ay] = pts[i - 1], dx = pts[i][0] - ax, dy = pts[i][1] - ay
        const t = Math.max(0, Math.min(1, ((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy || 1)))
        best = Math.min(best, Math.hypot(ax + t * dx - x, ay + t * dy - y))
    }
    return best
}

const COLORS = ["#e2447f", "#ee4a45", "#ff8f2e", "#ddb92f", "#62c04a", "#35c9ab", "#3a9fe0", "#a076f0"]
/** A cable's own colour: always the same for the same cable. */
export function cableColor(id) {
    let h = 7
    for (let i = 0; i < id.length; ++i) h = (h * 31 + id.charCodeAt(i)) % 1000003
    return COLORS[h % COLORS.length]
}
