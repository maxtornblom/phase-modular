import QtQuick

// The place in the bar as the two waves of the mark: they fill while the bar plays, a dot rides on the front.
Canvas {
    id: root
    property int step: -1                 // 0..15 while playing, -1 at rest
    property real amp: height / 2 - 4
    readonly property bool light: Theme.light
    onStepChanged: requestPaint()
    onLightChanged: requestPaint()
    onWidthChanged: requestPaint()
    onPaint: {
        const c = getContext("2d"), w = width - 8, mid = height / 2
        const y = (x, sign) => mid - sign * amp * Math.sin(x / w * Math.PI * 4)
        const line = (to, sign, col, thick) => { c.strokeStyle = col; c.lineWidth = thick; c.beginPath(); for (let x = 0; x <= to; x += 2) c.lineTo(4 + x, y(x, sign)); c.stroke() }
        c.reset(); c.lineCap = "round"; c.lineJoin = "round"
        line(w, -1, light ? "#D3D4DA" : "#303137", 1.8); line(w, 1, light ? "#F6C4B0" : "#4A2A1E", 1.8)
        if (step < 0) return
        const to = w * (step + 0.5) / 16
        line(to, -1, light ? "#6C6E76" : "#8A8B91", 1.8); line(to, 1, "#FF5A1F", 2.4)
        c.fillStyle = light ? "#141519" : "#FFFFFF"; c.beginPath(); c.arc(4 + to, y(to, 1), 3.6, 0, 2 * Math.PI); c.fill()
    }
}
