import "lettering.mjs" as Lettering
import QtQuick
import QtQuick.Shapes

// Arrange: every part of the rack gets a lane; where there is a clip the part plays. Select (also with a rubber band), move (Alt copies), trim, fade,
// draw, cut, copy, delete and duplicate clips; give clips variations and glides; drag on the ruler to loop a stretch.
// Above the lanes: the whole song in small, the ruler and the named sections, which move their clips and automation along. Left: each part's switches,
// level and meter. Below, after a divider, sit the knob automation lanes: a polyline of points (click to add, drag to move, double-click to delete, the pencil draws freehand).
// The editing rules live in the TypeScript logic (placeClip, splitAt, commitLanes, the section actions); this file is the view and the pointer work.
Rectangle {
    id: root
    objectName: "arrange"
    color: Theme.bg
    focus: true

    property var engine
    signal menuRequested(var items, real sx, real sy)
    signal goToSource(string id)

    readonly property var arr: engine && engine.arrange.tracks ? engine.arrange : ({ tracks: [], lanes: {}, parts: [], markers: [], enabled: false, total: 0, loop: null, bpm: 120 })
    readonly property var tracks: arr.tracks
    readonly property var markers: arr.markers || []
    readonly property var stored: arr.lanes
    property var draft: null
    readonly property var lanes: draft ? draft : stored
    property var sel: ({})            // "trackId:start" -> true
    property string tool: "select"    // select | draw | cut | hand
    property string amount: "medium"
    property real px: 14              // pixels per bar
    property int bar: -1              // playhead (song bar), -1 when not playing
    property real playPos: -1         // the same to the 16th, inside the loop region
    property int hoverBar: 0
    property int lastBar: 0           // where the last click was: Ctrl+V pastes there
    property string lastTrack: ""
    property var loopDraft: null
    readonly property var loop: loopDraft ? loopDraft : arr.loop
    property var clipboard: []        // [{track, clip}]
    property var drag: null
    property var band: null           // the rubber band: {x, y, w, h}
    property var hover: null          // {track, start, zone}: the clip under the mouse and what a press there does
    property int grid: 1              // bars that moving, trimming, drawing and looping snap to
    property string laneSize: "M"
    property bool follow: true        // the view goes along with the playhead ...
    property bool strayed: false      // ... until the user scrolls away
    // a part being moved by its head: its row, and where the head is held; the others make room
    property int rowFrom: -1
    property real rowY: 0
    readonly property int rowTo: rowFrom < 0 ? -1 : rowUnder(rowFrom, rowY + flick.contentY)
    // the rows are made anew when parts come or go (undo, Random) and a section with every change: the hand then holds nothing, and hears
    // no release either
    readonly property string rowIds: tracks.map(t => t.id).join()
    onRowIdsChanged: { rowFrom = -1; drag = null; band = null; draft = null }
    onMarkersChanged: secDrag = null
    function rowAt(i) { return rowFrom < 0 ? i : i === rowFrom ? rowTo : i > rowFrom && i <= rowTo ? i - 1 : i < rowFrom && i >= rowTo ? i + 1 : i }
    property string renaming: ""      // the section whose name is being typed
    property var secDrag: null        // a section border being dragged: {id, start, len, was}
    readonly property color bandFill: Qt.rgba(Theme.text.r, Theme.text.g, Theme.text.b, 0.08)
    readonly property color bandLine: Qt.rgba(Theme.text.r, Theme.text.g, Theme.text.b, 0.5)
    readonly property var noTrack: ({ id: "", type: "", label: "", color: "#888888", canVary: false, solo: false, off: false, fader: null, variants: [] })

    // ---- knob automation lanes ----
    readonly property var autos: arr.automation || []
    onAutosChanged: autoDraft = ({})                   // (the lanes are made anew: a drag in one of them is over)
    property var autoDraft: ({})                       // laneId -> points while one is being dragged
    property var autoSel: ({ lane: "", idx: ({}) })    // the selected points of one lane: index -> true
    property string flashLane: ""
    // ---- how high each row is: the size of all (S, M, L), or its own, drawn with the mouse ----
    readonly property real leastH: 28
    readonly property real mostH: 240
    property var ownH: ({})           // the id of a part or an automation lane -> its height
    readonly property var rowHs: tracks.map(t => ownH[t.id] || laneH)
    readonly property var rowYs: {    // where each part's row begins, in the order on screen (one may be in the hand)
        const at = [], out = []
        for (let i = 0; i < rowHs.length; ++i) at[rowAt(i)] = i
        let y = 0
        for (const i of at) { out[i] = y; y += rowHs[i] + laneGap }
        return out
    }
    /** The row that part `i` gets when its upper edge is held at `y`: after every other part it has passed the middle of. */
    function rowUnder(i, y) {
        let n = 0, top = 0
        for (let k = 0; k < tracks.length; ++k) { if (k === i) continue; const h = ownH[tracks[k].id] || laneH; if (top + h / 2 < y) ++n; top += h + laneGap }
        return n
    }
    /** `all`: every part gets the height, and the automation lanes keep theirs. 0 = the usual one again. */
    function setRowH(id, h, all) {
        const next = Object.assign({}, ownH)
        for (const k of all && trackOf(id) ? tracks.map(t => t.id) : [id]) if (h > 0) next[k] = clamp(Math.round(h), leastH, mostH); else delete next[k]
        ownH = next
    }
    function setLaneSize(s) { laneSize = s; ownH = ({}); saveView() }
    readonly property real autoH: 72
    readonly property real autoCollapsedH: 24
    readonly property real autoHeadH: 26
    readonly property real trackBottom: headH + rowHs.reduce((y, h) => y + h + laneGap, 0)
    readonly property var autoRows: {
        const out = []
        let y = trackBottom + autoHeadH
        for (const l of autos) { const h = l.collapsed ? autoCollapsedH : Math.max(56, ownH[l.id] || autoH); out.push({ y: y, h: h }); y += h + laneGap + 2 }
        return out
    }
    readonly property real autoBottom: autos.length && autoRows.length ? autoRows[autoRows.length - 1].y + autoRows[autoRows.length - 1].h : trackBottom + autoHeadH
    readonly property real contentH: autoBottom + 10
    property real stepAtBar: 0

    readonly property real labelW: width < 760 ? 150 : 196
    readonly property real rulerH: 18
    readonly property real sectionH: 24
    readonly property real headH: rulerH + sectionH + 2     // stays in place while the lanes scroll
    readonly property real overviewH: board.height > 250 ? 32 : 0
    readonly property real laneTop: bar0.height + overviewH + headH   // the first lane, from the top of the panel
    readonly property real laneH: laneSize === "S" ? 34 : laneSize === "L" ? 76 : 52
    readonly property real laneGap: 2
    readonly property real minPx: 1.5
    readonly property real maxPx: 96

    function lanesTotal(l) { let m = 0; for (const t of tracks) for (const c of (l[t.id] || [])) m = Math.max(m, c.start + c.len); return m }
    function autoLastBar() { let m = 0; for (const l of autos) for (const p of l.points) m = Math.max(m, p.bar); return Math.ceil(m) }
    readonly property int songEnd: { let m = Math.max(lanesTotal(lanes), arr.total); for (const s of markers) m = Math.max(m, s.start + s.len); return m }
    // most of a view of empty bars after the song, so there is room to go on and to zoom at its end
    readonly property int visibleBars: Math.max(32, Math.ceil(flick.width / px), Math.ceil((Math.max(songEnd, autoLastBar()) + Math.max(8, flick.width / px * 0.8)) / 8) * 8)
    readonly property real contentW: visibleBars * px
    readonly property int gridStep: { let s = 1; while (s * px < 30) s *= 2; return s }   // bars between two ruler numbers

    function keyOf(track, c) { return track + ":" + c.start }
    function clone(l) { return JSON.parse(JSON.stringify(l)) }
    function placeClip(clips, clip) { return engine.call("arrangement.placeClip", [clips, clip]) }
    function splitAt(clips, b) { return engine.call("arrangement.splitAt", [clips, b]) }
    function commit(next, moves) {    // moves: clips that travelled, so their automation points do too
        draft = null
        engine.act("song.commitLanes", moves ? [next, moves] : [next])
        if (moves) autoSel = { lane: "", idx: ({}) }    // the point indexes are stale
    }
    function moveOf(x, to, copy) { return { track: x.track, start: x.clip.start, len: x.clip.len, to: to, copy: copy } }
    function selRefs() { return Object.keys(sel).map(k => { const i = k.lastIndexOf(":"); return { track: k.substring(0, i), start: Number(k.substring(i + 1)) } }) }
    function trackOf(id) { for (const t of tracks) if (t.id === id) return t; return null }
    function canVary() { const r = selRefs(); return r.length > 0 && r.every(x => { const t = trackOf(x.track); return t && t.canVary }) }
    function clipAtBar(track, b) { for (const c of (stored[track] || [])) if (b >= c.start && b < c.start + c.len) return c; return null }
    function selectedItems() { const out = []; for (const t of tracks) for (const c of (stored[t.id] || [])) if (sel[keyOf(t.id, c)]) out.push({ track: t.id, clip: c }); return out }
    function apply(fn, moves) { const next = clone(stored); for (const t of tracks) next[t.id] = fn(t.id, next[t.id] || []); commit(next, moves) }
    function variantName(track, id) { const t = trackOf(track); if (!t || !id) return ""; for (const v of t.variants) if (v.id === id) return v.name; return "" }
    function seconds() { return Math.round(arr.total * 4 * 60 / Math.max(1, arr.bpm)) }
    function snapDown(b) { return Math.floor(b / grid) * grid }
    function snapNear(b) { return Math.round(b / grid) * grid }
    function clamp(v, lo, hi) { return Math.max(lo, Math.min(hi, v)) }

    // ---- what the clips play (drawn by ClipContent), kept until something it depends on changes ----
    property var previews: ({})
    property int previewRev: 0
    function previewOf(track, variant) {
        const k = track + "/" + (variant || "")
        if (previews[k] === undefined) {
            const r = engine.call("arrangement.preview", [track, variant])
            const notes = []
            if (r) for (const n of r.notes) notes.push([Number(n[0]), Number(n[1]), Number(n[2]), Number(n[3])])
            previews[k] = r ? { steps: r.steps, drums: r.drums, notes: notes, tile: null, tileStep: -1, rows: null } : null
        }
        return previews[k]
    }
    function dropPreviews() { previews = ({}); previewRev++ }
    property string variantsKey: ""
    Connections {
        target: root.engine
        function onPatternChanged() { root.dropPreviews() }
        function onStructureChanged() { root.dropPreviews() }
        function onHarmonyChanged() { root.dropPreviews() }
        function onGlobalsChanged() { root.dropPreviews() }
        function onParamChanged(id, key) { if (["density", "pulses", "steps", "rotate", "octave", "length"].indexOf(key) >= 0 && root.trackOf(id)) root.dropPreviews() }
        function onArrangeChanged() { // (a changed clip draws itself again; only new or gone variations need this)
            const k = JSON.stringify(root.tracks.map(t => [t.id, t.variants]))
            if (k !== root.variantsKey) { root.variantsKey = k; root.dropPreviews() }
        }
    }

    // ---- how the view is set up stays from one start to the next ----
    readonly property bool ready: engine ? engine.hasLogic : false
    onReadyChanged: loadView()
    Component.onCompleted: loadView()
    function loadView() {
        if (!ready) return
        const v = engine.call("arrangement.getView", []) || {}
        if (["S", "M", "L"].indexOf(v.laneSize) >= 0) laneSize = v.laneSize
        if ([1, 4, 8].indexOf(Number(v.grid)) >= 0) grid = Number(v.grid)
        if (v.follow === false) follow = false
        if (v.heights && typeof v.heights === "object") { const o = {}; for (const k in v.heights) if (v.heights[k] >= leastH && v.heights[k] <= mostH) o[k] = v.heights[k]; ownH = o }
    }
    function saveView() {
        const o = {}   // (only of rows that are still there)
        for (const r of tracks.concat(autos)) if (ownH[r.id]) o[r.id] = ownH[r.id]
        engine.call("arrangement.setView", [{ laneSize: laneSize, grid: grid, follow: follow, heights: o }])
    }

    // playhead: the last bar the engine reported, cleared when no event arrives for about 2 bars
    property real lastEvent: 0
    Connections {
        target: root.engine
        function onActivity(id, v) { if (id === "__song") { root.bar = v; root.lastEvent = Date.now(); root.stepAtBar = root.engine.step } }
    }
    // the song position, for the playhead and (in 16ths, Prefs.songStep; -1 when nothing plays) the ghost pointers on automated knobs
    function updatePlayPos() {
        if (bar < 0) playPos = -1
        else playPos = (arr.loop ? arr.loop.start + bar % Math.max(1, arr.loop.len) : bar % Math.max(1, arr.total)) + Math.max(0, Math.min(15, engine.step - stepAtBar)) / 16
        Prefs.songStep = playPos >= 0 && autos.length > 0 ? playPos * 16 : -1
        if (follow && !strayed && playPos >= 0 && !drag) {
            const x = playPos * px - flick.contentX
            if (x < 0 || x > flick.width - 30) flick.contentX = clamp(playPos * px - flick.width * 0.08, 0, Math.max(0, flick.contentWidth - flick.width))
        }
    }
    readonly property bool running: !!engine && engine.playing && arr.enabled
    onRunningChanged: { strayed = false; if (!running) { playPos = -1; Prefs.songStep = -1 } }
    onBarChanged: if (running) updatePlayPos()
    signal meterTick
    Timer { interval: 33; repeat: true; running: root.running; onTriggered: root.updatePlayPos() }
    Timer { interval: 33; repeat: true; running: !!root.engine && root.engine.playing && root.visible && Prefs.showMeters; onTriggered: root.meterTick(); onRunningChanged: root.meterTick() }

    function laneById(id) { for (const l of autos) if (l.id === id) return l; return null }
    function pointsOf(l) { return autoDraft[l.id] || l.points }
    function commitAuto(id, pts) {
        const clean = pts.map(p => p.hold ? { bar: p.bar, v: p.v, hold: true } : { bar: p.bar, v: p.v })
        autoDraft = ({})
        engine.act("song.setAutomationPoints", [id, clean])
    }
    function setAutoSel(id, idx) { autoSel = { lane: id, idx: idx } }
    function autoSelCount() { return autoSel.lane === "" ? 0 : Object.keys(autoSel.idx).length }
    function deleteAutoPoints(id, idx) {
        const l = laneById(id)
        if (!l) return
        commitAuto(id, l.points.filter((p, k) => !idx[k]))
        autoSel = { lane: "", idx: ({}) }
    }
    function toggleHold(id, idx) {
        const l = laneById(id)
        if (!l) return
        const all = Object.keys(idx).every(k => l.points[Number(k)] && l.points[Number(k)].hold)
        commitAuto(id, l.points.map((p, k) => idx[k] ? { bar: p.bar, v: p.v, hold: !all } : p))
    }
    function fmtAuto(l, v) { const a = Math.max(Math.abs(l.min), Math.abs(l.max)); return a >= 100 ? String(Math.round(v)) : a >= 10 ? v.toFixed(1) : v.toFixed(2) }
    function revealLane(id) {
        for (let i = 0; i < autos.length; ++i) if (autos[i].id === id) {
            flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, autoRows[i].y - headH - 10))
            flashLane = id
            flashTimer.restart()
        }
    }
    Timer { id: flashTimer; interval: 1400; onTriggered: root.flashLane = "" }
    function laneMenu(l, sx, sy) {
        root.menuRequested([{ heading: l.label },
            { label: l.collapsed ? "Expand" : "Collapse", run: () => root.engine.act("song.setAutomationCollapsed", [l.id, !l.collapsed]) },
            { label: "Go to module", run: () => root.goToSource(l.module) },
            { label: "Automate another knob…", run: () => picker.openAt(sx, sy, l.label.split(" · ")[0]) },
            { sep: true },
            { label: "Clear points", run: () => root.engine.act("song.clearAutomation", [l.id]) },
            { label: "Remove lane", danger: true, run: () => root.engine.act("song.removeAutomation", [l.id]) }], sx, sy)
    }
    Timer { interval: 400; running: true; repeat: true; onTriggered: if (Date.now() - root.lastEvent > 4 * 60000 / Math.max(1, root.arr.bpm) * 2.2) root.bar = -1 }
    AutomationPicker {
        id: picker
        engine: root.engine
        onPicked: (module, param) => {
            root.engine.act("song.addAutomation", [module, param])
            const id = root.engine.call("song.automationLaneFor", [module, param])
            if (id) root.revealLane(id)
        }
    }

    // ---- moving about ----
    function scrollTo(x) { strayed = true; flick.contentX = clamp(Math.round(x), 0, Math.max(0, flick.contentWidth - flick.width)) }
    /** Zoom, keeping the bar at `x` (in the view) where it is. */
    function zoomAt(factor, x) {
        const b = (flick.contentX + x) / px
        px = clamp(px * factor, minPx, maxPx)
        flick.contentX = clamp(Math.round(b * px - x), 0, Math.max(0, flick.contentWidth - flick.width))
    }
    function fit() {
        const bars = Math.max(8, songEnd, autoLastBar())
        px = clamp((flick.width - 40) / bars, minPx, 60)
        flick.contentX = 0; flick.contentY = 0
    }
    function nudge(x) { // a drag near the edge takes the view along
        const v = x - flick.contentX
        if (v > flick.width - 16) flick.contentX = Math.min(Math.max(0, flick.contentWidth - flick.width), flick.contentX + 14)
        else if (v < 16) flick.contentX = Math.max(0, flick.contentX - 14)
    }

    // ---- what can be done to clips (keys and menus share these) ----
    function selectAll(only) { const s = {}; for (const t of tracks) if (!only || t.id === only) for (const c of (stored[t.id] || [])) s[keyOf(t.id, c)] = true; sel = s }
    function selectBars(from, to) { const s = {}; for (const t of tracks) for (const c of (stored[t.id] || [])) if (c.start < to && c.start + c.len > from) s[keyOf(t.id, c)] = true; sel = s }
    function deleteSelected() { const gone = sel; sel = ({}); apply((t, clips) => clips.filter(c => !gone[keyOf(t, c)])) }
    function splitSelected(at) { const has = Object.keys(sel).length > 0; apply((t, clips) => (!has || clips.some(c => sel[keyOf(t, c)])) ? splitAt(clips, at) : clips) }
    function duplicateSelected() {
        const items = selectedItems()
        let lo = 1e9, hi = 0
        for (const x of items) { lo = Math.min(lo, x.clip.start); hi = Math.max(hi, x.clip.start + x.clip.len) }
        const span = hi - lo
        apply((t, clips) => items.filter(x => x.track === t).reduce((acc, x) => placeClip(acc, Object.assign({}, x.clip, { start: x.clip.start + span })), clips),
              items.map(x => moveOf(x, x.clip.start + span, true)))
        const s = {}
        for (const x of items) s[keyOf(x.track, { start: x.clip.start + span })] = true
        sel = s
    }
    /** Clips of one lane go to the lane clicked last when it is the same kind of part, all others back to their own. */
    function paste(track, at) {
        const from = [...new Set(clipboard.map(x => x.track))], items = []
        const to = trackOf(track), src = from.length === 1 ? trackOf(from[0]) : null
        const across = to && src && to.id !== src.id && to.type === src.type
        let base = 1e9
        for (const x of clipboard) base = Math.min(base, x.clip.start)
        for (const x of clipboard) {
            const lane = across ? to : trackOf(x.track)
            if (!lane) continue
            const c = Object.assign({}, x.clip, { start: at + x.clip.start - base })
            if (c.variant && !lane.variants.some(v => v.id === c.variant)) { delete c.variant; delete c.glide }   // (a variation belongs to its part)
            items.push({ track: lane.id, clip: c, was: x })
        }
        if (!items.length) return
        apply((t, clips) => items.filter(x => x.track === t).reduce((acc, x) => placeClip(acc, x.clip), clips),
              across ? undefined : items.map(x => moveOf(x.was, x.clip.start, true)))
        const s = {}
        for (const x of items) s[keyOf(x.track, x.clip)] = true
        sel = s
    }
    /** What a press on clip `c` at `x`, `y` (in the lane) takes hold of: a fade corner, an edge or the clip. */
    function zoneOf(t, c, x, y) {
        const x0 = c.start * px, x1 = (c.start + c.len) * px
        if (t.canVary && y < 13 && x1 - x0 > 30) {
            if (Math.abs(x - fadeX(c, "in")) < 8) return "fadeIn"
            if (Math.abs(x - fadeX(c, "out")) < 8) return "fadeOut"
        }
        return x - x0 < 6 ? "l" : x1 - x < 6 ? "r" : "body"
    }
    function fadeX(c, side) { return !c ? 0 : side === "in" ? Math.max(c.start * px + 7, (c.start + (c.fadeIn || 0)) * px) : Math.min((c.start + c.len) * px - 8, (c.start + c.len - (c.fadeOut || 0)) * px) }

    // ---- menus ----
    function barsMenu(title, list, now, run, g) { root.menuRequested([{ heading: title }].concat(list.map(b => ({ label: b === 0 ? "Off" : b + (b === 1 ? " bar" : " bars"), checked: b === now, run: () => run(b) }))), g.x, g.y) }
    /** `none`: [what no colour of its own is called, the colour that is seen then or null]. */
    function colorMenu(title, none, now, run, g) {
        root.menuRequested([{ heading: title }].concat([[none[0], null]].concat(root.ownColors).map(c => ({ label: c[0], swatch: c[1] || none[1], checked: (now || null) === c[1], run: () => run(c[1]) }))), g.x, g.y)
    }
    function variationMenu(track, c, refs, g) {
        const t = trackOf(track), items = [{ heading: "Variation" }]
        for (const a of ["subtle", "medium", "wild"]) items.push({ label: "New: " + a, run: () => root.engine.act("song.addVariationToClips", [refs, a]) })
        items.push({ sep: true })
        items.push({ label: "Original", checked: !c.variant, run: () => root.engine.act("song.setClipsVariant", [refs, null]) })
        for (const v of t.variants) items.push({ label: v.name, checked: c.variant === v.id, run: () => root.engine.act("song.setClipsVariant", [refs, v.id]) })
        root.menuRequested(items, g.x, g.y)
    }
    function clipMenu(track, c, at, g) {
        const t = trackOf(track), refs = selRefs(), vary = t.canVary, n = refs.length
        const lens = [0, 1, 2, 4, 8, 16]
        root.menuRequested([{ heading: n > 1 ? n + " clips" : t.label + " · bar " + (c.start + 1) + ", " + c.len + (c.len === 1 ? " bar" : " bars") },
            { label: "Split here", hint: "Ctrl+B", disabled: at <= c.start, run: () => root.splitSelected(at) },
            { label: "Duplicate", hint: "Ctrl+D", run: () => root.duplicateSelected() },
            { label: "Copy", hint: "Ctrl+C", run: () => root.clipboard = root.selectedItems() },
            { sep: true },
            { label: "Variation…", disabled: !vary, run: () => root.variationMenu(track, c, refs, g) },
            { label: "Glide in…", hint: c.glide ? c.glide + " bars" : "", disabled: !vary, run: () => root.barsMenu("Glide from the clip before", lens, c.glide || 0, b => root.engine.act("song.setClipsGlide", [refs, b]), g) },
            { label: "Fade in…", hint: c.fadeIn ? c.fadeIn + " bars" : "", disabled: !vary, run: () => root.barsMenu("Fade in", lens, c.fadeIn || 0, b => root.engine.act("song.setClipsFade", [refs, { fadeIn: b }]), g) },
            { label: "Fade out…", hint: c.fadeOut ? c.fadeOut + " bars" : "", disabled: !vary, run: () => root.barsMenu("Fade out", lens, c.fadeOut || 0, b => root.engine.act("song.setClipsFade", [refs, { fadeOut: b }]), g) },
            { label: "Fade curve…", disabled: !vary || !(c.fadeIn || c.fadeOut), run: () => root.menuRequested([{ heading: "Fade curve" }].concat([["linear", "Straight"], ["slow", "Slow start"], ["fast", "Fast start"]].map(cv => ({ label: cv[1], checked: (c.fadeCurve || "linear") === cv[0], run: () => root.engine.act("song.setClipsFade", [refs, { curve: cv[0] }]) }))), g.x, g.y) },
            { sep: true },
            { label: "Colour…", run: () => root.colorMenu(n > 1 ? "Colour of " + n + " clips" : "Colour of this clip", ["As its track", n > 1 ? null : t.color], c.color, col => root.engine.act("song.setClipsColor", [refs, col]), g) },
            { label: "Loop these bars", run: () => root.engine.act("song.setLoop", [{ start: c.start, len: c.len }]) },
            { label: "Automate a knob…", run: () => picker.openAt(g.x, g.y, t.label) },
            { label: "Go to source", run: () => root.goToSource(track) },
            { sep: true },
            { label: n > 1 ? "Delete " + n + " clips" : "Delete clip", hint: "Del", danger: true, run: () => root.deleteSelected() }], g.x, g.y)
    }
    function emptyMenu(track, at, g) {
        const t = trackOf(track)
        root.menuRequested([{ heading: t.label + " · bar " + (at + 1) },
            { label: "Paste here", hint: "Ctrl+V", disabled: clipboard.length === 0, run: () => root.paste(track, at) },
            { label: "New clip here", run: () => { const s = root.snapDown(at); root.apply((id, clips) => id === track ? root.placeClip(clips, { start: s, len: Math.max(4, root.grid) }) : clips) } },
            { label: "Select all clips of this part", run: () => root.selectAll(track) },
            { sep: true },
            { label: "New section from here", disabled: at <= 0 || root.markers.some(m => m.start === at), run: () => root.engine.act("song.splitSection", [at]) },
            { label: "Automate a knob…", run: () => picker.openAt(g.x, g.y, t.label) }], g.x, g.y)
    }
    function headMenu(t, g, lanes) {
        const at = root.tracks.findIndex(x => x.id === t.id)
        root.menuRequested([{ heading: t.label },
            { label: lanes && lanes.any ? "Show the level's lane" : "Automate the level", disabled: !lanes, run: () => lanes.reveal("level") },
            { label: "On", checked: !t.off, run: () => root.engine.act("toggleTrackOff", [t.id]) },
            { label: "Solo", checked: t.solo, run: () => root.engine.act("toggleTrackSolo", [t.id]) },
            { label: "Solo as well", hint: "Shift", disabled: t.solo, run: () => root.engine.act("toggleTrackSolo", [t.id, true]) },
            { sep: true },
            { label: "Select its clips", run: () => root.selectAll(t.id) },
            { label: "Automate a knob…", run: () => picker.openAt(g.x, g.y, t.label) },
            { label: "Go to source", run: () => root.goToSource(t.id) },
            { sep: true },
            { label: "Move up", hint: "or drag it", disabled: at <= 0, run: () => root.engine.act("song.moveTrack", [t.id, at - 1]) },
            { label: "Move down", disabled: at >= root.tracks.length - 1, run: () => root.engine.act("song.moveTrack", [t.id, at + 1]) },
            { label: "Usual order", disabled: !root.arr.ownOrder, run: () => root.engine.act("song.resetTrackOrder", []) },
            { sep: true },
            { label: "Small lanes", checked: root.laneSize === "S", run: () => root.setLaneSize("S") },
            { label: "Medium lanes", checked: root.laneSize === "M", run: () => root.setLaneSize("M") },
            { label: "Large lanes", checked: root.laneSize === "L", run: () => root.setLaneSize("L") }], g.x, g.y)
    }
    readonly property var ownColors: [["Red", "#ff6b6b"], ["Orange", "#ff9f45"], ["Yellow", "#ffd166"], ["Green", "#6fcf7c"], ["Blue", "#4db6e8"], ["Purple", "#b388ff"]]
    function sectionMenu(s, g) {
        const len = s.len + (s.len === 1 ? " bar" : " bars"), first = markers.length > 0 && markers[0].id === s.id
        root.menuRequested([{ heading: s.name + " · " + len },
            { label: "Rename", hint: "double-click", run: () => root.renaming = s.id },
            { label: "Colour…", run: () => root.colorMenu("Colour of " + s.name, ["None", null], s.color, col => root.engine.act("song.setSectionColor", [s.id, col]), g) },
            { label: "Length…", hint: len, disabled: s.empty, run: () => root.barsMenu("Length of " + s.name, [1, 2, 4, 8, 12, 16, 24, 32], s.len, b => root.engine.act("song.setSectionBars", [s.id, b]), g) },
            { sep: true },
            { label: "Duplicate", disabled: s.empty, run: () => root.engine.act("song.duplicateSection", [s.id]) },
            { label: "New section after it", run: () => root.engine.act("song.insertSection", [s.id, 8]) },
            { label: "New section before it", run: () => { const i = root.markers.findIndex(m => m.id === s.id); root.engine.act("song.insertSection", [i > 0 ? root.markers[i - 1].id : null, 8]) } },
            { label: "Join with the one before", disabled: first, run: () => root.engine.act("song.joinSection", [s.id]) },
            { sep: true },
            { label: "Select its clips", disabled: s.empty, run: () => root.selectBars(s.start, s.start + s.len) },
            { label: "Loop it", disabled: s.empty, run: () => root.engine.act("song.setLoop", [{ start: s.start, len: s.len }]) },
            { sep: true },
            { label: "Delete with its bars", danger: true, run: () => { root.sel = ({}); root.engine.act("song.deleteSection", [s.id]) } }], g.x, g.y)
    }

    // ---- toolbar: what belongs together shares a panel ----
    readonly property bool tight: width < 1180
    readonly property bool narrow: width < 1000    // what the wheel and the clip menu do as well makes room
    component Glass: Rectangle { anchors.verticalCenter: parent ? parent.verticalCenter : undefined; height: 36; radius: 18; color: Theme.panel }
    component Bare: Item { // an icon without a button around it; a round field under the tool in use
        id: b
        property string icon: ""
        property string tip: ""
        property bool on: false
        signal clicked
        width: root.tight ? 32 : 36; height: 36
        Rectangle { visible: b.on; anchors.centerIn: parent; width: b.width - 2; height: 30; radius: 15; color: Theme.selected }
        Icon { anchors.centerIn: parent; name: b.icon; size: 16; color: bm.containsMouse ? Theme.accent : b.on ? Theme.text : Theme.dim }
        Tip { text: b.tip; shown: bm.containsMouse }
        MouseArea { id: bm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: b.clicked() }
    }
    component Word: Item { // a word that acts
        id: wd
        property string text: ""
        property string tip: ""
        property color ink: Theme.text
        signal clicked
        width: wt.implicitWidth + (root.tight ? 14 : 22); height: 36; opacity: enabled ? 1 : 0.35
        Text { id: wt; anchors.centerIn: parent; text: wd.text; color: wm.containsMouse && wd.enabled ? Theme.accent : wd.ink; font.pixelSize: 13; font.weight: Font.Medium }
        Tip { text: wd.tip; shown: wm.containsMouse && wd.tip !== "" }
        MouseArea { id: wm; anchors.fill: parent; enabled: wd.enabled; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: wd.clicked() }
    }
    component Flag: Rectangle { // a small switch in a track header
        id: fl
        property string text: ""
        property string tip: ""
        property bool lit: false
        property color fill: Theme.selected
        signal clicked(bool shift)
        width: ft.implicitWidth + 12; height: 18; radius: 9
        color: lit ? fill : fm.containsMouse ? Theme.hover : Theme.surface
        Text { id: ft; anchors.centerIn: parent; text: fl.text; color: fl.lit ? (fl.fill === Theme.accent ? "white" : Theme.text) : Theme.faint; font.pixelSize: 11; font.weight: Font.DemiBold }
        Tip { text: fl.tip; shown: fm.containsMouse }
        MouseArea { id: fm; anchors.fill: parent; anchors.margins: -2; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: (m) => fl.clicked((m.modifiers & Qt.ShiftModifier) !== 0) }
    }
    Rectangle {
        id: bar0
        x: 0; y: 0; width: parent.width; height: 44; color: Theme.bg; z: 5
        Row {
            x: 10; height: parent.height; spacing: root.tight ? 6 : 10
            Glass { // play the rack as a loop, or the song below
                width: 124
                Rectangle { x: root.arr.enabled ? 62 : 3; y: 3; width: 59; height: 30; radius: 15; color: Theme.selected; Behavior on x { NumberAnimation { duration: 140; easing.type: Easing.OutQuad } } }
                Repeater {
                    model: ["Loop", "Song"]
                    Item {
                        required property int index
                        required property string modelData
                        x: 3 + index * 59; width: 59; height: 36
                        Text { anchors.centerIn: parent; text: modelData; color: root.arr.enabled === (index === 1) ? Theme.accent : Theme.dim; font.pixelSize: 13; font.weight: Font.Medium }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.engine.act("song.setSongEnabled", [index === 1]) }
                    }
                }
            }
            Glass {
                width: tools.width + 4
                Row {
                    id: tools
                    x: 2
                    Bare { icon: "cursor"; tip: "Select and move (V): drag on empty space for a rubber band, Alt copies, corners fade"; on: root.tool === "select"; onClicked: root.tool = "select" }
                    Bare { icon: "pencil"; tip: "Draw clips and automation curves (B)"; on: root.tool === "draw"; onClicked: root.tool = "draw" }
                    Bare { icon: "scissors"; tip: "Cut clips (C)"; on: root.tool === "cut"; onClicked: root.tool = "cut" }
                    Bare { icon: "hand"; tip: "Drag the view (H)"; on: root.tool === "hand"; onClicked: root.tool = "hand" }
                }
            }
            Glass { // how the lanes behave
                width: setup.width + 8
                Row {
                    id: setup
                    x: 4
                    Word { text: "Snap " + root.grid; ink: Theme.dim; tip: "Clips, sections and the loop snap to " + root.grid + (root.grid === 1 ? " bar" : " bars") + ": click for 1, 4 or 8"; onClicked: { root.grid = root.grid === 1 ? 4 : root.grid === 4 ? 8 : 1; root.saveView() } }
                    Word { text: "Size " + root.laneSize; ink: Theme.dim; tip: "Height of all tracks: click for small, medium or large. Drag the lower edge of a track's name for its own height"; onClicked: root.setLaneSize(root.laneSize === "S" ? "M" : root.laneSize === "M" ? "L" : "S") }
                }
            }
            Glass { // what happens to the chosen clips
                visible: root.width > 830
                width: vary.width + 8
                Row {
                    id: vary
                    x: 4
                    Word { text: root.amount.charAt(0).toUpperCase() + root.amount.slice(1); ink: Theme.dim; tip: "How far a variation goes: click for subtle, medium or wild"; onClicked: root.amount = root.amount === "subtle" ? "medium" : root.amount === "medium" ? "wild" : "subtle" }
                    Word { text: "Variation"; tip: "Give the chosen clips a variation of their part"; enabled: root.canVary(); onClicked: root.engine.act("song.addVariationToClips", [root.selRefs(), root.amount]) }
                    Word { text: "Original"; tip: "Back to the part as it is in the rack"; enabled: root.canVary(); onClicked: root.engine.act("song.setClipsVariant", [root.selRefs(), null]) }
                    Word { text: "Glide"; tip: "Let the knobs travel from the clip before into the chosen ones"; enabled: root.canVary(); onClicked: { const g = mapToItem(null, 0, height), refs = root.selRefs(); root.menuRequested([0, 1, 2, 4, 8].map(b => ({ label: b ? "Glide " + b + (b === 1 ? " bar" : " bars") : "Cut (no glide)", run: () => root.engine.act("song.setClipsGlide", [refs, b]) })), g.x, g.y) } }
                }
            }
            Rectangle { // lay the whole song out
                anchors.verticalCenter: parent.verticalCenter; width: aa.implicitWidth + 28; height: 36; radius: 18
                color: am.pressed ? Qt.darker(Theme.accent, 1.15) : am.containsMouse ? Qt.lighter(Theme.accent, 1.1) : Theme.accent
                Text { id: aa; anchors.centerIn: parent; text: root.narrow ? "Auto" : "Auto-arrange"; color: "white"; font.pixelSize: 13; font.weight: Font.DemiBold }
                Tip { text: "Intro, build, drop and a way out, from the parts in the rack"; shown: am.containsMouse }
                MouseArea { id: am; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.engine.act("song.autoArrangeSong", []) }
            }
            Bare { y: 4; icon: "trash"; tip: "Clear the song"; onClicked: root.engine.act("song.clearSong", []) }
        }
        Row {
            anchors.right: parent.right; anchors.rightMargin: 12; height: parent.height
            Bare { y: 4; icon: "loop"; tip: "Follow the playhead"; on: root.follow && !root.strayed; onClicked: { root.follow = !root.follow || root.strayed; root.strayed = false; root.saveView() } }
            Bare { visible: !root.narrow; y: 4; icon: "minus"; tip: "Zoom out (Ctrl+wheel)"; onClicked: root.zoomAt(1 / 1.25, flick.width / 2) }
            Bare { visible: !root.narrow; y: 4; icon: "plus"; tip: "Zoom in (Ctrl+wheel)"; onClicked: root.zoomAt(1.25, flick.width / 2) }
            Bare { y: 4; icon: "fit"; tip: "Fit the whole song (F)"; onClicked: root.fit() }
        }
    }

    Text {
        visible: root.tracks.length === 0 && root.autos.length === 0
        anchors.centerIn: parent; text: "The rack has no tracks yet. Random or add a part first."; color: Theme.faint; font.pixelSize: 14
    }

    // ---- timeline ----
    Item {
        id: board
        x: 0; y: bar0.height; width: parent.width; height: parent.height - bar0.height - 4
        visible: root.tracks.length > 0 || root.autos.length > 0

        Text { // how long the song is
            visible: root.overviewH > 0 && root.arr.total > 0
            x: 12; y: 6; color: Theme.dim; font.pixelSize: 12; font.features: ({ "tnum": 1 })
            text: root.arr.total + " bars, " + Math.floor(root.seconds() / 60) + ":" + ("0" + root.seconds() % 60).slice(-2)
        }
        ArrangeOverview {
            id: overview
            objectName: "overview"
            visible: root.overviewH > 0
            x: root.labelW; y: 1; width: parent.width - root.labelW - 12; height: 26
            tracks: root.tracks; lanes: root.stored; markers: root.markers; bars: Math.max(root.songEnd, 16)
            viewFrom: flick.contentX / root.px; viewTo: (flick.contentX + flick.width) / root.px
            playPos: root.playPos
            onGoTo: (bar) => root.scrollTo(bar * root.px - flick.width / 2)
            onZoomRequested: (f) => root.zoomAt(f, flick.width / 2)
        }

        Timer { // a part held at the edge brings the rows beyond it into view
            interval: 16; repeat: true; running: root.rowFrom >= 0
            onTriggered: {
                const over = root.rowY < -6 ? -1 : root.rowY + (root.rowHs[root.rowFrom] || 0) > heads.height + 6 ? 1 : 0
                if (over) flick.contentY = root.clamp(flick.contentY + over * 7, 0, Math.max(0, flick.contentHeight - flick.height))
            }
        }
        Item { // lane labels, fixed on the left (they scroll up and down with the lanes)
            id: heads
            x: 0; y: root.overviewH + root.headH; width: root.labelW; height: parent.height - y; clip: true
            Repeater {
                model: root.tracks.length
                Rectangle {
                    id: head
                    required property int index
                    readonly property var t: root.tracks[index] || root.noTrack
                    readonly property var fader: t.fader || null
                    objectName: "track-head"
                    readonly property bool held: root.rowFrom === index
                    x: 0; y: held ? root.rowY : (root.rowYs[index] || 0) - flick.contentY
                    z: held ? 2 : 0
                    Behavior on y { enabled: root.rowFrom >= 0 && !head.held; NumberAnimation { duration: 110; easing.type: Easing.OutQuad } }
                    width: root.labelW - 6; height: root.rowHs[index] || root.laneH; radius: 10; color: held ? Theme.surface : Theme.panel
                    border.width: held ? 1 : 0; border.color: Theme.accent
                    readonly property bool roomy: height >= 48

                    // the level is a knob value of the part (or of its mixer)
                    property real level: 0
                    property bool turning: false
                    function readLevel() { if (fader) { const v = root.engine.valuesOf(fader.id)[fader.param]; level = v === undefined ? fader.def : Number(v) } }
                    function setLevel(v) { level = root.clamp(v, fader.min, fader.max); root.engine.setParam(fader.id, fader.param, level) }
                    onFaderChanged: readLevel()
                    MixerLanes { // the song may turn it
                        id: headLanes
                        engine: root.engine
                        keys: head.fader ? ["level"] : []
                        place: (k) => head.fader ? [head.fader.id, head.fader.param] : ["", ""]
                        onTurned: (id, param, v) => head.level = v
                        onRested: head.readLevel()
                    }
                    Connections {
                        target: root.engine
                        function onParamChanged(id, key, value) { if (head.fader && id === head.fader.id && key === head.fader.param) head.level = Number(value) }
                        function onStructureChanged() { head.readLevel() }
                    }
                    Connections {
                        target: root
                        function onMeterTick() { const p = root.engine.playing ? root.engine.channelPeak(head.t.id) : Qt.point(0, 0); meter.l = p.x; meter.r = p.y }
                    }
                    MouseArea {
                        id: headMouse
                        anchors.fill: parent; acceptedButtons: Qt.LeftButton | Qt.RightButton
                        preventStealing: true
                        cursorShape: head.held ? Qt.ClosedHandCursor : Qt.ArrowCursor
                        // up or down: the part goes to another place in the list
                        property real downY; property real grab; property string id
                        property bool moved: false
                        onPressed: (m) => { moved = false; grab = m.y; downY = mapToItem(heads, m.x, m.y).y; id = head.t.id }
                        onPositionChanged: (m) => {
                            if (!(m.buttons & Qt.LeftButton)) return
                            const y = mapToItem(heads, m.x, m.y).y
                            if (!moved && Math.abs(y - downY) > 6 && root.tracks.length > 1) { moved = true; root.rowY = y - grab; root.rowFrom = head.index }
                            if (moved) root.rowY = root.clamp(y - grab, -head.height * 0.6, heads.height - head.height * 0.4)
                        }
                        onReleased: { const from = root.rowFrom, to = root.rowTo; if (from < 0) return; if (to !== from && head.t.id === id) root.engine.act("song.moveTrack", [id, to]); root.rowFrom = -1 }
                        onCanceled: root.rowFrom = -1
                        onClicked: (m) => {
                            root.forceActiveFocus()
                            if (moved) return
                            if (m.button === Qt.RightButton) { const g = mapToItem(null, m.x, m.y); root.headMenu(head.t, g, head.fader ? headLanes : null) }
                            else root.selectAll(head.t.id)
                        }
                    }
                    Rectangle { x: 8; anchors.verticalCenter: parent.verticalCenter; width: 4; height: Math.min(34, parent.height - 12); radius: 2; color: head.t.color; opacity: head.t.off ? 0.4 : 1 }
                    Text {
                        x: 19; y: head.fader ? (head.roomy ? parent.height / 2 - 19 : 3) : (parent.height - height) / 2; width: flags.x - x - 4
                        text: head.turning ? "Level " + Math.round((head.level - head.fader.min) / (head.fader.max - head.fader.min) * 100) + " %" : head.t.label
                        color: head.t.off ? Theme.faint : Theme.text; font.pixelSize: 13; font.weight: Font.Medium; elide: Text.ElideRight
                    }
                    Row {
                        id: flags
                        x: parent.width - width - 20; y: head.fader ? (head.roomy ? parent.height / 2 - 20 : 3) : (parent.height - height) / 2; spacing: 3
                        Flag { objectName: "head-on"; text: "On"; lit: !head.t.off; tip: head.t.off ? "Switch it on" : "Switch it off"; onClicked: root.engine.act("toggleTrackOff", [head.t.id]) }
                        Flag { objectName: "head-solo"; text: "S"; lit: head.t.solo; fill: Theme.accent; tip: "Hear only this one (Shift: this one as well)"; onClicked: (shift) => root.engine.act("toggleTrackSolo", [head.t.id, shift]) }
                    }
                    Item { // the level: a slim slider
                        objectName: "head-level"
                        visible: head.fader !== null
                        x: 19; y: head.roomy ? parent.height / 2 + 3 : parent.height - 13; width: parent.width - x - 20; height: head.roomy ? 16 : 11
                        readonly property real n: head.fader ? root.clamp((head.level - head.fader.min) / Math.max(1e-6, head.fader.max - head.fader.min), 0, 1) : 0
                        Rectangle { anchors.verticalCenter: parent.verticalCenter; width: parent.width; height: 4; radius: 2; color: Theme.ringOff }
                        Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 5 + parent.n * (parent.width - 10); height: 4; radius: 2; color: head.t.off ? Theme.faint : head.t.color }
                        Image { // the cap of the modules' sliders, lying down
                            x: Math.round(5 + parent.n * (parent.width - 10)) - 10; y: Math.round(parent.height / 2) - 6; width: 20; height: 12
                            rotation: 90; mipmap: true; source: "art/cap-plain.png"
                        }
                        MouseArea {
                            id: lm
                            anchors.fill: parent; anchors.topMargin: -2; anchors.bottomMargin: -3; hoverEnabled: true; preventStealing: true; cursorShape: Qt.SizeHorCursor
                            property real x0; property real v0
                            property bool spent    // it was double-clicked: the rest of this press turns nothing
                            onPressed: (m) => { spent = false; headLanes.hold("level", true); x0 = m.x; v0 = head.level; head.turning = true }
                            onPressedChanged: if (!pressed) { head.turning = false; headLanes.hold("level", false) }   // (also when the view changes under the hand)
                            onPositionChanged: (m) => { if (pressed && !spent && Math.abs(m.x - x0) > 0) head.setLevel(v0 + (m.x - x0) / width * (head.fader.max - head.fader.min) * (m.modifiers & Qt.ShiftModifier ? 0.2 : 1)) }
                            onDoubleClicked: { spent = true; head.setLevel(head.fader.def) }
                        }
                        Tip { text: "Level: drag, Shift for fine, double-click to reset"; shown: lm.containsMouse && !lm.pressed }
                    }
                    LevelMeter { id: meter; x: parent.width - 13; y: 6; width: 6; height: parent.height - 12; showHold: false; visible: Prefs.showMeters }
                }
            }

            Item { // the heading of the automation lanes
                visible: root.tracks.length > 0 || root.autos.length > 0
                x: 0; y: root.trackBottom - root.headH - flick.contentY; width: root.labelW - 6; height: root.autoHeadH
                Text { x: 12; anchors.verticalCenter: parent.verticalCenter; text: "Automation"; color: Theme.dim; font.pixelSize: 11; font.letterSpacing: 1; font.weight: Font.Bold }
                Rectangle {
                    objectName: "auto-add"
                    x: parent.width - width; anchors.verticalCenter: parent.verticalCenter; width: 26; height: 20; radius: 10; color: addM.containsMouse ? Theme.hover : Theme.panel
                    Icon { anchors.centerIn: parent; name: "plus"; size: 12; color: addM.containsMouse ? Theme.accent : Theme.text2 }
                    Tip { text: "Automate a knob"; shown: addM.containsMouse }
                    MouseArea { id: addM; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: { const g = mapToItem(null, width + 6, -60); picker.openAt(g.x, g.y, "") } }
                }
            }
            Repeater {
                model: root.autos
                Rectangle {
                    id: albl
                    required property var modelData
                    required property int index
                    readonly property var row: root.autoRows[index] || ({ y: 0, h: 0 })
                    readonly property bool coll: modelData.collapsed === true
                    objectName: "auto-label"
                    x: 0; y: row.y - root.headH - flick.contentY; width: root.labelW - 6; height: row.h; radius: 10; color: Theme.panel
                    opacity: root.arr.enabled ? 1 : 0.55
                    border.width: root.flashLane === modelData.id ? 2 : 0; border.color: Theme.accent
                    Rectangle { x: 8; anchors.verticalCenter: parent.verticalCenter; width: 4; height: Math.min(34, parent.height - 12); radius: 2; color: modelData.color }
                    readonly property var parts: modelData.label.split(" · ")
                    Text { x: 19; y: coll ? (parent.height - height) / 2 : 9; text: Lettering.sentence(coll ? modelData.label : (parts[1] || modelData.label)); color: Theme.text2; font.pixelSize: coll ? 11 : 12; font.weight: coll ? Font.Normal : Font.DemiBold; width: parent.width - 40; elide: Text.ElideRight }
                    Text { visible: !coll; x: 19; y: 27; text: parts[0]; color: Theme.dim; font.pixelSize: 11; width: parent.width - 26; elide: Text.ElideRight }
                    Text { visible: !coll; x: 19; y: 44; text: root.fmtAuto(modelData, modelData.min) + " – " + root.fmtAuto(modelData, modelData.max); color: Theme.dim; font.pixelSize: 11 }
                    Text { x: parent.width - 18; y: coll ? (parent.height - height) / 2 : 9; text: coll ? "▸" : "▾"; color: Theme.dim; font.pixelSize: 11 }
                    MouseArea {
                        anchors.fill: parent; acceptedButtons: Qt.LeftButton | Qt.RightButton
                        onPressed: (m) => {
                            if (m.button === Qt.RightButton) { const g = mapToItem(null, m.x, m.y); root.laneMenu(albl.modelData, g.x, g.y) }
                            else if (m.x > parent.width - 24) root.engine.act("song.setAutomationCollapsed", [albl.modelData.id, !albl.coll])
                        }
                    }
                }
            }
            Repeater { // the lower edge of every row: drag it for a higher or lower track
                model: root.tracks.length + root.autos.length
                MouseArea {
                    id: brim
                    required property int index
                    readonly property var auto: index < root.tracks.length ? null : root.autos[index - root.tracks.length] || null
                    readonly property string rowId: auto ? auto.id : (root.tracks[index] || root.noTrack).id
                    readonly property var autoRow: auto ? root.autoRows[index - root.tracks.length] || null : null
                    readonly property real rowTop: autoRow ? autoRow.y - root.headH : root.rowYs[index] || 0
                    readonly property real rowH: autoRow ? autoRow.h : root.rowHs[index] || 0
                    objectName: "row-brim"
                    visible: root.rowFrom < 0 && !(auto && auto.collapsed)
                    z: 3; x: 0; y: rowTop + rowH - 4 - flick.contentY; width: root.labelW - 6; height: 7
                    hoverEnabled: true; preventStealing: true; cursorShape: Qt.SizeVerCursor
                    property real downY; property real wasH
                    property bool spent    // it was double-clicked: the rest of this press draws nothing
                    onPressed: (m) => { spent = false; downY = mapToItem(heads, m.x, m.y).y + flick.contentY; wasH = rowH }
                    onPositionChanged: (m) => { if (pressed && !spent) root.setRowH(rowId, Math.max(root.leastH, wasH + mapToItem(heads, m.x, m.y).y + flick.contentY - downY), (m.modifiers & Qt.ShiftModifier) !== 0) }
                    onReleased: root.saveView()
                    onDoubleClicked: (m) => { spent = true; root.setRowH(rowId, 0, (m.modifiers & Qt.ShiftModifier) !== 0) }
                    Rectangle { anchors.horizontalCenter: parent.horizontalCenter; y: 3; width: parent.width - 24; height: 2; radius: 1; color: brim.pressed ? Theme.accent : Theme.text2; visible: brim.containsMouse || brim.pressed }
                    Tip { text: "Drag: higher or lower. Shift: all tracks. Double-click: the usual height"; shown: brim.containsMouse && !brim.pressed }
                }
            }
        }

        Flickable {
            id: flick
            objectName: "arrange-view"
            x: root.labelW; y: root.overviewH; width: parent.width - root.labelW; height: parent.height - y
            contentWidth: root.contentW
            contentHeight: root.contentH
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            interactive: false // dragging is for clips; scroll with the wheel
            pixelAligned: true // (the view stands on whole pixels: hits and lines stay sharp)
            // the wheel scrolls sideways; with more lanes than fit it scrolls up and down, and Shift goes sideways; Ctrl zooms at the pointer
            WheelHandler {
                id: wheel
                acceptedDevices: PointerDevice.AllDevices; acceptedModifiers: Qt.KeyboardModifierMask
                onWheel: (e) => {
                    if (e.modifiers & (Qt.ControlModifier | Qt.MetaModifier)) { root.zoomAt(Math.pow(1.0018, e.angleDelta.y), wheel.parent.mapToItem(flick, e.x, e.y).x); return }
                    const tall = flick.contentHeight > flick.height + 1
                    if (tall && !(e.modifiers & Qt.ShiftModifier) && Math.abs(e.angleDelta.y) >= Math.abs(e.angleDelta.x))
                        flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, flick.contentY - e.angleDelta.y * 0.6))
                    else root.scrollTo(flick.contentX - (e.angleDelta.y + e.angleDelta.x) * 0.6)
                }
            }

            // under the clips: the lanes' panels, the bar lines and the section borders
            Repeater {
                model: root.tracks.length
                Rectangle { required property int index; x: 0; y: root.headH + (root.rowYs[index] || 0); width: root.contentW; height: root.rowHs[index] || root.laneH; radius: 10; color: Theme.panel }
            }
            Repeater {
                model: Math.floor(root.visibleBars / root.gridStep)
                Rectangle { required property int index; x: Math.round(index * root.gridStep * root.px); y: root.headH; width: 1; height: root.trackBottom - root.headH; color: Theme.line }
            }
            Repeater {
                model: root.markers
                Rectangle { required property var modelData; visible: modelData.start > 0; x: Math.round(modelData.start * root.px); y: root.headH; width: 1; height: root.trackBottom - root.headH; color: Theme.border; opacity: 0.8 }
            }

            // the lanes
            Repeater {
                model: root.tracks.length
                Item {
                    id: lane
                    required property int index
                    readonly property var modelData: root.tracks[index] || root.noTrack
                    readonly property color tint: modelData.color
                    property var clips: []        // only replaced when they differ: a drag in one lane leaves the others alone
                    property string clipsKey: "[]"
                    readonly property var source: root.lanes[modelData.id] || []
                    onSourceChanged: { const k = JSON.stringify(source); if (k !== clipsKey) { clipsKey = k; clips = JSON.parse(k) } }
                    objectName: "lane"
                    x: 0; y: root.headH + (root.rowYs[index] || 0)
                    z: root.rowFrom === index ? 1 : 0
                    Behavior on y { enabled: root.rowFrom >= 0; NumberAnimation { duration: 110; easing.type: Easing.OutQuad } }
                    width: root.contentW; height: root.rowHs[index] || root.laneH
                    opacity: root.arr.enabled ? modelData.off ? 0.45 : 1 : 0.55

                    Repeater { // the bodies
                        model: lane.clips
                        Rectangle {
                            required property var modelData
                            x: Math.round(modelData.start * root.px); y: 3
                            width: Math.max(1, Math.round((modelData.start + modelData.len) * root.px) - 1 - x); height: lane.height - 6
                            radius: Math.min(7, width / 3)
                            readonly property color dye: modelData.color || lane.tint   // (a colour of its own is a little stronger: it was chosen to be seen)
                            objectName: "clip-body"
                            color: Qt.rgba(dye.r, dye.g, dye.b, (modelData.variant ? 0.36 : 0.22) + (modelData.color ? 0.1 : 0))
                            border.width: 1; border.color: Qt.rgba(dye.r, dye.g, dye.b, modelData.variant || modelData.color ? 0.7 : 0.45)
                        }
                    }
                    ClipContent {
                        height: lane.height
                        clips: lane.clips; px: root.px; viewX: flick.contentX; viewW: flick.width; tint: lane.tint; lane: lane.index
                        previewOf: (variant) => root.previewOf(lane.modelData.id, variant)
                        rev: root.previewRev
                    }
                    Repeater { // names, frames and handles
                        model: lane.clips
                        Item {
                            id: clip
                            required property var modelData
                            readonly property bool selected: root.sel[root.keyOf(lane.modelData.id, modelData)] === true
                            readonly property bool hot: root.hover !== null && root.hover.track === lane.modelData.id && root.hover.start === modelData.start
                            readonly property color dye: modelData.color || lane.tint
                            readonly property string name: root.variantName(lane.modelData.id, modelData.variant)
                            x: Math.round(modelData.start * root.px); y: 3; width: Math.max(1, Math.round((modelData.start + modelData.len) * root.px) - 1 - x); height: lane.height - 6
                            Rectangle { // the name of the variation; over the hits only where there is no line for it
                                readonly property real beside: clip.modelData.glide > 0 && clip.width > clip.modelData.glide * root.px + 50 ? clip.modelData.glide * root.px + 4 : 0   // clear of the glide line
                                visible: clip.name !== "" && clip.width > 34
                                x: 3 + beside; y: 2; width: Math.min(nameT.implicitWidth + 10, clip.width - 6 - beside); height: 14; radius: 5
                                color: Qt.rgba(Theme.panel.r, Theme.panel.g, Theme.panel.b, 0.72)
                                Text { id: nameT; x: 5; width: parent.width - 8; anchors.verticalCenter: parent.verticalCenter; text: clip.name; color: Theme.text; elide: Text.ElideRight; font.pixelSize: 10; font.weight: Font.DemiBold }
                            }
                            Rectangle { anchors.fill: parent; radius: Math.min(7, clip.width / 3); color: "transparent"; visible: clip.selected || clip.hot; border.width: clip.selected ? 2 : 1; border.color: clip.selected ? Theme.text : Qt.rgba(clip.dye.r, clip.dye.g, clip.dye.b, 0.9) }
                            Repeater { // the fade corners
                                model: clip.hot && lane.modelData.canVary && clip.width > 30 ? ["in", "out"] : []
                                Rectangle {
                                    required property string modelData
                                    readonly property bool held: root.hover !== null && root.hover.zone === (modelData === "in" ? "fadeIn" : "fadeOut")
                                    x: root.fadeX(clip.modelData, modelData) - clip.x - 4; y: 0; width: 9; height: 9; radius: 4.5
                                    color: held ? Theme.accent : Theme.text; border.width: 1.5; border.color: Theme.panel
                                }
                            }
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        hoverEnabled: true
                        readonly property string zone: root.hover !== null && root.hover.track === lane.modelData.id ? root.hover.zone : ""
                        cursorShape: root.tool === "draw" ? Qt.CrossCursor : root.tool === "cut" ? Qt.SplitHCursor : zone === "l" || zone === "r" ? Qt.SizeHorCursor : zone === "fadeIn" || zone === "fadeOut" ? Qt.PointingHandCursor : Qt.ArrowCursor
                        function barAt(x) { return Math.max(0, Math.floor(x / root.px)) }
                        onExited: if (!pressed) root.hover = null

                        onPositionChanged: (m) => {
                            const b = barAt(m.x)
                            root.hoverBar = b
                            const d = root.drag
                            if (!pressed) {
                                const c = root.clipAtBar(lane.modelData.id, b), h = root.hover
                                const z = c ? root.zoneOf(lane.modelData, c, m.x, m.y) : ""
                                if (!c) root.hover = null
                                else if (!h || h.track !== lane.modelData.id || h.start !== c.start || h.zone !== z) root.hover = { track: lane.modelData.id, start: c.start, zone: z }
                                return
                            }
                            if (!d) return
                            root.nudge(m.x)
                            if (d.kind === "band") {
                                const x0 = Math.min(d.x0, m.x), x1 = Math.max(d.x0, m.x), y = lane.y + m.y, y0 = Math.min(d.y0, y), y1 = Math.max(d.y0, y)
                                if (!root.band && x1 - x0 < 4 && y1 - y0 < 4) return
                                root.band = { x: x0, y: y0, w: x1 - x0, h: y1 - y0 }
                                const s = Object.assign({}, d.base)
                                for (let i = 0; i < root.tracks.length; ++i) {
                                    const top = root.headH + root.rowYs[i]
                                    if (top > y1 || top + root.rowHs[i] < y0) continue
                                    for (const c of (root.stored[root.tracks[i].id] || [])) if (c.start * root.px < x1 && (c.start + c.len) * root.px > x0) s[root.keyOf(root.tracks[i].id, c)] = true
                                }
                                root.sel = s
                                return
                            }
                            const delta = b - d.from
                            const next = root.clone(d.orig)
                            if (d.kind === "fade") {
                                const c = d.clip, bars = Math.round(d.side === "in" ? m.x / root.px - c.start : c.start + c.len - m.x / root.px)
                                d.bars = root.clamp(bars, 0, c.len - ((d.side === "in" ? c.fadeOut : c.fadeIn) || 0))
                                for (const r of d.refs) for (const x of (next[r.track] || [])) if (x.start === r.start) x[d.side === "in" ? "fadeIn" : "fadeOut"] = Math.min(d.bars, x.len - ((d.side === "in" ? x.fadeOut : x.fadeIn) || 0))
                            } else if (d.kind === "draw") {
                                const a = root.snapDown(Math.min(d.from, b)), e = root.snapDown(Math.max(d.from, b)) + root.grid
                                next[d.track] = root.placeClip(d.orig[d.track], { start: a, len: e - a })
                            } else if (d.kind === "trim") {
                                const c = d.clip
                                const rest = d.orig[d.track].filter(x => x.start !== c.start)
                                const end = c.start + c.len
                                const clipNew = Object.assign({}, c)
                                if (d.edge === "l") { clipNew.start = Math.max(0, Math.min(delta ? root.snapNear(c.start + delta) : c.start, end - 1)); clipNew.len = end - clipNew.start }
                                else clipNew.len = Math.max(1, (delta ? root.snapNear(end + delta) : end) - c.start)
                                next[d.track] = root.placeClip(rest, clipNew)
                            } else {
                                const moving = root.sel
                                let lo = 1e9
                                for (const k of Object.keys(moving)) lo = Math.min(lo, Number(k.substring(k.lastIndexOf(":") + 1)))
                                const shift = Math.max(delta ? root.snapNear(d.start + delta) - d.start : 0, -lo)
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
                            root.autoSel = ({ lane: "", idx: ({}) })
                            const track = lane.modelData.id
                            const b = barAt(m.x)
                            root.lastBar = root.snapDown(b)
                            root.lastTrack = track
                            const orig = root.clone(root.stored)
                            const c = root.clipAtBar(track, b)
                            if (m.button === Qt.RightButton) {
                                const g = mapToItem(null, m.x, m.y)
                                if (!c) { root.emptyMenu(track, b, g); return }
                                const k = root.keyOf(track, c)
                                if (!root.sel[k]) { const s = {}; s[k] = true; root.sel = s }
                                root.clipMenu(track, c, b, g)
                                return
                            }
                            if (c) {
                                const k = root.keyOf(track, c)
                                if (root.tool === "cut") { const next = root.clone(orig); next[track] = root.splitAt(orig[track], root.grid > 1 ? root.snapNear(m.x / root.px) : b); root.commit(next); return }
                                const shiftKey = (m.modifiers & Qt.ShiftModifier) !== 0
                                if (!root.sel[k]) { const s = shiftKey ? Object.assign({}, root.sel) : {}; s[k] = true; root.sel = s }
                                else if (shiftKey) { const s = Object.assign({}, root.sel); delete s[k]; root.sel = s; return }
                                const zone = root.zoneOf(lane.modelData, c, m.x, m.y)
                                if (zone === "fadeIn" || zone === "fadeOut") root.drag = { kind: "fade", side: zone === "fadeIn" ? "in" : "out", clip: c, bars: -1, orig: orig, refs: root.selRefs().filter(r => { const t = root.trackOf(r.track); return t && t.canVary }) }
                                else root.drag = zone !== "body" ? { kind: "trim", edge: zone, track: track, clip: c, from: b, orig: orig }
                                                                 : { kind: "move", track: track, from: b, start: c.start, orig: orig, copy: (m.modifiers & Qt.AltModifier) !== 0, shift: 0 }
                                return
                            }
                            if (root.tool === "draw") {
                                root.drag = { kind: "draw", track: track, from: b, orig: orig }
                                const next = root.clone(orig); next[track] = root.placeClip(orig[track] || [], { start: root.snapDown(b), len: root.grid }); root.draft = next
                                return
                            }
                            const more = (m.modifiers & Qt.ShiftModifier) !== 0
                            if (!more) root.sel = ({})
                            if (root.tool === "select") root.drag = { kind: "band", x0: m.x, y0: lane.y + m.y, base: more ? root.sel : ({}) }
                        }

                        onReleased: (m) => {
                            const d = root.drag
                            root.drag = null
                            root.band = null
                            if (!d || !root.draft) { root.draft = null; return }
                            let moves
                            if (d.kind === "fade") {
                                root.draft = null
                                root.hover = null
                                if (d.bars >= 0 && d.bars !== ((d.side === "in" ? d.clip.fadeIn : d.clip.fadeOut) || 0)) root.engine.act("song.setClipsFade", [d.refs, d.side === "in" ? { fadeIn: d.bars } : { fadeOut: d.bars }])
                                return
                            }
                            if (d.kind === "move" || d.kind === "trim") {
                                if (JSON.stringify(root.draft) === JSON.stringify(d.orig)) { root.draft = null; return }
                                if (d.kind === "move") {
                                    moves = []
                                    for (const t of root.tracks) for (const c of (d.orig[t.id] || []))
                                        if (root.sel[root.keyOf(t.id, c)]) moves.push(root.moveOf({ track: t.id, clip: c }, c.start + d.shift, d.copy))
                                    const s = {}
                                    for (const k of Object.keys(root.sel)) { const i = k.lastIndexOf(":"); s[k.substring(0, i) + ":" + (Number(k.substring(i + 1)) + d.shift)] = true }
                                    root.sel = s
                                } else root.sel = ({})
                            }
                            root.commit(root.draft, moves)
                        }
                        onCanceled: { root.drag = null; root.band = null; root.draft = null }
                    }
                }
            }
            Rectangle { visible: root.band !== null; x: root.band ? root.band.x : 0; y: root.band ? root.band.y : 0; width: root.band ? root.band.w : 0; height: root.band ? root.band.h : 0; color: root.bandFill; border.width: 1; border.color: root.bandLine; radius: 3; enabled: false }

            // ---- automation lanes, after a divider ----
            Rectangle { visible: root.autos.length > 0; x: 0; y: root.trackBottom + 1; width: root.contentW; height: 1; color: Theme.border; enabled: false }
            Repeater {
                model: root.autos
                Item {
                    id: al
                    required property var modelData
                    required property int index
                    objectName: "auto-lane"
                    readonly property var row: root.autoRows[index] || ({ y: 0, h: 0 })
                    readonly property bool coll: modelData.collapsed === true
                    readonly property var pts: root.autoDraft[modelData.id] || modelData.points
                    readonly property real pad: coll ? 4 : 9
                    readonly property real span: Math.max(1, height - 2 * pad)
                    readonly property color col: modelData.color
                    readonly property var selIdx: root.autoSel.lane === modelData.id ? root.autoSel.idx : ({})
                    property int hoverIdx: -1
                    property var adrag: null      // a point drag, or a press on empty lane (marquee / add)
                    property var marq: null
                    readonly property bool drawing: adrag !== null && adrag.kind === "draw"
                    readonly property bool dense: drawing || (pts.length > 2 && (pts[pts.length - 1].bar - pts[0].bar) * root.px / pts.length < 7) // handles would lie on top of each other
                    readonly property int infoIdx: adrag && adrag.kind === "move" && adrag.moved ? adrag.anchor : hoverIdx
                    x: 0; y: row.y; width: root.contentW; height: row.h
                    opacity: root.arr.enabled ? 1 : 0.55

                    function clamp01(n) { return isNaN(n) ? 0 : Math.max(0, Math.min(1, n)) }
                    function nOf(v) { const mn = modelData.min, mx = modelData.max; return clamp01(modelData.exp && mn > 0 ? Math.log(Math.max(v, mn) / mn) / Math.log(mx / mn) : (v - mn) / (mx - mn)) }
                    function vOf(n) { const mn = modelData.min, mx = modelData.max, c = clamp01(n); return modelData.exp && mn > 0 ? mn * Math.pow(mx / mn, c) : mn + c * (mx - mn) }
                    function yOf(n) { return pad + (1 - n) * span }
                    function snap(bar, free) { const b = Math.max(0, bar); return free ? b : Math.round(b * 16) / 16 }
                    function hit(mx, my) {
                        let best = -1, bd = 81
                        for (let i = 0; i < pts.length; ++i) {
                            const dx = mx - pts[i].bar * root.px, dy = my - yOf(nOf(pts[i].v)), d = dx * dx + dy * dy
                            if (d <= bd) { bd = d; best = i }
                        }
                        return best
                    }
                    // the polyline as drawn: flat out to both edges, a hold point steps to the next one
                    readonly property var line: {
                        const out = []
                        if (!pts.length) return out
                        const p0 = pts[0]
                        out.push(Qt.point(0, yOf(nOf(p0.v))))
                        for (let i = 0; i < pts.length; ++i) {
                            const x = pts[i].bar * root.px, y = yOf(nOf(pts[i].v))
                            if (i > 0 && pts[i - 1].hold) out.push(Qt.point(x, yOf(nOf(pts[i - 1].v))))
                            out.push(Qt.point(x, y))
                        }
                        out.push(Qt.point(root.contentW, yOf(nOf(pts[pts.length - 1].v))))
                        return out
                    }
                    function makeDrag(i, idx, m) {
                        const orig = JSON.parse(JSON.stringify(pts)), G = 1 / 16
                        let dtMin = -1e9, dtMax = 1e9, dnMin = -1, dnMax = 1
                        for (const key of Object.keys(idx)) {
                            const k = Number(key)
                            if (k >= orig.length) continue
                            let j = k - 1, c = 0
                            while (j >= 0 && idx[j]) { j--; c++ }
                            dtMin = Math.max(dtMin, (j >= 0 ? orig[j].bar + (c + 1) * G : c * G) - orig[k].bar)
                            let u = k + 1; c = 0
                            while (u < orig.length && idx[u]) { u++; c++ }
                            if (u < orig.length) dtMax = Math.min(dtMax, orig[u].bar - (c + 1) * G - orig[k].bar)
                            const n = nOf(orig[k].v)
                            dnMin = Math.max(dnMin, -n); dnMax = Math.min(dnMax, 1 - n)
                        }
                        return { kind: "move", anchor: i, idx: idx, orig: orig, mx0: m.x, my0: m.y, moved: false, dtMin: dtMin, dtMax: dtMax, dnMin: dnMin, dnMax: dnMax }
                    }
                    function pressLeft(m) {
                        root.forceActiveFocus()
                        root.sel = ({})
                        const i = hit(m.x, m.y), shift = (m.modifiers & Qt.ShiftModifier) !== 0
                        if (root.tool === "draw") { adrag = { kind: "draw", mx0: m.x, my0: m.y, at: -1, v: 0, stroke: {}, old: pts, moved: false }; return }
                        let idx = Object.assign({}, selIdx)
                        if (i >= 0) {
                            if (shift) { if (idx[i]) { delete idx[i]; root.setAutoSel(modelData.id, idx); return } idx[i] = true }
                            else if (!idx[i]) { idx = ({}); idx[i] = true }
                            root.setAutoSel(modelData.id, idx)
                            adrag = makeDrag(i, idx, m)
                        } else {
                            if (!shift) { idx = ({}); root.setAutoSel(modelData.id, idx) }
                            adrag = { kind: "empty", mx0: m.x, my0: m.y, base: idx, marquee: false }
                        }
                    }
                    /** Freehand: a point on every 16th the pointer passed; the curve under the stroke is replaced. */
                    function drawTo(m, d) {
                        const s = Math.max(0, Math.round(m.x / root.px * 16)), v = vOf(1 - (m.y - pad) / span)
                        const from = d.at < 0 ? s : d.at, v0 = d.at < 0 ? v : d.v
                        for (let k = Math.min(from, s); k <= Math.max(from, s); ++k) d.stroke[k] = from === s ? v : v0 + (v - v0) * (k - from) / (s - from)
                        d.at = s; d.v = v
                        const line = strokeOf(d), a = line[0].bar, b = line[line.length - 1].bar
                        const o = Object.assign({}, root.autoDraft)
                        o[modelData.id] = d.old.filter(p => p.bar < a).concat(line, d.old.filter(p => p.bar > b))
                        root.autoDraft = o
                    }
                    function strokeOf(d) { return Object.keys(d.stroke).map(Number).sort((a, b) => a - b).map(k => ({ bar: k / 16, v: d.stroke[k] })) }
                    function dragTo(m) {
                        const d = adrag
                        if (!d) return
                        const dx = m.x - d.mx0, dy = m.y - d.my0
                        if (d.kind === "draw") {
                            if (!d.moved && Math.abs(dx) < 3 && Math.abs(dy) < 3) return
                            if (!d.moved) { d.moved = true; drawTo({ x: d.mx0, y: d.my0 }, d) }
                            drawTo(m, d)
                            return
                        }
                        if (d.kind === "move") {
                            if (!d.moved && Math.abs(dx) < 3 && Math.abs(dy) < 3) return
                            d.moved = true
                            const free = (m.modifiers & Qt.ShiftModifier) !== 0
                            const a0 = d.orig[d.anchor].bar
                            const dt = Math.max(d.dtMin, Math.min(d.dtMax, snap(a0 + dx / root.px, free) - a0))
                            const dn = Math.max(d.dnMin, Math.min(d.dnMax, -dy / span))
                            const next = d.orig.map((p, k) => d.idx[k] ? Object.assign({}, p, { bar: p.bar + dt, v: vOf(nOf(p.v) + dn) }) : p)
                            const o = Object.assign({}, root.autoDraft); o[modelData.id] = next; root.autoDraft = o
                        } else {
                            if (!d.marquee && Math.abs(dx) < 4 && Math.abs(dy) < 4) return
                            d.marquee = true
                            const x0 = Math.min(d.mx0, m.x), x1 = Math.max(d.mx0, m.x), y0 = Math.min(d.my0, m.y), y1 = Math.max(d.my0, m.y)
                            marq = { x: x0, y: y0, w: x1 - x0, h: y1 - y0 }
                            const idx = Object.assign({}, d.base)
                            for (let i = 0; i < pts.length; ++i) {
                                const px = pts[i].bar * root.px, py = yOf(nOf(pts[i].v))
                                if (px >= x0 && px <= x1 && py >= y0 && py <= y1) idx[i] = true
                            }
                            root.setAutoSel(modelData.id, idx)
                        }
                    }
                    function release(m) {
                        const d = adrag
                        adrag = null; marq = null
                        if (!d) return
                        if (d.kind === "draw" && d.moved) {
                            root.autoDraft = ({})
                            root.engine.act("song.drawAutomation", [modelData.id, strokeOf(d)])
                        } else if (d.kind === "move") {
                            const next = root.autoDraft[modelData.id]
                            if (!d.moved || !next) { root.autoDraft = ({}); return }
                            if (next.some((p, k) => p.bar !== d.orig[k].bar || p.v !== d.orig[k].v)) root.commitAuto(modelData.id, next)
                            else root.autoDraft = ({})
                        } else if (!d.marquee) {   // a click on the empty lane adds a point (snapped to 1/16 bar, Shift = free)
                            const bar = snap(m.x / root.px, (m.modifiers & Qt.ShiftModifier) !== 0)
                            const np = { bar: bar, v: vOf(1 - (m.y - pad) / span) }
                            const next = pts.filter(p => Math.abs(p.bar - bar) > 1e-6).concat([np]).sort((a, b) => a.bar - b.bar)
                            const idx = {}; idx[next.findIndex(p => p === np)] = true
                            root.setAutoSel(modelData.id, idx)
                            root.commitAuto(modelData.id, next)
                        }
                    }
                    function pointMenu(i, m) {
                        let idx = selIdx
                        if (!idx[i]) { idx = {}; idx[i] = true; root.setAutoSel(modelData.id, idx) }
                        const g = mapToItem(null, m.x, m.y), id = modelData.id, keys = Object.keys(idx)
                        const allHold = keys.every(k => pts[Number(k)] && pts[Number(k)].hold)
                        root.menuRequested([{ heading: modelData.label + (keys.length > 1 ? " · " + keys.length + " points" : " · bar " + (pts[i].bar + 1).toFixed(2)) },
                            { label: "Hold (step to the next point)", checked: allHold, run: () => root.toggleHold(id, idx) },
                            { label: keys.length > 1 ? "Delete " + keys.length + " points" : "Delete point", danger: true, run: () => root.deleteAutoPoints(id, idx) }], g.x, g.y)
                    }

                    Rectangle { anchors.fill: parent; radius: 10; color: Theme.panel; border.width: root.flashLane === modelData.id ? 2 : 0; border.color: Theme.accent }
                    Repeater {
                        model: Math.floor(root.visibleBars / root.gridStep)
                        Rectangle { required property int index; x: index * root.gridStep * root.px; width: 1; height: al.height; color: Theme.line; opacity: 0.7 }
                    }
                    Rectangle { visible: !al.coll; x: 0; y: al.height / 2; width: parent.width; height: 1; color: Theme.line; opacity: 0.5 }
                    Shape {
                        anchors.fill: parent
                        ShapePath {   // the area under the line
                            strokeColor: "transparent"; fillColor: Qt.rgba(al.col.r, al.col.g, al.col.b, 0.14)
                            PathPolyline { path: al.line.length ? al.line.concat([Qt.point(root.contentW, al.height), Qt.point(0, al.height)]) : [] }
                        }
                        ShapePath {
                            strokeColor: al.col; strokeWidth: 1.8; fillColor: "transparent"; joinStyle: ShapePath.RoundJoin
                            PathPolyline { path: al.line }
                        }
                    }
                    Repeater {
                        model: al.coll || al.dense ? [] : al.pts
                        Rectangle {
                            required property var modelData
                            required property int index
                            readonly property bool sel: al.selIdx[index] === true
                            objectName: "auto-point"
                            x: modelData.bar * root.px - 5; y: al.yOf(al.nOf(modelData.v)) - 5; width: 10; height: 10
                            radius: modelData.hold ? 2 : 5
                            color: sel ? Theme.text : al.col
                            border.width: 2; border.color: al.hoverIdx === index || sel ? Theme.text : Theme.panel
                        }
                    }
                    Rectangle {   // value and bar of the point under the mouse / being dragged
                        visible: !al.coll && al.infoIdx >= 0 && al.infoIdx < al.pts.length
                        readonly property var p: al.infoIdx >= 0 && al.infoIdx < al.pts.length ? al.pts[al.infoIdx] : ({ bar: 0, v: 0 })
                        x: p.bar * root.px + 9; y: Math.max(0, Math.min(al.height - height, al.yOf(al.nOf(p.v)) - height / 2)); width: infoT.width + 10; height: 16; radius: 3
                        color: Theme.surface; border.width: 1; border.color: Theme.border
                        Text { id: infoT; anchors.centerIn: parent; text: root.fmtAuto(al.modelData, parent.p.v) + " · " + (parent.p.bar + 1).toFixed(2); color: Theme.text; font.pixelSize: 11 }
                    }
                    Rectangle { visible: al.marq !== null; x: al.marq ? al.marq.x : 0; y: al.marq ? al.marq.y : 0; width: al.marq ? al.marq.w : 0; height: al.marq ? al.marq.h : 0; color: root.bandFill; border.width: 1; border.color: root.bandLine }
                    Text { visible: !al.coll && al.pts.length === 0; x: 10; anchors.verticalCenter: parent.verticalCenter; text: "Click to add a point, or draw a curve with the pencil"; color: Theme.dim; font.pixelSize: 11 }

                    MouseArea {
                        anchors.fill: parent
                        enabled: !al.coll && root.tool !== "hand"
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        hoverEnabled: true
                        cursorShape: root.tool === "draw" ? Qt.CrossCursor : al.hoverIdx >= 0 ? Qt.SizeAllCursor : Qt.CrossCursor
                        onExited: al.hoverIdx = -1
                        onPositionChanged: (m) => { if (pressed) al.dragTo(m); else al.hoverIdx = al.hit(m.x, m.y) }
                        onPressed: (m) => {
                            if (m.button === Qt.RightButton) { const i = al.hit(m.x, m.y); if (i >= 0) al.pointMenu(i, m); return }
                            al.pressLeft(m)
                        }
                        onReleased: (m) => { if (m.button === Qt.LeftButton) al.release(m) }
                        onDoubleClicked: (m) => {
                            const i = al.hit(m.x, m.y)
                            if (m.button !== Qt.LeftButton || i < 0) return
                            al.adrag = null
                            root.deleteAutoPoints(al.modelData.id, { [i]: true })
                        }
                    }
                }
            }

            // hand tool: drag anywhere to pan
            MouseArea {
                visible: root.tool === "hand"; enabled: visible
                x: 0; y: 0; width: Math.max(root.contentW, flick.width); height: Math.max(root.contentH, flick.height)
                cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                property point p0; property real cx0; property real cy0
                onPressed: (m) => { root.strayed = true; p0 = mapToItem(null, m.x, m.y); cx0 = flick.contentX; cy0 = flick.contentY }
                onPositionChanged: (m) => {
                    if (!pressed) return
                    const p = mapToItem(null, m.x, m.y)
                    flick.contentX = Math.max(0, Math.min(flick.contentWidth - flick.width, cx0 - (p.x - p0.x)))
                    flick.contentY = Math.max(0, Math.min(Math.max(0, flick.contentHeight - flick.height), cy0 - (p.y - p0.y)))
                }
            }

            // the loop region over the lanes, and the playhead
            Rectangle { visible: root.loop !== null; x: root.loop ? root.loop.start * root.px : 0; y: root.headH; width: root.loop ? root.loop.len * root.px : 0; height: root.trackBottom - root.headH; color: Qt.rgba(1, 0.35, 0.12, 0.07); enabled: false }

            Item { // ruler and sections: in place while the lanes scroll up
                id: headline
                x: 0; y: flick.contentY; z: 10; width: root.contentW; height: root.headH
                Rectangle { anchors.fill: parent; color: Theme.bg }

                // ruler: bar numbers; drag to set the loop region, click inside it to clear it
                Item {
                    id: ruler
                    x: 0; y: 0; width: root.contentW; height: root.rulerH
                    Repeater {
                        model: Math.floor(root.visibleBars / root.gridStep)
                        Text { required property int index; x: index * root.gridStep * root.px + 3; y: 2; text: index * root.gridStep + 1; color: Theme.dim; font.pixelSize: 11 }
                    }
                    Rectangle { visible: root.loop !== null; x: root.loop ? root.loop.start * root.px : 0; width: root.loop ? root.loop.len * root.px : 0; height: parent.height
                        color: Qt.rgba(1, 0.35, 0.12, 0.35); Rectangle { width: 2; height: parent.height; color: Theme.accent } Rectangle { x: parent.width - 2; width: 2; height: parent.height; color: Theme.accent } }
                    MouseArea {
                        id: rulerM
                        anchors.fill: parent; hoverEnabled: true
                        property int a
                        property bool moved
                        function region(b) { const s = root.snapDown(Math.min(a, b)); return { start: s, len: root.snapDown(Math.max(a, b)) + root.grid - s } }
                        onPressed: (m) => { root.forceActiveFocus(); a = Math.max(0, Math.floor(m.x / root.px)); root.lastBar = a; moved = false }
                        onPositionChanged: (m) => {
                            if (!pressed) return
                            const b = Math.max(0, Math.floor(m.x / root.px))
                            root.nudge(m.x)
                            if (b !== a) moved = true
                            if (moved) root.loopDraft = region(b)
                        }
                        onReleased: (m) => {
                            const b = Math.max(0, Math.floor(m.x / root.px))
                            root.loopDraft = null
                            if (moved) root.engine.act("song.setLoop", [region(b)])
                            else if (root.arr.loop && a >= root.arr.loop.start && a < root.arr.loop.start + root.arr.loop.len) root.engine.act("song.setLoop", [null])
                        }
                        Tip { text: "Drag to loop some bars, click the loop to take it off"; shown: rulerM.containsMouse && !rulerM.pressed }
                    }
                }

                // the named sections
                Repeater {
                    model: root.markers
                    Rectangle {
                        id: sec
                        required property var modelData
                        required property int index
                        readonly property bool dragged: root.secDrag !== null && root.secDrag.id === modelData.id
                        readonly property bool editing: root.renaming === modelData.id
                        readonly property bool dyed: modelData.color !== ""
                        readonly property color dye: dyed ? modelData.color : Theme.surface
                        readonly property color plain: Theme.light ? Theme.hover : Theme.surface   // (the page is as light as a surface there)
                        objectName: "section"
                        x: modelData.start * root.px; y: root.rulerH; z: dragged ? 1 : 0
                        width: Math.max(3, (dragged ? root.secDrag.len : modelData.len) * root.px - 2); height: root.sectionH - 3; radius: Math.min(7, width / 3)
                        color: dyed ? Qt.tint(Theme.surface, Qt.rgba(dye.r, dye.g, dye.b, Theme.light ? 0.5 : 0.42)) : secM.containsMouse ? (Theme.light ? Theme.selected : Theme.hover) : plain
                        opacity: modelData.empty ? 0.55 : 1
                        border.width: dragged || editing ? 1.5 : 0; border.color: Theme.accent
                        Text {
                            visible: !sec.editing && sec.width > 34
                            x: 8; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 12 - (barsT.visible ? barsT.width + 4 : 0)
                            text: sec.modelData.name; color: Theme.text2; font.weight: Font.Medium; font.pixelSize: 11; elide: Text.ElideRight
                        }
                        Text {
                            id: barsT
                            visible: !sec.editing && (sec.dragged || sec.width > 110)
                            anchors.right: parent.right; anchors.rightMargin: 9; anchors.verticalCenter: parent.verticalCenter
                            text: sec.modelData.empty ? "empty" : (sec.dragged ? root.secDrag.len : sec.modelData.len) + (sec.dragged ? " bars" : ""); color: sec.dragged ? Theme.accent : Theme.dim; font.pixelSize: 11
                        }
                        MouseArea {
                            id: secM
                            anchors.fill: parent; hoverEnabled: true; acceptedButtons: Qt.LeftButton | Qt.RightButton; enabled: !sec.editing
                            readonly property bool edge: sec.width > 14 && mouseX > width - 8 && !sec.modelData.empty
                            cursorShape: edge || sec.dragged ? Qt.SizeHorCursor : Qt.ArrowCursor
                            onPressed: (m) => {
                                root.forceActiveFocus()
                                if (m.button === Qt.RightButton) { const g = mapToItem(null, m.x, m.y); root.sectionMenu(sec.modelData, g) }
                                else if (edge) root.secDrag = { id: sec.modelData.id, start: sec.modelData.start, len: sec.modelData.len, was: sec.modelData.len }
                                else { root.lastBar = sec.modelData.start; root.selectBars(sec.modelData.start, sec.modelData.start + sec.modelData.len) }
                            }
                            onPositionChanged: (m) => {
                                if (!pressed || !sec.dragged) return
                                const end = root.snapNear(Math.round((sec.x + m.x) / root.px)), s = root.secDrag
                                root.nudge(sec.x + m.x)
                                if (Math.max(1, end - s.start) !== s.len) root.secDrag = { id: s.id, start: s.start, len: Math.max(1, end - s.start), was: s.was }
                            }
                            onReleased: {
                                const s = root.secDrag
                                root.secDrag = null
                                if (s && s.len !== s.was) { root.sel = ({}); root.engine.act("song.setSectionBars", [s.id, s.len]) }
                            }
                            onCanceled: root.secDrag = null
                            onDoubleClicked: (m) => { if (m.button === Qt.LeftButton && !edge) root.renaming = sec.modelData.id }
                            Tip { text: secM.edge ? "Drag to make it longer or shorter" : sec.modelData.name + ": double-click to rename, right-click for more"; shown: secM.containsMouse && !secM.pressed }
                        }
                        Loader {
                            active: sec.editing
                            anchors.fill: parent
                            sourceComponent: TextInput {
                                objectName: "section-name"
                                x: 8; width: Math.max(80, sec.width - 12); height: sec.height; verticalAlignment: TextInput.AlignVCenter
                                color: Theme.text; font.pixelSize: 11; font.weight: Font.Medium; selectByMouse: true; selectionColor: Theme.accent; maximumLength: 24
                                text: sec.modelData.name
                                property bool done: false
                                function finish(keep) { if (done) return; done = true; const id = sec.modelData.id, name = text; root.renaming = ""; root.forceActiveFocus(); if (keep && name.trim() !== "" && name !== sec.modelData.name) root.engine.act("song.renameSection", [id, name]) }
                                Component.onCompleted: { forceActiveFocus(); selectAll() }
                                onAccepted: finish(true)
                                Keys.onEscapePressed: finish(false)
                                onActiveFocusChanged: if (!activeFocus) finish(true)
                            }
                        }
                    }
                }
                Rectangle { // one more
                    objectName: "section-add"
                    visible: root.markers.length > 0
                    readonly property var last: root.markers.length ? root.markers[root.markers.length - 1] : ({ id: "", start: 0, len: 0 })
                    x: (last.start + last.len) * root.px + 3; y: root.rulerH; width: 26; height: root.sectionH - 3; radius: 7
                    color: plusM.containsMouse ? Theme.hover : Theme.panel
                    Icon { anchors.centerIn: parent; name: "plus"; size: 11; color: plusM.containsMouse ? Theme.accent : Theme.dim }
                    Tip { text: "New section at the end"; shown: plusM.containsMouse }
                    MouseArea { id: plusM; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.engine.act("song.insertSection", [parent.last.id, 8]) }
                }
            }
            Rectangle { // where the section being dragged will end
                visible: root.secDrag !== null; z: 11; x: root.secDrag ? (root.secDrag.start + root.secDrag.len) * root.px - 1 : 0; y: flick.contentY + root.rulerH; width: 1.5; height: root.trackBottom; color: Theme.accent; enabled: false
            }
            Rectangle { visible: root.playPos >= 0; z: 12; x: root.playPos * root.px; y: 0; width: 2; height: parent.height; color: Theme.accent; enabled: false }
        }
    }

    Rectangle { // how far down the lanes are scrolled
        visible: board.visible && flick.contentHeight > flick.height + 1
        readonly property real area: flick.height - root.headH - 8
        x: parent.width - 6; width: 4; radius: 2; color: Theme.selected; opacity: 0.8
        height: Math.max(24, area * flick.height / flick.contentHeight)
        y: board.y + root.overviewH + root.headH + 4 + (area - height) * flick.contentY / Math.max(1, flick.contentHeight - flick.height)
    }

    // ---- keyboard: V / B / C / H tools, F fits the song to the window, S or Ctrl+B split at the playhead while playing (at the mouse when stopped), Delete, Esc, Ctrl+A / C / V / D, arrows ----
    Keys.onPressed: (e) => {
        if (renaming !== "") { e.accepted = false; return }   // a name is being typed: what the field leaves over is not for the clips
        const mod = (e.modifiers & (Qt.ControlModifier | Qt.MetaModifier)) !== 0
        const k = e.text.toLowerCase()
        const has = Object.keys(sel).length > 0
        let handled = true
        if (!mod && k === "v") tool = "select"
        else if (!mod && k === "b") tool = "draw"
        else if (!mod && k === "c") tool = "cut"
        else if ((!mod && k === "s") || (mod && e.key === Qt.Key_B)) splitSelected(playPos >= 0 ? Math.floor(playPos) : hoverBar)  // playhead while playing, mouse position when stopped
        else if (!mod && k === "f") fit()
        else if (!mod && k === "h") tool = "hand"
        else if (!has && autoSelCount() > 0 && (e.key === Qt.Key_Delete || e.key === Qt.Key_Backspace)) deleteAutoPoints(autoSel.lane, autoSel.idx)
        else if (!has && autoSelCount() > 0 && e.key === Qt.Key_Escape) autoSel = { lane: "", idx: ({}) }
        else if (has && (e.key === Qt.Key_Delete || e.key === Qt.Key_Backspace)) deleteSelected()
        else if (e.key === Qt.Key_Escape && has) sel = ({})
        else if (mod && e.key === Qt.Key_A) selectAll()
        else if (has && mod && e.key === Qt.Key_C) clipboard = selectedItems()
        else if (mod && e.key === Qt.Key_V && clipboard.length) paste(lastTrack, lastBar)
        else if (has && mod && e.key === Qt.Key_D) duplicateSelected()
        else if (has && (e.key === Qt.Key_Left || e.key === Qt.Key_Right)) {
            const d = (e.key === Qt.Key_Left ? -1 : 1) * grid
            const items = selectedItems()
            if (items.some(x => x.clip.start + d < 0)) { e.accepted = true; return }
            const gone = {}
            for (const x of items) gone[keyOf(x.track, x.clip)] = true
            apply((t, clips) => items.filter(x => x.track === t).reduce((acc, x) => placeClip(acc, Object.assign({}, x.clip, { start: x.clip.start + d })), clips.filter(c => !gone[keyOf(t, c)])),
                  items.map(x => moveOf(x, x.clip.start + d, false)))
            const s = {}
            for (const x of items) s[keyOf(x.track, { start: x.clip.start + d })] = true
            sel = s
        }
        else handled = false
        e.accepted = handled
    }
}
