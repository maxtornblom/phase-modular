import QtQuick
import "lettering.mjs" as Lettering

// A sequencer's row of eight: sliders (a note, a length, a chord per step) and cells to switch steps, in columns under
// the step numbers. `box` is the module (its values, its engine); banks come from faces.ts.
Item {
    id: root
    property var bank            // {x, w, label, numbers, rows: [{ids, kind, label, y, h}]}
    property var box
    property int playing: -1
    property color mark: Skin.lit   // the step playing now
    readonly property real gap: 6
    readonly property real colW: (width - gap) / 8
    function cx(i) { return i * colW + (i > 3 ? gap : 0) }
    function param(id) { return box.info.params.find(p => p.id === id) }

    PanelPlate {
        readonly property var last: root.bank.rows[root.bank.rows.length - 1]
        x: 8 - root.bank.x; width: root.width + 5 - x
        y: root.bank.rows[0].y - 32; height: last.y + last.h + 8 - y
    }
    Repeater { // step numbers and lamps
        model: 8
        Item {
            required property int index
            x: root.cx(index); width: root.colW; y: root.bank.rows[0].y - 26
            RackText { anchors.horizontalCenter: parent.horizontalCenter; text: index + 1; color: index % 4 === 0 ? Skin.text : Skin.dim; font.pixelSize: 10; font.weight: Font.Bold }
            Rectangle { x: parent.width / 2 - 3; y: 14; width: 6; height: 5; radius: 2.5; color: root.playing === index ? Skin.led : Skin.cell }
        }
    }
    Repeater {
        model: root.bank.rows
        Item {
            id: row
            required property var modelData
            y: modelData.y; width: root.width; height: modelData.h
            RackText { visible: text !== ""; anchors { right: parent.left; rightMargin: 5; verticalCenter: parent.verticalCenter } text: Lettering.sentence(row.modelData.label); color: Skin.text; font.pixelSize: 10; font.weight: Font.Bold }
            Rectangle { visible: row.modelData.kind === "slider"; anchors.fill: parent; radius: 2; color: Qt.darker(Skin.display, 1.5) }
            Repeater {
                model: row.modelData.ids
                Item {
                    id: cell
                    required property string modelData
                    required property int index
                    readonly property var p: root.param(modelData)
                    readonly property var opts: p.kind === "select" ? p.options : null
                    readonly property var v: root.box.vals[modelData] !== undefined ? root.box.vals[modelData] : p.def
                    readonly property real lo: opts ? 0 : p.min ?? 0
                    readonly property real hi: opts ? opts.length - 1 : p.max ?? 1
                    readonly property real num: opts ? Math.max(0, opts.findIndex(o => o.value === v)) : Number(v)
                    readonly property bool now: root.playing === index
                    function put(n) {
                        const x = lo + Math.max(0, Math.min(1, n)) * (hi - lo), q = opts || p.int ? Math.round(x) : Math.round(x * 1000) / 1000
                        const out = opts ? opts[q].value : q
                        if (out !== v) root.box.engine.setParam(root.box.info.id, modelData, out)
                    }
                    x: root.cx(index); width: root.colW; height: row.height
                    Rectangle { visible: row.modelData.kind === "slider"; anchors.horizontalCenter: parent.horizontalCenter; y: 5; width: 1.5; height: parent.height - 10; color: Skin.cell }
                    Rectangle {
                        visible: row.modelData.kind === "slider"
                        x: 3; width: parent.width - 6; height: 7; radius: 1.5
                        y: 4 + (1 - (cell.num - cell.lo) / Math.max(1e-9, cell.hi - cell.lo)) * (parent.height - 14)
                        color: cell.now ? root.mark : ma.containsMouse ? Skin.dim : Skin.cellOn
                    }
                    Rectangle {
                        visible: row.modelData.kind === "button"
                        x: 2.5; y: 1; width: parent.width - 5; height: parent.height - 2; radius: 2.5
                        color: cell.v === true ? Skin.cellOn : ma.containsMouse ? Skin.cellLine : Skin.cell
                    }
                    RackText { // the value while the mouse is on it
                        visible: ma.containsMouse && row.modelData.kind === "slider"
                        anchors.horizontalCenter: parent.horizontalCenter; y: -12; z: 5
                        text: cell.opts ? cell.opts[cell.num].label : cell.p.int ? String(cell.num) : cell.num.toFixed(1); color: Skin.lit; font.pixelSize: 10; font.weight: Font.Bold
                    }
                    MouseArea {
                        id: ma
                        anchors.fill: parent
                        hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        function at(y) { return 1 - (y - 7) / Math.max(1, height - 14) }
                        onPressed: (m) => { root.box.rack.selectedId = root.box.info.id; if (row.modelData.kind === "button") root.box.engine.setParam(root.box.info.id, cell.modelData, cell.v !== true); else cell.put(at(m.y)) }
                        onPositionChanged: (m) => { if (pressed && row.modelData.kind === "slider") cell.put(at(m.y)) }
                        onWheel: (w) => { if (row.modelData.kind === "slider") cell.put((cell.num - cell.lo) / (cell.hi - cell.lo) + (w.angleDelta.y > 0 ? 1 : -1) * Math.max(0.03, 1 / Math.max(1, cell.opts || cell.p.int ? cell.hi - cell.lo : 1e9))) }
                    }
                }
            }
        }
    }
}
