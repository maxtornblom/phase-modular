import QtQuick
import QtQuick.Shapes

// What a module does to the sound, drawn from its knobs: an envelope, a compressor's curve, the dips of a duck. A sketch, not a measurement.
// It is drawn again only when a knob it shows is turned; while the module works a light dot runs along it.
Item {
    id: root
    objectName: "shape"
    property int drawn: 0                // how often (for the tests)
    property string kind                 // the module's type
    property var vals: ({})
    property var params: []              // the module's knobs: their ranges, and what a knob starts at
    property string caption              // a few words in the corner
    property real bpm: 128               // (duck: its dips are counted in beats)
    property var engine: null
    property string module

    readonly property var shows: ({ adsr: ["attack", "decay", "sustain", "release", "depth", "long"], compressor: ["threshold", "ratio", "knee", "makeup", "cmix"], duck: ["depth", "release", "every", "shape"] })[kind] || []
    readonly property string key: shows.map(id => raw(id)).join("|") + "|" + (kind === "duck" ? bpm : 0) + "|" + Math.round(width) + "|" + Math.round(height)
    onKeyChanged: redraw()
    Component.onCompleted: redraw()

    function spec(id) { for (const p of params) if (p.id === id) return p; return null }
    function raw(id) { const x = vals[id]; if (x !== undefined) return x; const p = spec(id); return p ? p.def : 0 }
    function v(id) { return Number(raw(id)) }
    /** Where the knob stands, 0 to 1. */
    function n(id) {
        const p = spec(id), x = v(id)
        if (!p) return 0
        return Math.max(0, Math.min(1, p.curve === "exp" ? Math.log(x / p.min) / Math.log(p.max / p.min) : (x - p.min) / (p.max - p.min)))
    }
    property var lines: []               // polylines
    property var area: []                // the surface under one of them
    property real marker: -1             // an upright line: where a compressor begins
    readonly property real pad: 7
    readonly property real floor: height - (caption !== "" ? 19 : pad)
    readonly property real span: width - 2 * pad
    /** A line that stands on the floor, f(0..1) = 0..1. */
    function hill(f, count) {
        const out = []
        for (let i = 0; i <= count; ++i) out.push(Qt.point(pad + span * i / count, floor - (floor - pad) * Math.max(0, Math.min(1, f(i / count)))))
        area = [Qt.point(pad, floor)].concat(out, [Qt.point(pad + span, floor), Qt.point(pad, floor)])
        return [out]
    }
    function redraw() {
        if (width < 20 || height < 20 || !shows.length) return
        area = []; marker = -1; ++drawn
        switch (kind) {
        case "adsr": {
            const a = 0.02 + 0.26 * n("attack"), d = 0.26 * n("decay") + 0.01, r = 0.02 + 0.26 * n("release"), s = v("sustain"), hold = 0.16
            const t = a + d + hold + r, whole = Math.max(0.6, t)
            parts = [a / whole, (a + d) / whole, (a + d + hold) / whole]
            lines = hill(u => { const x = u * whole; return v("depth") * (x < a ? x / a : x < a + d ? s + (1 - s) * Math.exp(-4.6 * (x - a) / d) : x < a + d + hold ? s : s * Math.exp(-4.6 * (x - a - d - hold) / r)) }, 110)
            break
        }
        case "compressor": {
            const th = v("threshold"), knee = Math.max(0.01, v("knee")), s = 1 / v("ratio") - 1, mix = v("cmix")
            lines = hill(u => { const x = -60 + 60 * u, o = x - th, gr = o <= 0 ? 0 : o < knee ? s * o * o / (2 * knee) : s * (o - knee / 2)
                return (x + 20 * Math.log10(1 - mix + mix * Math.pow(10, (gr + v("makeup")) / 20)) + 60) / 66 }, 60)
            marker = pad + span * (th + 60) / 60
            break
        }
        case "duck": {
            const each = v("every"), tau = v("release") / (2.5 + 2.5 * (1 - v("shape"))), sec = 60 / Math.max(30, bpm)
            lines = hill(u => 1 - v("depth") * Math.exp(-((u * 3.999) % each) * sec / tau), 128)
            break
        }
        }
    }
    PanelPlate { anchors.fill: parent }
    Repeater { // the beats
        model: root.kind === "duck" ? 3 : 0
        Rectangle { required property int index; x: root.pad + root.span * (index + 1) / 4; y: 4; width: 1; height: root.floor - 4; color: Skin.cell }
    }
    Rectangle { visible: root.marker >= 0; x: root.marker; y: 4; width: 1; height: root.floor - 4; color: Skin.cellLine }
    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        ShapePath { strokeColor: "transparent"; strokeWidth: -1; fillColor: Qt.alpha(Skin.led, 0.12); PathPolyline { path: root.area } }
        ShapePath { strokeColor: Skin.led; strokeWidth: 2; fillColor: "transparent"; joinStyle: ShapePath.RoundJoin; capStyle: ShapePath.FlatCap; PathMultiline { paths: root.lines } }
    }
    // ---- the dot ----
    property var parts: []               // (adsr) where the attack, the decay and the hold end, 0 to 1
    property real spot: -1               // where the dot is, 0 to 1; -1 = nowhere
    property real last: 0
    property int same: 0
    property int dip: 0                  // (duck) which of the dips in sight is going on
    /** The first point of the line between two places where it has come to this height. */
    function reach(height, from, to, up) {
        const p = lines[0] || [], n = p.length - 1
        for (let i = Math.ceil(from * n); i <= to * n; ++i) { const h = (floor - p[i].y) / (floor - pad); if (up ? h >= height : h <= height) return i / n }
        return to
    }
    function follow() {
        const now = engine ? engine.moduleNow(module, kind === "compressor" ? 6 : 1) : 0, was = last
        last = now
        same = now === was && !(engine && engine.playing) ? same + 1 : 0
        if (!lines.length) return
        if (same > 20) { spot = -1; return }   // stopped, and nothing moves any more (without a sound device the engine stands still where it was)
        if (kind === "compressor") {
            const h = (20 * Math.log10(Math.max(1e-6, now)) + 60) / 66
            spot = h <= 0.02 ? -1 : reach(Math.min(1, h), 0, 1, true)
        } else if (kind === "adsr") {
            const top = v("sustain") * v("depth")
            if (now < 0.004) spot = -1
            else if (now > was + 0.0005) spot = reach(now, 0, parts[0], true)
            else if (Math.abs(now - top) < 0.012) spot = spot < parts[1] ? parts[1] : Math.min(parts[2], spot + 0.004)
            else spot = now > top ? reach(now, parts[0], parts[1], false) : reach(now, parts[2], 1, false)
        } else {
            const each = v("every"), tau = v("release") / (2.5 + 2.5 * (1 - v("shape"))), most = v("depth")
            if (now > was + 0.1) dip = (dip + 1) % Math.max(1, Math.round(4 / each))
            if (now < 0.002 && !(engine && engine.playing)) spot = -1
            else if (now >= 0.002 && most > 0) spot = Math.min(0.999, (dip * each + Math.min(each * 0.98, tau * Math.log(Math.max(1, most / now)) * bpm / 60)) / 4)
        }
    }
    Timer { interval: 16; repeat: true; running: Prefs.showMeters && root.visible && !!root.engine && (root.engine.playing || root.spot >= 0); onTriggered: root.follow() }
    Rectangle {
        objectName: "shape-dot"
        readonly property var at: { const p = root.lines[0] || [], i = Math.round(root.spot * (p.length - 1)); return root.spot >= 0 && p[i] ? p[i] : null }
        visible: at !== null && Prefs.showMeters
        width: 9; height: 9; radius: 4.5; color: Skin.lit
        x: at ? at.x - 4.5 : 0; y: at ? at.y - 4.5 : 0
    }
    RackText {
        visible: text !== ""
        x: root.width - width - 9; y: root.height - height - 3
        text: root.caption; color: Skin.led; font.pixelSize: 11; font.weight: Font.DemiBold
    }
}
