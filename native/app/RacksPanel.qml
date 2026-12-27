import QtQuick

// The racks panel: the rack tabs and the rack canvas.
Item {
    id: root
    property var engine
    property alias rack: rack
    property bool closable: false
    signal closeRequested
    signal menuRequested(var items, real sx, real sy)

    function focusModule(id) { rack.focusModule(id) }

    // ---- called by the module browser ----
    function addRackFile(text) { const c = rack.centre(); try { engine.act("snippets.addRackFileText", [text, c.x - 100, c.y - 60]) } catch (e) { console.warn(e) } }
    function addSnippet(name) { const c = rack.centre(); engine.act("snippets.add", [name, c.x - 100, c.y - 60]) }
    function addModule(type) { const c = rack.centre(); engine.act("addModule", [type, c.x - 100, c.y - 60]) }
    function dropModule(type, w, sx, sy) { const at = rack.worldFromScene(sx, sy); if (at) engine.act("addModule", [type, at.x - w / 2, at.y - 14]) }

    Rack {
        id: rack
        anchors.fill: parent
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
        width: parent.width
        rack: root.rack
        engine: root.engine
        visible: engine.hasLogic
        closable: root.closable
        onCloseRequested: root.closeRequested()
        onMenuRequested: (items, sx, sy) => root.menuRequested(items, sx, sy)
    }
}
