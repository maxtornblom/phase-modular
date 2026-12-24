import "lettering.mjs" as Lettering
import QtQuick
import QtQuick.Shapes

// Arrange: every part of the rack gets a lane; where there is a clip the part plays. Select, move (Alt copies), trim,
// draw, cut, delete and duplicate clips; give clips variations and glides; drag on the ruler to loop a stretch.
// Below the track lanes, after a divider, sit the knob automation lanes: a polyline of points (click to add, drag to move, double-click to delete).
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
    property string tool: "select"    // select | draw | cut | hand
    property string amount: "medium"
    property real px: 14              // pixels per bar
    property int bar: -1              // playhead (song bar), -1 when not playing
    property int hoverBar: 0
    property int lastBar: 0
    property var loopDraft: null
    readonly property var loop: loopDraft ? loopDraft : arr.loop
    property var clipboard: []        // [{track, clip}]
    property var drag: null

    // ---- knob automation lanes ----
    readonly property var autos: arr.automation || []
    property var autoDraft: ({})                       // laneId -> points while one is being dragged
    property var autoSel: ({ lane: "", idx: ({}) })    // the selected points of one lane: index -> true
    property string flashLane: ""
    readonly property real autoH: 72
    readonly property real autoCollapsedH: 24
    readonly property real autoHeadH: 22
    readonly property real trackBottom: rulerH + sectionH + 2 + tracks.length * (laneH + laneGap)
    readonly property var autoRows: {
        const out = []
        let y = trackBottom + autoHeadH
        for (const l of autos) { const h = l.collapsed ? autoCollapsedH : autoH; out.push({ y: y, h: h }); y += h + laneGap + 2 }
        return out
    }
    readonly property real autoBottom: autos.length && autoRows.length ? autoRows[autoRows.length - 1].y + autoRows[autoRows.length - 1].h : trackBottom
    readonly property real contentH: autoBottom + 10
    property real stepAtBar: 0

    readonly property real labelW: 112
    readonly property real rulerH: 18
    readonly property real sectionH: 20
    readonly property real laneH: 34
    readonly property real laneGap: 2

    function lanesTotal(l) { let m = 0; for (const t of tracks) for (const c of (l[t.id] || [])) m = Math.max(m, c.start + c.len); return m }
    function autoLastBar() { let m = 0; for (const l of autos) for (const p of l.points) m = Math.max(m, p.bar); return Math.ceil(m) }
    readonly property int visibleBars: Math.max(32, Math.ceil((Math.max(lanesTotal(lanes), arr.total, autoLastBar()) + 8) / 8) * 8)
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
        function onActivity(id, v) { if (id === "__song") { root.bar = v; root.lastEvent = Date.now(); root.stepAtBar = root.engine.step } }
    }
    // the song position in 16ths, for the ghost pointers on automated knobs (Prefs.songStep; -1 when nothing plays)
    function updateSongStep() {
        if (bar < 0) { Prefs.songStep = -1; return }
        const ab = arr.loop ? arr.loop.start + bar % Math.max(1, arr.loop.len) : bar % Math.max(1, arr.total)
        Prefs.songStep = ab * 16 + Math.max(0, Math.min(15, engine.step - stepAtBar))
    }
    Timer {
        interval: 66; repeat: true
        running: !!root.engine && root.engine.playing && root.arr.enabled && root.autos.length > 0
        onTriggered: root.updateSongStep()
        onRunningChanged: if (!running) Prefs.songStep = -1
    }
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
            flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, autoRows[i].y - 30))
            flashLane = id
            flashTimer.restart()
        }
    }
    Timer { id: flashTimer; interval: 1400; onTriggered: root.flashLane = "" }
    function fit() {
        const bars = Math.max(8, arr.total, lanesTotal(stored), autoLastBar())
        px = Math.max(5, Math.min(60, (flick.width - 24) / bars))
        flick.contentX = 0; flick.contentY = 0
    }
    function laneMenu(l, sx, sy) {
        root.menuRequested([{ heading: l.label },
            { label: l.collapsed ? "Expand" : "Collapse", run: () => root.engine.act("song.setAutomationCollapsed", [l.id, !l.collapsed]) },
            { label: "Go to module", run: () => root.goToSource(l.module) },
            { sep: true },
            { label: "Clear points", run: () => root.engine.act("song.clearAutomation", [l.id]) },
            { label: "Remove lane", danger: true, run: () => root.engine.act("song.removeAutomation", [l.id]) }], sx, sy)
    }
    Timer { interval: 400; running: true; repeat: true; onTriggered: if (Date.now() - root.lastEvent > 4 * 60000 / Math.max(1, root.arr.bpm) * 2.2) root.bar = -1 }

    // ---- toolbar: what belongs together shares a panel ----
    component Glass: Rectangle { anchors.verticalCenter: parent ? parent.verticalCenter : undefined; height: 36; radius: 18; color: Theme.panel }
    component Bare: Item { // an icon without a button around it; a round field under the tool in use
        id: b
        property string icon: ""
        property string tip: ""
        property bool on: false
        signal clicked
        width: 36; height: 36
        Rectangle { visible: b.on; anchors.centerIn: parent; width: 34; height: 30; radius: 15; color: Theme.selected }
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
        width: wt.implicitWidth + (root.width < 1000 ? 16 : 22); height: 36; opacity: enabled ? 1 : 0.35
        Text { id: wt; anchors.centerIn: parent; text: wd.text; color: wm.containsMouse && wd.enabled ? Theme.accent : wd.ink; font.pixelSize: 13; font.weight: Font.Medium }
        Tip { text: wd.tip; shown: wm.containsMouse && wd.tip !== "" }
        MouseArea { id: wm; anchors.fill: parent; enabled: wd.enabled; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: wd.clicked() }
    }
    Rectangle {
        id: bar0
        x: 0; y: 0; width: parent.width; height: 44; color: Theme.bg
        Row {
            x: 10; height: parent.height; spacing: bar0.width < 1000 ? 6 : 10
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
                    Bare { icon: "cursor"; tip: "Select and move (V)"; on: root.tool === "select"; onClicked: root.tool = "select" }
                    Bare { icon: "pencil"; tip: "Draw clips (B)"; on: root.tool === "draw"; onClicked: root.tool = "draw" }
                    Bare { icon: "scissors"; tip: "Cut clips (C)"; on: root.tool === "cut"; onClicked: root.tool = "cut" }
                    Bare { icon: "hand"; tip: "Drag the view (H)"; on: root.tool === "hand"; onClicked: root.tool = "hand" }
                }
            }
            Glass { // what happens to the chosen clips
                width: vary.width + 8
                Row {
                    id: vary
                    x: 4
                    Word { text: root.amount.charAt(0).toUpperCase() + root.amount.slice(1); ink: Theme.dim; tip: "How far a variation goes: click for subtle, medium or wild"; onClicked: root.amount = root.amount === "subtle" ? "medium" : root.amount === "medium" ? "wild" : "subtle" }
                    Word { text: "Variation"; enabled: root.canVary(); onClicked: root.engine.act("song.addVariationToClips", [root.selRefs(), root.amount]) }
                    Word { text: "Original"; enabled: root.canVary(); onClicked: root.engine.act("song.setClipsVariant", [root.selRefs(), null]) }
                    Word { text: "Glide"; enabled: root.canVary(); onClicked: { const g = mapToItem(null, 0, height), refs = root.selRefs(); root.menuRequested([0, 1, 2, 4, 8].map(b => ({ label: b ? "Glide " + b + (b === 1 ? " bar" : " bars") : "Cut (no glide)", run: () => root.engine.act("song.setClipsGlide", [refs, b]) })), g.x, g.y) } }
                }
            }
            Rectangle { // lay the whole song out
                anchors.verticalCenter: parent.verticalCenter; width: aa.implicitWidth + 28; height: 36; radius: 18
                color: am.pressed ? Qt.darker(Theme.accent, 1.15) : am.containsMouse ? Qt.lighter(Theme.accent, 1.1) : Theme.accent
                Text { id: aa; anchors.centerIn: parent; text: "Auto-arrange"; color: "white"; font.pixelSize: 13; font.weight: Font.DemiBold }
                Tip { text: "Intro, build, drop and a way out, from the parts in the rack"; shown: am.containsMouse }
                MouseArea { id: am; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.engine.act("song.autoArrangeSong", []) }
            }
            Bare { y: 4; icon: "trash"; tip: "Clear the song"; onClicked: root.engine.act("song.clearSong", []) }
        }
        Row {
            anchors.right: parent.right; anchors.rightMargin: 12; height: parent.height
            Text { visible: bar0.width > 860; anchors.verticalCenter: parent.verticalCenter; color: Theme.dim; font.pixelSize: 12; font.features: ({ "tnum": 1 }); rightPadding: 8; text: root.arr.total > 0 ? root.arr.total + " bars, " + Math.floor(root.seconds() / 60) + ":" + ("0" + root.seconds() % 60).slice(-2) : "" }
            Bare { y: 4; icon: "minus"; tip: "Zoom out"; onClicked: root.px = Math.max(5, root.px / 1.25) }
            Bare { y: 4; icon: "plus"; tip: "Zoom in"; onClicked: root.px = Math.min(60, root.px * 1.25) }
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

        Item { // lane labels, fixed on the left (they scroll up and down with the lanes)
            x: 0; y: 0; width: root.labelW; height: parent.height; clip: true
        Column {
            x: 0; y: root.rulerH + root.sectionH + 2 - flick.contentY; width: root.labelW; spacing: root.laneGap
            Repeater {
                model: root.tracks
                Rectangle {
                    required property var modelData
                    width: root.labelW - 6; height: root.laneH; radius: 10; color: Theme.panel
                    opacity: modelData.off ? 0.5 : 1
                    Rectangle { x: 8; anchors.verticalCenter: parent.verticalCenter; width: 4; height: Math.min(18, parent.height - 10); radius: 2; color: modelData.color }
                    Text { x: 19; anchors.verticalCenter: parent.verticalCenter; text: modelData.label; color: Theme.text; font.pixelSize: 13; font.weight: Font.Medium; width: parent.width - 16; elide: Text.ElideRight }
                    TapHandler {
                        acceptedButtons: Qt.RightButton
                        onTapped: (p) => { const g = parent.mapToItem(null, p.position.x, p.position.y); root.menuRequested([{ heading: modelData.label }, { label: "Go to source", run: () => root.goToSource(modelData.id) }, { label: "Solo", checked: modelData.solo, run: () => root.engine.act("toggleTrackSolo", [modelData.id]) }, { label: "Off", checked: modelData.off, run: () => root.engine.act("toggleTrackOff", [modelData.id]) }], g.x, g.y) }
                    }
                }
            }
        }

        Text { visible: root.autos.length > 0; x: 12; y: root.trackBottom + 4 - flick.contentY; text: "Automation"; color: Theme.dim; font.pixelSize: 11; font.letterSpacing: 1; font.weight: Font.Bold }
        Repeater {
            model: root.autos
            Rectangle {
                id: albl
                required property var modelData
                required property int index
                readonly property var row: root.autoRows[index] || ({ y: 0, h: 0 })
                readonly property bool coll: modelData.collapsed === true
                objectName: "auto-label"
                x: 0; y: row.y - flick.contentY; width: root.labelW - 6; height: row.h; radius: 10; color: Theme.panel
                opacity: root.arr.enabled ? 1 : 0.55
                border.width: root.flashLane === modelData.id ? 2 : 0; border.color: Theme.accent
                Rectangle { x: 8; anchors.verticalCenter: parent.verticalCenter; width: 4; height: Math.min(18, parent.height - 10); radius: 2; color: modelData.color }
                readonly property var parts: modelData.label.split(" · ")
                Text { x: 19; y: coll ? (parent.height - height) / 2 : 7; text: Lettering.sentence(coll ? modelData.label : (parts[1] || modelData.label)); color: Theme.text2; font.pixelSize: coll ? 10 : 11; font.weight: coll ? Font.Normal : Font.DemiBold; width: parent.width - 32; elide: Text.ElideRight }
                Text { visible: !coll; x: 19; y: 23; text: parts[0]; color: Theme.dim; font.pixelSize: 11; width: parent.width - 20; elide: Text.ElideRight }
                Text { visible: !coll; x: 19; y: 40; text: root.fmtAuto(modelData, modelData.min) + " – " + root.fmtAuto(modelData, modelData.max); color: Theme.dim; font.pixelSize: 11 }
                Text { x: parent.width - 18; y: coll ? (parent.height - height) / 2 : 7; text: coll ? "▸" : "▾"; color: Theme.dim; font.pixelSize: 11 }
                MouseArea {
                    anchors.fill: parent; acceptedButtons: Qt.LeftButton | Qt.RightButton
                    onPressed: (m) => {
                        if (m.button === Qt.RightButton) { const g = mapToItem(null, m.x, m.y); root.laneMenu(albl.modelData, g.x, g.y) }
                        else if (m.x > parent.width - 24) root.engine.act("song.setAutomationCollapsed", [albl.modelData.id, !albl.coll])
                    }
                }
            }
        }
        }

        Flickable {
            id: flick
            x: root.labelW; y: 0; width: parent.width - root.labelW; height: parent.height
            contentWidth: root.contentW + 20
            contentHeight: root.contentH
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            interactive: false // dragging is for clips; scroll with the wheel
            // the wheel scrolls sideways; with more lanes than fit it scrolls up and down, and Shift goes sideways
            WheelHandler {
                acceptedDevices: PointerDevice.AllDevices; acceptedModifiers: Qt.KeyboardModifierMask
                onWheel: (e) => {
                    const tall = flick.contentHeight > flick.height + 1
                    if (tall && !(e.modifiers & Qt.ShiftModifier) && Math.abs(e.angleDelta.y) >= Math.abs(e.angleDelta.x))
                        flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, flick.contentY - e.angleDelta.y * 0.6))
                    else flick.contentX = Math.max(0, Math.min(flick.contentWidth - flick.width, flick.contentX - (e.angleDelta.y + e.angleDelta.x) * 0.6))
                }
            }

            // ruler: bar numbers; drag to set the loop region, click inside it to clear it
            Item {
                id: ruler
                x: 0; y: 0; width: root.contentW; height: root.rulerH
                Repeater {
                    model: Math.floor(root.visibleBars / 4)
                    Text { required property int index; x: index * 4 * root.px + 3; y: 2; text: index * 4 + 1; color: Theme.dim; font.pixelSize: 11 }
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
                        x: startOf() * root.px; width: modelData.bars * root.px - 2; height: parent.height - 2; radius: 6
                        color: Theme.surface
                        Text { x: 8; anchors.verticalCenter: parent.verticalCenter; text: modelData.name; color: Theme.text2; font.weight: Font.Medium; font.pixelSize: 11; width: parent.width - 8; elide: Text.ElideRight }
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

                    Rectangle { anchors.fill: parent; radius: 10; color: Theme.panel }

                    Repeater {
                        model: root.lanes[lane.modelData.id] || []
                        Rectangle {
                            id: clip
                            required property var modelData
                            readonly property bool selected: root.sel[root.keyOf(lane.modelData.id, modelData)] === true
                            x: modelData.start * root.px; y: 3
                            width: modelData.len * root.px - 1; height: lane.height - 6
                            radius: 7
                            color: Qt.rgba(Qt.color(lane.modelData.color).r, Qt.color(lane.modelData.color).g, Qt.color(lane.modelData.color).b, modelData.variant ? 0.42 : 0.26)
                            border.width: selected ? 2 : 0
                            border.color: selected ? Theme.text : Qt.rgba(Qt.color(lane.modelData.color).r, Qt.color(lane.modelData.color).g, Qt.color(lane.modelData.color).b, 0.9)
                            clip: true
                            Rectangle { x: 5; anchors.verticalCenter: parent.verticalCenter; width: 4; height: parent.height - 10; radius: 2; color: lane.modelData.color }   // the part's colour at its start
                            Text { visible: modelData.variant !== undefined && modelData.variant !== null; x: 15; anchors.verticalCenter: parent.verticalCenter; text: root.variantName(lane.modelData.id, modelData.variant); color: Theme.light ? "#3a2a22" : "#ffffff"; elide: Text.ElideRight; width: parent.width - 18; font.pixelSize: 11; font.weight: Font.DemiBold }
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
                            root.autoSel = ({ lane: "", idx: ({}) })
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
                    function dragTo(m) {
                        const d = adrag
                        if (!d) return
                        const dx = m.x - d.mx0, dy = m.y - d.my0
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
                        if (d.kind === "move") {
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
                    Repeater {   // a faint line every 4 bars
                        model: Math.floor(root.visibleBars / 4)
                        Rectangle { required property int index; x: index * 4 * root.px; width: 1; height: al.height; color: Theme.line; opacity: 0.7 }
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
                        model: al.coll ? [] : al.pts
                        Rectangle {
                            required property var modelData
                            required property int index
                            readonly property bool sel: al.selIdx[index] === true
                            objectName: "auto-point"
                            x: modelData.bar * root.px - 5; y: al.yOf(al.nOf(modelData.v)) - 5; width: 10; height: 10
                            radius: modelData.hold ? 2 : 5
                            color: sel ? "#ffffff" : al.col
                            border.width: 2; border.color: al.hoverIdx === index || sel ? "#ffffff" : Theme.panel
                        }
                    }
                    Rectangle {   // value and bar of the point under the mouse / being dragged
                        visible: !al.coll && al.infoIdx >= 0 && al.infoIdx < al.pts.length
                        readonly property var p: al.infoIdx >= 0 && al.infoIdx < al.pts.length ? al.pts[al.infoIdx] : ({ bar: 0, v: 0 })
                        x: p.bar * root.px + 9; y: Math.max(0, Math.min(al.height - height, al.yOf(al.nOf(p.v)) - height / 2)); width: infoT.width + 10; height: 16; radius: 3
                        color: Theme.surface; border.width: 1; border.color: Theme.border
                        Text { id: infoT; anchors.centerIn: parent; text: root.fmtAuto(al.modelData, parent.p.v) + " · " + (parent.p.bar + 1).toFixed(2); color: Theme.text; font.pixelSize: 11 }
                    }
                    Rectangle { visible: al.marq !== null; x: al.marq ? al.marq.x : 0; y: al.marq ? al.marq.y : 0; width: al.marq ? al.marq.w : 0; height: al.marq ? al.marq.h : 0; color: Qt.rgba(1, 1, 1, 0.08); border.width: 1; border.color: Qt.rgba(1, 1, 1, 0.6) }
                    Text { visible: !al.coll && al.pts.length === 0; x: 10; anchors.verticalCenter: parent.verticalCenter; text: "click to add a point"; color: Theme.dim; font.pixelSize: 11 }

                    MouseArea {
                        anchors.fill: parent
                        enabled: !al.coll && root.tool !== "hand"
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        hoverEnabled: true
                        cursorShape: al.hoverIdx >= 0 ? Qt.SizeAllCursor : Qt.CrossCursor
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
                onPressed: (m) => { p0 = mapToItem(null, m.x, m.y); cx0 = flick.contentX; cy0 = flick.contentY }
                onPositionChanged: (m) => {
                    if (!pressed) return
                    const p = mapToItem(null, m.x, m.y)
                    flick.contentX = Math.max(0, Math.min(flick.contentWidth - flick.width, cx0 - (p.x - p0.x)))
                    flick.contentY = Math.max(0, Math.min(Math.max(0, flick.contentHeight - flick.height), cy0 - (p.y - p0.y)))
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

    // ---- keyboard: V / B / C / H tools, F fits the song to the window, S split at the playhead while playing (at the mouse when stopped), Delete, Esc, Ctrl+A / C / V / D, arrows ----
    Keys.onPressed: (e) => {
        const mod = (e.modifiers & (Qt.ControlModifier | Qt.MetaModifier)) !== 0
        const k = e.text.toLowerCase()
        const has = Object.keys(sel).length > 0
        let handled = true
        if (!mod && k === "v") tool = "select"
        else if (!mod && k === "b") tool = "draw"
        else if (!mod && k === "c") tool = "cut"
        else if (!mod && k === "s") { const at = bar >= 0 ? bar : hoverBar;  /* playhead while playing, mouse position when stopped */ apply((t, clips) => (!has || clips.some(c => sel[keyOf(t, c)])) ? splitAt(clips, at) : clips) }
        else if (!mod && k === "f") fit()
        else if (!mod && k === "h") tool = "hand"
        else if (!has && autoSelCount() > 0 && (e.key === Qt.Key_Delete || e.key === Qt.Key_Backspace)) deleteAutoPoints(autoSel.lane, autoSel.idx)
        else if (!has && autoSelCount() > 0 && e.key === Qt.Key_Escape) autoSel = { lane: "", idx: ({}) }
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
