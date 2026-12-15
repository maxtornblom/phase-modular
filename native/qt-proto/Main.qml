import QtQuick
import QtQuick.Window
import QtQuick.Dialogs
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
            if (logicPath !== "" && (window.arg("--fresh") !== "" || Qt.application.arguments.indexOf("--fresh") >= 0 || !restoreAutosave())) run("phase.actions.randomizeAll('acid')")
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

    FileDialog {
        id: openDialog
        title: "Open a patch"
        nameFilters: ["PHASE patches (*.json)", "All files (*)"]
        onAccepted: { const err = engine.openFile(selectedFile); if (err !== "") console.warn(err) }
    }
    FileDialog {
        id: saveDialog
        title: "Save the patch"
        fileMode: FileDialog.SaveFile
        defaultSuffix: "json"
        nameFilters: ["PHASE patches (*.json)"]
        onAccepted: { const err = engine.saveFile(selectedFile); if (err !== "") console.warn(err) }
    }

    ContextMenu { id: menu }

    Rectangle { // the module in the hand while dragging from the list
        id: ghost
        property var item: null
        property real gx: 0
        property real gy: 0
        visible: item !== null
        x: gx + 10; y: gy + 6; z: 90
        width: label.width + 28; height: 28; radius: 6
        color: "#2e3136"; border.width: 1; border.color: item ? item.color : "#fff"
        opacity: 0.9
        Text { id: label; anchors.centerIn: parent; text: ghost.item ? ghost.item.label : ""; color: "#f0f0f0"; font.pixelSize: 12 }
    }

    // Parts: one button per kind of sound. The mode decides what a click does: replace the part, add another, or keep only it.
    property string partMode: "replace"
    Row {
        id: parts
        x: 16; y: 90; height: 28; spacing: 6
        visible: engine.hasLogic
        Text { anchors.verticalCenter: parent.verticalCenter; text: "Parts"; color: "#6a6e76"; font.pixelSize: 11; rightPadding: 4 }
        Repeater {
            model: [{ t: "drums", l: "KICK", c: "#ff6b6b" }, { t: "bass", l: "BASS", c: "#ffb04d" }, { t: "lead", l: "LEAD", c: "#4cc9f0" }, { t: "pad", l: "PAD", c: "#b388ff" }, { t: "sequencer", l: "SEQ", c: "#ffd166" }]
            Rectangle {
                required property var modelData
                readonly property bool present: { for (const m of engine.layout) if (m.type === modelData.t && m.rack === engine.rackView) return true; return false }
                width: pl.implicitWidth + 28; height: 28; radius: 6
                color: pm.containsMouse ? "#33363d" : "#25282d"
                Rectangle { x: 8; anchors.verticalCenter: parent.verticalCenter; width: 8; height: 8; radius: 4; color: modelData.c; opacity: parent.present ? 1 : 0.35 }
                Text { id: pl; x: 22; anchors.verticalCenter: parent.verticalCenter; text: modelData.l; color: "#d8dbe0"; font.pixelSize: 12; font.weight: Font.DemiBold }
                MouseArea {
                    id: pm
                    anchors.fill: parent; hoverEnabled: true
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    onClicked: (m) => {
                        if (m.button === Qt.RightButton) {
                            const g = mapToItem(null, m.x, m.y)
                            menu.open(g.x, g.y, [{ heading: modelData.l }, { label: "Replace this part", run: () => engine.act("rollPart", [modelData.t, "replace"]) }, { label: "Add another one", run: () => engine.act("rollPart", [modelData.t, "add"]) }, { label: "Only this part", run: () => engine.act("rollPart", [modelData.t, "solo"]) }])
                        } else engine.act("rollPart", [modelData.t, window.partMode])
                    }
                }
            }
        }
        Item { width: 12; height: 1 }
        Text { anchors.verticalCenter: parent.verticalCenter; text: "Mode"; color: "#6a6e76"; font.pixelSize: 11; rightPadding: 4 }
        Repeater {
            model: [{ m: "replace", l: "Replace" }, { m: "add", l: "Add" }, { m: "solo", l: "Solo" }]
            Rectangle {
                required property var modelData
                width: ml.implicitWidth + 20; height: 28; radius: 6
                color: window.partMode === modelData.m ? "#2e3136" : "transparent"
                border.width: window.partMode === modelData.m ? 1 : 0; border.color: "#4a4e57"
                Text { id: ml; anchors.centerIn: parent; text: modelData.l; color: window.partMode === modelData.m ? "#f0f0f0" : "#9aa0a8"; font.pixelSize: 12 }
                MouseArea { anchors.fill: parent; onClicked: window.partMode = modelData.m }
            }
        }
    }

    Shortcut { sequence: "Space"; onActivated: engine.playing ? engine.stop() : engine.play() }
    Shortcut { sequence: "Ctrl+Z"; enabled: engine.hasLogic; onActivated: engine.run("phase.actions.undo()") }
    Shortcut { sequence: "Ctrl+Y"; enabled: engine.hasLogic; onActivated: engine.run("phase.actions.redo()") }
    Shortcut { sequence: "R"; enabled: engine.hasLogic; onActivated: engine.run("phase.actions.randomizeAll()") }
    Shortcut { sequence: "N"; enabled: engine.hasLogic; onActivated: engine.run("phase.actions.variation()") }

    Sidebar {
        id: sidebar
        visible: engine.hasLogic
        x: 0; y: 124; width: 190; height: parent.height - 124
        generators: engine.hasLogic ? engine.eval("phase.generators") : []
        effects: engine.hasLogic ? engine.eval("phase.effects") : []
        masterView: engine.rackView === "master"
        onAdd: (type) => { const c = rack.centre(); engine.act("addModule", [type, c.x - 100, c.y - 60]) }
        onDragging: (item, sx, sy) => { ghost.item = item; ghost.gx = sx; ghost.gy = sy }
        onDropped: (type, w, sx, sy) => {
            const at = rack.worldFromScene(sx, sy)
            if (at) engine.act("addModule", [type, at.x - w / 2, at.y - 14])
        }
    }

    RackTabs {
        x: sidebar.width + 12; y: 124 + 8
        engine: engine
        visible: engine.hasLogic
        onMenuRequested: (items, sx, sy) => menu.open(sx, sy, items)
    }

    Rack {
        id: rack
        anchors { fill: parent; topMargin: engine.hasLogic ? 124 : 56; leftMargin: engine.hasLogic ? 190 : 0 }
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
        Btn { text: "Random knobs"; visible: engine.hasLogic; onClicked: engine.run("phase.actions.randomKnobs()") }
        Btn { text: "Undo"; visible: engine.hasLogic; onClicked: engine.run("phase.actions.undo()") }
        Btn { text: "Redo"; visible: engine.hasLogic; onClicked: engine.run("phase.actions.redo()") }
        Btn { text: "Clear"; visible: engine.hasLogic; onClicked: engine.run("phase.actions.clearRack()") }
        Btn { text: "New"; visible: engine.hasLogic; onClicked: engine.newPatch() }
        Btn { text: "Open"; visible: engine.hasLogic; onClicked: openDialog.open() }
        Btn { text: "Save"; visible: engine.hasLogic; onClicked: saveDialog.open() }
        Item { width: 8; height: 1 }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            color: "#9aa0a8"; font.pixelSize: 13
            text: "step " + engine.step + "   level " + engine.level.toFixed(2) + "   |   " + engine.audio + "   |   " + engine.status
        }
    }
}
