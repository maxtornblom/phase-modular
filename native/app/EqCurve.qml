import QtQuick

// The curve of a channel's low cut and three-band EQ, as the engine filters it (native/core/src/modules/Strip.h).
// `interactive`: drag its points, wheel over one of them, double-click = neutral.
Item {
    id: root
    property real lowcut: 20
    property real low: 0
    property real mid: 0
    property real midfreq: 1000
    property real high: 0
    property color color: Theme.accent
    property bool interactive: false
    signal moved(string key, real value)
    readonly property string holding: area.pressed ? area.held : ""   // the point in the hand
    readonly property string autoKey: interactive ? area.over : ""     // see MixerLanes

    readonly property bool flat: lowcut <= 20 && low === 0 && mid === 0 && high === 0
    readonly property real range: interactive ? 15 : 14        // dB above and below the middle
    readonly property int foot: interactive ? 14 : 0           // the room of the low cut's handle
    readonly property real plotH: height - foot
    function xOf(hz) { return Math.log(hz / 20) / Math.LN10 / 3 * width }
    function hzAt(x) { return 20 * Math.pow(10, Math.max(0, Math.min(1, x / width)) * 3) }
    function yOf(db) { return plotH / 2 - db / range * (plotH / 2 - 2) }
    function dbAt(y) { return (plotH / 2 - y) / (plotH / 2 - 2) * range }

    // ---- the response: the magnitude of each filter ----
    readonly property real sr: 48000
    function mag(c, hz) { // c: b0 b1 b2 a0 a1 a2
        const w = 2 * Math.PI * hz / sr, c1 = Math.cos(w), s1 = Math.sin(w), c2 = Math.cos(2 * w), s2 = Math.sin(2 * w)
        const nr = c[0] + c[1] * c1 + c[2] * c2, ni = c[1] * s1 + c[2] * s2, dr = c[3] + c[4] * c1 + c[5] * c2, di = c[4] * s1 + c[5] * s2
        return 10 * Math.log(Math.max(1e-9, (nr * nr + ni * ni) / (dr * dr + di * di))) / Math.LN10
    }
    function shelf(hz, db, up) {
        const A = Math.pow(10, db / 40), w = 2 * Math.PI * hz / sr, cw = Math.cos(w), q = 2 * Math.sqrt(A) * Math.sin(w) * Math.SQRT2 / 2, k = up ? -1 : 1
        return [A * ((A + 1) - k * (A - 1) * cw + q), k * 2 * A * ((A - 1) - k * (A + 1) * cw), A * ((A + 1) - k * (A - 1) * cw - q),
                (A + 1) + k * (A - 1) * cw + q, -k * 2 * ((A - 1) + k * (A + 1) * cw), (A + 1) + k * (A - 1) * cw - q]
    }
    function bell(hz, db) { const A = Math.pow(10, db / 40), w = 2 * Math.PI * hz / sr, cw = Math.cos(w), al = Math.sin(w) / 1.8; return [1 + al * A, -2 * cw, 1 - al * A, 1 + al / A, -2 * cw, 1 - al / A] }
    function highpass(hz) { const w = 2 * Math.PI * hz / sr, cw = Math.cos(w), al = Math.sin(w) * Math.SQRT2 / 2; return [(1 + cw) / 2, -(1 + cw), (1 + cw) / 2, 1 + al, -2 * cw, 1 - al] }
    function filters() {
        const f = []
        if (lowcut > 20) f.push(highpass(lowcut))
        if (low !== 0) f.push(shelf(140, low, false))
        if (mid !== 0) f.push(bell(midfreq, mid))
        if (high !== 0) f.push(shelf(6500, high, true))
        return f
    }
    function response(f, hz) { let db = 0; for (const c of f) db += mag(c, hz); return db }

    readonly property var watched: [lowcut, low, mid, midfreq, high, color, Theme.light, width, height]
    onWatchedChanged: plot.requestPaint()
    Canvas {
        id: plot
        anchors.fill: parent
        onPaint: {
            const g = getContext("2d"), w = width, h = root.plotH, mid = Math.round(root.yOf(0)) + 0.5
            g.reset()
            g.lineWidth = 1; g.strokeStyle = Theme.line
            g.beginPath()
            if (root.interactive) {
                for (const hz of [100, 1000, 10000]) { const x = Math.round(root.xOf(hz)) + 0.5; g.moveTo(x, 0); g.lineTo(x, h) }
                for (const db of [-12, -6, 6, 12]) { const y = Math.round(root.yOf(db)) + 0.5; g.moveTo(0, y); g.lineTo(w, y) }
            }
            g.stroke()
            g.strokeStyle = Theme.ringOff; g.beginPath(); g.moveTo(0, mid); g.lineTo(w, mid); g.stroke()
            if (root.flat) { if (root.interactive) { g.strokeStyle = Theme.dim; g.lineWidth = 1.5; g.beginPath(); g.moveTo(0, mid); g.lineTo(w, mid); g.stroke() } return }
            const f = root.filters(), pts = []
            for (let x = 0; x <= w; x += 2) pts.push([x, Math.max(-2, Math.min(h + 2, root.yOf(root.response(f, root.hzAt(x)))))])
            g.save(); g.beginPath(); g.rect(0, 0, w, h); g.clip()
            g.beginPath(); g.moveTo(0, mid)
            for (const p of pts) g.lineTo(p[0], p[1])
            g.lineTo(w, mid); g.closePath()
            g.fillStyle = Qt.rgba(root.color.r, root.color.g, root.color.b, Theme.light ? 0.25 : 0.2); g.fill()
            g.beginPath()
            pts.forEach((p, i) => i ? g.lineTo(p[0], p[1]) : g.moveTo(p[0], p[1]))
            g.strokeStyle = Theme.light ? Qt.darker(root.color, 1.25) : root.color; g.lineWidth = root.interactive ? 2 : 1.5; g.lineJoin = "round"; g.stroke()
            g.restore()
        }
    }

    // ---- the points ----
    readonly property var points: ["low", "mid", "high", "lowcut"]
    function px(k) { return k === "low" ? xOf(Math.max(60, 0)) : k === "mid" ? xOf(midfreq) : k === "high" ? xOf(11000) : Math.max(5, xOf(lowcut)) }
    function py(k) { return k === "lowcut" ? height - 6 : Math.max(5, Math.min(plotH - 5, yOf(root[k]))) }
    function hzText(hz) { return hz >= 1000 ? (hz / 1000).toFixed(hz >= 9950 ? 0 : 1) + "k" : String(Math.round(hz)) }
    function dbText(db) { return (db > 0 ? "+" : "") + db.toFixed(1) }
    function say(k) { return k === "lowcut" ? (lowcut <= 20 ? "Low cut off" : "Low cut " + hzText(lowcut) + " Hz") : k === "mid" ? hzText(midfreq) + " Hz  " + dbText(mid) + " dB" : (k === "low" ? "Low " : "High ") + dbText(root[k]) + " dB" }
    readonly property string hot: area.pressed ? area.held : area.over

    Rectangle { // how far the low cut reaches
        visible: root.interactive && root.lowcut > 20
        x: Math.round(root.px("lowcut")); y: 0; width: 1; height: root.height - 10; color: Theme.dim; opacity: 0.6
    }
    Repeater {
        model: root.interactive ? root.points : []
        Rectangle {
            required property string modelData
            objectName: "eq-" + modelData
            readonly property bool lit: root.hot === modelData
            readonly property bool set: modelData === "lowcut" ? root.lowcut > 20 : root[modelData] !== 0
            width: lit ? 13 : 11; height: width; radius: modelData === "lowcut" ? 3 : width / 2
            x: Math.round(root.px(modelData) - width / 2); y: Math.round(root.py(modelData) - height / 2)
            color: lit ? Theme.accent : set ? Theme.text : Theme.screen
            border.width: 2; border.color: lit ? Theme.accent : set ? Theme.text : Theme.dim
        }
    }
    Text { // what is being turned
        visible: root.hot !== ""
        x: 6; y: 3; text: root.hot !== "" ? root.say(root.hot) : ""; color: Theme.text; font.pixelSize: 11; font.weight: Font.DemiBold; font.features: ({ "tnum": 1 })
    }
    MouseArea {
        id: area
        enabled: root.interactive; visible: root.interactive
        anchors.fill: parent; hoverEnabled: true; preventStealing: true
        cursorShape: over !== "" ? Qt.PointingHandCursor : Qt.ArrowCursor
        property string held: ""
        property string over: ""
        property real lastX
        property real lastY
        property real ax    // where the drag has got to
        property real ay
        function near(x, y) {
            let best = "", d = 16
            for (const k of root.points) { const e = Math.hypot(root.px(k) - x, root.py(k) - y); if (e < d) { d = e; best = k } }
            return best
        }
        function put(k, v) { if (v !== root[k]) root.moved(k, v) }
        function gain(db) { const v = Math.max(-12, Math.min(12, Math.round(db * 10) / 10)); return Math.abs(v) < 0.25 ? 0 : v }
        function hz(x, lo, hi) { return Math.max(lo, Math.min(hi, Math.round(root.hzAt(x)))) }
        onExited: over = ""
        onPressed: (m) => { held = near(m.x, m.y); lastX = m.x; lastY = m.y; if (held !== "") { ax = root.px(held); ay = held === "lowcut" ? 0 : root.yOf(root[held]) } }
        onReleased: held = ""
        onCanceled: held = ""
        onPositionChanged: (m) => {
            over = near(m.x, m.y)
            if (!pressed || held === "") return
            const f = (m.modifiers & Qt.ShiftModifier) ? 0.2 : 1
            ax = Math.max(0, Math.min(root.width, ax + (m.x - lastX) * f)); ay = Math.max(root.yOf(12), Math.min(root.yOf(-12), ay + (m.y - lastY) * f))
            lastX = m.x; lastY = m.y
            if (held === "lowcut") put("lowcut", ax <= 6 ? 20 : hz(ax, 20, 500))
            else {
                put(held, gain(root.dbAt(ay)))
                if (held === "mid") put("midfreq", hz(ax, 100, 8000))
            }
        }
        onDoubleClicked: (m) => {
            const k = near(m.x, m.y)
            if (k === "") return
            held = ""
            put(k, k === "lowcut" ? 20 : 0)
            if (k === "mid") put("midfreq", 1000)
        }
        onWheel: (w) => {
            const k = near(w.x, w.y), s = Math.sign(w.angleDelta.y || w.angleDelta.x), fine = (w.modifiers & Qt.ShiftModifier) !== 0
            if (k === "") { w.accepted = false; return }
            if (k === "lowcut") put("lowcut", Math.max(20, Math.min(500, Math.round(root.lowcut * Math.pow(fine ? 1.03 : 1.12, s)))))
            else put(k, Math.max(-12, Math.min(12, Math.round((root[k] + s * (fine ? 0.1 : 0.5)) * 10) / 10)))
        }
    }
}
