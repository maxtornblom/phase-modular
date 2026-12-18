import QtQuick

// Arrange: every part of the rack gets a lane; where there is a clip the part plays. Select, move (Alt copies), trim,
// draw, cut, delete and duplicate clips; give clips variations and glides; drag on the ruler to loop a stretch.
// The editing rules live in the TypeScript logic (placeClip, splitAt, commitLanes); this file is the view and the pointer work.
Rectangle {
    id: root
    objectName: "arrange"
    color: Theme.bg
    focus: true

    property var engine
    signal menuRequested(var items, real sx, real sy)
    signal goToSource(string id)

    readonly property var arr: engine && engine.arrange.tracks ? engine.arrange : ({ tracks: [], lanes: {}, parts: [], enabled: false, total: 0, loop: null, bpm: 120 })
    readonly property var tracks: arr.tracks
    readonly property var stored: arr.lanes
    property var draft: null
    readonly property var lanes: draft ? draft : stored
    property var sel: ({})            // "trackId:start" -> true
    property string tool: "select"    // select | draw | cut
    property string amount: "medium"
    property real px: 14              // pixels per bar
    property int bar: -1              // playhead (song bar), -1 when not playing
    property int hoverBar: 0
    property int lastBar: 0
    property var loopDraft: null
    readonly property var loop: loopDraft ? loopDraft : arr.loop
    property var clipboard: []        // [{track, clip}]
    property var drag: null

    readonly property real labelW: 112
    readonly property real rulerH: 18
    readonly property real sectionH: 20
    readonly property real laneH: 34
    readonly property real laneGap: 2

    function lanesTotal(l) { let m = 0; for (const t of tracks) for (const c of (l[t.id] || [])) m = Math.max(m, c.start + c.len); return m }
    readonly property int visibleBars: Math.max(32, Math.ceil((Math.max(lanesTotal(lanes), arr.total) + 8) / 8) * 8)
    readonly property real contentW: visibleBars * px

    function keyOf(track, c) { return track + ":" + c.start }
    function clone(l) { return JSON.parse(JSON.stringify(l)) }
    function placeClip(clips, clip) { return engine.call("arrangement.placeClip", [clips, clip]) }
    function splitAt(clips, b) { return engine.call("arrangement.splitAt", [clips, b]) }
    function commit(next) { draft = null; engine.act("song.commitLanes", [next]) }
    function selRefs() { return Object.keys(sel).map(k => { const i = k.lastIndexOf(":"); return { track: k.substring(0, i), start: Number(k.substring(i + 1)) } }) }
    function trackOf(id) { for (const t of tracks) if (t.id === id) return t; return null }
    function canVary() { const r = selRefs(); return r.length > 0 && r.every(x => { const t = trackOf(x.track); return t && t.canVary }) }
    function clipAtBar(track, b) { for (const c of (stored[track] || [])) if (b >= c.start && b < c.start + c.len) return c; return null }
    function selectedItems() { const out = []; for (const t of tracks) for (const c of (stored[t.id] || [])) if (sel[keyOf(t.id, c)]) out.push({ track: t.id, clip: c }); return out }
    function apply(fn) { const next = clone(stored); for (const t of tracks) next[t.id] = fn(t.id, next[t.id] || []); commit(next) }
    function variantName(track, id) { const t = trackOf(track); if (!t || !id) return ""; for (const v of t.variants) if (v.id === id) return v.name; return "" }
    function seconds() { return Math.round(arr.total * 4 * 60 / Math.max(1, arr.bpm)) }

    // playhead: the last bar the engine reported, cleared when no event arrives for about 2 bars
    property real lastEvent: 0
    Connections {
        target: root.engine
        function onActivity(id, v) { if (id === "__song") { root.bar = v; root.lastEvent = Date.now() } }
    }
    Timer { interval: 400; running: true; repeat: true; onTriggered: if (Date.now() - root.lastEvent > 4 * 60000 / Math.max(1, root.arr.bpm) * 2.2) root.bar = -1 }

    // ---- toolbar ----
    Rectangle {
        id: bar0
        x: 0; y: 0; width: parent.width; height: 44; color: Theme.panel
        Row {
            x: 12; anchors.verticalCenter: parent.verticalCenter; spacing: 8
            Text { anchors.verticalCenter: parent.verticalCenter; text: "ARRANGE"; color: Theme.dim; font.pixelSize: 12; font.letterSpacing: 1; font.weight: Font.Bold; rightPadding: 6 }
            SmallBtn { text: "LOOP"; accentText: true; checked: !root.arr.enabled; onClicked: root.engine.act("song.setSongEnabled", [false]) }
            SmallBtn { text: "ARRANGE"; accentText: true; checked: root.arr.enabled; onClicked: root.engine.act("song.setSongEnabled", [true]) }
            Item { width: 8; height: 1 }
            SmallBtn { text: "Select"; checked: root.tool === "select"; onClicked: root.tool = "select" }
            SmallBtn { text: "Draw"; checked: root.tool === "draw"; onClicked: root.tool = "draw" }
            SmallBtn { text: "Cut"; checked: root.tool === "cut"; onClicked: root.tool = "cut" }
            Item { width: 8; height: 1 }
            SmallBtn { text: root.amount.charAt(0).toUpperCase() + root.amount.slice(1); onClicked: root.amount = root.amount === "subtle" ? "medium" : root.amount === "medium" ? "wild" : "subtle" }
            SmallBtn { text: "+ VARIATION"; enabled: root.canVary(); onClicked: root.engine.act("song.addVariationToClips", [root.selRefs(), root.amount]) }
            SmallBtn { text: "ORIGINAL"; enabled: root.canVary(); onClicked: root.engine.act("song.setClipsVariant", [root.selRefs(), null]) }
            SmallBtn {
                text: "Glide"; enabled: root.canVary()
                onClicked: { const g = mapToItem(null, 0, height), refs = root.selRefs(); root.menuRequested([0, 1, 2, 4, 8].map(b => ({ label: b ? "Glide " + b + (b === 1 ? " bar" : " bars") : "Cut (no glide)", run: () => root.engine.act("song.setClipsGlide", [refs, b]) })), g.x, g.y) }
            }
            Item { width: 8; height: 1 }
            SmallBtn { text: "AUTO-ARRANGE"; onClicked: root.engine.act("song.autoArrangeSong", []) }
            SmallBtn { text: "Clear"; onClicked: root.engine.act("song.clearSong", []) }
            Item { width: 8; height: 1 }
            SmallBtn { text: "−"; onClicked: root.px = Math.max(5, root.px / 1.25) }
            SmallBtn { text: "+"; onClicked: root.px = Math.min(60, root.px * 1.25) }
            Text { anchors.verticalCenter: parent.verticalCenter; color: Theme.faint; font.pixelSize: 11; leftPadding: 6; text: root.arr.total > 0 ? root.arr.total + " bars · " + Math.floor(root.seconds() / 60) + ":" + ("0" + root.seconds() % 60).slice(-2) : "" }
        }
    }

    Text {
        visible: root.tracks.length === 0
        anchors.centerIn: parent; text: "The rack has no tracks yet. Random or add a part first."; color: Theme.faint; font.pixelSize: 14
    }

    // ---- timeline ----
    Item {
        id: board
        x: 0; y: bar0.height; width: parent.width; height: parent.height - bar0.height - 4
        visible: root.tracks.length > 0

        Column { // lane labels, fixed on the left
            x: 0; y: root.rulerH + root.sectionH + 2; width: root.labelW; spacing: root.laneGap
            Repeater {
                model: root.tracks
                Rectangle {
                    required property var modelData
                    width: root.labelW - 6; height: root.laneH; radius: 5; color: Theme.panel
                    opacity: modelData.off ? 0.5 : 1
                    Rectangle { x: 0; y: 6; width: 3; height: parent.height - 12; radius: 1.5; color: modelData.color }
                    Text { x: 12; anchors.verticalCenter: parent.verticalCenter; text: modelData.label; color: Theme.text2; font.pixelSize: 12; width: parent.width - 16; elide: Text.ElideRight }
                    TapHandler {
                        acceptedButtons: Qt.RightButton
                        onTapped: (p) => { const g = parent.mapToItem(null, p.position.x, p.position.y); root.menuRequested([{ heading: modelData.label }, { label: "Go to source", run: () => root.goToSource(modelData.id) }, { label: "Solo", checked: modelData.solo, run: () => root.engine.act("toggleTrackSolo", [modelData.id]) }, { label: "Off", checked: modelData.off, run: () => root.engine.act("toggleTrackOff", [modelData.id]) }], g.x, g.y) }
                    }
                }
            }
        }

        Flickable {
            id: flick
            x: root.labelW; y: 0; width: parent.width - root.labelW; height: parent.height
            contentWidth: root.contentW + 20
            contentHeight: root.rulerH + root.sectionH + 2 + root.tracks.length * (root.laneH + root.laneGap) + 10
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            interactive: false // dragging is for clips; scroll with the wheel
            WheelHandler { acceptedDevices: PointerDevice.AllDevices; acceptedModifiers: Qt.NoModifier; onWheel: (e) => { flick.contentX = Math.max(0, Math.min(flick.contentWidth - flick.width, flick.contentX - (e.angleDelta.y + e.angleDelta.x) * 0.6)) } }

            // ruler: bar numbers; drag to set the loop region, click inside it to clear it
            Item {
                id: ruler
                x: 0; y: 0; width: root.contentW; height: root.rulerH
                Repeater {
                    model: Math.floor(root.visibleBars / 4)
                    Text { required property int index; x: index * 4 * root.px + 3; y: 2; text: index * 4 + 1; color: Theme.faint; font.pixelSize: 10 }
                }
                Rectangle { visible: root.loop !== null; x: root.loop ? root.loop.start * root.px : 0; width: root.loop ? root.loop.len * root.px : 0; height: parent.height
                    color: Qt.rgba(1, 0.35, 0.12, 0.35); Rectangle { width: 2; height: parent.height; color: "#ff5a1f" } Rectangle { x: parent.width - 2; width: 2; height: parent.height; color: "#ff5a1f" } }
                MouseArea {
                    anchors.fill: parent
                    property int a
                    property bool moved
                    onPressed: (m) => { root.forceActiveFocus(); a = Math.max(0, Math.floor(m.x / root.px)); root.lastBar = a; moved = false }
                    onPositionChanged: (m) => {
                        if (!pressed) return
                        const b = Math.max(0, Math.floor(m.x / root.px))
                        if (b !== a) moved = true
                        if (moved) root.loopDraft = { start: Math.min(a, b), len: Math.abs(b - a) + 1 }
                    }
                    onReleased: (m) => {
                        const b = Math.max(0, Math.floor(m.x / root.px))
                        root.loopDraft = null
                        if (moved) root.engine.act("song.setLoop", [{ start: Math.min(a, b), len: Math.abs(b - a) + 1 }])
                        else if (root.arr.loop && a >= root.arr.loop.start && a < root.arr.loop.start + root.arr.loop.len) root.engine.act("song.setLoop", [null])
                    }
                }
            }

            // sections (the song parts the lanes compile to)
            Item {
                x: 0; y: root.rulerH; width: root.contentW; height: root.sectionH
                Repeater {
                    model: root.arr.parts
                    Rectangle {
                        required property var modelData
                        required property int index
                        function startOf() { let at = 0; for (let i = 0; i < index; ++i) at += root.arr.parts[i].bars; return at }
                        x: startOf() * root.px; width: modelData.bars * root.px - 2; height: parent.height - 2; radius: 4
                        color: Theme.surface
                        Text { x: 6; anchors.verticalCenter: parent.verticalCenter; text: modelData.name; color: Theme.dim; font.pixelSize: 10; width: parent.width - 8; elide: Text.ElideRight }
                    }
                }
            }

            // bar grid: a faint line every 4 bars across the lanes
            Repeater {
                model: Math.floor(root.visibleBars / 4)
                Rectangle { required property int index; x: index * 4 * root.px; y: root.rulerH + root.sectionH + 2; width: 1; height: root.tracks.length * (root.laneH + root.laneGap); color: Theme.panel }
            }

            // the lanes
            Repeater {
                model: root.tracks
                Item {
                    id: lane
                    required property var modelData
                    required property int index
                    x: 0; y: root.rulerH + root.sectionH + 2 + index * (root.laneH + root.laneGap)
                    width: root.contentW; height: root.laneH
                    opacity: root.arr.enabled ? 1 : 0.55

                    Rectangle { anchors.fill: parent; radius: 4; color: Theme.panel }

                    Repeater {
                        model: root.lanes[lane.modelData.id] || []
                        Rectangle {
                            id: clip
                            required property var modelData
                            readonly property bool selected: root.sel[root.keyOf(lane.modelData.id, modelData)] === true
                            x: modelData.start * root.px; y: 3
                            width: modelData.len * root.px - 1; height: lane.height - 6
                            radius: 4
                            color: Qt.rgba(Qt.color(lane.modelData.color).r, Qt.color(lane.modelData.color).g, Qt.color(lane.modelData.color).b, modelData.variant ? 0.55 : 0.4)
                            border.width: selected ? 2 : 1
                            border.color: selected ? "#ffffff" : Qt.rgba(Qt.color(lane.modelData.color).r, Qt.color(lane.modelData.color).g, Qt.color(lane.modelData.color).b, 0.9)
                            clip: true
                            Text { visible: modelData.variant !== undefined && modelData.variant !== null; x: 6; anchors.verticalCenter: parent.verticalCenter; text: root.variantName(lane.modelData.id, modelData.variant); color: "#ffffff"; font.pixelSize: 10; font.weight: Font.DemiBold }
                            Rectangle { // fades: the clip darkens towards the silent end
                                visible: (modelData.fadeIn || 0) > 0; x: 0; width: Math.min(modelData.fadeIn || 0, modelData.len) * root.px; height: parent.height
                                gradient: Gradient { orientation: Gradient.Horizontal; GradientStop { position: 0; color: "#cc000000" } GradientStop { position: 1; color: "transparent" } }
                            }
                            Rectangle {
                                visible: (modelData.fadeOut || 0) > 0; width: Math.min(modelData.fadeOut || 0, modelData.len) * root.px; height: parent.height; x: parent.width - width
                                gradient: Gradient { orientation: Gradient.Horizontal; GradientStop { position: 0; color: "transparent" } GradientStop { position: 1; color: "#cc000000" } }
                            }
                            Rectangle { visible: modelData.glide > 0; x: 0; y: parent.height - 4; width: Math.min(modelData.glide, modelData.len) * root.px; height: 3; color: "#ffffff"; opacity: 0.7 }
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        hoverEnabled: true
                        cursorShape: root.tool === "draw" ? Qt.CrossCursor : root.tool === "cut" ? Qt.SplitHCursor : Qt.ArrowCursor
                        function barAt(x) { return Math.max(0, Math.floor(x / root.px)) }

                        onPositionChanged: (m) => {
                            const b = barAt(m.x)
                            root.hoverBar = b
                            const d = root.drag
                            if (!d || !pressed) return
                            const delta = b - d.from
                            const next = root.clone(d.orig)
                            if (d.kind === "draw") {
                                next[d.track] = root.placeClip(d.orig[d.track], { start: Math.min(d.from, b), len: Math.abs(b - d.from) + 1 })
                            } else if (d.kind === "trim") {
                                const c = d.clip
                                const rest = d.orig[d.track].filter(x => x.start !== c.start)
                                const end = c.start + c.len
                                const clipNew = Object.assign({}, c)
                                if (d.edge === "l") { clipNew.start = Math.max(0, Math.min(c.start + delta, end - 1)); clipNew.len = end - clipNew.start }
                                else clipNew.len = Math.max(1, c.len + delta)
                                next[d.track] = root.placeClip(rest, clipNew)
                            } else {
                                const moving = root.sel
                                let lo = 1e9
                                for (const k of Object.keys(moving)) lo = Math.min(lo, Number(k.substring(k.lastIndexOf(":") + 1)))
                                const shift = Math.max(delta, -lo)
                                for (const t of root.tracks) {
                                    const mine = (d.orig[t.id] || []).filter(c => moving[root.keyOf(t.id, c)])
                                    if (!mine.length) continue
                                    let out = d.copy ? d.orig[t.id] : d.orig[t.id].filter(c => !moving[root.keyOf(t.id, c)])
                                    for (const c of mine) out = root.placeClip(out, Object.assign({}, c, { start: c.start + shift }))
                                    next[t.id] = out
                                }
                                d.shift = shift
                            }
                            root.draft = next
                        }

                        onPressed: (m) => {
                            root.forceActiveFocus()
                            const track = lane.modelData.id
                            const b = barAt(m.x)
                            root.lastBar = b
                            const orig = root.clone(root.stored)
                            const c = root.clipAtBar(track, b)
                            if (m.button === Qt.RightButton) {
                                if (!c) return
                                const k = root.keyOf(track, c)
                                if (!root.sel[k]) { const s = {}; s[k] = true; root.sel = s }
                                const refs = root.sel[k] ? root.selRefs() : [{ track: track, start: c.start }]
                                const vary = lane.modelData.canVary
                                const g = mapToItem(null, m.x, m.y)
                                const items = [{ heading: lane.modelData.label + " · bar " + (c.start + 1) }]
                                for (const a of ["subtle", "medium", "wild"]) items.push({ label: "Add variation: " + a, disabled: !vary, run: () => root.engine.act("song.addVariationToClips", [refs, a]) })
                                for (const v of lane.modelData.variants) items.push({ label: "Play " + v.name, checked: c.variant === v.id, run: () => root.engine.act("song.setClipsVariant", [refs, v.id]) })
                                items.push({ label: "Back to original", checked: !c.variant, disabled: !c.variant, run: () => root.engine.act("song.setClipsVariant", [refs, null]) })
                                items.push({ sep: true })
                                for (const gb of [0, 1, 2, 4, 8]) items.push({ label: gb ? "Glide in over " + gb + (gb === 1 ? " bar" : " bars") : "No glide (cut)", checked: (c.glide || 0) === gb, disabled: !vary, run: () => root.engine.act("song.setClipsGlide", [refs, gb]) })
                                items.push({ sep: true })
                                for (const fb of [0, 1, 2, 4, 8]) items.push({ label: fb ? "Fade in over " + fb + (fb === 1 ? " bar" : " bars") : "No fade in", checked: (c.fadeIn || 0) === fb, run: () => root.engine.act("song.setClipsFade", [refs, { fadeIn: fb }]) })
                                for (const fb of [0, 1, 2, 4, 8]) items.push({ label: fb ? "Fade out over " + fb + (fb === 1 ? " bar" : " bars") : "No fade out", checked: (c.fadeOut || 0) === fb, run: () => root.engine.act("song.setClipsFade", [refs, { fadeOut: fb }]) })
                                for (const cv of [["linear", "Fade curve: linear"], ["slow", "Fade curve: slow start"], ["fast", "Fade curve: fast start"]]) items.push({ label: cv[1], checked: (c.fadeCurve || "linear") === cv[0], run: () => root.engine.act("song.setClipsFade", [refs, { curve: cv[0] }]) })
                                items.push({ sep: true })
                                items.push({ label: "Go to source", run: () => root.goToSource(lane.modelData.id) })
                                items.push({ label: "Delete clip", danger: true, run: () => root.apply((t, clips) => clips.filter(x => !(t === track && root.sel[root.keyOf(t, x)]))) })
                                root.menuRequested(items, g.x, g.y)
                                return
                            }
                            if (c) {
                                const k = root.keyOf(track, c)
                                if (root.tool === "cut") { const next = root.clone(orig); next[track] = root.splitAt(orig[track], b); root.commit(next); return }
                                const shiftKey = (m.modifiers & Qt.ShiftModifier) !== 0
                                if (!root.sel[k]) { const s = shiftKey ? Object.assign({}, root.sel) : {}; s[k] = true; root.sel = s }
                                else if (shiftKey) { const s = Object.assign({}, root.sel); delete s[k]; root.sel = s; return }
                                const px = root.px
                                const nearL = m.x - c.start * px < 6, nearR = (c.start + c.len) * px - m.x < 6
                                root.drag = nearL || nearR ? { kind: "trim", edge: nearL ? "l" : "r", track: track, clip: c, from: b, orig: orig }
                                                           : { kind: "move", track: track, from: b, orig: orig, copy: (m.modifiers & Qt.AltModifier) !== 0, shift: 0 }
                                return
                            }
                            if (root.tool === "draw") {
                                root.drag = { kind: "draw", track: track, from: b, orig: orig }
                                const next = root.clone(orig); next[track] = root.placeClip(orig[track] || [], { start: b, len: 1 }); root.draft = next
                                return
                            }
                            if (!(m.modifiers & Qt.ShiftModifier)) root.sel = ({})
                        }

                        onReleased: (m) => {
                            const d = root.drag
                            root.drag = null
                            if (!d || !root.draft) { root.draft = null; return }
                            if (d.kind === "move" || d.kind === "trim") {
                                if (JSON.stringify(root.draft) === JSON.stringify(d.orig)) { root.draft = null; return }
                                if (d.kind === "move") {
                                    const s = {}
                                    for (const k of Object.keys(root.sel)) { const i = k.lastIndexOf(":"); s[k.substring(0, i) + ":" + (Number(k.substring(i + 1)) + d.shift)] = true }
                                    root.sel = s
                                } else root.sel = ({})
                            }
                            root.commit(root.draft)
                        }
                    }
                }
            }

            // the loop region over the lanes, and the playhead
            Rectangle { visible: root.loop !== null; x: root.loop ? root.loop.start * root.px : 0; y: root.rulerH; width: root.loop ? root.loop.len * root.px : 0; height: root.tracks.length * (root.laneH + root.laneGap) + root.sectionH + 2; color: Qt.rgba(1, 0.35, 0.12, 0.08); enabled: false }
            Rectangle {
                visible: root.bar >= 0 && root.arr.enabled
                x: ((root.arr.loop ? root.arr.loop.start + (root.bar % Math.max(1, root.arr.loop.len)) : root.bar % Math.max(1, root.arr.total)) * root.px)
                y: 0; width: 2; height: parent.height; color: "#ff5a1f"; enabled: false
            }
        }
    }

    // ---- keyboard: V / B / C tools, S split at the playhead while playing (at the mouse when stopped), Delete, Esc, Ctrl+A / C / V / D, arrows ----
    Keys.onPressed: (e) => {
        const mod = (e.modifiers & (Qt.ControlModifier | Qt.MetaModifier)) !== 0
        const k = e.text.toLowerCase()
        const has = Object.keys(sel).length > 0
        let handled = true
        if (!mod && k === "v") tool = "select"
        else if (!mod && k === "b") tool = "draw"
        else if (!mod && k === "c") tool = "cut"
        else if (!mod && k === "s") { const at = bar >= 0 ? bar : hoverBar;  /* playhead while playing, mouse position when stopped */ apply((t, clips) => (!has || clips.some(c => sel[keyOf(t, c)])) ? splitAt(clips, at) : clips) }
        else if (has && (e.key === Qt.Key_Delete || e.key === Qt.Key_Backspace)) { apply((t, clips) => clips.filter(c => !sel[keyOf(t, c)])); sel = ({}) }
        else if (e.key === Qt.Key_Escape && has) sel = ({})
        else if (mod && e.key === Qt.Key_A) { const s = {}; for (const t of tracks) for (const c of (stored[t.id] || [])) s[keyOf(t.id, c)] = true; sel = s }
        else if (has && mod && e.key === Qt.Key_C) clipboard = selectedItems()
        else if (mod && e.key === Qt.Key_V && clipboard.length) {
            let base = 1e9
            for (const x of clipboard) base = Math.min(base, x.clip.start)
            const at = lastBar, items = clipboard
            apply((t, clips) => items.filter(x => x.track === t).reduce((acc, x) => placeClip(acc, Object.assign({}, x.clip, { start: at + x.clip.start - base })), clips))
        }
        else if (has && mod && e.key === Qt.Key_D) {
            const items = selectedItems()
            let lo = 1e9, hi = 0
            for (const x of items) { lo = Math.min(lo, x.clip.start); hi = Math.max(hi, x.clip.start + x.clip.len) }
            const span = hi - lo
            apply((t, clips) => items.filter(x => x.track === t).reduce((acc, x) => placeClip(acc, Object.assign({}, x.clip, { start: x.clip.start + span })), clips))
            const s = {}
            for (const x of items) s[keyOf(x.track, { start: x.clip.start + span })] = true
            sel = s
        }
        else if (has && (e.key === Qt.Key_Left || e.key === Qt.Key_Right)) {
            const d = e.key === Qt.Key_Left ? -1 : 1
            const items = selectedItems()
            if (d < 0 && items.some(x => x.clip.start === 0)) { e.accepted = true; return }
            const gone = {}
            for (const x of items) gone[keyOf(x.track, x.clip)] = true
            apply((t, clips) => items.filter(x => x.track === t).reduce((acc, x) => placeClip(acc, Object.assign({}, x.clip, { start: x.clip.start + d })), clips.filter(c => !gone[keyOf(t, c)])))
            const s = {}
            for (const x of items) s[keyOf(x.track, { start: x.clip.start + d })] = true
            sel = s
        }
        else handled = false
        e.accepted = handled
    }
}
