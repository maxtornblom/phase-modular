import QtQuick
import QtQuick.Shapes
import QtQuick.Controls

// One module: a flat panel with an accent bar, a title and its jacks. Knobs and widgets come in later steps.
Rectangle {
    id: root
    objectName: "module"
    required property var info // {id, type, label, color, x, y, w, h, ports: [{id, label, dir, type, x, y}]}
    property var engine // emits activity(id, value)
    property var pos    // {x, y}, moved by the engine as the module is dragged
    property var rack   // the Rack item: cable dragging lives there

    property real glow: 0   // 1 right after the module does something, fades to 0
    property int value: -1  // last event value: the step, or the beat for the clock
    readonly property bool hasSteps: ["drums", "drumseq", "bass", "lead", "sequencer"].indexOf(info.type) >= 0

    NumberAnimation { id: fade; target: root; property: "glow"; from: 1; to: 0; duration: 240; easing.type: Easing.OutQuad }
    Connections {
        target: root.engine
        function onActivity(id, v) {
            if (id !== root.info.id) return
            root.value = v
            fade.restart()
        }
    }

    x: pos ? pos.x : info.x
    y: pos ? pos.y : info.y
    width: info.w
    height: info.h
    radius: 3
    color: Theme.panel
    readonly property bool selected: !!(root.rack && root.rack.isSelected(info.id))
    // one screen pixel at any zoom: a 1-unit line at 66 % zoom is 0.66 px and its edges come and go
    readonly property real px: 1 / Math.min(1, root.rack ? root.rack.zoom : 1)
    border.width: (selected ? 2 : 1) * px
    border.color: selected ? Qt.rgba(1, 0.35, 0.12, 0.75) : (info.locked ? Qt.darker(info.color, 1.8) : Theme.border)

    readonly property var signalColors: ({ audio: "#f08a1c", note: "#1f9fd0", mod: "#9a5fd0", clock: "#2fae55", gate: "#e0507a" })

    RackText { // maker's mark at the bottom, like the web modules
        anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 4 }
        text: "PHASE"; color: Theme.faint; font.pixelSize: 10; font.weight: Font.Bold; font.letterSpacing: 2.2
    }


    function menuItems() {
        const id = info.id, e = root.engine, locked = info.locked === true
        const out = info.type === "output" || info.type === "masterin" || info.type === "masterout"
        const items = [{ heading: info.label }]
        const n = root.rack ? root.rack.selectionCount : 0
        if (n > 1 && root.selected) {
            items.push({ label: "Duplicate " + n, hint: "Ctrl+D", run: () => root.rack.duplicateSelection() })
            items.push({ label: "Delete " + n, hint: "Del", danger: true, run: () => root.rack.deleteSelection() })
            items.push({ label: "Save sound (" + n + " modules)", run: () => { e.call("snippets.saveSound", [root.rack.selectedIds(), info.label + " sound"]); Prefs.snippetsRev++ } })
            items.push({ sep: true })
        }
        if (out) return items
        items.push({ label: "Randomize", disabled: locked || info.params.length === 0, run: () => e.act("randomizeModule", [id]) })
        items.push({ label: "Randomize knobs only", disabled: locked || info.params.length === 0, run: () => e.act("randomizeKnobs", [id]) })
        items.push({ label: "New pattern", disabled: locked || !info.patterned, run: () => e.act("newPattern", [id]) })
        if (info.variantType) items.push({ label: "Add variation", run: () => e.act("addVariant", [id]) })
        if (info.hasStereo) items.push({ label: "Stereo", checked: root.vals.stereo === "stereo", run: () => e.setParam(id, "stereo", root.vals.stereo === "stereo" ? "mono" : "stereo") })
        if (info.hasPan) {
            const pn = Number(root.vals.pan ?? 0)
            items.push({ label: "Pan: Left", checked: pn <= -0.99, run: () => e.setParam(id, "pan", -1) })
            items.push({ label: "Pan: Centre", checked: Math.abs(pn) < 0.01, run: () => e.setParam(id, "pan", 0) })
            items.push({ label: "Pan: Right", checked: pn >= 0.99, run: () => e.setParam(id, "pan", 1) })
        }
        items.push({ sep: true })
        items.push({ label: "Lock (Random leaves it alone)", checked: locked, run: () => e.act("toggleLock", [id]) })
        items.push({ label: "Duplicate", hint: "Ctrl+D", run: () => e.act("duplicateModule", [id]) })
        items.push({ label: "Save part", run: () => { e.call("snippets.savePart", [id, info.label]); Prefs.snippetsRev++ } })
        items.push({ label: "Pull out all cables", run: () => e.act("unplugModule", [id]) })
        items.push({ sep: true })
        items.push({ label: "Delete", hint: "Del", danger: true, run: () => { if (root.rack.isSelected(id)) root.rack.select(id, true); e.act("removeModule", [id]) } })
        return items
    }

    // a click anywhere on the module selects it; a right-click opens its menu
    TapHandler {
        id: bodyTap
        onTapped: root.rack.select(root.info.id, !!(point.modifiers & (Qt.ShiftModifier | Qt.ControlModifier | Qt.MetaModifier)))
        onDoubleTapped: root.rack.zoomToModule(root.info.id)
    }
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: (p) => { if (!root.rack.isSelected(root.info.id)) root.rack.select(root.info.id, false); const g = root.mapToItem(null, p.position.x, p.position.y); root.rack.menuRequested(root.menuItems(), g.x, g.y) }
    }

    MouseArea { // drag the module by its header
        x: 0; y: 0; width: parent.width; height: 30
        cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
        property real startX; property real startY; property point start
        property var group: []        // [{id, x, y}] start positions when dragging a multi-selection
        property bool collapseOnRelease: false
        property bool moved: false
        onPressed: (m) => {
            const rack = root.rack
            const add = !!(m.modifiers & (Qt.ShiftModifier | Qt.ControlModifier | Qt.MetaModifier))
            moved = false
            collapseOnRelease = false
            if (add) rack.select(root.info.id, true)
            else if (rack.isSelected(root.info.id) && rack.selectionCount > 1) collapseOnRelease = true   // a plain click collapses on release, a drag moves the group
            else rack.select(root.info.id, false)
            group = []
            if (rack.isSelected(root.info.id) && rack.selectionCount > 1)
                group = rack.selectedIds().map(id => { const q = rack.pos[id]; return { id: id, x: q ? q.x : 0, y: q ? q.y : 0 } })
            start = mapToItem(root.parent, m.x, m.y); startX = root.x; startY = root.y
        }
        onPositionChanged: (m) => {
            if (!pressed) return
            const p = mapToItem(root.parent, m.x, m.y)
            const dx = p.x - start.x, dy = p.y - start.y
            if (Math.abs(dx) + Math.abs(dy) > 0) moved = true
            if (group.length > 1) root.engine.act("moveModules", [group.map(g => [g.id, g.x + dx, g.y + dy])])
            else root.engine.act("moveModule", [root.info.id, startX + dx, startY + dy])
        }
        onReleased: if (collapseOnRelease && !moved) root.rack.select(root.info.id, false)
    }

    readonly property bool fixed: info.type === "output" || info.type === "masterin" || info.type === "masterout"
    HoverHandler { id: boxHover }
    Rectangle { // lock, duplicate and delete: a small bar above the module's top right corner (shown on hover or when selected), clear of the title and the drag area
        id: actionBar
        visible: !root.fixed && (boxHover.hovered || barHover.hovered || (root.selected && root.rack.selectionCount <= 1) || info.locked === true)
        z: 30
        width: actions.width + 8; height: 26; radius: 6
        readonly property bool below: root.rack && root.rack.panY + root.y * root.rack.zoom < 34   // too close to the top edge of the rack: show the bar under the module instead
        x: root.width - width; y: below ? root.height - 1 : -height + 1
        color: Theme.panel; border.width: 1; border.color: Theme.border
        HoverHandler { id: barHover }
        Row {
            id: actions
            x: 4; anchors.verticalCenter: parent.verticalCenter; spacing: 1
            Repeater {
                model: [{ i: "lock", t: "Lock: Random leaves it alone", a: "toggleLock" }, { i: "copy", t: "Duplicate (Ctrl+D)", a: "duplicateModule" }, { i: "x", t: "Delete (Del)", a: "removeModule" }]
                Rectangle {
                    required property var modelData
                    readonly property bool on: modelData.a === "toggleLock" && root.info.locked === true
                    width: 22; height: 22; radius: 4
                    color: hb.containsMouse ? Theme.surface : "transparent"
                    Icon { anchors.centerIn: parent; name: modelData.i === "lock" && !parent.on ? "unlock" : modelData.i; size: 13; color: parent.on ? Theme.accent : hb.containsMouse ? Theme.text : Theme.dim }
                    MouseArea {
                        id: hb; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        ToolTip.visible: containsMouse; ToolTip.delay: 600; ToolTip.text: modelData.t
                        onClicked: { if (modelData.a === "removeModule" && root.rack.isSelected(root.info.id)) root.rack.select(root.info.id, true); root.engine.act(modelData.a, [root.info.id]) }
                    }
                }
            }
        }
    }

    Image { // hatched strip under the title row
        x: 10; y: 28; width: parent.width - 20; height: 5
        fillMode: Image.Tile; horizontalAlignment: Image.AlignLeft; verticalAlignment: Image.AlignTop
        sourceSize: Qt.size(5, 5)
        source: "data:image/svg+xml;utf8," + encodeURIComponent("<svg xmlns='http://www.w3.org/2000/svg' width='5' height='5'><path d='M-1 6L6 -1M4 6L6 4M-1 1L1 -1' stroke='" + Theme.border + "' stroke-width='1'/></svg>")
    }
    Rectangle { // activity LED
        x: 12; y: 12; width: 8; height: 8; radius: 4
        color: info.color
        opacity: 0.18 + 0.82 * root.glow
    }

    Row { // the 16 steps; the playing one is lit
        visible: root.hasSteps && root.info.type !== "drums" && root.info.type !== "drumseq" && root.pattern.kind !== "notes"
        x: 12; y: 40; spacing: 2
        Repeater {
            model: 16
            Rectangle {
                required property int index
                width: (root.width - 24 - 15 * 2) / 16; height: 8; radius: 2
                color: root.value >= 0 && index === root.value % 16 ? root.info.color : Theme.hover
            }
        }
    }

    Row { // the clock's four beats
        visible: root.info.type === "clock"
        x: 26; y: 11; spacing: 4
        Repeater {
            model: 4
            Rectangle {
                required property int index
                width: 8; height: 8; radius: 4
                color: root.value === index ? root.info.color : Theme.hover
            }
        }
    }

    // the part a sound source plays, as a coloured tag next to the LED (hidden when the panel is too narrow for tag and title)
    readonly property string part: ({ drums: "Drums", drumseq: "Drums", kick: "Kick", snare: "Snare", clap: "Clap", hat: "Hat", perc: "Perc", hardkick: "Kick", deepkick: "Kick", asnare: "Snare", aclap: "Clap", metal: "Hat", fmdrum: "Perc", bass: "Bass", acid: "Bass", lead: "Lead", pad: "Pad", drone: "Drone", noise: "Atmos" })[info.type] || ""
    Rectangle {
        id: partPill
        visible: root.part !== "" && 26 + width + 10 + titleText.implicitWidth + 12 <= root.width
        x: 26; y: 7; width: pillText.implicitWidth + 12; height: 17; radius: 4
        color: Qt.lighter(info.color, 1.15)
        RackText { id: pillText; anchors.centerIn: parent; text: root.part; color: "#16181c"; font.pixelSize: 10; font.weight: Font.Bold }
    }
    RackText { // stereo effects carry an ST tag, panned parts an L/R mark
        visible: text !== ""
        x: partPill.visible ? partPill.x + partPill.width + 6 : 26; y: 11
        text: (info.hasStereo && root.vals.stereo === "stereo" ? "ST" : "") + (info.hasPan && Number(root.vals.pan ?? 0) !== 0 ? (Number(root.vals.pan) < 0 ? " L" : " R") + Math.round(Math.abs(Number(root.vals.pan)) * 100) : "")
        color: Theme.dim; font.pixelSize: 10; font.weight: Font.Bold; font.letterSpacing: 0.6
    }

    RackText {
        id: titleText
        anchors { right: parent.right; rightMargin: 12; top: parent.top; topMargin: 8 }
        text: info.label.toLowerCase()
        color: Theme.text
        font.pixelSize: 14
        font.weight: Font.DemiBold
    }

    // Knob values, kept in sync with the logic through the engine's paramChanged signal.
    property var vals: root.engine ? root.engine.valuesOf(info.id) : ({})
    Connections {
        target: root.engine
        function onParamChanged(id, key, value) {
            if (id !== root.info.id) return
            root.vals[key] = value
            root.valsChanged()
        }
    }

    // Step pattern (drum grid, note steps), kept in sync through patternChanged.
    property var pattern: root.engine ? root.engine.patternOf(info.id) : ({})
    Connections {
        target: root.engine
        function onPatternChanged(id, p) { if (id === root.info.id) root.pattern = p }
    }

    DrumGrid {
        visible: root.info.type === "drums" || root.info.type === "drumseq"
        x: 12; y: 42; width: root.width - 24
        pattern: root.pattern
        color: Theme.accent
        playing: root.value
        onToggled: (lane, step) => root.engine.act("toggleDrumStep", [root.info.id, lane, step])
    }

    StepStrip {
        visible: root.pattern.kind === "notes"
        x: 12; y: 42; width: root.width - 24
        pattern: root.pattern
        color: Theme.accent
        playing: root.value
        onToggled: (step) => root.engine.act("toggleNoteStep", [root.info.id, step])
    }

    Rectangle { // the clock's tempo readout
        visible: root.info.type === "clock"
        x: 12; y: 38; width: root.width - 24; height: 20; radius: 3
        color: Theme.well; border.width: root.px; border.color: Theme.line
        RackText {
            anchors.centerIn: parent
            text: Math.round(Number(root.engine.globals.bpm || 128)) + " BPM · SW " + Math.round(Number(root.engine.globals.swing || 0) * 100) + " %"
            color: Theme.text; font.pixelSize: 10; font.weight: Font.Bold; font.letterSpacing: 0.4
        }
    }
    FilterCurve {
        visible: root.info.type === "lowpass" || root.info.type === "highpass"
        x: 12; y: 40; width: root.width - 24
        mode: root.info.type
        cutoff: Number(root.vals.cutoff ?? 1000)
        res: Number(root.vals.res ?? 1)
    }
    LiveMeter {
        visible: Prefs.showMeters && (root.info.type === "lfo" || root.info.type === "compressor")
        x: 12; y: 42; width: root.width - 24
        engine: root.engine; moduleId: root.info.id
        mode: root.info.type === "lfo" ? "bipolar" : "reduction"
        color: root.info.color
    }

    ChordStrip {
        visible: root.info.type === "pad"
        x: 12; y: 40
        engine: root.engine
        color: root.info.color
    }

    // the clock lists ten outputs down its right edge: one column of knobs leaves room for their labels
    readonly property int cols: info.cols

    // the clock also carries the song's tempo and swing (globals, the same values as the top bar's BPM and SWING fields)
    readonly property var cells: info.type === "clock"
        ? [{ id: "_bpm", label: "BPM", kind: "knob", def: 128, min: 80, max: 180, curve: "lin", unit: "", int: true, options: [] },
           { id: "_swing", label: "SWING", kind: "knob", def: 0, min: 0, max: 0.75, curve: "lin", unit: "", int: false, options: [] }].concat(info.params)
        : info.params
    function cellValue(id, def) {
        if (id === "_bpm") return Number(root.engine.globals.bpm || def)
        if (id === "_swing") return Number(root.engine.globals.swing || 0)
        return root.vals[id] !== undefined ? Number(root.vals[id]) : def
    }
    Repeater { // knobs, selects and toggles in the same grid as the web app
        model: root.cells
        Item {
            id: cell
            required property var modelData
            required property int index
            x: 18 + (index % root.cols) * 54
            y: 40 + info.widgetH + Math.floor(index / root.cols) * 66
            width: 54; height: 66

            Loader {
                sourceComponent: cell.modelData.kind === "knob" ? knobC : cell.modelData.kind === "select" ? selectC : toggleC
            }
            Component {
                id: knobC
                Knob {
                    label: cell.modelData.label
                    value: root.cellValue(cell.modelData.id, cell.modelData.def)
                    minimum: cell.modelData.min; maximum: cell.modelData.max; def: cell.modelData.def
                    exp: cell.modelData.curve === "exp"; isInt: cell.modelData.int; unit: cell.modelData.unit
                    hero: cell.index === 0
                    help: Help.param(cell.modelData.id)
                    onMoved: (v) => {
                        if (cell.modelData.id === "_bpm") root.engine.act("setGlobal", [{ bpm: v }])
                        else if (cell.modelData.id === "_swing") root.engine.act("setGlobal", [{ swing: v }])
                        else root.engine.setParam(root.info.id, cell.modelData.id, v)
                    }
                    onPressedDown: root.rack.selectedId = root.info.id
                }
            }
            Component {
                id: selectC
                Item { // shows the current option; a click opens the list
                    width: 54; height: 66
                    readonly property var opts: cell.modelData.options
                    readonly property int cur: { for (let i = 0; i < opts.length; ++i) if (opts[i].value === root.vals[cell.modelData.id]) return i; return 0 }
                    Rectangle {
                        x: 3; y: 8; width: 48; height: 22; radius: 4; color: selMouse.containsMouse ? Theme.hover : Theme.surface2; border.width: 1; border.color: selMouse.containsMouse ? Theme.border : Theme.pressed
                        RackText { x: 6; anchors.verticalCenter: parent.verticalCenter; width: 30; elide: Text.ElideRight; text: parent.parent.opts.length ? parent.parent.opts[parent.parent.cur].label : ""; color: Theme.text; font.pixelSize: 10 }
                        RackText { anchors.right: parent.right; anchors.rightMargin: 5; anchors.verticalCenter: parent.verticalCenter; text: "▾"; color: Theme.dim; font.pixelSize: 10 }   // the drop-down arrow
                    }
                    RackText { y: 40; width: 54; horizontalAlignment: Text.AlignHCenter; text: cell.modelData.label; color: Theme.text2; font.pixelSize: 10; font.weight: Font.Bold; font.letterSpacing: 0.6 }
                    MouseArea { // click opens the list of options
                        id: selMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: (m) => {
                            root.rack.selectedId = root.info.id
                            const g = mapToItem(null, 3, 30)
                            const o = parent.opts
                            const items = o.map(function (opt, i) { return { label: opt.label, checked: i === parent.cur, run: function () { root.engine.setParam(root.info.id, cell.modelData.id, opt.value) } } })
                            root.rack.menuRequested(items, g.x, g.y)
                        }
                    }
                }
            }
            Component {
                id: toggleC
                Item {
                    width: 54; height: 66
                    readonly property bool on: root.vals[cell.modelData.id] === true
                    Rectangle {
                        x: 13; y: 12; width: 28; height: 16; radius: 8
                        color: parent.on ? (hTg.hovered ? Qt.lighter(root.info.color, 1.15) : root.info.color) : (hTg.hovered ? Theme.border : Theme.hover)
                        HoverHandler { id: hTg; cursorShape: Qt.PointingHandCursor }
                        Rectangle { x: parent.parent.on ? 14 : 2; y: 2; width: 12; height: 12; radius: 6; color: Theme.text; Behavior on x { NumberAnimation { duration: 90 } } }
                    }
                    RackText { y: 40; width: 54; horizontalAlignment: Text.AlignHCenter; text: cell.modelData.label; color: Theme.text2; font.pixelSize: 10; font.weight: Font.Bold; font.letterSpacing: 0.6 }
                    MouseArea { anchors.fill: parent; onClicked: { root.rack.selectedId = root.info.id; root.engine.setParam(root.info.id, cell.modelData.id, !parent.on) } }
                }
            }
        }
    }

    // the jack bay: a rule across the panel above the inputs, the outputs in an outlined strip of their own
    readonly property var outsP: info.ports.filter(p => p.dir === "out")
    Rectangle {
        visible: info.ports.length > 0
        x: 10; y: info.jackTop - 2; width: root.width - 20; height: root.px
        color: Theme.border
    }
    Rectangle {
        visible: root.outsP.length > 0
        readonly property real x0: root.outsP.length ? Math.min(...root.outsP.map(p => p.x)) - 21 : 0
        readonly property real y0: root.outsP.length ? Math.min(...root.outsP.map(p => p.y)) - 27 : 0
        x: x0; y: y0; radius: 5
        width: root.outsP.length ? Math.max(...root.outsP.map(p => p.x)) + 21 - x0 : 0
        height: root.outsP.length ? Math.max(...root.outsP.map(p => p.y)) + 15 - y0 : 0
        color: Theme.well; border.width: 1.5 * root.px; border.color: Theme.border
    }
    // a knob that a modulation jack moves is joined to that jack by a thin line with an arrow (CUTOFF -> CUT, FREQ -> PITCH)
    function linkedParam(portId) { return portId === "cut" ? (info.type === "noise" ? "tone" : "cutoff") : portId === "pitch" ? "freq" : "" }
    Repeater {
        model: info.ports.filter(p => p.dir === "in" && root.linkedParam(p.id) !== "" && root.cells.some(c => c.id === root.linkedParam(p.id)))
        Shape {
            id: link
            required property var modelData
            readonly property int idx: root.cells.findIndex(c => c.id === root.linkedParam(modelData.id))
            readonly property real kx: 18 + (idx % root.cols) * 54 + 27
            readonly property real ky: 40 + info.widgetH + Math.floor(idx / root.cols) * 66 + 54
            readonly property real midY: info.jackTop - 8
            readonly property real jy: modelData.y - 26
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                strokeColor: Theme.faint; strokeWidth: 1; fillColor: "transparent"
                startX: link.kx; startY: link.ky
                PathLine { x: link.kx; y: link.midY }
                PathLine { x: link.modelData.x; y: link.midY }
                PathLine { x: link.modelData.x; y: link.jy }
            }
            ShapePath { // arrowhead
                strokeWidth: 0; fillColor: Theme.faint
                startX: link.modelData.x - 3; startY: link.jy - 4
                PathLine { x: link.modelData.x + 3; y: link.jy - 4 }
                PathLine { x: link.modelData.x; y: link.jy }
                PathLine { x: link.modelData.x - 3; y: link.jy - 4 }
            }
        }
    }
    Repeater {
        model: info.ports
        Rectangle { // jack
            required property var modelData
            width: 16; height: 16; radius: 8
            x: modelData.x - 8
            y: modelData.y - 8
            color: "#0a0a0c"
            border.width: 3
            border.color: Theme.light ? "#3b3e44" : "#8a8e96"   // neutral like hardware jacks: the cable carries the colour
            Rectangle { // ring on jacks a held cable can be dropped on
                anchors.centerIn: parent
                width: 22; height: 22; radius: 11
                color: "transparent"
                border.width: 2
                border.color: root.signalColors[modelData.type]
                visible: root.rack && root.rack.pending !== null && modelData.type === root.rack.pending.type && modelData.dir !== root.rack.pending.dir
            }
            Rectangle { // ring on both ends of the cable under the mouse
                objectName: "jack-hot"
                anchors.centerIn: parent
                width: 26; height: 26; radius: 13
                color: "transparent"
                border.width: 2.5
                border.color: root.signalColors[modelData.type]
                visible: !!(root.rack && root.rack.jackHot(root.info.id, modelData.id))
                SequentialAnimation on opacity {
                    running: parent.visible
                    loops: Animation.Infinite
                    NumberAnimation { from: 1; to: 0.35; duration: 450; easing.type: Easing.InOutSine }
                    NumberAnimation { from: 0.35; to: 1; duration: 450; easing.type: Easing.InOutSine }
                }
            }
            MouseArea { // press, drag and release carry a cable
                anchors.centerIn: parent
                width: 26; height: 26
                cursorShape: Qt.CrossCursor
                hoverEnabled: true
                ToolTip.visible: containsMouse && !pressed && root.rack.pending === null
                ToolTip.delay: 500
                ToolTip.text: modelData.label + " (" + modelData.type + (modelData.dir === "in" ? " input)" : " output)") + (Help.port(modelData.id) !== "" ? "\n" + Help.port(modelData.id) : "")
                function world(m) { return mapToItem(root.parent, m.x, m.y) }
                onPressed: (m) => root.rack.startCable(root.info.id, modelData, world(m))
                onPositionChanged: (m) => { if (pressed) root.rack.moveCable(world(m)) }
                onReleased: (m) => root.rack.dropCable(world(m))
                onCanceled: root.rack.pending = null
            }
            Icon { // a waveform output is labelled with its shape
                readonly property string wave: ({ SIN: "sine", TRI: "tri", SAW: "saw", SQR: "square" })[modelData.label] || ""
                visible: wave !== ""
                name: wave; size: 12; color: Theme.text2
                anchors.horizontalCenter: parent.horizontalCenter
                y: -18
            }
            RackText { // jack name above the jack
                visible: ["SIN", "TRI", "SAW", "SQR"].indexOf(modelData.label) < 0
                text: modelData.label
                font.pixelSize: 9
                font.bold: true
                font.letterSpacing: 0.4
                color: Theme.text2
                anchors.horizontalCenter: parent.horizontalCenter
                y: -17
            }
            Rectangle { // signal light: output jacks glow when their module is active
                anchors.centerIn: parent
                width: 6; height: 6; radius: 3
                color: root.signalColors[modelData.type]
                opacity: modelData.dir === "out" ? root.glow : 0
            }
        }
    }
}
