import QtQuick
import "routes.mjs" as Routes
import QtQuick.Controls

// The rack canvas: modules and cables in world coordinates under a pan/zoom view.
//   wheel: zoom around the cursor (horizontal wheel pans)   drag on empty canvas: marquee select (middle button, Alt+drag or the hand tool (H): pan)
//   F: fit / zoom to selection   + / -: zoom   Del: delete selection   Ctrl+D: duplicate   Ctrl+A: select all   Esc: deselect
Item {
    id: root
    property var allLayout: []   // every module of the patch
    property var allCables: []
    property string rackView: "main"
    // only the rack on screen: the first rack, an extra rack or the master chain
    readonly property var layout: allLayout.filter(m => m.rack === rackView)
    readonly property var cables: { const ids = {}; for (const m of layout) ids[m.id] = true; return allCables.filter(c => ids[c.from.module] && ids[c.to.module]) }
    property var engine
    property string selectedId: ""   // the primary (last selected) module; `selection` holds the whole set
    property var selection: ({})     // id -> true; always reassigned (never mutated) so bindings re-evaluate
    readonly property int selectionCount: Object.keys(selection).length
    property string tool: "select"   // "select": drag on empty canvas draws a marquee   "hand": drag pans
    property var marquee: null       // {x, y, w, h} in view coordinates while a marquee is drawn
    property real marqueeEndedAt: 0
    property var marqueeBase: ({})

    function selectedIds() { return Object.keys(selection) }
    function isSelected(id) { return selection[id] === true }
    function select(id, additive) {
        const s = additive ? Object.assign({}, selection) : {}
        if (additive && s[id]) {
            delete s[id]
            selection = s
            const rest = Object.keys(s)
            selectedId = rest.length > 0 ? rest[rest.length - 1] : ""
        } else {
            s[id] = true
            selection = s
            selectedId = id
        }
    }
    function clearSelection() { selection = ({}); selectedId = "" }
    function selectMany(ids) {
        const s = {}
        for (const id of ids) s[id] = true
        selection = s
        selectedId = ids.length > 0 ? ids[ids.length - 1] : ""
    }
    // keep selectedId and selection in step when selectedId is set directly (knob press, --select=, zoomToModule)
    onSelectedIdChanged: {
        if (selectedId === "") { if (selectionCount > 0 && !selection[""]) selection = ({}) }
        else if (!selection[selectedId]) { const s = {}; s[selectedId] = true; selection = s }
    }
    function deleteSelection() {
        const ids = selectedIds()
        if (ids.length === 0) return
        if (ids.length === 1) engine.act("removeModule", [ids[0]])
        else engine.act("removeModules", [ids])
        clearSelection()
    }
    function duplicateSelection() {
        const ids = selectedIds()
        if (ids.length === 0) return
        if (ids.length === 1) { engine.act("duplicateModule", [ids[0]]); return }
        const before = {}
        for (const m of allLayout) before[m.id] = true
        engine.act("duplicateModules", [ids])
        selectMany(allLayout.filter(m => !before[m.id]).map(m => m.id))
    }
    signal menuRequested(var items, real sx, real sy)   // right-click menus are shown by the window

    // Live module positions (id -> {x, y}): set when the layout is rebuilt, then moved by the engine's positionChanged.
    property var pos: ({})
    Connections {
        target: root.engine
        function onPositionChanged(id, x, y) { root.pos[id] = { x: x, y: y }; root.posChanged() }
    }

    readonly property var signalColors: ({ audio: "#f08a1c", note: "#1f9fd0", mod: "#9a5fd0", clock: "#2fae55", gate: "#e0507a" })
    readonly property real zMin: 0.25
    readonly property real zMax: 1.6

    property real topInset: 46   // room for the rack tabs above the rack
    property real zoom: 0.8
    property real panX: 20
    property real panY: 20
    property bool userMoved: false // once you move the view yourself, resizing the window stops re-fitting

    objectName: "rack"
    clip: true
    focus: true
    Component.onCompleted: { forceActiveFocus(); fit() }
    onWidthChanged: if (!userMoved) fit()
    onHeightChanged: if (!userMoved) fit()
    onLayoutChanged: {
        const p = {}
        for (const m of layout) p[m.id] = { x: m.x, y: m.y }
        pos = p
        if (selectionCount > 0) { // drop selected modules that are gone
            const ids = {}
            for (const m of allLayout) ids[m.id] = true
            const keep = selectedIds().filter(id => ids[id])
            if (keep.length !== selectionCount) selectMany(keep)
        }
        if (!userMoved) fit()
    }

    // ---- cable dragging: press a jack, drag, release on a compatible jack ----
    // pending = {module, port, dir, type, mx, my} while a cable is held: the anchor jack and the mouse in world coordinates.
    property var pending: null
    property string hoverCableId: ""
    readonly property var hoverCable: { if (hoverCableId === "") return null; for (const c of cables) if (c.id === hoverCableId) return c; return null }
    // The cable whose menu is open, or that was just followed to one of its ends: it stays lit.
    property string shownCableId: ""
    readonly property var shownCable: { if (shownCableId === "") return null; for (const c of cables) if (c.id === shownCableId) return c; return null }
    // Is this jack an end of the cable under the mouse? (the far end lights up too)
    function jackHot(moduleId, portId) {
        const c = hoverCable || shownCable
        return c !== null && pending === null && ((c.from.module === moduleId && c.from.port === portId) || (c.to.module === moduleId && c.to.port === portId))
    }
    property bool cancelled: false

    function cableInto(moduleId, portId) {
        for (let i = cables.length - 1; i >= 0; --i)
            if (cables[i].to.module === moduleId && cables[i].to.port === portId) return cables[i]
        return null
    }

    // Press on a jack. An input that already has a cable lifts that cable and carries its other end.
    function startCable(moduleId, port, world) {
        cancelled = false
        hoverCableId = ""
        if (port.dir === "in") {
            const c = cableInto(moduleId, port.id)
            if (c) {
                const src = jackInfo(c.from.module, c.from.port)
                engine.act("disconnect", [c.id])
                if (src) { pending = { module: c.from.module, port: c.from.port, dir: "out", type: src.type, mx: world.x, my: world.y }; return }
            }
        }
        pending = { module: moduleId, port: port.id, dir: port.dir, type: port.type, mx: world.x, my: world.y }
    }
    function moveCable(world) {
        if (pending) pending = { module: pending.module, port: pending.port, dir: pending.dir, type: pending.type, mx: world.x, my: world.y }
    }
    function dropCable(world) {
        const p = pending
        pending = null
        if (!p || cancelled) return
        let best = null, bestD = 18
        for (const m of layout)
            for (const q of m.ports) {
                if (q.dir === p.dir || q.type !== p.type) continue
                const at = jackAt(m.id, q)
                const d = Math.hypot(at.x - world.x, at.y - world.y)
                if (d < bestD) { bestD = d; best = { module: m.id, port: q.id, dir: q.dir } }
            }
        if (best) engine.act("connect", [{ module: p.module, port: p.port, dir: p.dir }, best])
    }
    function jackAt(moduleId, port) {
        const m = layout.find(x => x.id === moduleId)
        const q = pos[moduleId] || m
        return { x: q.x + port.x, y: q.y + port.y }
    }
    function jackInfo(moduleId, portId) { return jack(moduleId, portId) }

    // World position and signal type of a jack, found by module id and port id.
    function jack(moduleId, portId) {
        for (const m of layout) {
            if (m.id !== moduleId) continue
            for (const p of m.ports)
                if (p.id === portId) { const q = pos[m.id] || m; return { x: q.x + p.x, y: q.y + p.y, type: p.type } }
        }
        return null
    }

    // Tidy cables: where each one runs ({cable id: {points, path, mid}}), worked out again when a module or cable moves.
    readonly property var routes: {
        if (!Prefs.tidyCables) return ({})
        const ends = []
        for (const c of cables) {
            const a = jack(c.from.module, c.from.port), b = jack(c.to.module, c.to.port)
            if (a && b) ends.push({ id: c.id, a: { m: c.from.module, x: a.x, y: a.y }, b: { m: c.to.module, x: b.x, y: b.y } })
        }
        return Routes.routeCables(layout.map(m => { const q = pos[m.id] || m; return { id: m.id, x: q.x, y: q.y, w: m.w, h: m.h } }), ends)
    }
    // The points a cable is drawn through: its route, or the curve CableLine hangs between the jacks, sampled.
    function cablePoints(c) {
        if (routes[c.id]) return routes[c.id].points
        const a = jack(c.from.module, c.from.port), b = jack(c.to.module, c.to.port)
        if (!a || !b) return null
        if (Prefs.straightCables) return [[a.x, a.y], [b.x, b.y]]
        const sag = Math.min(170, Math.hypot(b.x - a.x, b.y - a.y) * 0.3) + 30
        const dx = (b.x - a.x) * 0.25
        const x1 = a.x + dx, y1 = a.y + sag, x2 = b.x - dx, y2 = b.y + sag
        const pts = []
        for (let i = 0; i <= 24; ++i) {
            const t = i / 24, u = 1 - t
            pts.push([u*u*u*a.x + 3*u*u*t*x1 + 3*u*t*t*x2 + t*t*t*b.x, u*u*u*a.y + 3*u*u*t*y1 + 3*u*t*t*y2 + t*t*t*b.y])
        }
        return pts
    }
    function cableDistance(c, wx, wy) { const p = cablePoints(c); return p ? Routes.distanceTo(p, wx, wy) : 1e9 }
    // Middle of a cable in view coordinates (tests and menus).
    function cableMidView(c) {
        const p = cablePoints(c)
        const at = routes[c.id] ? routes[c.id].mid : p.length > 2 ? p[12] : [(p[0][0] + p[1][0]) / 2, (p[0][1] + p[1][1]) / 2]
        return Qt.point(at[0] * zoom + panX, at[1] * zoom + panY)
    }
    function cableColor(id, type) { return Prefs.ownCableColors ? Routes.cableColor(id) : signalColors[type] }
    // Is a view point on or right next to a jack? (The jack wins there: it lifts the cable.)
    function nearJack(sx, sy) {
        const wx = (sx - panX) / zoom, wy = (sy - panY) / zoom
        for (const m of layout) {
            const q = pos[m.id] || m
            for (const p of m.ports)
                if (Math.hypot(q.x + p.x - wx, q.y + p.y - wy) < 16) return true
        }
        return false
    }
    function cableAt(sx, sy) { // view coordinates
        const wx = (sx - panX) / zoom, wy = (sy - panY) / zoom
        let hit = null, hitD = 8 / zoom
        for (const c of cables) {
            const d = cableDistance(c, wx, wy)
            if (d < hitD) { hitD = d; hit = c }
        }
        return hit
    }

    // World position of a window point (where a module dropped from the list lands), or null outside the rack.
    function worldFromScene(sx, sy) {
        const p = mapFromItem(null, sx, sy)
        if (p.x < 0 || p.y < topInset || p.x > width || p.y > height) return null
        return { x: (p.x - panX) / zoom, y: (p.y - panY) / zoom }
    }

    // Select a module and bring it to the middle of the view.
    // Zoom in on one module (double-click, or F with it selected); the same again, or F with nothing selected, fits the whole rack.
    property string zoomedId: ""
    function zoomToModule(id) {
        const m = layout.find(x => x.id === id)
        if (!m) return
        if (zoomedId === id) { zoomedId = ""; userMoved = false; fit(); return }
        selectedId = id
        zoomedId = id
        const q = pos[id] || m
        const z = Math.max(zMin, Math.min(zMax, 0.8 * Math.min(width / m.w, (height - topInset) / m.h)))
        zoom = z
        panX = width / 2 - (q.x + m.w / 2) * z
        panY = topInset + (height - topInset) / 2 - (q.y + m.h / 2) * z
        userMoved = true
    }

    // Zoom so that all selected modules fill the view (F with several selected).
    function tidy() { userMoved = false; engine.act("tidyRack", []) }
    function zoomToSelection() {
        let x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9
        for (const id of selectedIds()) {
            const m = layout.find(x => x.id === id)
            if (!m) continue
            const q = pos[id] || m
            x0 = Math.min(x0, q.x); y0 = Math.min(y0, q.y)
            x1 = Math.max(x1, q.x + m.w); y1 = Math.max(y1, q.y + m.h)
        }
        if (x1 < x0) return
        zoomedId = ""
        const h = height - topInset
        const z = Math.max(zMin, Math.min(zMax, 0.85 * Math.min(width / (x1 - x0), h / (y1 - y0))))
        zoom = z
        panX = width / 2 - (x0 + x1) / 2 * z
        panY = topInset + h / 2 - (y0 + y1) / 2 * z
        userMoved = true
    }

    // Does a view point lie on a module? (a drag from there pans instead of drawing a marquee)
    function overModule(sx, sy) {
        const wx = (sx - panX) / zoom, wy = (sy - panY) / zoom
        for (const m of layout) {
            const q = pos[m.id] || m
            if (wx >= q.x && wx <= q.x + m.w && wy >= q.y && wy <= q.y + m.h) return true
        }
        return false
    }
    // Ids of the modules whose rectangle meets a view rectangle.
    function modulesIn(vx, vy, vw, vh) {
        const x0 = (vx - panX) / zoom, y0 = (vy - panY) / zoom, x1 = (vx + vw - panX) / zoom, y1 = (vy + vh - panY) / zoom
        const out = []
        for (const m of layout) {
            const q = pos[m.id] || m
            if (q.x <= x1 && q.x + m.w >= x0 && q.y <= y1 && q.y + m.h >= y0) out.push(m.id)
        }
        return out
    }

    // Glide to a module, near enough to read it, select it and light its outline for a moment.
    function focusModule(id) {
        const m = layout.find(x => x.id === id)
        if (!m) return
        select(id, false)
        const q = pos[id] || m, cy = (height + topInset) / 2
        glide.stop()
        glide.x0 = (width / 2 - panX) / zoom; glide.y0 = (cy - panY) / zoom; glide.z0 = zoom
        glide.x1 = q.x + m.w / 2; glide.y1 = q.y + m.h / 2; glide.z1 = Math.max(zoom, Math.min(zMax, 0.7))
        userMoved = true
        glide.start()
        litId = id
        litAnim.restart()
    }
    function followCable(c, id) {
        focusModule(id)
        shownCableId = c.id
        shownTimer.restart()
    }
    property string litId: ""
    Timer { id: shownTimer; interval: 2400; onTriggered: root.shownCableId = "" }
    Connections { target: Prefs; function onMenuOpenChanged() { if (!Prefs.menuOpen && !shownTimer.running) root.shownCableId = "" } }
    NumberAnimation {
        id: glide
        property real x0; property real y0; property real z0
        property real x1; property real y1; property real z1
        target: root; property: "glideAt"; from: 0; to: 1; duration: 320; easing.type: Easing.InOutCubic
    }
    property real glideAt: 0
    onGlideAtChanged: {
        if (!glide.running) return
        const t = glideAt, z = glide.z0 + (glide.z1 - glide.z0) * t
        zoom = z
        panX = width / 2 - (glide.x0 + (glide.x1 - glide.x0) * t) * z
        panY = (height + topInset) / 2 - (glide.y0 + (glide.y1 - glide.y0) * t) * z
    }

    // The middle of the visible rack in world coordinates (where a module added from the list lands).
    readonly property var notes: engine ? engine.notes : []
    function addNote() { const c = centre(); engine.act("notes.add", [c.x - 90, c.y - 40]) }
    function centre() { return { x: (width / 2 - panX) / zoom, y: (height / 2 - panY) / zoom } }

    function fit(minZoom) {   // minZoom: how far it may zoom out (default 0.25: the whole rack)
        if (!layout || layout.length === 0 || width <= 0 || height <= 0) return
        let x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9
        for (const m of layout) {
            x0 = Math.min(x0, m.x); y0 = Math.min(y0, m.y)
            x1 = Math.max(x1, m.x + m.w); y1 = Math.max(y1, m.y + m.h)
        }
        x0 -= 60; y0 -= 40; x1 += 60; y1 += 40
        const h = height - topInset - 70   // (keeps the rack clear of the floating toolbar at the bottom)
        const z = Math.max(minZoom === undefined ? 0.25 : minZoom, Math.min(1.1, Math.min(width / (x1 - x0), h / (y1 - y0))))
        zoom = z
        panX = (width - (x1 - x0) * z) / 2 - x0 * z
        panY = topInset + (h - (y1 - y0) * z) / 2 - y0 * z
    }

    // Zoom to `z`, keeping the world point under `at` (view coordinates) where it is.
    function zoomAt(at, z) {
        glide.stop()
        z = Math.max(zMin, Math.min(zMax, z))
        const wx = (at.x - panX) / zoom
        const wy = (at.y - panY) / zoom
        zoom = z
        panX = at.x - wx * z
        panY = at.y - wy * z
        userMoved = true
    }

    Item { // dotted grid, panned and zoomed with the world (24 unit spacing like the web canvas)
        id: grid
        readonly property real tile: 96 * root.zoom   // one major square of four minor ones
        clip: true; anchors.fill: parent
        Image {
            x: (root.panX % grid.tile) - grid.tile; y: (root.panY % grid.tile) - grid.tile
            width: root.width + 2 * grid.tile; height: root.height + 2 * grid.tile
            fillMode: Image.Tile
            horizontalAlignment: Image.AlignLeft; verticalAlignment: Image.AlignTop
            sourceSize: Qt.size(grid.tile, grid.tile)
            cache: false
            source: "data:image/svg+xml;utf8," + encodeURIComponent("<svg xmlns='http://www.w3.org/2000/svg' width='96' height='96' viewBox='0 0 96 96'><path d='M24 0V96M48 0V96M72 0V96M0 24H96M0 48H96M0 72H96' stroke='" + Theme.gridDot + "' stroke-width='1'/><path d='M0.5 0V96M0 0.5H96' stroke='" + Theme.gridMajor + "' stroke-width='1'/></svg>")
        }
    }

    Item {
        id: world
        x: root.panX
        y: root.panY
        scale: root.zoom
        transformOrigin: Item.TopLeft
        // RackText items below lay their text out at this zoom and undo the scale, so rack text stays crisp at any zoom
        readonly property real textZoom: root.zoom

        Repeater {
            model: root.notes
            NoteItem { required property var modelData; note: modelData; engine: root.engine; z: 20 }
        }

        Repeater {
            model: root.layout
            ModuleBox { required property var modelData; info: modelData; engine: root.engine; rack: root; pos: root.pos[modelData.id] }
        }

        CableLine { // the cable in the hand
            visible: root.pending !== null
            readonly property var a: root.pending ? root.jack(root.pending.module, root.pending.port) : null
            readonly property bool fromOut: root.pending ? root.pending.dir === "out" : true
            x1: a ? (fromOut ? a.x : root.pending.mx) : 0; y1: a ? (fromOut ? a.y : root.pending.my) : 0
            x2: a ? (fromOut ? root.pending.mx : a.x) : 0; y2: a ? (fromOut ? root.pending.my : a.y) : 0
            lineColor: a ? root.signalColors[a.type] : "white"
            dashed: true; plugs: false
            z: 5
        }

        Rectangle { // the outline of the module just gone to
            objectName: "lit-module"
            readonly property var m: root.litId === "" ? null : root.layout.find(x => x.id === root.litId) || null
            readonly property var q: m ? root.pos[m.id] || m : null
            visible: m !== null && opacity > 0
            x: q ? q.x - 7 : 0; y: q ? q.y - 7 : 0; width: m ? m.w + 14 : 0; height: m ? m.h + 14 : 0
            radius: 8; color: "transparent"; border.width: 4; border.color: Theme.accent; opacity: 0
            SequentialAnimation on opacity {
                id: litAnim
                running: false
                NumberAnimation { to: 1; duration: 200 }
                NumberAnimation { to: 0.35; duration: 300 }
                NumberAnimation { to: 1; duration: 300 }
                PauseAnimation { duration: 900 }
                NumberAnimation { to: 0; duration: 500 }
            }
        }

        Repeater {
            model: root.cables
            CableLine {
                required property var modelData
                path: root.routes[modelData.id] ? root.routes[modelData.id].path : ""
                kind: a ? a.type : ""
                readonly property var a: root.jack(modelData.from.module, modelData.from.port)
                readonly property var b: root.jack(modelData.to.module, modelData.to.port)
                visible: a !== null && b !== null
                x1: a ? a.x : 0; y1: a ? a.y : 0
                x2: b ? b.x : 0; y2: b ? b.y : 0
                lineColor: a ? root.cableColor(modelData.id, a.type) : "white"
                highlight: root.hoverCableId === modelData.id || root.shownCableId === modelData.id
            }
        }
    }

    // Hover lights the cable under the mouse, a click on it removes it, a right-click opens its menu; empty rack deselects.
    // (Plain handlers, not an overlay: an overlay item in front of the modules swallowed the jack presses.)
    HoverHandler {
        cursorShape: root.tool === "hand" ? Qt.OpenHandCursor : Qt.ArrowCursor
        onPointChanged: { const c = root.pending || root.marquee ? null : root.cableAt(point.position.x, point.position.y); root.hoverCableId = c ? c.id : "" }
        onHoveredChanged: if (!hovered) root.hoverCableId = ""
    }
    TapHandler {
        onTapped: (p) => {
            if (Date.now() - root.marqueeEndedAt < 200) return
            const c = root.cableAt(p.position.x, p.position.y)
            if (c) { root.engine.act("disconnect", [c.id]); root.hoverCableId = "" }
            else if (!(point.modifiers & (Qt.ShiftModifier | Qt.ControlModifier | Qt.MetaModifier))) root.clearSelection()
        }
    }
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: (p) => {
            const c = root.cableAt(p.position.x, p.position.y)
            if (!c) return
            const g = root.mapToItem(null, p.position.x, p.position.y)
            const name = (id) => { const m = root.layout.find(x => x.id === id); return m ? m.label : "" }
            root.shownCableId = c.id
            root.menuRequested([{ heading: "Cable" },
                { label: "Go to source", hint: name(c.from.module), run: () => root.followCable(c, c.from.module) },
                { label: "Go to destination", hint: name(c.to.module), run: () => root.followCable(c, c.to.module) },
                { sep: true }, { label: "Delete cable", danger: true, run: () => root.engine.act("disconnect", [c.id]) }], g.x, g.y)
        }
    }

    // Cables sit above the modules: this overlay only exists where a cable is (containmentMask), so a click on a cable
    // removes it, a right-click opens its menu and hovering lights it, while everything else falls through to the modules.
    // (the cable being dragged is drawn above, inside the world)
    // Drag: the middle button, Alt+left, the hand tool or a drag that starts on a module pans; a left drag on empty canvas
    // in select mode draws a marquee (Shift/Ctrl/Meta adds to the selection).
    DragHandler {
        id: drag
        target: null
        acceptedButtons: Qt.LeftButton | Qt.MiddleButton
        grabPermissions: PointerHandler.CanTakeOverFromHandlersOfDifferentType // never steal a knob drag from the knob
        property real startX
        property real startY
        property bool panning: true
        onActiveChanged: {
            if (active) {
                const pp = centroid.pressPosition
                panning = (centroid.pressedButtons & Qt.MiddleButton) || (centroid.modifiers & Qt.AltModifier) || root.tool === "hand" || root.overModule(pp.x, pp.y)
                root.hoverCableId = ""
                if (panning) { glide.stop(); startX = root.panX; startY = root.panY; root.userMoved = true }
                else root.marqueeBase = (centroid.modifiers & (Qt.ShiftModifier | Qt.ControlModifier | Qt.MetaModifier)) ? Object.assign({}, root.selection) : ({})
            } else if (!panning) {
                root.marquee = null
                root.marqueeEndedAt = Date.now()
            }
        }
        onTranslationChanged: {
            if (!active) return
            if (panning) { root.panX = startX + translation.x; root.panY = startY + translation.y; return }
            const pp = centroid.pressPosition
            const x = Math.min(pp.x, pp.x + translation.x), y = Math.min(pp.y, pp.y + translation.y)
            const w = Math.abs(translation.x), h = Math.abs(translation.y)
            root.marquee = { x: x, y: y, w: w, h: h }
            const ids = Object.keys(root.marqueeBase)
            for (const id of root.modulesIn(x, y, w, h)) if (!root.marqueeBase[id]) ids.push(id)
            root.selectMany(ids)
        }
    }
    Rectangle { // the marquee
        visible: root.marquee !== null
        objectName: "marquee"
        x: root.marquee ? root.marquee.x : 0; y: root.marquee ? root.marquee.y : 0
        width: root.marquee ? root.marquee.w : 0; height: root.marquee ? root.marquee.h : 0
        z: 50
        color: Qt.rgba(1, 0.35, 0.12, 0.10); border.width: 1; border.color: Qt.rgba(1, 0.35, 0.12, 0.8)
    }

    WheelHandler {
        acceptedDevices: PointerDevice.AllDevices   // wheel events from some systems (Wayland) are not reported as Mouse/TouchPad
        onWheel: (e) => {
            if (Math.abs(e.angleDelta.x) > Math.abs(e.angleDelta.y)) {
                root.panX -= e.angleDelta.x * 0.5
                root.userMoved = true
            } else {
                root.zoomAt(point.position, root.zoom * Math.exp(e.angleDelta.y * 0.0012))
            }
        }
    }

    Keys.onPressed: (e) => {
        const c = Qt.point(width / 2, height / 2)
        if (e.key === Qt.Key_F) { if (selectionCount > 1) zoomToSelection(); else if (selectedId !== "") zoomToModule(selectedId); else { zoomedId = ""; userMoved = false; fit() } }
        else if (e.key === Qt.Key_H && !(e.modifiers & Qt.ControlModifier)) tool = "hand"
        else if (e.key === Qt.Key_V && !(e.modifiers & Qt.ControlModifier)) tool = "select"
        else if (e.key === Qt.Key_T && !(e.modifiers & Qt.ControlModifier)) tidy()
        else if (e.key === Qt.Key_A && (e.modifiers & Qt.ControlModifier)) selectMany(layout.map(m => m.id))
        else if (e.key === Qt.Key_Plus || e.key === Qt.Key_Equal) zoomAt(c, zoom * 1.2)
        else if (e.key === Qt.Key_Minus) zoomAt(c, zoom / 1.2)
        else if (e.key === Qt.Key_C && !(e.modifiers & Qt.ControlModifier)) addNote()
        else if (e.key === Qt.Key_Escape && pending) cancelled = true
        else if (e.key === Qt.Key_Escape && selectionCount > 0) clearSelection()
        else if ((e.key === Qt.Key_Delete || e.key === Qt.Key_Backspace) && selectionCount > 0) deleteSelection()
        else if (e.key === Qt.Key_D && (e.modifiers & Qt.ControlModifier) && selectionCount > 0) duplicateSelection()
        else return
        e.accepted = true
    }

    Rectangle { // the floating toolbar at the bottom: master chain, zoom, fit, note, cable opacity
        anchors { bottom: parent.bottom; horizontalCenter: parent.horizontalCenter; bottomMargin: 12 }
        height: 40; width: tb.width + 12; radius: 8
        color: Theme.panel; border.width: 1; border.color: Theme.line
        Row {
            id: tb
            x: 6; anchors.verticalCenter: parent.verticalCenter; spacing: 4
            component TbBtn: Rectangle {
                id: tbb
                property string text: ""
                property string icon: ""
                property bool on: false
                signal clicked
                width: Math.max(30, tl.implicitWidth + 16); height: 28; radius: 5
                color: on ? Theme.accent : tm.containsMouse ? Theme.surface : "transparent"
                Text { id: tl; visible: tbb.icon === ""; anchors.centerIn: parent; text: tbb.text; color: tbb.on ? "white" : Theme.text; font.pixelSize: 13 }
                Icon { visible: tbb.icon !== ""; anchors.centerIn: parent; name: tbb.icon; size: 16; color: tbb.on ? "white" : Theme.text }
                readonly property bool hovered: tm.containsMouse
                MouseArea { id: tm; anchors.fill: parent; hoverEnabled: true; onClicked: tbb.clicked() }
            }
            TbBtn { text: "Master"; on: root.rackView === "master"; onClicked: root.engine.act(root.rackView === "master" ? "showRack" : "openMasterChain", root.rackView === "master" ? ["main"] : []) }
            Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 1; height: 20; color: Theme.line }
            TbBtn { icon: "cursor"; on: root.tool === "select"; onClicked: root.tool = "select"; ToolTip.visible: hovered; ToolTip.delay: 600; ToolTip.text: "Select: drag on empty canvas to select several (V)" }
            TbBtn { icon: "hand"; on: root.tool === "hand"; onClicked: root.tool = "hand"; ToolTip.visible: hovered; ToolTip.delay: 600; ToolTip.text: "Hand: drag to pan (H). Middle button or Alt+drag always pans" }
            Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 1; height: 20; color: Theme.line }
            TbBtn { text: "−"; onClicked: root.zoomAt(Qt.point(root.width / 2, root.height / 2), root.zoom / 1.2) }
            Text { anchors.verticalCenter: parent.verticalCenter; width: 44; horizontalAlignment: Text.AlignHCenter; text: Math.round(root.zoom * 100) + "%"; color: Theme.dim; font.pixelSize: 11 }
            TbBtn { text: "+"; onClicked: root.zoomAt(Qt.point(root.width / 2, root.height / 2), root.zoom * 1.2) }
            TbBtn { icon: "fit"; onClicked: { root.userMoved = false; root.fit() } }
            TbBtn { icon: "tidy"; onClicked: root.tidy(); ToolTip.visible: hovered; ToolTip.delay: 600; ToolTip.text: "Tidy: lay the modules out in rows (T)" }
            TbBtn { icon: Prefs.tidyCables ? "lanes" : "hang"; onClicked: root.engine.setSetting("cableStyle", Prefs.tidyCables ? "curved" : "tidy"); ToolTip.visible: hovered; ToolTip.delay: 600; ToolTip.text: Prefs.tidyCables ? "Let the cables hang (L)" : "Tidy cables: each in its own lane between the rows (L)" }
            Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 1; height: 20; color: Theme.line }
            TbBtn { icon: "file"; onClicked: root.addNote() }
            Item { // cable opacity
                anchors.verticalCenter: parent.verticalCenter; width: 134; height: 30
                Text { x: 2; anchors.verticalCenter: parent.verticalCenter; text: "~"; color: Theme.dim; font.pixelSize: 16 }
                Rectangle { x: 22; anchors.verticalCenter: parent.verticalCenter; width: 70; height: 3; radius: 2; color: Theme.pressed
                    Rectangle { width: parent.width * ((Prefs.cableAlpha - 0.2) / 0.8); height: parent.height; radius: 2; color: Theme.text }
                    Rectangle { x: parent.width * ((Prefs.cableAlpha - 0.2) / 0.8) - 6; anchors.verticalCenter: parent.verticalCenter; width: 12; height: 12; radius: 6; color: Theme.text }
                    MouseArea { anchors.fill: parent; anchors.margins: -8; function set(m) { Prefs.cableAlpha = 0.2 + 0.8 * Math.max(0, Math.min(1, m.x / width)) } onPressed: (m) => set(m); onPositionChanged: (m) => { if (pressed) set(m) } }
                }
                Text { x: 100; anchors.verticalCenter: parent.verticalCenter; text: Math.round(Prefs.cableAlpha * 100) + "%"; color: Theme.dim; font.pixelSize: 11 }
            }
        }
    }
}
