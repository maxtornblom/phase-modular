import QtQuick

// The Acid Seq's step editor: a note area (click or drag a column to set its note 0-12, wheel for one semitone) and
// flag rows UP, DN (octave), ACC, SLD and ON below it. The playing step is lit.
Item {
    id: root
    property var pattern: ({})   // {kind: "notes", steps: [{w, deg, oct, len, acc, slide}]}
    property int playing: -1
    property int length: 16
    signal edited(int step, var part)

    readonly property var steps: pattern.steps ? pattern.steps : []
    readonly property real cellW: (width - 24) / 16
    readonly property real noteH: 46
    // the flag rows (Step Seq: RAT is the pattern's slide flag, a ratchet there; Seq 16: no accents or ratchets)
    property var rows: [{ l: "UP", k: "up" }, { l: "DN", k: "dn" }, { l: "ACC", k: "acc" }, { l: "SLD", k: "slide" }, { l: "ON", k: "w" }]
    function on(s, k) { return !!s && (k === "up" ? s.oct > 0 : k === "dn" ? s.oct < 0 : k === "w" ? s.w > 0 : s[k] === true) }
    function toggle(i, k) {
        const s = steps[i]
        if (!s) return
        if (k === "up") root.edited(i, { oct: s.oct > 0 ? 0 : 1 })
        else if (k === "dn") root.edited(i, { oct: s.oct < 0 ? 0 : -1 })
        else if (k === "w") root.edited(i, { w: s.w > 0 ? 0 : 1 })
        else { const p = {}; p[k] = !(s[k] === true); root.edited(i, p) }
    }
    height: noteH + 4 + rows.length * 12

    Rectangle { anchors.fill: parent; anchors.margins: -4; radius: 6; color: Theme.well; border.width: 1; border.color: Theme.line }
    Repeater { // octave guides: C, the fifth, C an octave up
        model: [0, 7, 12]
        Rectangle { required property int modelData; x: 24; width: root.width - 24; height: 1; y: root.noteH - 3 - modelData / 12 * (root.noteH - 6); color: Theme.line }
    }
    Repeater {
        model: 16
        Item {
            id: col
            required property int index
            readonly property var s: root.steps[index]
            readonly property bool active: index < root.length && !!s
            readonly property bool now: root.playing >= 0 && index === root.playing % Math.max(1, root.length)
            x: 24 + index * root.cellW; width: root.cellW - 1; height: root.height
            opacity: active ? 1 : 0.35
            Rectangle { width: parent.width; height: root.noteH; radius: 2; color: col.now ? Qt.rgba(1, 0.35, 0.12, 0.25) : index % 4 === 0 ? Theme.pressed : "transparent" }
            Rectangle { // the note: a block at its pitch
                visible: !!col.s && col.s.w > 0
                x: 1; width: parent.width - 2; height: 5; radius: 1.5
                y: col.s ? root.noteH - 6 - Math.max(0, Math.min(12, col.s.deg)) / 12 * (root.noteH - 8) : 0
                color: col.s && col.s.acc ? Theme.accent : Theme.text2
            }
            MouseArea { // click / drag sets the note, the wheel moves it a semitone
                width: parent.width; height: root.noteH
                enabled: col.active
                cursorShape: Qt.PointingHandCursor
                function noteAt(y) { return Math.max(0, Math.min(12, Math.round((root.noteH - 6 - y) / (root.noteH - 8) * 12))) }
                onPressed: (m) => root.edited(col.index, { deg: noteAt(m.y), w: 1 })
                onPositionChanged: (m) => { if (pressed && col.s && noteAt(m.y) !== col.s.deg) root.edited(col.index, { deg: noteAt(m.y) }) }
                onWheel: (w) => { if (col.s) root.edited(col.index, { deg: Math.max(0, Math.min(12, col.s.deg + (w.angleDelta.y > 0 ? 1 : -1))) }) }
            }
            Repeater {
                model: root.rows
                Rectangle {
                    required property var modelData
                    required property int index
                    readonly property bool lit: root.on(col.s, modelData.k)
                    y: root.noteH + 4 + index * 12; x: 1; width: col.width - 2; height: 10; radius: 2.5
                    color: lit ? (modelData.k === "acc" || modelData.k === "w" ? Theme.accent : Theme.text2) : Theme.pressed
                    border.width: lit ? 0 : 1; border.color: Theme.line
                    MouseArea { anchors.fill: parent; enabled: col.active; cursorShape: Qt.PointingHandCursor; onClicked: root.toggle(col.index, modelData.k) }
                }
            }
        }
    }
    Repeater { // row labels
        model: root.rows
        RackText { required property var modelData; required property int index; x: 0; y: root.noteH + 4 + index * 12; height: 10; verticalAlignment: Text.AlignVCenter; text: modelData.l; color: Theme.faint; font.pixelSize: 8; font.weight: Font.Bold }
    }
    RackText { x: 0; y: 2; text: "NOTE"; color: Theme.faint; font.pixelSize: 8; font.weight: Font.Bold }
}
