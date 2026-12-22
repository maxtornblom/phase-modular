import QtQuick

// The Acid Seq's step editor: a note area (click or drag a column to set its note 0-12, wheel for one semitone) and
// flag rows UP, DN (octave), ACC, SLD and ON below it. The playing step is lit.
// Multiseq (`velocity`): the grid shows 16 of the pattern's steps from `offset`; ACC is the velocity (0.7 or 1), and
// there are TIE and RAT (1-4 hits, the number shown) rows.
Item {
    id: root
    property var pattern: ({})   // {kind: "notes", steps: [{w, deg, oct, len, acc, slide}]}
    property int playing: -1
    property int length: 16
    property int offset: 0          // the first step shown
    property bool velocity: false   // accents are the velocity w, not the acc flag
    readonly property real onW: velocity ? 0.7 : 1
    signal edited(int step, var part)

    readonly property var steps: pattern.steps ? pattern.steps : []
    property bool dark: false       // the acid modules' black panel, in either theme
    readonly property color ink: dark ? "#f1efe8" : Theme.text
    readonly property color faded: dark ? "#8b8980" : Theme.dim
    readonly property color cellOff: dark ? "#1d1d20" : Theme.cell
    readonly property color cellEdge: dark ? "#55534d" : Theme.cellLine
    readonly property color cellFull: dark ? "#f1efe8" : Theme.cellOn
    readonly property real gap: 6
    readonly property real cellW: (width - 32 - 3 * gap) / 16
    function cx(i) { return 32 + i * cellW + Math.floor(i / 4) * gap }
    readonly property real topY: 22                                    // step numbers and lamps
    readonly property real flagH: 17
    readonly property real noteH: height - topY - 6 - rows.length * flagH
    // the flag rows (Step Seq: RAT is the pattern's slide flag, a ratchet there; Seq 16: no accents or ratchets)
    property var rows: [{ l: "UP", k: "up" }, { l: "DN", k: "dn" }, { l: "ACC", k: "acc" }, { l: "SLD", k: "slide" }, { l: "ON", k: "w" }]
    function on(s, k) { return !!s && (k === "up" ? s.oct > 0 : k === "dn" ? s.oct < 0 : k === "w" ? s.w > 0 : k === "vacc" ? s.w >= 0.8 : k === "rat" ? s.rat > 1 : s[k] === true) }
    function toggle(i, k) {
        const at = root.offset + i, s = steps[at]
        if (!s) return
        if (k === "up") root.edited(at, { oct: s.oct > 0 ? 0 : 1 })
        else if (k === "dn") root.edited(at, { oct: s.oct < 0 ? 0 : -1 })
        else if (k === "w") root.edited(at, { w: s.w > 0 ? 0 : root.onW })
        else if (k === "vacc") root.edited(at, { w: s.w >= 0.8 ? 0.7 : 1 })
        else if (k === "rat") root.edited(at, { rat: (s.rat || 1) % 4 + 1 })
        else { const p = {}; p[k] = !(s[k] === true); root.edited(at, p) }
    }

    Rectangle { x: 28; y: root.topY; width: root.width - 28; height: root.noteH; radius: 2; color: root.dark ? "#050506" : Theme.display; border.width: 1; border.color: root.dark ? "#3a3935" : Theme.displayLine }
    Repeater { // octave guides: C, the fifth, C an octave up
        model: [0, 7, 12]
        Rectangle { required property int modelData; x: 29; width: root.width - 30; height: 1; y: root.topY + root.noteH - 8 - modelData / 12 * (root.noteH - 16); color: root.dark ? "#26252a" : Theme.displayLine; opacity: 0.7 }
    }
    Repeater {
        model: 16
        Item {
            id: col
            required property int index
            readonly property var s: root.steps[root.offset + index]
            readonly property bool active: index < root.length && !!s
            readonly property bool now: root.playing >= 0 && index === root.playing % Math.max(1, root.length)
            x: root.cx(index); width: root.cellW; height: root.height
            opacity: active ? 1 : 0.35
            RackText { anchors.horizontalCenter: parent.horizontalCenter; text: col.index + 1; color: col.index % 4 === 0 ? root.ink : root.faded; font.pixelSize: 9; font.weight: Font.Bold }
            Rectangle { x: 1; y: 14; width: parent.width - 2; height: 4; radius: 1; color: col.now ? Theme.accent : root.dark ? "#4a2a20" : Theme.ring }
            Rectangle { visible: col.now; x: 0; y: root.topY + 1; width: parent.width; height: root.noteH - 2; color: Qt.rgba(1, 0.35, 0.12, 0.18) }
            Rectangle { visible: !root.dark; anchors.horizontalCenter: parent.horizontalCenter; y: root.topY + 6; width: 1.5; height: root.noteH - 12; color: Theme.ring }   // the slot the note slides in
            Rectangle { // the note: a handle at its pitch
                x: 2; width: parent.width - 4; height: 6; radius: 1.5
                y: col.s ? root.topY + root.noteH - 11 - Math.max(0, Math.min(12, col.s.deg)) / 12 * (root.noteH - 16) : 0
                visible: !!col.s
                opacity: col.s && col.s.w > 0 ? 1 : 0.28
                color: col.now || (col.s && col.s.w > 0 && (root.velocity ? col.s.w >= 0.8 : col.s.acc)) ? Theme.accent : root.cellFull
            }
            MouseArea { // click / drag sets the note, the wheel moves it a semitone
                y: root.topY; width: parent.width; height: root.noteH
                enabled: col.active
                cursorShape: Qt.PointingHandCursor
                function noteAt(y) { return Math.max(0, Math.min(12, Math.round((root.noteH - 8 - y) / (root.noteH - 16) * 12))) }
                onPressed: (m) => root.edited(root.offset + col.index, { deg: noteAt(m.y), w: root.velocity && col.s.w > 0 ? col.s.w : root.onW })
                onPositionChanged: (m) => { if (pressed && col.s && noteAt(m.y) !== col.s.deg) root.edited(root.offset + col.index, { deg: noteAt(m.y) }) }
                onWheel: (w) => { if (col.s) root.edited(root.offset + col.index, { deg: Math.max(0, Math.min(12, col.s.deg + (w.angleDelta.y > 0 ? 1 : -1))) }) }
            }
            Repeater {
                model: root.rows
                Rectangle {
                    required property var modelData
                    required property int index
                    readonly property bool lit: root.on(col.s, modelData.k)
                    y: root.topY + root.noteH + 6 + index * root.flagH; x: 1.5; width: col.width - 3; height: root.flagH - 4; radius: 2
                    color: lit ? (modelData.k === "acc" || modelData.k === "vacc" ? Theme.accent : root.cellFull) : root.cellOff
                    border.width: 1; border.color: lit ? "transparent" : root.cellEdge
                    RackText { // RAT: hits in the step
                        visible: modelData.k === "rat" && parent.lit
                        anchors.centerIn: parent; text: visible ? col.s.rat : ""; color: root.cellOff; font.pixelSize: 8; font.weight: Font.Bold
                    }
                    MouseArea { anchors.fill: parent; enabled: col.active; cursorShape: Qt.PointingHandCursor; onClicked: root.toggle(col.index, modelData.k) }
                }
            }
        }
    }
    Repeater { // row labels
        model: root.rows
        RackText { required property var modelData; required property int index; x: 0; y: root.topY + root.noteH + 6 + index * root.flagH; height: root.flagH - 4; verticalAlignment: Text.AlignVCenter; text: modelData.l; color: root.ink; font.pixelSize: 9; font.weight: Font.Bold }
    }
    RackText { x: 0; y: root.topY + root.noteH / 2 - 6; text: "NOTE"; color: root.ink; font.pixelSize: 9; font.weight: Font.Bold }
}
