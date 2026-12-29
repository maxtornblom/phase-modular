import QtQuick
import "lettering.mjs" as Lettering

// One module: a metal front panel in its family's finish (Skin.finish), screwed to the rails. The name at the top, displays
// and controls under it, the jacks at the bottom with the outputs on a filled field (positions: src/core/faces.ts).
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
        function onQuieted(id) { if (id === root.info.id) root.value = -1 } // or the step cursor stays where it was
    }

    x: pos ? pos.x : info.x
    y: pos ? pos.y : info.y
    width: info.w
    height: info.h
    readonly property string family: Skin.familyOf[info.type] || "other"
    readonly property var metal: Skin.finishes[family]
    readonly property color lettering: metal.print
    readonly property color plate: metal.panel
    readonly property bool darkPanel: plate.hslLightness < 0.5
    readonly property var face: info.face        // where everything sits (src/core/faces.ts)
    readonly property bool acidFace: face.dark === true   // the acid modules: their own lines (AcidFace), jack names under the jacks
    gradient: Gradient { // light falling on the metal from above
        GradientStop { position: 0; color: Qt.lighter(root.plate, root.darkPanel ? 1.22 : 1.045) }
        GradientStop { position: 0.3; color: root.plate }
        GradientStop { position: 1; color: Qt.darker(root.plate, 1.07) }
    }
    readonly property bool selected: !!(root.rack && root.rack.isSelected(info.id))
    // one screen pixel at any zoom: a 1-unit line at 66 % zoom is 0.66 px and its edges come and go
    readonly property real px: 1 / Math.min(1, root.rack ? root.rack.zoom : 1)

    readonly property var signalColors: root.rack ? root.rack.signalColors : ({})

    Image { anchors.fill: parent; source: "art/brushed.png"; fillMode: Image.Tile; horizontalAlignment: Image.AlignLeft; verticalAlignment: Image.AlignTop }
    // the edges: lit on the left and along the top, dark on the right and at the bottom, so neighbours part
    Rectangle { width: parent.width; height: root.px; color: "#FFFFFF"; opacity: root.darkPanel ? 0.22 : 0.6 }
    Rectangle { width: root.px; height: parent.height; color: "#FFFFFF"; opacity: root.darkPanel ? 0.2 : 0.7 }
    Rectangle { x: parent.width - width; width: 1.4 * root.px; height: parent.height; color: "#000000"; opacity: root.darkPanel ? 0.75 : 0.5 }
    Rectangle { y: parent.height - height; width: parent.width; height: root.px; color: "#000000"; opacity: 0.5 }
    Loader { active: root.acidFace; sourceComponent: AcidFace { type: root.info.type; width: root.width; lettering: root.lettering; field: root.metal.field } }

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

    // drag the module by its head or by its bare foot
    Repeater {
        model: [[0, 66], [466, root.height - 466]]
        MouseArea {
        required property var modelData
        y: modelData[0]; width: root.width; height: modelData[1]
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

    }
    readonly property bool fixed: info.type === "output" || info.type === "masterin" || info.type === "masterout"
    HoverHandler { id: boxHover }
    Rectangle { // lock, duplicate and delete: under the name, on the right (shown on hover, when selected or locked), clear of the controls and of most cables
        id: actionBar
        visible: !root.fixed && (boxHover.hovered || barHover.hovered || (root.selected && root.rack.selectionCount <= 1) || info.locked === true)
        z: 30
        width: actions.width + 6; height: 23; radius: 3
        x: root.width - width - 5; y: 43
        color: Skin.ink; border.width: 1; border.color: Skin.border
        HoverHandler { id: barHover }
        Row {
            id: actions
            x: 3; anchors.verticalCenter: parent.verticalCenter; spacing: 0
            Repeater {
                model: [{ i: "lock", t: "Lock: Random leaves it alone", a: "toggleLock" }, { i: "copy", t: "Duplicate (Ctrl+D)", a: "duplicateModule" }, { i: "x", t: "Delete (Del)", a: "removeModule" }]
                Rectangle {
                    required property var modelData
                    readonly property bool on: modelData.a === "toggleLock" && root.info.locked === true
                    width: 21; height: 19; radius: 2
                    color: hb.containsMouse ? Skin.hover : "transparent"
                    Icon { anchors.centerIn: parent; name: modelData.i === "lock" && !parent.on ? "unlock" : modelData.i; size: 13; color: parent.on || hb.containsMouse ? Skin.lit : Skin.dim }
                    MouseArea {
                        id: hb; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        Tip { shown: hb.containsMouse; text: modelData.t }
                        onClicked: { if (modelData.a === "removeModule" && root.rack.isSelected(root.info.id)) root.rack.select(root.info.id, true); root.engine.act(modelData.a, [root.info.id]) }
                    }
                }
            }
        }
    }

    // ---- the head: a lamp between the screws, the name, under it the part it plays, stereo and pan ----
    // the part a sound source plays (hidden when its name says the same)
    readonly property string part: ({ drums: "Drums", drumseq: "Drums", kick: "Kick", snare: "Snare", clap: "Clap", hat: "Hat", perc: "Perc", hardkick: "Kick", deepkick: "Kick", asnare: "Snare", aclap: "Clap", metal: "Hat", fmdrum: "Perc", bass: "Bass", acid: "Bass", lead: "Lead", pad: "Pad", drone: "Drone", noise: "Atmos" })[info.type] || ""
    readonly property string name: Lettering.moduleName(face.title)
    Rectangle { // the lamp: lights as the module plays
        x: root.width / 2 - 4; y: 7; width: 8; height: 8; radius: 4
        color: "#1B1312"; border.width: 1; border.color: root.darkPanel ? "#8A8C8F" : "#55575A"
        Rectangle { anchors.centerIn: parent; width: 6; height: 6; radius: 3; color: root.family === "seq" || root.family === "mod" ? "#4FD873" : Skin.led; opacity: root.glow; visible: opacity > 0 }
    }
    RackText { // the name, a little smaller where the panel is narrow
        id: titleText
        x: 5; y: 18; width: root.width - 10; height: 24
        horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter; elide: Text.ElideRight
        text: root.name
        color: root.lettering
        font.pixelSize: Math.max(12, Math.min(root.width > 400 ? 21 : 19, Math.floor((root.width - 14) / Math.max(1, nameSize.advanceWidth) * 100)))
        font.weight: Font.Medium
        font.letterSpacing: 0.2
    }
    RackText {
        x: 12; y: 43; width: root.width - 24
        horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight
        visible: text !== "" && !(actionBar.visible && root.width < 260)
        text: [root.name.toLowerCase().indexOf(root.part.toLowerCase()) >= 0 ? "" : root.part,
            info.hasStereo && root.vals.stereo === "stereo" ? "Stereo" : "",
            info.hasPan && Number(root.vals.pan ?? 0) !== 0 ? (Number(root.vals.pan) < 0 ? "L" : "R") + Math.round(Math.abs(Number(root.vals.pan)) * 100) : ""].filter(t => t !== "").join("  ·  ")
        color: root.lettering; opacity: 0.75; font.pixelSize: 11; font.weight: Font.Medium
    }
    TextMetrics { id: nameSize; text: root.name; font.family: titleText.font.family; font.pixelSize: 100; font.weight: Font.Medium }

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
    PanelPlate { // under it (the pictures bring their own)
        visible: widgetLoader.active && ["drumgrid", "notes", "multiseq", "steps", "chords", "levels"].indexOf(root.widgetKind) >= 0
        x: widgetLoader.x - 8; y: widgetLoader.y - 6; width: widgetLoader.width + 16; height: widgetLoader.height + 12
    }
    Loader {
        id: widgetLoader
        active: root.widget !== null && root.widget !== undefined
        readonly property real grow: ["curve", "eq", "dualfilter", "carve", "euclid", "reduction", "shape"].indexOf(root.widgetKind) >= 0 ? 8 : 0   // a picture is its own plate: as wide as the others
        x: active ? root.widget.x - grow : 0; y: active ? root.widget.y : 0
        width: active ? root.widget.w + 2 * grow : 0; height: active ? root.widget.h : 0
        sourceComponent: ({ drumgrid: drumW, notes: notesW, multiseq: multiW, steps: stepsW, curve: curveW, chords: chordsW, reduction: reductionW, shape: ["adsr", "duck"].indexOf(root.info.type) >= 0 ? shapeW : scopeW, levels: levelsW })[root.widgetKind] || graphW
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
        Item {
        id: noteEditor
        // an Acid Seq of several bars: one of them at a time, with a button for each
        readonly property int bars: root.info.type === "acidseq" ? Math.max(1, Math.ceil(Math.min(Number(root.vals.length ?? 16), (root.pattern.steps || []).length) / 16)) : 1
        property int bar: 0
        readonly property int shown: Math.min(bar, bars - 1)
        Row {
            objectName: "acidBars"
            visible: noteEditor.bars > 1; x: 32; y: -72; spacing: 5
            Repeater {
                model: noteEditor.bars
                Rectangle {
                    required property int index
                    readonly property bool current: noteEditor.shown === index
                    readonly property bool now: root.value >= 0 && Math.floor(root.value / 16) === index
                    width: 26; height: 20; radius: 2.5
                    color: current ? Skin.led : Skin.cell; border.width: 1; border.color: now ? Skin.lit : Skin.ink
                    RackText { anchors.centerIn: parent; text: parent.index + 1; color: parent.current ? Skin.ink : Skin.lit; font.pixelSize: 11; font.weight: Font.Bold }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { root.rack.selectedId = root.info.id; noteEditor.bar = parent.index } }
                }
            }
        }
        AcidGrid {
            anchors.fill: parent
            offset: noteEditor.shown * 16
            rows: root.info.type === "stepseq" ? [{ l: "UP", k: "up" }, { l: "DN", k: "dn" }, { l: "ACC", k: "acc" }, { l: "RAT", k: "slide" }, { l: "GATE", k: "w" }]
                : root.info.type === "seq16" ? [{ l: "UP", k: "up" }, { l: "DN", k: "dn" }, { l: "GATE", k: "w" }]
                : [{ l: "UP", k: "up" }, { l: "DN", k: "dn" }, { l: "ACC", k: "acc" }, { l: "SLD", k: "slide" }, { l: "ON", k: "w" }]
            pattern: root.pattern
            playing: noteEditor.bars === 1 ? root.value : Math.floor(root.value / 16) === noteEditor.shown ? root.value % 16 : -1
            length: Math.min(16, Number(root.vals.length ?? 16) - offset)
            onEdited: (step, part) => root.engine.act("setNoteStep", [root.info.id, step, part])
        }
        }
    }
    Component {
        id: multiW
        Item {
            id: quad
            readonly property int len: Number(root.vals[root.editTrack + "_len"] ?? 16)
            property int bar: 0
            readonly property int shown: len > 16 ? bar : 0
            readonly property int first: root.editIndex * 16 + shown * 64                                 // where this bar is saved
            readonly property bool written: (root.pattern.steps || []).length > 64                       // (else a second bar is the first one again)
            readonly property int pos: root.value < 0 ? -1 : (root.value >> (5 * root.editIndex)) & 31
            Row { // the two bars of a line longer than one
                objectName: "quadBars"
                visible: quad.len > 16; x: 236; spacing: 5
                Repeater {
                    model: 2
                    Rectangle {
                        required property int index
                        readonly property bool current: quad.shown === index
                        width: 26; height: 20; radius: 2.5
                        color: current ? Skin.led : Skin.cell; border.width: 1; border.color: quad.pos >= 0 && quad.pos >> 4 === index ? Skin.lit : Skin.ink
                        RackText { anchors.centerIn: parent; text: parent.index + 1; color: parent.current ? Skin.ink : Skin.lit; font.pixelSize: 11; font.weight: Font.Bold }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { root.rack.selectedId = root.info.id; quad.bar = parent.index } }
                    }
                }
            }
            Row { // the track the grid and the knobs edit
                x: 32; spacing: 5
                Repeater {
                    model: ["a", "b", "c", "d"]
                    Rectangle {
                        required property string modelData
                        readonly property bool current: root.editTrack === modelData
                        width: 40; height: 20; radius: 2.5
                        color: current ? Skin.led : hTrack.hovered ? Skin.cellLine : Skin.cell
                        RackText { anchors.centerIn: parent; text: parent.modelData.toUpperCase(); color: parent.current ? Skin.ink : Skin.text; font.pixelSize: 11; font.weight: Font.Bold }
                        HoverHandler { id: hTrack; cursorShape: Qt.PointingHandCursor }
                        MouseArea { anchors.fill: parent; onClicked: { root.rack.selectedId = root.info.id; root.engine.setParam(root.info.id, "edit", parent.modelData) } }
                    }
                }
            }
            AcidGrid {
                objectName: "quadGrid"
                y: 26; width: parent.width; height: parent.height - 26
                rows: [{ l: "UP", k: "up" }, { l: "DN", k: "dn" }, { l: "ACC", k: "vacc" }, { l: "SLD", k: "slide" }, { l: "TIE", k: "tie" }, { l: "RAT", k: "rat" }, { l: "GATE", k: "w" }]
                velocity: true
                offset: quad.written ? quad.first : root.editIndex * 16
                pattern: root.pattern
                playing: quad.pos >= 0 && quad.pos >> 4 === quad.shown ? quad.pos & 15 : -1
                length: Math.min(16, quad.len - 16 * quad.shown)
                onEdited: (step, part) => root.engine.act("setNoteStep", [root.info.id, quad.first + step - offset, part])
            }
        }
    }
    Component {
        id: stepsW
        Item {
            readonly property bool own: root.pattern.kind === "notes"
            StepStrip { // a line of its own to edit
                visible: parent.own; width: parent.width
                pattern: root.pattern; color: Skin.cellOn; playing: root.value
                onToggled: (step) => root.engine.act("toggleNoteStep", [root.info.id, step])
            }
            Row { // played by a style: the 16 steps, the playing one lit
                visible: !parent.own; y: 16; spacing: 3
                Repeater {
                    model: 16
                    Rectangle { required property int index; width: (root.widget.w - 15 * 3) / 16; height: 16; radius: 2.5; color: root.value >= 0 && index === root.value % 16 ? Skin.lit : index % 4 === 0 ? Skin.cellLine : Skin.cell }
                }
            }
        }
    }
    Component { id: curveW; FilterCurve { mode: root.info.type; cutoff: Number(root.vals.cutoff ?? 1000); res: Number(root.vals.res ?? 1) } }
    Component { id: chordsW; ChordStrip { engine: root.engine; color: Skin.led } }
    Component {
        id: reductionW
        ShapeGraph { // the curve, and along the bottom how far it is turning the sound down now
            id: grBox
            engine: root.engine; module: root.info.id; kind: "compressor"; vals: root.vals; params: root.info.params
            caption: Number(root.vals.ratio ?? 4).toFixed(1) + ":1  ·  GR " + Math.min(0, gr).toFixed(1) + " dB"
            property real gr: 0
            FrameAnimation { running: Prefs.showMeters; onTriggered: grBox.gr = root.engine ? root.engine.meter(root.info.id) : 0 }
            Rectangle { x: 3; y: parent.height - 6; height: 3; radius: 1.5; color: Skin.led; width: (parent.width - 6) * Math.min(1, Math.max(0, -grBox.gr / 24)) }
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
                    Rectangle { anchors.fill: parent; radius: 1.5; color: Skin.cell }
                    Rectangle {
                        readonly property real lv: root.engine ? Math.max(0, Math.min(1, 1 + 20 * Math.log10(Math.max(1e-4, index ? root.engine.levelR : root.engine.levelL)) / 48)) : 0
                        x: 2; width: 9; radius: 1; height: 114 * lv; y: 116 - height; color: lv > 0.94 ? Skin.led : "#4FD873"
                    }
                    RackText { anchors.horizontalCenter: parent.horizontalCenter; y: 121; text: index ? "R" : "L"; color: Skin.text; font.pixelSize: 11; font.weight: Font.Bold }
                }
            }
        }
    }
    Component { // the sound of the module, passing by
        id: scopeW
        Item {
            PanelPlate { anchors.fill: parent }
            ScopeView {
                id: live
                objectName: "scope-view"
                // an LFO or envelope: two of its cycles in sight, as far as the engine's columns (15 ms each) reach back
                readonly property int columns: Math.max(2, Math.floor(width))
                readonly property real cycle: root.info.type === "lfo" ? Number(root.vals.rate ?? 4) * 60 / Number((root.engine && root.engine.globals.bpm) || 128)
                    : Number(root.vals.rise ?? 0.05) + Number(root.vals.fall ?? 0.4)
                control: ["lfo", "risefall", "gaterule", "funnel", "quantizer"].indexOf(root.info.type) >= 0
                unipolar: root.info.type === "risefall" || root.info.type === "gaterule"
                melody: root.info.type === "funnel" || root.info.type === "quantizer"
                stretch: root.info.type === "lfo" || root.info.type === "risefall" ? Math.max(1, Math.min(Math.floor(992 / columns), Math.ceil(2 * cycle / (columns * 0.015)))) : 1
                x: 6; y: 6; width: parent.width - 12; height: parent.height - 12 - (words.visible ? 13 : 0)
                engine: root.engine; module: root.info.id; color: Skin.led; zoom: words.k
                // (an LFO runs on in the engine after Stop: its display empties and sleeps all the same)
                running: Prefs.showMeters && (!live.control || !!(root.engine && root.engine.playing))
                standing: ["drone", "noise"].indexOf(root.info.type) >= 0
            }
            RackText {
                id: words
                visible: text !== ""
                x: parent.width - width - 9; y: parent.height - height - 3
                text: root.face.caption !== "" ? root.told(root.face.caption) : ""; color: Skin.led; font.pixelSize: 11; font.weight: Font.DemiBold
            }
        }
    }
    Component { id: shapeW; ShapeGraph { engine: root.engine; module: root.info.id; kind: root.info.type; vals: root.vals; params: root.info.params; caption: root.face.caption !== "" ? root.told(root.face.caption) : root.info.type === "adsr" && root.vals.long === true ? "x20" : ""; bpm: kind === "duck" && root.engine ? Number(root.engine.globals.bpm || 128) : 128 } }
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
    readonly property bool talks: info.type === "robottalk"   // its display is a field to type in
    /** The words of a display with the settings filled in. */
    function told(words) { root.vals; return Lettering.sentence(words.replace(/\{(\w+)\}/g, (m, id) => root.shown(id)).replace("PATCH PATCH", "SONG KEY").replace("PATCH", "SONG KEY")) }
    Rectangle { // the display: the setting that says most about the module
        visible: root.face.display !== ""
        x: 14; y: 74; width: root.width - 28; height: 30; radius: 3
        color: Skin.display; border.width: 1; border.color: Skin.displayLine
        RackText {
            anchors.fill: parent; anchors.leftMargin: 6; anchors.rightMargin: 6
            horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter; elide: Text.ElideRight
            visible: !writing.open
            text: root.talks && root.vals.text ? root.vals.text : root.told(root.face.display)
            color: Skin.led; font.pixelSize: 12; font.weight: Font.DemiBold; font.letterSpacing: 0.3
        }
        Loader { // Robot Talk: a click on the display, and it is a field to type in
            id: writing
            readonly property bool open: item !== null && item.open
            active: root.talks; anchors.fill: parent
            sourceComponent: Item {
                readonly property bool open: spoken.visible
                HoverHandler { id: overDisplay; cursorShape: Qt.IBeamCursor }
                Rectangle { visible: overDisplay.hovered || spoken.visible; anchors.fill: parent; radius: 3; color: "transparent"; border.width: 1; border.color: Skin.led }
                Tip { text: root.vals.text ? "Click to change what it says. Empty: the four words again" : "Click and type your own words"; shown: overDisplay.hovered && !spoken.visible }
                MouseArea { anchors.fill: parent; enabled: !spoken.visible; onClicked: { root.rack.selectedId = root.info.id; spoken.start() } }
                TextInput { // Robot Talk: words of the user's own
                    id: spoken
                    objectName: "spokenText"
                    visible: false
                    anchors.fill: parent; anchors.leftMargin: 8; anchors.rightMargin: 8
                    verticalAlignment: TextInput.AlignVCenter; clip: true
                    color: Skin.led; selectionColor: Skin.led; selectedTextColor: Skin.ink
                    font.pixelSize: 12; font.weight: Font.DemiBold
                    maximumLength: 80
                    function start() { text = root.vals.text || ""; visible = true; forceActiveFocus(); selectAll() }
                    function finish(keep) {
                        if (!visible) return
                        visible = false
                        const said = text.trim()
                        if (keep && said !== (root.vals.text || "")) root.engine.setParam(root.info.id, "text", said)
                        root.rack.forceActiveFocus()
                    }
                    onAccepted: finish(true)
                    onActiveFocusChanged: if (!activeFocus) finish(true)
                    Keys.onEscapePressed: finish(false)
                }
            }
        }
    }
    Loader { // eight steps of sliders and cells
        active: !!root.face.banks
        x: active ? root.face.banks.x : 0; width: active ? root.face.banks.w : 0
        sourceComponent: SliderBank { bank: root.face.banks; box: root; playing: root.value < 0 ? -1 : root.value % 8 }
    }

    // the clock also carries the song's tempo and swing (globals, the same values as the top bar's BPM and SWING fields)
    readonly property var cells: info.type === "clock"
        ? [{ id: "_bpm", label: "BPM", kind: "knob", def: 128, min: 60, max: 200, curve: "lin", unit: "", int: true, options: [] },
           { id: "_swing", label: "SWING", kind: "knob", def: 0, min: 0, max: 0.75, curve: "lin", unit: "", int: false, options: [] }].concat(info.params)
        : info.params
    function cellValue(id, def) {
        if (id === "_bpm") return Number(root.engine.globals.bpm || def)
        if (id === "_swing") return Number(root.engine.globals.swing || 0)
        return root.vals[id] !== undefined ? Number(root.vals[id]) : def
    }
    Repeater { // knobs, selects and switches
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
            y: !at ? 0 : dial ? at.y - at.r - 14 : at.y - (at.k === "hero" ? 44 : at.k === "big" ? 36 : at.k === "slider" ? 78 : at.k === "lamp" ? 9 : 28)

            Loader {
                sourceComponent: !cell.at ? null : cell.at.k === "slider" ? sliderC : cell.at.k === "wave" ? waveC : cell.at.k === "lamp" ? lampC : cell.modelData.kind === "knob" ? knobC : cell.modelData.kind === "select" || cell.dial ? switchC : toggleC
            }
            Component {
                id: knobC
                Knob {
                    finish: root.family; lettering: root.lettering; pointer: root.metal.line
                    label: root.cellLabel(cell.modelData)
                    value: root.cellValue(root.pid(cell.modelData.id), cell.modelData.def)
                    minimum: cell.modelData.min; maximum: cell.modelData.max; def: cell.modelData.def
                    exp: cell.modelData.curve === "exp"; isInt: cell.modelData.int; unit: cell.modelData.unit
                    dial: cell.dial ? cell.at.r : 0
                    face: cell.dial ? "" : cell.at.k
                    labelAbove: dial > 40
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
                    finish: root.family; lettering: root.lettering; pointer: root.metal.line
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
            Component { // SAW / SQR: two small round buttons, the chosen one lit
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
                                y: 3; width: 19; height: 19; radius: 9.5; color: "#26272A"; border.width: 2; border.color: "#8E9093"
                                Rectangle { anchors.centerIn: parent; width: 11; height: 11; radius: 5.5; color: Skin.led; opacity: ringItem.on ? 1 : ringMouse.containsMouse ? 0.4 : 0.12 }
                            }
                            RackText { y: 27; width: parent.width; horizontalAlignment: Text.AlignHCenter; text: Lettering.sentence(ringItem.modelData.label.toUpperCase()); color: root.lettering; font.pixelSize: 11; font.weight: Font.DemiBold }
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
                    x: (cell.width - width) / 2; finish: root.family; lettering: root.lettering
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
                    Image { // a small toggle switch, up = on, with its lamp
                        x: 15; y: 9; width: 28; height: 36; mipmap: true
                        source: parent.on ? "art/toggle-on.png" : "art/toggle-off.png"
                        HoverHandler { cursorShape: Qt.PointingHandCursor }
                    }
                    Rectangle { x: 47; y: 15; width: 6; height: 6; radius: 3; color: parent.on ? Skin.led : "#3A1F1C"; border.width: 0.8; border.color: root.darkPanel ? "#77797C" : "#55575A" }
                    RackText { y: 51; width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: Lettering.sentence(root.cellLabel(cell.modelData)); color: root.lettering; font.pixelSize: 11; font.weight: Font.DemiBold }
                    MouseArea {
                        anchors.fill: parent; hoverEnabled: true
                        Tip { delay: 700; shown: parent.containsMouse; text: Help.param(cell.modelData.id, root.info.type) }
                        onClicked: { root.rack.selectedId = root.info.id; root.engine.setParam(root.info.id, root.pid(cell.modelData.id), !parent.on) }
                    }
                }
            }
            Component { // on/off where there is no room for a switch: one button, lit when on
                id: lampC
                Item {
                    width: 58; height: 18
                    readonly property bool on: root.vals[root.pid(cell.modelData.id)] !== undefined ? root.vals[root.pid(cell.modelData.id)] === true : cell.modelData.def === true
                    Rectangle {
                        anchors.fill: parent; radius: 2.5
                        color: parent.on ? Skin.led : lampMouse.containsMouse ? Skin.cellLine : Skin.cell
                        border.width: 1; border.color: Skin.ink
                    }
                    RackText { anchors.fill: parent; anchors.leftMargin: 3; anchors.rightMargin: 3; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter; elide: Text.ElideRight; text: Lettering.sentence(root.cellLabel(cell.modelData)); color: parent.on ? Skin.ink : Skin.lit; font.pixelSize: 11; font.weight: Font.Bold }
                    MouseArea {
                        id: lampMouse
                        anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        Tip { delay: 700; shown: parent.containsMouse; text: Help.param(cell.modelData.id, root.info.type) }
                        onClicked: { root.rack.selectedId = root.info.id; root.engine.setParam(root.info.id, root.pid(cell.modelData.id), !parent.on) }
                    }
                }
            }
        }
    }

    // ---- the jacks: a rule above them, the outputs on their field, a line from a knob to the jack that moves it ----
    Rectangle {
        visible: root.face.rule > 0
        x: 14; y: root.face.rule; width: root.width - 28; height: root.px
        color: root.lettering; opacity: 0.28
    }
    Rectangle {
        visible: !!root.face.plate
        x: visible ? root.face.plate[0] : 0; y: visible ? root.face.plate[1] : 0
        width: visible ? root.face.plate[2] : 0; height: visible ? root.face.plate[3] : 0
        radius: 4; color: root.metal.field
    }
    Repeater {
        model: root.face.lines
        Rectangle { required property var modelData; x: modelData[0] - width / 2; y: modelData[1]; width: 1.3 * root.px; height: modelData[2] - modelData[1]; color: root.lettering; opacity: 0.7 }
    }
    Repeater {
        model: info.ports
        Item {
            id: jackItem
            required property var modelData
            readonly property bool out: modelData.dir === "out"
            width: 26; height: 26
            x: modelData.x - 13
            y: modelData.y - 13
            Image { x: -3; y: -3; width: 32; height: 32; source: "art/jack.png"; mipmap: true }
            Rectangle { // ring on jacks a held cable can be dropped on
                anchors.centerIn: parent
                width: 32; height: 32; radius: 16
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
                width: 34; height: 34
                cursorShape: Qt.CrossCursor
                hoverEnabled: true
                Tip { delay: 500; shown: parent.containsMouse && !parent.pressed && root.rack.pending === null; text: Lettering.sentence(modelData.label) + " (" + modelData.type + (modelData.dir === "in" ? " input)" : " output)") + (Help.port(modelData.id) !== "" ? "\n" + Help.port(modelData.id) : "") }
                function world(m) { return mapToItem(root.parent, m.x, m.y) }
                onPressed: (m) => root.rack.startCable(root.info.id, modelData, world(m))
                onPositionChanged: (m) => { if (pressed) root.rack.moveCable(world(m)) }
                onReleased: (m) => root.rack.dropCable(world(m))
                onCanceled: root.rack.pending = null
            }
            Icon { // a waveform output is labelled with its shape
                readonly property string wave: ({ SIN: "sine", TRI: "tri", SAW: "saw", SQR: "square" })[modelData.label] || ""
                visible: wave !== ""
                name: wave; size: 14; color: root.metal.fieldPrint
                x: 6; y: -17
            }
            RackText { // the jack's name above it (a knob's own jack: the line says it)
                visible: ["SIN", "TRI", "SAW", "SQR"].indexOf(modelData.label) < 0 && !root.face.lines.some(l => l[3] === modelData.id)
                y: root.acidFace ? 29 : -16.5; width: 58; x: 13 - width / 2; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight
                text: Lettering.sentence(modelData.label)
                font.pixelSize: 11; font.weight: Font.DemiBold
                color: jackItem.out ? root.metal.fieldPrint : root.lettering
            }
        }
    }
}
