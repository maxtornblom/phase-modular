import QtQuick

// Melodic steps as a row of little faders: the handle height is the pitch, the button under it is the gate (lit = plays,
// brighter = more likely, wider = longer note, outlined = accent, rounded corner = slide). Click a step to toggle it.
// Lines of more than two bars show two at a time: the ones playing, or the ones picked with the marks at the top.
Item {
    id: root
    property var pattern: ({})  // {kind: "notes", length, steps: [{w, deg, oct, len, acc, slide}]}
    property color color: Theme.accent
    property int playing: -1
    signal toggled(int step)

    readonly property var steps: pattern.steps ? pattern.steps : []
    readonly property int total: steps.length
    readonly property int pages: Math.max(1, Math.ceil(total / 32))
    property int page: 0
    readonly property int first: pages > 1 ? Math.min(page, pages - 1) * 32 : 0
    readonly property int count: pages > 1 ? Math.min(32, total - first) : total // steps in view
    readonly property real cellW: (width) / Math.max(1, count)
    onPlayingChanged: if (pages > 1 && playing >= 0) page = Math.floor((playing % total) / 32)
    // pitch range for the handle heights
    readonly property real lo: { let m = 0; for (const s of steps) m = Math.min(m, s.deg + s.oct * 7); return m }
    readonly property real hi: { let m = 4; for (const s of steps) m = Math.max(m, s.deg + s.oct * 7); return Math.max(m, lo + 4) }

    height: 34

    Repeater {
        model: root.count
        Item {
            id: cell
            required property int index
            readonly property var s: root.steps[root.first + index]
            readonly property bool on: !!(s && s.w > 0)
            readonly property bool now: root.playing >= 0 && root.first + index === root.playing % root.total
            x: index * root.cellW
            width: root.cellW - 2
            height: root.height

            Rectangle { // playing column
                anchors.fill: parent; radius: 3
                color: cell.now ? Qt.rgba(1, 0.35, 0.12, 0.25) : "transparent"
            }
            Rectangle { // fader track
                anchors.horizontalCenter: parent.horizontalCenter
                y: 2; width: 2; height: 20; radius: 1
                color: cell.index % 4 === 0 ? Theme.border : Theme.line
            }
            Rectangle { // fader handle at the step's pitch
                readonly property real frac: cell.s ? (cell.s.deg + cell.s.oct * 7 - root.lo) / (root.hi - root.lo) : 0
                anchors.horizontalCenter: parent.horizontalCenter
                width: Math.min(10, cell.width - 2); height: 4; radius: 1
                y: 2 + (1 - frac) * 16
                color: cell.on ? Theme.text : Theme.faint
            }
            Rectangle { // gate button
                x: 1; y: 26
                width: cell.s && cell.s.len > 1 ? Math.min(cell.s.len, root.count - cell.index) * root.cellW - 4 : cell.width - 2
                height: 8; radius: 2
                topRightRadius: cell.s && cell.s.slide ? 5 : 2
                color: cell.on ? root.color : Theme.pressed
                opacity: cell.on ? 0.35 + cell.s.w * 0.65 : 1
                border.width: cell.s && cell.s.acc ? 1 : 0
                border.color: Theme.text
            }
            HoverHandler { id: hc; cursorShape: Qt.PointingHandCursor }
            Rectangle { anchors.fill: parent; radius: 3; color: Theme.text; opacity: hc.hovered ? 0.1 : 0 }
            MouseArea { anchors.fill: parent; onClicked: root.toggled(root.first + cell.index) }
        }
    }
    Row { // which bars are in view
        visible: root.pages > 1
        anchors.right: parent.right; y: -7; spacing: 3
        Repeater {
            model: root.pages
            Rectangle {
                required property int index
                width: 16; height: 4; radius: 2
                color: index === root.page ? root.color : Theme.pressed
                MouseArea { anchors { fill: parent; margins: -3 } cursorShape: Qt.PointingHandCursor; onClicked: root.page = index }
            }
        }
    }
}
