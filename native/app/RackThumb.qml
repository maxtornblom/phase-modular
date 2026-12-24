import QtQuick

// A small picture of a rack: front panels between rails with their knobs, output fields and a few cables.
// `rack` = {w, h, boxes: [{x, y, w, h, dark, knobs, hero}], cables: [[x1, y1, x2, y2, colour]]}, as the logic lays it out.
Canvas {
    id: root
    property var rack: ({ w: 1, h: 1, boxes: [], cables: [] })
    onRackChanged: requestPaint()
    Connections { target: Theme; function onFogChanged() { root.requestPaint() } }
    onPaint: {
        const g = getContext("2d"); g.reset()
        const pad = 6, k = Math.min((width - 2 * pad) / Math.max(1, rack.w), (height - 2 * pad) / Math.max(1, rack.h))
        g.translate((width - rack.w * k) / 2, (height - rack.h * k) / 2)
        // the logic does not say what a box is: the finish follows its shape, so the same module always gets the same one
        const F = Skin.finishes, tone = [F.drums, F.seq, F.source, F.filter, F.mod, F.fx, F.mix]
        for (const b of rack.boxes) {
            const x = b.x * k, y = b.y * k, w = Math.max(3, b.w * k - 0.6), h = b.h * k, f = tone[(Math.round(b.w) + b.knobs * 3) % tone.length]
            g.fillStyle = f.panel; g.fillRect(x, y, w, h)
            g.fillStyle = f.field; g.fillRect(x + w * 0.45, y + h * 0.8, w * 0.45, h * 0.14)
            const r = Math.max(0.9, h * 0.035), step = r * 3.1, cols = Math.max(1, Math.floor((w - r) / step))
            g.fillStyle = f.knob
            for (let i = 0; i < b.knobs; ++i) {
                const cx = x + (w - (cols - 1) * step) / 2 + (i % cols) * step, cy = y + h * 0.2 + Math.floor(i / cols) * step
                if (cy > y + h * 0.72) break
                g.beginPath(); g.arc(cx, cy, i === 0 && b.hero ? r * 1.7 : r, 0, 7); g.fill()
            }
        }
        g.lineWidth = 1.2
        for (const c of rack.cables) {
            const y1 = c[1] * k, y2 = c[3] * k, sag = Math.min(14, Math.abs(c[2] - c[0]) * k * 0.2 + 3)
            g.strokeStyle = c[4]; g.beginPath(); g.moveTo(c[0] * k, y1)
            g.bezierCurveTo(c[0] * k, y1 + sag, c[2] * k, y2 + sag, c[2] * k, y2); g.stroke()
        }
    }
}
