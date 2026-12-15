import QtQuick

// Melodic step view: bar height = pitch, opacity = step importance, a wider bar for longer notes. Click toggles a step.
Item {
    id: root
    property var pattern: ({})  // {kind: "notes", length, steps: [{w, deg, oct, len, acc, slide}]}
    property color color: "#ffffff"
    property int playing: -1
    signal toggled(int step)

    readonly property var steps: pattern.steps ? pattern.steps : []
    readonly property int count: steps.length
    readonly property real cellW: (width) / Math.max(1, count)
    // pitch range for the bar heights
    readonly property real lo: { let m = 0; for (const s of steps) m = Math.min(m, s.deg + s.oct * 7); return m }
    readonly property real hi: { let m = 4; for (const s of steps) m = Math.max(m, s.deg + s.oct * 7); return Math.max(m, lo + 4) }

    height: 34

    Repeater {
        model: root.count
        Item {
            id: cell
            required property int index
            readonly property var s: root.steps[index]
            x: index * root.cellW
            width: root.cellW - 2
            height: root.height

            Rectangle {
                anchors.fill: parent; radius: 2
                color: root.playing >= 0 && cell.index === root.playing % root.count ? Theme.border : (cell.index % 4 === 0 ? Theme.pressed : Theme.surface2)
            }
            Rectangle { // the note
                visible: cell.s && cell.s.w > 0
                readonly property real frac: cell.s ? (cell.s.deg + cell.s.oct * 7 - root.lo) / (root.hi - root.lo) : 0
                x: 1; width: cell.s && cell.s.len > 1 ? Math.min(cell.s.len, root.count - cell.index) * root.cellW - 4 : cell.width - 2
                height: (0.2 + 0.8 * frac) * (cell.height - 2)
                y: cell.height - 1 - height
                radius: 1
                topRightRadius: cell.s && cell.s.slide ? 6 : 1
                color: root.color
                opacity: cell.s ? 0.3 + cell.s.w * 0.7 : 0
                border.width: cell.s && cell.s.acc ? 1 : 0
                border.color: root.color
            }
            HoverHandler { id: hc; cursorShape: Qt.PointingHandCursor }
            Rectangle { anchors.fill: parent; radius: 2; color: Theme.text; opacity: hc.hovered ? 0.14 : 0 }
            MouseArea { anchors.fill: parent; onClicked: root.toggled(cell.index) }
        }
    }
}
