import QtQuick

// A small picture of a rack: its panels with their big knobs and a few cables. `rack` = {w, h, boxes: [{x, y, w, h, dark, knobs}], cables: [[x1, y1, x2, y2, colour]]}.
Canvas {
    id: root
    property var rack: ({ w: 1, h: 1, boxes: [], cables: [] })
    onRackChanged: requestPaint()
    Connections { target: Theme; function onLightChanged() { root.requestPaint() } }
    onPaint: {
        const g = getContext("2d"); g.reset()
        const pad = 6, k = Math.min((width - 2 * pad) / Math.max(1, rack.w), (height - 2 * pad) / Math.max(1, rack.h))
        g.translate((width - rack.w * k) / 2, (height - rack.h * k) / 2)
        for (const b of rack.boxes) {
            const x = b.x * k, y = b.y * k, w = Math.max(3, b.w * k - 0.8), h = b.h * k, dark = b.dark || !Theme.light
            g.fillStyle = b.dark ? "#0d0d0f" : Theme.light ? "#ffffff" : "#26262b"; g.fillRect(x, y, w, h)
            g.strokeStyle = Theme.light ? "#c9c9cf" : "#45454d"; g.lineWidth = 0.6; g.strokeRect(x, y, w, h)
            // knobs in rows, the main one lit
            const r = Math.max(0.9, h * 0.035), step = r * 3.1, cols = Math.max(1, Math.floor((w - r) / step))
            for (let i = 0; i < b.knobs; ++i) {
                const cx = x + (w - (cols - 1) * step) / 2 + (i % cols) * step, cy = y + h * 0.22 + Math.floor(i / cols) * step
                if (cy > y + h * 0.66) break
                g.fillStyle = i === 0 && b.hero ? "#ff5a1f" : dark ? "#d8d8dc" : "#1b1b1e"
                g.beginPath(); g.arc(cx, cy, i === 0 && b.hero ? r * 1.7 : r, 0, 7); g.fill()
            }
            g.fillStyle = dark ? "#3c3c44" : "#e4e4e0"; g.fillRect(x + w * 0.08, y + h * 0.78, w * 0.84, h * 0.13)
        }
        g.lineWidth = 0.9; g.globalAlpha = 0.85
        for (const c of rack.cables) {
            const sag = Math.min(16, Math.abs(c[2] - c[0]) * k * 0.25 + 4)
            g.strokeStyle = c[4]; g.beginPath(); g.moveTo(c[0] * k, c[1] * k)
            g.bezierCurveTo(c[0] * k, c[1] * k + sag, c[2] * k, c[3] * k + sag, c[2] * k, c[3] * k); g.stroke()
        }
    }
}
