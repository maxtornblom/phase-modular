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
    readonly property bool hasSteps: ["drums", "drumseq", "bass", "lead", "sequencer", "acidseq", "chordarp", "stepseq", "seq16"].indexOf(info.type) >= 0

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
    color: dark ? "#101012" : Theme.panel
    readonly property var face: info.face        // where everything sits (src/core/faces.ts)
    readonly property bool dark: face.dark === true   // black with light dials (AcidFace)
    readonly property bool selected: !!(root.rack && root.rack.isSelected(info.id))
    // one screen pixel at any zoom: a 1-unit line at 66 % zoom is 0.66 px and its edges come and go
    readonly property real px: 1 / Math.min(1, root.rack ? root.rack.zoom : 1)
    border.width: (selected ? 2 : 1) * px
    border.color: selected ? Qt.rgba(1, 0.35, 0.12, 0.75) : (info.locked ? Qt.darker(info.color, 1.8) : Theme.border)

    readonly property var signalColors: ({ audio: "#f08a1c", note: "#1f9fd0", mod: "#9a5fd0", clock: "#2fae55", gate: "#e0507a" })

    Loader {
        active: root.dark
        anchors.fill: parent
        sourceComponent: AcidFace { type: root.info.type; glow: root.glow; square: root.vals.wave === "square" }
    }

    RackText { // maker's mark at the bottom, like the web modules
        visible: !root.dark
        anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 12 }
        text: "PHASE"; color: Theme.faint; font.pixelSize: 10; font.weight: Font.Bold; font.letterSpacing: 2.2
    }


    // ---- knob automation: the lane of a knob (from the arrange view's automation list), the ghost value while the song plays, the knob menu ----
    function laneOf(param) {
        const list = root.engine && root.engine.arrange ? root.engine.arrange.automation : null
        if (list) for (const l of list) if (l.module === root.info.id && l.param === param) return l
        return null
    }
    function ghostOf(lane) {
        if (!lane || Prefs.songStep < 0 || !root.engine) return NaN
        const v = root.engine.call("automationValueAt", [lane, Prefs.songStep])
        return v === null || v === undefined ? NaN : v
    }
    function knobMenu(cellData, lane, sx, sy) {
        const e = root.engine, id = root.info.id, p = cellData.id
        const items = [{ heading: root.info.label + " · " + cellData.label }]
        if (p.charAt(0) !== "_") {
            items.push({ label: "Automate", disabled: lane !== null, run: () => { e.act("song.addAutomation", [id, p]); const l = e.call("song.automationLaneFor", [id, p]); if (l) Prefs.revealAutomation(l) } })
            items.push({ label: "Show lane", disabled: lane === null, run: () => Prefs.revealAutomation(lane.id) })
            items.push({ label: "Remove automation", danger: true, disabled: lane === null, run: () => e.act("song.removeAutomation", [lane.id]) })
            items.push({ sep: true })
        }
        items.push({ label: "Reset to default", run: () => { if (p === "_bpm") e.act("setGlobal", [{ bpm: cellData.def }]); else if (p === "_swing") e.act("setGlobal", [{ swing: cellData.def }]); else e.setParam(id, p, cellData.def) } })
        root.rack.menuRequested(items, sx, sy)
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
        x: 0; y: 0; width: parent.width; height: 58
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
        visible: !root.dark
        x: 14; y: 56; width: parent.width - 28; height: 7
        fillMode: Image.Tile; horizontalAlignment: Image.AlignLeft; verticalAlignment: Image.AlignTop
        sourceSize: Qt.size(7, 7)
        source: "data:image/svg+xml;utf8," + encodeURIComponent("<svg xmlns='http://www.w3.org/2000/svg' width='7' height='7'><path d='M0 7L7 0' stroke='" + Theme.dim + "' stroke-width='1'/></svg>")
    }
    Rectangle { // activity LED
        visible: !root.dark
        x: 14; y: 30; width: 8; height: 8; radius: 4
        color: info.color
        opacity: 0.18 + 0.82 * root.glow
    }

    // the part a sound source plays, as a coloured tag next to the LED (hidden when the panel is too narrow for tag and title)
    readonly property string part: ({ drums: "Drums", drumseq: "Drums", kick: "Kick", snare: "Snare", clap: "Clap", hat: "Hat", perc: "Perc", hardkick: "Kick", deepkick: "Kick", asnare: "Snare", aclap: "Clap", metal: "Hat", fmdrum: "Perc", bass: "Bass", acid: "Bass", lead: "Lead", pad: "Pad", drone: "Drone", noise: "Atmos" })[info.type] || ""
    Rectangle {
        id: partPill
        visible: !root.dark && root.part !== "" && 28 + width + 8 + titleText.implicitWidth + 14 <= root.width
        x: 28; y: 25; width: pillText.implicitWidth + 12; height: 17; radius: 4
        color: Qt.lighter(info.color, 1.15)
        RackText { id: pillText; anchors.centerIn: parent; text: root.part; color: "#16181c"; font.pixelSize: 10; font.weight: Font.Bold }
    }
    RackText { // stereo effects carry an ST tag, panned parts an L/R mark
        visible: text !== ""
        readonly property real headX: partPill.visible ? partPill.x + partPill.width + 6 : 28
        readonly property bool fits: headX + implicitWidth + 6 + titleText.implicitWidth + 12 <= root.width   // a narrow panel has no room by the title: down by the maker's mark
        x: fits ? headX : 14; y: fits ? 28 : 11
        text: (info.hasStereo && root.vals.stereo === "stereo" ? "ST" : "") + (info.hasPan && Number(root.vals.pan ?? 0) !== 0 ? (Number(root.vals.pan) < 0 ? " L" : " R") + Math.round(Math.abs(Number(root.vals.pan)) * 100) : "")
        color: Theme.dim; font.pixelSize: 10; font.weight: Font.Bold; font.letterSpacing: 0.6
    }

    RackText {
        id: titleText
        visible: !root.dark
        anchors { right: parent.right; rightMargin: 14; top: parent.top; topMargin: 23 }
        text: root.face.title
        color: Theme.text
        font.pixelSize: 16
        font.weight: Font.Bold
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

    // MULTISEQ: the A-D switch picks the track the grid and the knobs edit (the panel lists the `a_` knobs; pid() swaps
    // in the edited track's). The activity value packs the four playheads, 4 bits each.
    readonly property string editTrack: info.type === "multiseq" ? String(vals.edit ?? "a") : ""
    readonly property int editIndex: Math.max(0, "abcd".indexOf(editTrack))
    function pid(id) { return editTrack !== "" && id.startsWith("a_") ? editTrack + id.slice(1) : id }
    function cellLabel(c) { return editTrack !== "" && c.id.startsWith("a_") ? c.label.slice(2) : c.label }

    // ---- the display or editor under the title ----
    readonly property var widget: face.widget
    readonly property string widgetKind: widget ? widget.kind : ""
    Loader {
        id: widgetLoader
        active: root.widget !== null && root.widget !== undefined
        x: active ? root.widget.x : 0; y: active ? root.widget.y : 0
        width: active ? root.widget.w : 0; height: active ? root.widget.h : 0
        sourceComponent: ({ drumgrid: drumW, notes: notesW, multiseq: multiW, steps: stepsW, curve: curveW, chords: chordsW, reduction: reductionW, levels: levelsW })[root.widgetKind] || graphW
    }
    Component {
        id: drumW
        DrumGrid {
            labels: root.info.type === "chordarp" ? ["R", "3", "5", "^R", "^3", "^5"] : ["BD", "SD", "CP", "CH", "OH", "PC"]
            pattern: root.pattern
            playing: root.value
            onToggled: (lane, step) => root.engine.act("toggleDrumStep", [root.info.id, lane, step])
        }
    }
    Component {
        id: notesW
        AcidGrid {
            dark: root.dark
            rows: root.info.type === "stepseq" ? [{ l: "UP", k: "up" }, { l: "DN", k: "dn" }, { l: "ACC", k: "acc" }, { l: "RAT", k: "slide" }, { l: "GATE", k: "w" }]
                : root.info.type === "seq16" ? [{ l: "UP", k: "up" }, { l: "DN", k: "dn" }, { l: "GATE", k: "w" }]
                : [{ l: "UP", k: "up" }, { l: "DN", k: "dn" }, { l: "ACC", k: "acc" }, { l: "SLD", k: "slide" }, { l: "ON", k: "w" }]
            pattern: root.pattern
            playing: root.value
            length: Number(root.vals.length ?? 16)
            onEdited: (step, part) => root.engine.act("setNoteStep", [root.info.id, step, part])
        }
    }
    Component {
        id: multiW
        Item {
            Row { // the track the grid and the knobs edit
                x: 32; spacing: 5
                Repeater {
                    model: ["a", "b", "c", "d"]
                    Rectangle {
                        required property string modelData
                        readonly property bool current: root.editTrack === modelData
                        width: 40; height: 18; radius: 3
                        color: current ? Theme.accent : Theme.cell; border.width: 1; border.color: current ? Theme.accent : hTrack.hovered ? Theme.accent : Theme.cellLine
                        RackText { anchors.centerIn: parent; text: parent.modelData.toUpperCase(); color: parent.current ? "#16181c" : Theme.text; font.pixelSize: 10; font.weight: Font.Bold }
                        HoverHandler { id: hTrack; cursorShape: Qt.PointingHandCursor }
                        MouseArea { anchors.fill: parent; onClicked: { root.rack.selectedId = root.info.id; root.engine.setParam(root.info.id, "edit", parent.modelData) } }
                    }
                }
            }
            AcidGrid {
                y: 26; width: parent.width; height: parent.height - 26
                rows: [{ l: "UP", k: "up" }, { l: "DN", k: "dn" }, { l: "ACC", k: "vacc" }, { l: "SLD", k: "slide" }, { l: "TIE", k: "tie" }, { l: "RAT", k: "rat" }, { l: "GATE", k: "w" }]
                velocity: true
                offset: root.editIndex * 16
                pattern: root.pattern
                playing: root.value < 0 ? -1 : (root.value >> (4 * root.editIndex)) & 15
                length: Number(root.vals[root.editTrack + "_len"] ?? 16)
                onEdited: (step, part) => root.engine.act("setNoteStep", [root.info.id, step, part])
            }
        }
    }
    Component {
        id: stepsW
        Item {
            readonly property bool own: root.pattern.kind === "notes"
            StepStrip { // a line of its own to edit
                visible: parent.own; width: parent.width
                pattern: root.pattern; color: Theme.cellOn; playing: root.value
                onToggled: (step) => root.engine.act("toggleNoteStep", [root.info.id, step])
            }
            Row { // played by a style: the 16 steps, the playing one lit
                visible: !parent.own; y: 16; spacing: 3
                Repeater {
                    model: 16
                    Rectangle { required property int index; width: (root.widget.w - 15 * 3) / 16; height: 16; radius: 2; color: root.value >= 0 && index === root.value % 16 ? Theme.accent : Theme.cell; border.width: 1; border.color: Theme.cellLine }
                }
            }
        }
    }
    Component { id: curveW; FilterCurve { mode: root.info.type; cutoff: Number(root.vals.cutoff ?? 1000); res: Number(root.vals.res ?? 1) } }
    Component { id: chordsW; ChordStrip { engine: root.engine; color: root.info.color } }
    Component {
        id: reductionW
        Rectangle {
            id: grBox
            radius: 3; color: Theme.display; border.width: 1; border.color: Theme.displayLine
            property real gr: 0
            FrameAnimation { running: Prefs.showMeters; onTriggered: grBox.gr = root.engine ? root.engine.meter(root.info.id) : 0 }
            Rectangle { x: 3; y: 3; height: parent.height - 6; radius: 2; color: Theme.accent; opacity: 0.55; width: (parent.width - 6) * Math.min(1, Math.max(0, -grBox.gr / 24)) }
            RackText { anchors.centerIn: parent; text: Number(root.vals.ratio ?? 4).toFixed(1) + ":1  ·  GR " + Math.min(0, grBox.gr).toFixed(1) + " dB"; color: Theme.text; font.pixelSize: 10; font.weight: Font.Bold }
        }
    }
    Component {
        id: levelsW
        Item { // the rack's output, left and right
            Repeater {
                model: 2
                Item {
                    required property int index
                    x: root.width / 2 - 16 - 15 + index * 16; width: 13; height: 118
                    Rectangle { anchors.fill: parent; radius: 2; color: Theme.display; border.width: 1; border.color: Theme.displayLine }
                    Rectangle {
                        readonly property real lv: root.engine ? Math.max(0, Math.min(1, 1 + 20 * Math.log10(Math.max(1e-4, index ? root.engine.levelR : root.engine.levelL)) / 48)) : 0
                        x: 2; width: 9; height: 112 * lv; y: 115 - height; color: lv > 0.94 ? Theme.accent : "#23a047"
                    }
                    RackText { anchors.horizontalCenter: parent.horizontalCenter; y: 121; text: index ? "R" : "L"; color: Theme.text; font.pixelSize: 10; font.weight: Font.Bold }
                }
            }
        }
    }
    Component { id: graphW; PanelGraph { kind: root.widgetKind; vals: root.vals; playing: root.value } }

    /** A value the way the display and the menus write it. */
    readonly property var notes: ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]
    function shown(id) {
        if (id === "_bpm") return String(Math.round(Number(root.engine.globals.bpm || 128)))
        if (id === "root" && info.type === "quantizer") return notes[((Math.round(Number(vals.root ?? 0)) % 12) + 12) % 12]
        const c = cells.find(p => p.id === id)
        if (!c) return ""
        const k = pid(id)
        if (c.kind === "knob") {
            const v = cellValue(k, c.def)
            return c.int ? String(Math.round(v)) : c.unit === "Hz" ? (v >= 1000 ? (v / 1000).toFixed(1) + " kHz" : Math.round(v) + " Hz") : Math.abs(c.max) <= 2 ? String(Math.round(v * 100)) : v.toFixed(1)
        }
        const v = vals[k] !== undefined ? vals[k] : c.def, o = c.options.find(q => q.value === v)
        return (o ? o.label : String(v)).toUpperCase()
    }
    Rectangle { // the display: the setting that says most about the module
        visible: root.face.display !== ""
        x: 14; y: 74; width: root.width - 28; height: 30; radius: 3
        color: Theme.display; border.width: 1; border.color: Theme.displayLine
        RackText {
            anchors.fill: parent; anchors.leftMargin: 6; anchors.rightMargin: 6
            horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter; elide: Text.ElideRight
            text: { root.vals; return root.face.display.replace(/\{(\w+)\}/g, (m, id) => root.shown(id)).replace("PATCH PATCH", "SONG KEY").replace("PATCH", "SONG KEY") }
            color: Theme.text; font.pixelSize: 10; font.weight: Font.Bold; font.letterSpacing: 0.4
        }
    }
    Loader { // eight steps of sliders and cells
        active: !!root.face.banks
        x: active ? root.face.banks.x : 0; width: active ? root.face.banks.w : 0
        sourceComponent: SliderBank { bank: root.face.banks; box: root; playing: root.value < 0 ? -1 : root.value % 8 }
    }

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
            readonly property var at: root.face.controls[modelData.id] || null   // {x, y: its centre, k: the kind of control, r: a dial's radius}
            readonly property bool dial: at !== null && at.r !== undefined
            visible: at !== null
            width: dial ? Math.max(66, 2 * at.r + 40) : at && at.k === "hero" ? 86 : at && at.k === "big" ? 70 : 58
            height: 66
            x: at ? at.x - width / 2 : 0
            y: !at ? 0 : dial ? at.y - at.r - 14 : at.y - (at.k === "hero" ? 44 : at.k === "big" ? 36 : at.k === "slider" ? 78 : 28)

            Loader {
                sourceComponent: !cell.at ? null : cell.at.k === "slider" ? sliderC : cell.at.k === "wave" ? waveC : cell.modelData.kind === "knob" ? knobC : cell.modelData.kind === "select" || cell.dial ? switchC : toggleC
            }
            Component {
                id: knobC
                Knob {
                    label: root.cellLabel(cell.modelData)
                    value: root.cellValue(root.pid(cell.modelData.id), cell.modelData.def)
                    minimum: cell.modelData.min; maximum: cell.modelData.max; def: cell.modelData.def
                    exp: cell.modelData.curve === "exp"; isInt: cell.modelData.int; unit: cell.modelData.unit
                    dial: cell.dial ? cell.at.r : 0
                    face: cell.dial ? "" : cell.at.k
                    labelAbove: dial > 40
                    ring: !cell.dial ? "transparent" : cell.modelData.id === "cutoff" ? "#6fd05a" : cell.modelData.id === "accent" ? "#e23b30" : "transparent"
                    help: Help.param(root.pid(cell.modelData.id), root.info.type)
                    onMoved: (v) => {
                        if (cell.modelData.id === "_bpm") root.engine.act("setGlobal", [{ bpm: v }])
                        else if (cell.modelData.id === "_swing") root.engine.act("setGlobal", [{ swing: v }])
                        else root.engine.setParam(root.info.id, root.pid(cell.modelData.id), v)
                    }
                    readonly property var lane: root.laneOf(root.pid(cell.modelData.id))
                    automated: lane !== null
                    ghost: lane !== null ? root.ghostOf(lane) : NaN
                    onMenuRequested: (sx, sy) => root.knobMenu(Object.assign({}, cell.modelData, { id: root.pid(cell.modelData.id), label: root.pid(cell.modelData.id) === cell.modelData.id ? cell.modelData.label : root.editTrack.toUpperCase() + " " + root.cellLabel(cell.modelData) }), lane, sx, sy)
                    onPressedDown: { root.rack.selectedId = root.info.id; if (lane !== null) root.engine.act("song.holdAutomation", [lane.id, true]) }   // while the knob is held the user hears the knob, not the lane
                    onReleased: if (lane !== null) root.engine.act("song.holdAutomation", [lane.id, false])
                }
            }
            Component { // a switch of a faced panel: a dial with a stop per option
                id: switchC
                Knob {
                    readonly property var opts: cell.modelData.kind === "toggle" ? [{ value: false, label: "OFF" }, { value: true, label: "ON" }] : cell.modelData.options
                    readonly property var cur: root.vals[root.pid(cell.modelData.id)] !== undefined ? root.vals[root.pid(cell.modelData.id)] : cell.modelData.def
                    function indexIn(v) { for (let i = 0; i < opts.length; ++i) if (opts[i].value === v) return i; return 0 }
                    dial: cell.dial ? cell.at.r : 0
                    face: cell.dial ? "" : cell.at.k
                    listOnClick: opts.length > 3
                    label: root.cellLabel(cell.modelData)
                    texts: opts.map(o => o.label.toUpperCase())
                    value: indexIn(cur); minimum: 0; maximum: opts.length - 1; def: indexIn(cell.modelData.def); isInt: true
                    help: Help.param(cell.modelData.id, root.info.type)
                    onMoved: (v) => { if (opts[v].value !== cur) root.engine.setParam(root.info.id, root.pid(cell.modelData.id), opts[v].value) }
                    onMenuRequested: (sx, sy) => root.rack.menuRequested(opts.map((o, i) => ({ label: o.label, checked: i === value, run: () => root.engine.setParam(root.info.id, root.pid(cell.modelData.id), o.value) })), sx, sy)
                    onPressedDown: root.rack.selectedId = root.info.id
                }
            }
            Component { // SAW / SQR: two lit rings
                id: waveC
                Row {
                    x: 4; y: 18; spacing: 6
                    Repeater {
                        model: cell.modelData.options
                        Item {
                            id: ringItem
                            required property var modelData
                            readonly property bool on: (root.vals.wave !== undefined ? root.vals.wave : cell.modelData.def) === modelData.value
                            width: 26; height: 46
                            Rectangle {
                                anchors.horizontalCenter: parent.horizontalCenter
                                y: 3; width: 18; height: 18; radius: 9
                                color: "#101012"; border.width: 3; border.color: ringMouse.containsMouse ? Theme.accent : "#f1efe8"
                                Rectangle { anchors.centerIn: parent; width: 8; height: 8; radius: 4; color: Theme.accent; visible: ringItem.on }
                            }
                            RackText { y: 27; width: parent.width; horizontalAlignment: Text.AlignHCenter; text: ringItem.modelData.label.toUpperCase(); color: "#f1efe8"; font.pixelSize: 10; font.weight: Font.Bold; font.letterSpacing: 0.4 }
                            MouseArea { id: ringMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: { root.rack.selectedId = root.info.id; root.engine.setParam(root.info.id, "wave", ringItem.modelData.value) } }
                        }
                    }
                }
            }
            Component {
                id: sliderC
                Fader1 {
                    readonly property var p: cell.modelData
                    readonly property real v: root.cellValue(p.id, p.def)
                    readonly property var lane: root.laneOf(p.id)
                    x: (cell.width - width) / 2
                    label: p.label.replace("LVL ", "").replace("MASTER", "M"); help: Help.param(p.id, root.info.type); automated: lane !== null
                    text: Math.abs(p.max) <= 1 && p.unit === "" ? String(Math.round(v * 100)) : p.unit === "s" && v < 1 ? Math.round(v * 1000) + "ms" : v.toFixed(2) + p.unit
                    n: p.curve === "exp" ? Math.log(v / p.min) / Math.log(p.max / p.min) : (v - p.min) / (p.max - p.min)
                    onTurned: (t) => root.engine.setParam(root.info.id, p.id, Math.round((p.curve === "exp" ? p.min * Math.pow(p.max / p.min, t) : p.min + t * (p.max - p.min)) * 10000) / 10000)
                    onReset: root.engine.setParam(root.info.id, p.id, p.def)
                    onPressedDown: { root.rack.selectedId = root.info.id; if (lane !== null) root.engine.act("song.holdAutomation", [lane.id, true]) }
                    onReleased: if (lane !== null) root.engine.act("song.holdAutomation", [lane.id, false])
                    onMenuRequested: (sx, sy) => root.knobMenu(p, lane, sx, sy)
                }
            }
            Component {
                id: toggleC
                Item {
                    width: 58; height: 66
                    readonly property bool on: root.vals[root.pid(cell.modelData.id)] !== undefined ? root.vals[root.pid(cell.modelData.id)] === true : cell.modelData.def === true
                    Rectangle { // a small switch: the block slides over and lights
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: 20; width: 34; height: 17; radius: 3
                        color: Theme.light ? "#d9dad5" : "#33363d"; border.width: 1; border.color: hTg.hovered ? Theme.accent : Theme.plateLine
                        HoverHandler { id: hTg; cursorShape: Qt.PointingHandCursor }
                        Rectangle { x: parent.parent.on ? 20 : 3; y: 3; width: 11; height: 11; radius: 2; color: parent.parent.on ? "#ff3d1f" : Theme.light ? "#8a8c87" : "#8b8f98"; Behavior on x { NumberAnimation { duration: 90 } } }
                    }
                    RackText { y: 52; width: parent.width; horizontalAlignment: Text.AlignHCenter; text: root.cellLabel(cell.modelData); color: Theme.text; font.pixelSize: 10; font.weight: Font.Bold; font.letterSpacing: 0.4 }
                    MouseArea {
                        anchors.fill: parent; hoverEnabled: true
                        ToolTip.visible: containsMouse; ToolTip.delay: 700; ToolTip.text: Help.param(cell.modelData.id, root.info.type)
                        onClicked: { root.rack.selectedId = root.info.id; root.engine.setParam(root.info.id, root.pid(cell.modelData.id), !parent.on) }
                    }
                }
            }
        }
    }

    // ---- the jacks: a rule above them, the outputs on their plate, a line from a knob to the jack that moves it ----
    Rectangle {
        visible: root.face.rule > 0
        x: 14; y: root.face.rule; width: root.width - 28; height: root.px
        color: Theme.plateLine
    }
    Loader {
        active: !!root.face.plate
        x: active ? root.face.plate[0] : 0; y: active ? root.face.plate[1] : 0
        width: active ? root.face.plate[2] : 0; height: active ? root.face.plate[3] : 0
        sourceComponent: PanelPlate {}
    }
    Repeater {
        model: root.face.lines
        Item {
            required property var modelData
            x: modelData[0]; y: modelData[1]
            Rectangle { x: -4; y: root.face.rule - parent.y - 2; width: 8; height: 5; color: Theme.panel }   // the rule makes way
            Rectangle { x: -width / 2; width: root.px; height: modelData[2] - modelData[1]; color: Theme.dim }
            Rectangle { x: -2; y: -2; width: 4; height: 4; radius: 2; color: Theme.dim }
            Rectangle { x: -2; y: modelData[2] - modelData[1] - 2; width: 4; height: 4; radius: 2; color: Theme.dim }
        }
    }
    Repeater {
        model: info.ports
        Rectangle { // jack
            required property var modelData
            width: 25; height: 25; radius: 12.5
            x: modelData.x - 12.5
            y: modelData.y - 12.5
            color: Theme.light ? "#a3a39c" : "#6f7178"
            border.width: 1.5
            border.color: Theme.light ? "#5f605b" : "#9a9ca2"   // neutral like hardware jacks: the cable carries the colour
            Rectangle { anchors.centerIn: parent; width: 16; height: 16; radius: 8; color: "#060607"; border.width: 2; border.color: "#2c2d30" }
            Rectangle { // ring on jacks a held cable can be dropped on
                anchors.centerIn: parent
                width: 30; height: 30; radius: 15
                color: "transparent"
                border.width: 2
                border.color: root.signalColors[modelData.type]
                visible: root.rack && root.rack.pending !== null && modelData.type === root.rack.pending.type && modelData.dir !== root.rack.pending.dir
            }
            Rectangle { // ring on both ends of the cable under the mouse
                objectName: "jack-hot"
                anchors.centerIn: parent
                width: 34; height: 34; radius: 17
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
                name: wave; size: 14; color: Theme.text
                anchors.horizontalCenter: parent.horizontalCenter
                y: -17
            }
            RackText { // jack name above the jack
                visible: ["SIN", "TRI", "SAW", "SQR"].indexOf(modelData.label) < 0 && !root.face.lines.some(l => l[3] === modelData.id)   // (a knob's own jack: the line says it)
                text: modelData.label
                font.pixelSize: 9
                font.bold: true
                font.letterSpacing: 0.4
                color: !root.dark ? Theme.text : modelData.dir === "out" ? "#141416" : "#f1efe8"
                anchors.horizontalCenter: parent.horizontalCenter
                y: root.dark ? 28 : -15
            }
            Rectangle { // signal light: output jacks glow when their module is active
                anchors.centerIn: parent
                width: 7; height: 7; radius: 3.5
                color: root.signalColors[modelData.type]
                opacity: modelData.dir === "out" ? root.glow : 0
            }
        }
    }
}
