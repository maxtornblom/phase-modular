import QtQuick

// A filter's response drawn from its knobs: the 12 dB/oct curve of the lowpass or highpass (Web Audio biquad, Q in dB),
// on a log frequency axis from 20 Hz to 20 kHz. Purely a picture; the knobs below change it.
Item {
    id: root
    property string mode: "lowpass"     // lowpass | highpass
    property real cutoff: 1000
    property real res: 1                // Q in dB, as the biquad takes it
    property color color: Theme.ringOn
    onColorChanged: cv.requestPaint()
    height: 36
    onCutoffChanged: cv.requestPaint()
    onResChanged: cv.requestPaint()
    Rectangle { anchors.fill: parent; radius: 3; color: Theme.display; border.width: 1; border.color: Theme.displayLine }
    Canvas {
        id: cv
        anchors.fill: parent; anchors.margins: 2
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            const w = width, h = height, q = Math.pow(10, root.res / 20)
            const lo = Math.log(20), hi = Math.log(20000), top = 18, bottom = -30   // dB shown at the top and bottom edge
            const yOf = (db) => (top - Math.max(bottom, Math.min(top, db))) / (top - bottom) * h
            ctx.strokeStyle = Theme.displayLine; ctx.lineWidth = 1
            for (const f of [100, 1000, 10000]) { const x = (Math.log(f) - lo) / (hi - lo) * w; ctx.beginPath(); ctx.moveTo(x, 0); ctx.lineTo(x, h); ctx.stroke() }
            ctx.beginPath()
            for (let i = 0; i <= 64; ++i) {
                const x = i / 64 * w, f = Math.exp(lo + i / 64 * (hi - lo)), r = f / Math.max(1, root.cutoff)
                const den = Math.sqrt((1 - r * r) * (1 - r * r) + (r / q) * (r / q))
                const mag = (root.mode === "highpass" ? r * r : 1) / Math.max(1e-6, den)
                const y = yOf(20 * Math.log10(mag))
                if (i === 0) ctx.moveTo(x, y); else ctx.lineTo(x, y)
            }
            ctx.strokeStyle = root.color; ctx.lineWidth = 1.6; ctx.stroke()
            ctx.lineTo(w, h); ctx.lineTo(0, h); ctx.closePath()
            ctx.fillStyle = Qt.rgba(root.color.r, root.color.g, root.color.b, 0.07); ctx.fill()
        }
    }
    RackText {
        x: 6; y: 3
        text: (root.mode === "highpass" ? "HP " : "LP ") + (root.cutoff >= 1000 ? (root.cutoff / 1000).toFixed(1) + "k" : Math.round(root.cutoff)) + "  Q " + root.res.toFixed(1)
        color: root.color; font.pixelSize: 9; font.weight: Font.Bold; font.letterSpacing: 0.5
    }
}
