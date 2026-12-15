import QtQuick

// The racks panel: the module list on the left, the rack tabs and the rack canvas.
Item {
    id: root
    property var engine
    property bool sidebarOpen: true
    property alias rack: rack
    signal menuRequested(var items, real sx, real sy)

    function focusModule(id) { rack.focusModule(id) }

    Sidebar {
        id: sidebar
        visible: engine.hasLogic && root.sidebarOpen
        x: 0; y: 0; width: visible ? 190 : 0; height: parent.height
        generators: engine.hasLogic ? engine.eval("phase.generators") : []
        effects: engine.hasLogic ? engine.eval("phase.effects") : []
        masterView: engine.rackView === "master"
        engine: root.engine
        onAddRackFile: (text) => {
            const c = rack.centre()
            try { engine.act("snippets.addRackFileText", [text, c.x - 100, c.y - 60]) } catch (e) { console.warn(e) }
        }
        onAddSnippet: (name) => { const c = rack.centre(); engine.act("snippets.add", [name, c.x - 100, c.y - 60]) }
        onAdd: (type) => { const c = rack.centre(); engine.act("addModule", [type, c.x - 100, c.y - 60]) }
        onDragging: (item, sx, sy) => { ghost.item = item; ghost.gx = root.mapFromItem(null, sx, sy).x; ghost.gy = root.mapFromItem(null, sx, sy).y }
        onDropped: (type, w, sx, sy) => {
            const at = rack.worldFromScene(sx, sy)
            if (at) engine.act("addModule", [type, at.x - w / 2, at.y - 14])
        }
    }

    Rack {
        id: rack
        anchors { fill: parent; leftMargin: sidebar.width }
        // --zoom=1.3 starts zoomed in on the middle (for screenshots)
        Component.onCompleted: {
            for (const a of Qt.application.arguments)
                if (a.indexOf("--zoom=") === 0) zoomAt(Qt.point(width / 2, height / 2), parseFloat(a.substring(7)))
        }
        allLayout: engine.layout
        allCables: engine.cables
        rackView: engine.rackView
        engine: root.engine
        onMenuRequested: (items, sx, sy) => root.menuRequested(items, sx, sy)
    }

    RackTabs {
        x: sidebar.width + 12; y: 8
        engine: root.engine
        visible: engine.hasLogic
        onMenuRequested: (items, sx, sy) => root.menuRequested(items, sx, sy)
    }

    Rectangle { // the module in the hand while dragging from the list
        id: ghost
        property var item: null
        property real gx: 0
        property real gy: 0
        visible: item !== null
        x: gx + 10; y: gy + 6; z: 90
        width: label.width + 28; height: 28; radius: 6
        color: Theme.selected; border.width: 1; border.color: item ? item.color : "#fff"
        opacity: 0.9
        Text { id: label; anchors.centerIn: parent; text: ghost.item ? ghost.item.label : ""; color: Theme.text; font.pixelSize: 12 }
    }
}
