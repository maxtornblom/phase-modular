import QtQuick
import QtQuick.Window
import PhaseProto

Window {
    width: 1400
    height: 860
    visible: true
    title: "PHASE Qt prototype"
    color: "#1b1d21"
    id: window

    function arg(prefix) {
        for (const a of Qt.application.arguments)
            if (a.indexOf(prefix) === 0) return a.substring(prefix.length)
        return ""
    }
    function patchArg() {
        for (const a of Qt.application.arguments.slice(1))
            if (a.indexOf("--") !== 0) return a
        return ""
    }

    // --logic=logic.js runs the TypeScript logic bundle (random racks, undo...); a patch file instead plays that file
    Engine {
        id: engine
        Component.onCompleted: {
            openAudio()
            if (logicPath !== "") run("phase.actions.randomizeAll('acid')")
        }
        logicPath: window.arg("--logic=")
        patchPath: window.arg("--logic=") === "" ? window.patchArg() : ""
    }

    Row { // genre chips: Random in that style
        id: genres
        x: 16; y: 54; height: 28; spacing: 6
        visible: engine.hasLogic
        Repeater {
            model: engine.hasLogic ? engine.eval("phase.genres") : []
            Rectangle {
                required property var modelData
                width: chip.implicitWidth + 18; height: 28; radius: 14
                color: chipMouse.containsMouse ? "#33363d" : "#25282d"
                Text { id: chip; anchors.centerIn: parent; text: modelData.label; color: "#c8ccd2"; font.pixelSize: 12 }
                MouseArea { id: chipMouse; anchors.fill: parent; hoverEnabled: true; onClicked: engine.run("phase.actions.randomizeAll('" + modelData.id + "')") }
            }
        }
    }

    ContextMenu { id: menu }

    Shortcut { sequence: "Space"; onActivated: engine.playing ? engine.stop() : engine.play() }
    Shortcut { sequence: "Ctrl+Z"; enabled: engine.hasLogic; onActivated: engine.run("phase.actions.undo()") }
    Shortcut { sequence: "Ctrl+Y"; enabled: engine.hasLogic; onActivated: engine.run("phase.actions.redo()") }
    Shortcut { sequence: "R"; enabled: engine.hasLogic; onActivated: engine.run("phase.actions.randomizeAll()") }
    Shortcut { sequence: "N"; enabled: engine.hasLogic; onActivated: engine.run("phase.actions.variation()") }

    Sidebar {
        id: sidebar
        visible: engine.hasLogic
        x: 0; y: 92; width: 190; height: parent.height - 92
        generators: engine.hasLogic ? engine.eval("phase.generators") : []
        effects: engine.hasLogic ? engine.eval("phase.effects") : []
        masterView: engine.rackView === "master"
        onAdd: (type) => { const c = rack.centre(); engine.act("addModule", [type, c.x - 100, c.y - 60]) }
    }

    RackTabs {
        x: sidebar.width + 12; y: 92 + 8
        engine: engine
        visible: engine.hasLogic
        onMenuRequested: (items, sx, sy) => menu.open(sx, sy, items)
    }

    Rack {
        id: rack
        anchors { fill: parent; topMargin: engine.hasLogic ? 92 : 56; leftMargin: engine.hasLogic ? 190 : 0 }
        // --zoom=1.3 starts zoomed in on the middle (for screenshots)
        Component.onCompleted: {
            for (const a of Qt.application.arguments)
                if (a.indexOf("--zoom=") === 0) zoomAt(Qt.point(width / 2, height / 2), parseFloat(a.substring(7)))
        }
        allLayout: engine.layout
        allCables: engine.cables
        rackView: engine.rackView
        engine: engine
        onMenuRequested: (items, sx, sy) => menu.open(sx, sy, items)
    }

    Row { // transport and actions
        x: 16; y: 10; height: 36; spacing: 8

        Btn { text: engine.playing ? "Stop" : "Play"; accent: engine.playing; onClicked: engine.playing ? engine.stop() : engine.play() }
        Btn { text: "Random"; visible: engine.hasLogic; onClicked: engine.run("phase.actions.randomizeAll()") }
        Btn { text: "Variation"; visible: engine.hasLogic; onClicked: engine.run("phase.actions.variation()") }
        Btn { text: "Undo"; visible: engine.hasLogic; onClicked: engine.run("phase.actions.undo()") }
        Btn { text: "Redo"; visible: engine.hasLogic; onClicked: engine.run("phase.actions.redo()") }
        Item { width: 8; height: 1 }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            color: "#9aa0a8"; font.pixelSize: 13
            text: "step " + engine.step + "   level " + engine.level.toFixed(2) + "   |   " + engine.audio + "   |   " + engine.status
        }
    }
}
