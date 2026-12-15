import QtQuick
import QtQuick.Controls

// The rack canvas: modules and cables in world coordinates under a pan/zoom view.
//   wheel: zoom around the cursor (horizontal wheel pans)   drag (or middle button): pan   F: fit   + / -: zoom
Item {
    id: root
    property var allLayout: []   // every module of the patch
    property var allCables: []
    property string rackView: "main"
    // only the rack on screen: the first rack, an extra rack or the master chain
    readonly property var layout: allLayout.filter(m => m.rack === rackView)
    readonly property var cables: { const ids = {}; for (const m of layout) ids[m.id] = true; return allCables.filter(c => ids[c.from.module] && ids[c.to.module]) }
    property var engine
    property string selectedId: ""
    signal menuRequested(var items, real sx, real sy)   // right-click menus are shown by the window

    // Live module positions (id -> {x, y}): set when the layout is rebuilt, then moved by the engine's positionChanged.
    property var pos: ({})
    Connections {
        target: root.engine
        function onPositionChanged(id, x, y) { root.pos[id] = { x: x, y: y }; root.posChanged() }
    }

    readonly property var signalColors: ({ audio: "#f08a1c", note: "#1f9fd0", mod: "#9a5fd0", clock: "#2fae55" })
    readonly property real zMin: 0.25
    readonly property real zMax: 1.6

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
        if (!userMoved) fit()
    }

    // ---- cable dragging: press a jack, drag, release on a compatible jack ----
    // pending = {module, port, dir, type, mx, my} while a cable is held: the anchor jack and the mouse in world coordinates.
    property var pending: null
    property bool cancelled: false

    function cableInto(moduleId, portId) {
        for (let i = cables.length - 1; i >= 0; --i)
            if (cables[i].to.module === moduleId && cables[i].to.port === portId) return cables[i]
        return null
    }

    // Press on a jack. An input that already has a cable lifts that cable and carries its other end.
    function startCable(moduleId, port, world) {
        cancelled = false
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

    // The middle of the visible rack in world coordinates (where a module added from the list lands).
    function centre() { return { x: (width / 2 - panX) / zoom, y: (height / 2 - panY) / zoom } }

    function fit() {
        if (!layout || layout.length === 0 || width <= 0 || height <= 0) return
        let x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9
        for (const m of layout) {
            x0 = Math.min(x0, m.x); y0 = Math.min(y0, m.y)
            x1 = Math.max(x1, m.x + m.w); y1 = Math.max(y1, m.y + m.h)
        }
        x0 -= 60; y0 -= 40; x1 += 60; y1 += 40
        const z = Math.max(zMin, Math.min(1.1, Math.min(width / (x1 - x0), height / (y1 - y0))))
        zoom = z
        panX = (width - (x1 - x0) * z) / 2 - x0 * z
        panY = (height - (y1 - y0) * z) / 2 - y0 * z
    }

    // Zoom to `z`, keeping the world point under `at` (view coordinates) where it is.
    function zoomAt(at, z) {
        z = Math.max(zMin, Math.min(zMax, z))
        const wx = (at.x - panX) / zoom
        const wy = (at.y - panY) / zoom
        zoom = z
        panX = at.x - wx * z
        panY = at.y - wy * z
        userMoved = true
    }

    Item {
        id: world
        x: root.panX
        y: root.panY
        scale: root.zoom
        transformOrigin: Item.TopLeft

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
            dashed: true
            z: 5
        }

        Repeater {
            model: root.cables
            CableLine {
                required property var modelData
                readonly property var a: root.jack(modelData.from.module, modelData.from.port)
                readonly property var b: root.jack(modelData.to.module, modelData.to.port)
                visible: a !== null && b !== null
                x1: a ? a.x : 0; y1: a ? a.y : 0
                x2: b ? b.x : 0; y2: b ? b.y : 0
                lineColor: a ? root.signalColors[a.type] : "white"
            }
        }
    }

    // clicking empty rack deselects
    TapHandler { onTapped: root.selectedId = "" }
    // (the cable being dragged is drawn above, inside the world)
    // Drag anywhere (left or middle button) to pan.
    DragHandler {
        id: drag
        target: null
        acceptedButtons: Qt.LeftButton | Qt.MiddleButton
        grabPermissions: PointerHandler.CanTakeOverFromHandlersOfDifferentType // never steal a knob drag from the knob
        property real startX
        property real startY
        onActiveChanged: if (active) { startX = root.panX; startY = root.panY; root.userMoved = true }
        onTranslationChanged: if (active) { root.panX = startX + translation.x; root.panY = startY + translation.y }
    }

    WheelHandler {
        acceptedModifiers: Qt.NoModifier | Qt.ControlModifier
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
        if (e.key === Qt.Key_F) { userMoved = false; fit() }
        else if (e.key === Qt.Key_Plus || e.key === Qt.Key_Equal) zoomAt(c, zoom * 1.2)
        else if (e.key === Qt.Key_Minus) zoomAt(c, zoom / 1.2)
        else if (e.key === Qt.Key_Escape && pending) cancelled = true
        else if ((e.key === Qt.Key_Delete || e.key === Qt.Key_Backspace) && selectedId !== "") { engine.act("removeModule", [selectedId]); selectedId = "" }
        else if (e.key === Qt.Key_D && (e.modifiers & Qt.ControlModifier) && selectedId !== "") engine.act("duplicateModule", [selectedId])
        else return
        e.accepted = true
    }

    Row { // small zoom bar
        anchors { bottom: parent.bottom; horizontalCenter: parent.horizontalCenter; bottomMargin: 12 }
        spacing: 6
        Repeater {
            model: [
                { t: "−", f: () => root.zoomAt(Qt.point(root.width / 2, root.height / 2), root.zoom / 1.2) },
                { t: Math.round(root.zoom * 100) + "%", f: null },
                { t: "+", f: () => root.zoomAt(Qt.point(root.width / 2, root.height / 2), root.zoom * 1.2) },
                { t: "Fit", f: () => { root.userMoved = false; root.fit() } }
            ]
            Rectangle {
                required property var modelData
                width: Math.max(34, label.implicitWidth + 16); height: 30; radius: 8
                color: modelData.f ? "#2a2d33" : "transparent"
                Text { id: label; anchors.centerIn: parent; text: modelData.t; color: "#c8ccd2"; font.pixelSize: 14 }
                MouseArea { anchors.fill: parent; enabled: modelData.f !== null; onClicked: modelData.f() }
            }
        }
    }
}
