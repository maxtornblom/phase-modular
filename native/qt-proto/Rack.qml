import QtQuick
import QtQuick.Controls

// The rack canvas: modules and cables in world coordinates under a pan/zoom view.
//   wheel: zoom around the cursor (horizontal wheel pans)   drag (or middle button): pan   F: fit   + / -: zoom
Item {
    id: root
    property var layout: []
    property var cables: []
    property var engine

    readonly property var signalColors: ({ audio: "#f08a1c", note: "#1f9fd0", mod: "#9a5fd0", clock: "#2fae55" })
    readonly property real zMin: 0.25
    readonly property real zMax: 1.6

    property real zoom: 0.8
    property real panX: 20
    property real panY: 20
    property bool userMoved: false // once you move the view yourself, resizing the window stops re-fitting

    clip: true
    focus: true
    Component.onCompleted: { forceActiveFocus(); fit() }
    onWidthChanged: if (!userMoved) fit()
    onHeightChanged: if (!userMoved) fit()
    onLayoutChanged: if (!userMoved) fit()

    // World position and signal type of a jack, found by module id and port id.
    function jack(moduleId, portId) {
        for (const m of layout) {
            if (m.id !== moduleId) continue
            for (const p of m.ports)
                if (p.id === portId) return { x: m.x + p.x, y: m.y + p.y, type: p.type }
        }
        return null
    }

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
            ModuleBox { required property var modelData; info: modelData; engine: root.engine }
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

    // Drag anywhere (left or middle button) to pan.
    DragHandler {
        id: drag
        target: null
        acceptedButtons: Qt.LeftButton | Qt.MiddleButton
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
