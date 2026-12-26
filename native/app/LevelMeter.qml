import QtQuick

// A stereo level meter: green up to -12 dB, yellow up to -3, red above, with a line that stays at the loudest moment for a while.
// Set `l` and `r` (linear peaks), or call feed() once per frame and it falls back by itself. The dB scale is shared with the Fader.
Item {
    id: root
    property real l: 0
    property real r: 0
    property bool horizontal: false
    property bool showHold: true
    property real topDb: 0              // the loudest the meter shows
    property color back: Theme.ringOff
    property real holdL: 0
    property real holdR: 0
    property real holdLAt: 0
    property real holdRAt: 0

    readonly property real floorDb: -60
    implicitWidth: horizontal ? 120 : 11
    implicitHeight: horizontal ? 11 : 120

    // more room for the loud part, where the mixing happens
    readonly property var bend: [[-60, 0], [-36, 0.166], [-24, 0.328], [-12, 0.592], [0, 1]]
    function raw(db) {
        if (db >= -12) return 1 + db * 0.034
        for (let i = 3; i > 0; i--) { const a = bend[i - 1], b = bend[i]; if (db >= a[0]) return a[1] + (db - a[0]) * (b[1] - a[1]) / (b[0] - a[0]) }
        return 0
    }
    function posOf(db) { return Math.max(0, Math.min(1, raw(db) / raw(topDb))) }
    function dbAt(pos) {
        const y = pos * raw(topDb)
        if (y >= 0.592) return (y - 1) / 0.034
        for (let i = 3; i > 0; i--) { const a = bend[i - 1], b = bend[i]; if (y >= a[1]) return a[0] + (y - a[1]) * (b[0] - a[0]) / (b[1] - a[1]) }
        return floorDb
    }
    function pos(gain) { return gain <= 0.001 ? 0 : posOf(20 * Math.log(gain) / Math.LN10) }
    readonly property bool still: l === 0 && r === 0 && holdL === 0 && holdR === 0

    /** The peaks of this frame, and the time in ms. */
    function feed(pl, pr, now) {
        const fall = (was, p) => { const v = Math.max(p, was * 0.9); return v < 0.001 ? 0 : v }
        l = fall(l, pl); r = fall(r, pr)
        if (l >= holdL) { holdL = l; holdLAt = now } else if (now - holdLAt > 1500) holdL = fall(holdL, l)
        if (r >= holdR) { holdR = r; holdRAt = now } else if (now - holdRAt > 1500) holdR = fall(holdR, r)
    }

    function clear() { l = r = holdL = holdR = 0 }

    component Zone: Rectangle { // a stretch of the bar between two places of the scale
        property real from
        property real to
        readonly property real len: root.horizontal ? parent.width : parent.height
        readonly property real a: Math.round(from * len)
        readonly property real b: Math.max(a, Math.round(to * len))
        visible: b > a
        x: root.horizontal ? a : 0; y: root.horizontal ? 0 : len - b
        width: root.horizontal ? b - a : parent.width; height: root.horizontal ? parent.height : b - a
    }
    component Bar: Rectangle {
        id: bar
        property real level
        property real hold
        readonly property real v: root.pos(level)
        readonly property real h: root.pos(hold)
        width: root.horizontal ? root.width : (root.width - 1) / 2; height: root.horizontal ? (root.height - 1) / 2 : root.height
        color: root.back
        Zone { from: 0; to: Math.min(bar.v, root.posOf(-12)); color: Theme.light ? "#23A860" : "#3CCB7A" }
        Zone { from: root.posOf(-12); to: Math.min(bar.v, root.posOf(-3)); color: Theme.light ? "#E3A008" : "#F5C542" }
        Zone { from: root.posOf(-3); to: bar.v; color: "#FF3B30" }
        Rectangle {
            visible: root.showHold && bar.h > 0
            x: root.horizontal ? Math.round(bar.h * (bar.width - 2)) : 0; y: root.horizontal ? 0 : Math.round((1 - bar.h) * (bar.height - 2))
            width: root.horizontal ? 2 : bar.width; height: root.horizontal ? bar.height : 2
            color: bar.hold >= 0.708 ? "#FF3B30" : Theme.text
        }
    }
    Bar { level: root.l; hold: root.holdL }
    Bar { level: root.r; hold: root.holdR; x: root.horizontal ? 0 : root.width - width; y: root.horizontal ? root.height - height : 0 }
}
