import QtQuick
import QtQuick.Shapes

// The small picture in a module's display, computed from its knobs: a filter's response, the EQ curve, Carve's envelope,
// the steps of a Euclid rhythm.
Item {
    id: root
    property string kind
    property var vals: ({})
    property int playing: -1
    function v(id, d) { return vals[id] !== undefined ? Number(vals[id]) : d }

    Rectangle { anchors.fill: parent; radius: 3; color: Theme.display; border.width: 1; border.color: Theme.displayLine }

    readonly property real lo: 20
    readonly property real hi: 20000
    function fx(f) { return 4 + (width - 8) * Math.log(f / lo) / Math.log(hi / lo) }
    /** Level in dB of a 2-pole state variable filter (0 LP, 1 BP, 2 HP, 3 notch) at f. */
    function svf(mode, fc, q, f, twice) {
        const w = f / fc, re = 1 - w * w, im = w / q, den = Math.sqrt(re * re + im * im)
        const m = mode === 0 ? 1 / den : mode === 1 ? w / q / den : mode === 2 ? w * w / den : Math.abs(re) / den
        return 20 * Math.log10(Math.max(1e-5, twice ? m * m : m))
    }
    function level(f) {
        if (kind === "eq") {
            const bell = (g, c, q) => g * Math.exp(-0.5 * Math.pow(Math.log2(f / c) * q * 1.4, 2))
            const shelf = (g, c, up) => g / (1 + Math.pow(up ? c / f : f / c, 2))
            let d = shelf(v("low", 0), v("lowfreq", 120), false) + bell(v("mid", 0), v("freq", 1000), v("q", 1)) + shelf(v("high", 0), v("highfreq", 8000), true)
            const lc = v("lowcut", 20), hc = v("highcut", 20000)
            if (lc > 21) d += svf(2, lc, 0.707, f, false)
            if (hc < 19500) d += svf(0, hc, 0.707, f, false)
            return d
        }
        const modes = { lp: 0, bp: 1, hp: 2, notch: 3, "0": 0, "1": 1, "2": 2, "3": 3 }
        const q = r => 0.6 + Math.pow(r, 2) * 12
        const f1 = v("freq1", 800), f2 = v("freq2", 2400)
        const a = svf(modes[String(vals.shape1)] ?? 0, f1, q(v("res1", 0.3)), f, vals.pole1 === true), b = svf(modes[String(vals.shape2)] ?? 0, f2, q(v("res2", 0.3)), f, vals.pole2 === true)
        return vals.par === true ? 20 * Math.log10((Math.pow(10, a / 20) + Math.pow(10, b / 20)) / 2) : a + b
    }
    readonly property bool curve: kind === "eq" || kind === "dualfilter"
    readonly property var points: {
        const out = [], h = height
        if (curve) {
            const top = kind === "eq" ? 18 : 20, span = kind === "eq" ? 36 : 56
            for (let i = 0; i <= 90; ++i) { const f = lo * Math.pow(hi / lo, i / 90); out.push(Qt.point(fx(f), 4 + (h - 8) * Math.max(0, Math.min(1, (top - level(f)) / span)))) }
        } else if (kind === "carve") {
            const a = v("attack", 0.005), hd = v("hold", 0), d = v("decay", 0.3), t = Math.max(0.05, a + hd + d), x = s => 5 + (width - 10) * s / t
            out.push(Qt.point(x(0), h - 5))
            out.push(Qt.point(x(a), 6))
            out.push(Qt.point(x(a + hd), 6))
            for (let i = 1; i <= 24; ++i) out.push(Qt.point(x(a + hd + d * i / 24), h - 5 - (h - 11) * Math.exp(-4.5 * i / 24)))
        }
        return out
    }
    Repeater { // 100, 1k, 10k
        model: root.curve ? [100, 1000, 10000] : []
        Rectangle { required property real modelData; x: root.fx(modelData); y: 4; width: 1; height: root.height - 8; color: Theme.displayLine }
    }
    Shape {
        visible: root.points.length > 0
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        ShapePath { strokeColor: Theme.ringOn; strokeWidth: 1.8; fillColor: "transparent"; joinStyle: ShapePath.RoundJoin; PathPolyline { path: root.points } }
    }
    Flow { // Euclid: one cell a step, filled where it plays
        visible: root.kind === "euclid"
        readonly property int n: Math.max(1, Math.min(32, Math.round(root.v("steps", 8))))
        readonly property int k: Math.max(0, Math.min(n, Math.round(root.v("pulses", 3))))
        readonly property real cw: Math.min(16, (root.width - 14) / Math.min(16, n) - 2)
        x: (root.width - Math.min(n, 16) * (cw + 2)) / 2; y: n > 16 ? 7 : 15; width: Math.min(n, 16) * (cw + 2) + 1; spacing: 2
        Repeater {
            model: root.kind === "euclid" ? parent.n : 0
            Rectangle {
                required property int index
                readonly property int j: (((index + Math.round(root.v("rotate", 0))) % parent.n) + parent.n) % parent.n
                width: parent.cw; height: 13; radius: 1.5
                color: (j * parent.k) % parent.n < parent.k ? Theme.cellOn : Theme.cell
                border.width: root.playing === index ? 2 : 1; border.color: root.playing === index ? Theme.accent : Theme.cellLine
            }
        }
    }
}
