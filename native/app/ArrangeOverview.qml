import QtQuick

// The whole song in one strip: every clip, the sections, and a frame around what the timeline below shows. Click or drag to go there.
Rectangle {
    id: root
    property var tracks: []
    property var lanes: ({})
    property var markers: []
    property real bars: 32          // what the strip is wide
    property real viewFrom: 0       // bars in view
    property real viewTo: 8
    property real playPos: -1
    signal goTo(real bar)           // the bar to put in the middle
    signal zoomRequested(real factor)

    radius: 8
    color: Theme.panel
    clip: true
    readonly property real scaleX: (width - 8) / Math.max(1, bars)

    Canvas {
        id: pic
        x: 4; width: root.width - 8; height: root.height
        property var src: [root.lanes, root.tracks, root.markers, root.bars, Theme.light]
        onSrcChanged: requestPaint()
        onPaint: {
            const ctx = getContext("2d"), s = root.scaleX, n = Math.max(1, root.tracks.length)
            ctx.reset()
            for (const m of root.markers) {
                if (m.color) { const c = Qt.color(m.color); ctx.fillStyle = Qt.rgba(c.r, c.g, c.b, 0.22); ctx.fillRect(m.start * s, 0, m.len * s, height) }
                if (m.start > 0) { ctx.fillStyle = Theme.selected; ctx.fillRect(Math.round(m.start * s), 0, 1, height) }
            }
            const row = (height - 6) / n, h = Math.max(1, Math.min(4, row - (row > 2.5 ? 1 : 0)))
            for (let i = 0; i < root.tracks.length; ++i) {
                ctx.fillStyle = Theme.light ? Qt.darker(root.tracks[i].color, 1.25) : root.tracks[i].color
                ctx.globalAlpha = root.tracks[i].off ? 0.3 : 0.85
                for (const c of (root.lanes[root.tracks[i].id] || [])) { const a = Math.round(c.start * s); ctx.fillRect(a, 3 + Math.round(i * row), Math.max(1, Math.round((c.start + c.len) * s) - 1 - a), Math.max(1, Math.round(h))) }
            }
        }
    }
    Rectangle { // what is in view
        x: 4 + Math.max(0, root.viewFrom) * root.scaleX; width: Math.max(8, (Math.min(root.bars, root.viewTo) - Math.max(0, root.viewFrom)) * root.scaleX)
        height: root.height; radius: 6
        color: Qt.rgba(Theme.text.r, Theme.text.g, Theme.text.b, ma.containsMouse || ma.pressed ? 0.12 : 0.07); border.width: 1; border.color: Theme.faint
    }
    Rectangle { visible: root.playPos >= 0; x: 4 + root.playPos * root.scaleX; width: 2; height: root.height; color: Theme.accent }
    MouseArea {
        id: ma
        anchors.fill: parent; hoverEnabled: true
        cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
        property real grab: 0
        function barAt(x) { return (x - 4) / root.scaleX }
        onPressed: (m) => { // on the frame: hold it where it was taken; beside it: go there
            const b = barAt(m.x), mid = (root.viewFrom + root.viewTo) / 2
            grab = b >= root.viewFrom && b <= root.viewTo ? b - mid : 0
            if (!grab) root.goTo(b)
        }
        onPositionChanged: (m) => { if (pressed) root.goTo(barAt(m.x) - grab) }
        onWheel: (w) => root.zoomRequested(w.angleDelta.y > 0 ? 1.15 : 1 / 1.15)
    }
    Tip { text: "The whole song: drag to move the view, wheel to zoom"; shown: ma.containsMouse && !ma.pressed }
}
