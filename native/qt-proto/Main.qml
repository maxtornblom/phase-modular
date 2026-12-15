import QtQuick
import QtQuick.Window
import QtQuick.Controls
import QtQuick.Dialogs
import PhaseProto

Window {
    width: 1400
    height: 860
    visible: true
    title: "PHASE Qt prototype"
    color: Theme.bg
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
            if (window.arg("--run=") !== "") run(window.arg("--run="))   // e.g. --run=phase.song.autoArrangeSong()
        }
        logicPath: window.arg("--logic=") !== "" ? window.arg("--logic=") : window.patchArg() === "" ? defaultLogic() : ""
        patchPath: window.arg("--logic=") === "" ? window.patchArg() : ""
    }

    Row { // genre chips: Random in that style
        id: genres
        x: 16; y: 90; height: 28; spacing: 6
        visible: engine.hasLogic
            Rectangle { // the style manager opens before the style chips
                width: 28; height: 28; radius: 14; color: smMouse.containsMouse ? Theme.hover : Theme.surface
                Text { anchors.centerIn: parent; text: "⚙"; color: Theme.text2; font.pixelSize: 14 }
                MouseArea { id: smMouse; anchors.fill: parent; hoverEnabled: true; onClicked: styleManager.open() }
            }
        Repeater {
            model: engine.hasLogic && Prefs.stylesRev >= 0 ? engine.eval("phase.genres()") : []
            Rectangle {
                required property var modelData
                width: chip.implicitWidth + 18; height: 28; radius: 14
                color: chipMouse.containsMouse ? Theme.hover : Theme.surface
                Text { id: chip; anchors.centerIn: parent; text: modelData.label; color: Theme.text2; font.pixelSize: 12 }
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
    Binding { target: Prefs; property: "knobSensitivity"; value: engine.settings.knobSensitivity || 1 }
    Binding { target: Prefs; property: "straightCables"; value: engine.settings.cableStyle === "straight" }
    Binding { target: Prefs; property: "tidyCables"; value: engine.settings.cableStyle === "tidy" }
    Binding { target: Prefs; property: "showMeters"; value: engine.settings.showMeters !== false }
    ExportDialog { id: exportDialog; engine: engine }
    SettingsDialog { id: settingsDialog; engine: engine; menu: menu }
    StyleManager { id: styleManager; engine: engine }
    WelcomeDialog { id: welcomeDialog; engine: engine; onOpenFileRequested: openDialog.open() }
    Component.onCompleted: { if (engine.hasLogic) Help.load(engine); Theme.light = arg("--theme=") !== "" ? arg("--theme=") === "light" : (engine.hasLogic && engine.eval("localStorage.getItem('phase.theme')") === "light"); if (arg("--dialog=") === "export") Qt.callLater(exportDialog.open); if (arg("--dialog=") === "styles") Qt.callLater(styleManager.open); if (arg("--dialog=") === "welcome") Qt.callLater(welcomeDialog.open); if (Qt.application.arguments.length <= 2 && engine.hasLogic && engine.eval("phase.welcome.atStartup()") === true) Qt.callLater(welcomeDialog.open); if (arg("--dialog=") === "settings") Qt.callLater(settingsDialog.open) }   // --dialog=export shows it at start (screenshots)

    Row { // global musical settings: tempo, feel, key, scale, chords
        id: globalsRow
        x: 16; y: 48; height: 36; spacing: 8
        visible: engine.hasLogic
        readonly property var g: engine.globals
        DragNumber { label: "BPM"; value: globalsRow.g.bpm || 120; from: 80; to: 180; dflt: 128; onMoved: (v) => engine.act("setGlobal", [{ bpm: v }]) }
        DragNumber { label: "SWING"; value: (globalsRow.g.swing || 0) * 100; suffix: "%"; dflt: 0; onMoved: (v) => engine.act("setGlobal", [{ swing: v / 100 }]) }
        DragNumber { label: "GROOVE"; value: (globalsRow.g.groove || 0) * 100; suffix: "%"; dflt: 0; onMoved: (v) => engine.act("setGlobal", [{ groove: v / 100 }]) }
        Choice {
            label: "KEY"; menu: menu; current: globalsRow.g.key
            options: engine.hasLogic ? engine.eval("phase.noteNames").map((n, i) => ({ value: i, label: n })) : []
            onPicked: (v) => engine.act("setGlobal", [{ key: v }])
        }
        Choice {
            label: "SCALE"; menu: menu; current: globalsRow.g.scale
            options: engine.hasLogic ? engine.eval("phase.scales").map(x => ({ value: x.id, label: x.label })) : []
            onPicked: (v) => engine.act("setGlobal", [{ scale: v }])
        }
        Rectangle { // the chord progression: click for a new one, the lock keeps key, scale and chords through Random
            id: chords
            readonly property var h: engine.harmony
            width: chordText.implicitWidth + 60; height: 36; radius: 8
            color: chordMouse.containsMouse ? Theme.hover : Theme.surface
            Text { x: 10; y: 4; text: "CHORDS"; color: Theme.faint; font.pixelSize: 9; font.weight: Font.DemiBold }
            Text { id: chordText; x: 10; y: 15; text: (chords.h.labels && chords.h.labels.length ? chords.h.labels.join(" · ") : "—") + "  /" + (chords.h.barsPerChord || 2) + "bar"; color: chords.h.locked ? Theme.faint : Theme.text; font.pixelSize: 14; font.weight: Font.DemiBold }
            MouseArea { id: chordMouse; anchors.fill: parent; anchors.rightMargin: 34; hoverEnabled: true; onClicked: if (!chords.h.locked) engine.act("regenerateHarmony", []) }
            Rectangle {
                anchors.right: parent.right; anchors.rightMargin: 6; anchors.verticalCenter: parent.verticalCenter
                width: 24; height: 24; radius: 6
                color: chords.h.locked ? "#ff5a1f" : lockMouse.containsMouse ? Theme.pressed : "transparent"
                Text { anchors.centerIn: parent; text: chords.h.locked ? "🔒" : "🔓"; font.pixelSize: 12 }
                MouseArea { id: lockMouse; anchors.fill: parent; hoverEnabled: true; onClicked: engine.act("toggleHarmonyLock", []) }
            }
        }
    }

    // Parts: one button per kind of sound. The mode decides what a click does: replace the part, add another, or keep only it.
    property string partMode: "replace"
    Row {
        id: parts
        x: 16; y: 124; height: 28; spacing: 6
        visible: engine.hasLogic
        Text { anchors.verticalCenter: parent.verticalCenter; text: "Parts"; color: Theme.faint; font.pixelSize: 11; rightPadding: 4 }
        Repeater {
            model: [{ t: "drums", l: "KICK", c: "#ff6b6b" }, { t: "bass", l: "BASS", c: "#ffb04d" }, { t: "lead", l: "LEAD", c: "#4cc9f0" }, { t: "pad", l: "PAD", c: "#b388ff" }, { t: "sequencer", l: "SEQ", c: "#ffd166" }]
            Rectangle {
                required property var modelData
                readonly property bool present: { for (const m of engine.layout) if (m.type === modelData.t && m.rack === engine.rackView) return true; return false }
                width: pl.implicitWidth + 28; height: 28; radius: 6
                color: pm.containsMouse ? Theme.hover : Theme.surface
                Rectangle { x: 8; anchors.verticalCenter: parent.verticalCenter; width: 8; height: 8; radius: 4; color: modelData.c; opacity: parent.present ? 1 : 0.35 }
                Text { id: pl; x: 22; anchors.verticalCenter: parent.verticalCenter; text: modelData.l; color: Theme.text2; font.pixelSize: 12; font.weight: Font.DemiBold }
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
        Text { anchors.verticalCenter: parent.verticalCenter; text: "Mode"; color: Theme.faint; font.pixelSize: 11; rightPadding: 4 }
        Repeater {
            model: [{ m: "replace", l: "Replace" }, { m: "add", l: "Add" }, { m: "solo", l: "Solo" }]
            Rectangle {
                required property var modelData
                width: ml.implicitWidth + 20; height: 28; radius: 6
                color: window.partMode === modelData.m ? Theme.selected : "transparent"
                border.width: window.partMode === modelData.m ? 1 : 0; border.color: Theme.border
                Text { id: ml; anchors.centerIn: parent; text: modelData.l; color: window.partMode === modelData.m ? Theme.text : Theme.dim; font.pixelSize: 12 }
                MouseArea { anchors.fill: parent; onClicked: window.partMode = modelData.m }
            }
        }
    }

    Shortcut { sequence: "Ctrl+1"; onActivated: window.showPanel("racks", false) }
    Shortcut { sequence: "Ctrl+2"; onActivated: window.showPanel("mixer", false) }
    Shortcut { sequence: "Ctrl+3"; onActivated: window.showPanel("arrange", false) }
    Shortcut { sequence: "Ctrl+Shift+1"; onActivated: window.showPanel("racks", true) }
    Shortcut { sequence: "Ctrl+Shift+2"; onActivated: window.showPanel("mixer", true) }
    Shortcut { sequence: "Ctrl+Shift+3"; onActivated: window.showPanel("arrange", true) }
    Shortcut { sequence: "Tab"; onActivated: window.cyclePanels() }
    Shortcut { sequence: "Ctrl+\\"; onActivated: window.sidebarOpen = !window.sidebarOpen }
    Shortcut { sequence: "Space"; onActivated: engine.playing ? engine.stop() : engine.play() }
    Shortcut { sequence: "Ctrl+Z"; enabled: engine.hasLogic; onActivated: engine.run("phase.actions.undo()") }
    Shortcut { sequence: "Ctrl+Y"; enabled: engine.hasLogic; onActivated: engine.run("phase.actions.redo()") }
    Shortcut { sequence: "R"; enabled: engine.hasLogic; onActivated: engine.run("phase.actions.randomizeAll()") }
    Shortcut { sequence: "N"; enabled: engine.hasLogic; onActivated: engine.run("phase.actions.variation()") }

    // ---- panels: the rail picks Racks / Mixer / Arrange; several can be stacked with Ctrl+click or Ctrl+Shift+1..3 ----
    property var shown: arg("--panels=") !== "" ? arg("--panels=").split(",") : ["racks"]   // --panels=racks,mixer opens several
    property bool sidebarOpen: true
    readonly property var order: ["racks", "mixer", "arrange"]
    readonly property string firstShown: { for (const id of order) if (shown.indexOf(id) >= 0) return id; return "racks" }

    function showPanel(id, add) {
        if (add) { shown = shown.indexOf(id) >= 0 ? (shown.length > 1 ? shown.filter(x => x !== id) : shown) : shown.concat([id]) }
        else shown = [id]
    }
    function cyclePanels() {
        const i = order.indexOf(shown.length ? shown[0] : "racks")
        shown = [order[(i + 1) % order.length]]
    }
    function goToSource(id) { showPanel("racks", false); racksPanel.focusModule(id) }

    Row {
        id: body
        x: 0; y: engine.hasLogic ? 158 : 56
        width: parent.width; height: parent.height - y

        Rail {
            height: parent.height
            visible: engine.hasLogic
            shown: window.shown; sidebarOpen: window.sidebarOpen
            onPick: (id, add) => window.showPanel(id, add)
            onToggleSidebar: window.sidebarOpen = !window.sidebarOpen
        }

        SplitView {
            id: split
            width: parent.width - (engine.hasLogic ? 48 : 0); height: parent.height
            orientation: Qt.Vertical
            handle: Rectangle { implicitHeight: 5; color: SplitHandle.pressed ? "#ff5a1f" : SplitHandle.hovered ? Theme.border : Theme.surface2 }

            RacksPanel {
                id: racksPanel
                visible: window.shown.indexOf("racks") >= 0
                SplitView.fillHeight: window.firstShown === "racks"
                SplitView.preferredHeight: 360
                SplitView.minimumHeight: 150
                engine: engine; sidebarOpen: window.sidebarOpen
                onMenuRequested: (items, sx, sy) => menu.open(sx, sy, items)
            }
            MixerPanel {
                id: mixerPanel
                visible: window.shown.indexOf("mixer") >= 0
                SplitView.fillHeight: window.firstShown === "mixer"
                SplitView.preferredHeight: 380
                SplitView.minimumHeight: 260
                engine: engine
                onMenuRequested: (items, sx, sy) => menu.open(sx, sy, items)
                onGoToSource: (id) => window.goToSource(id)
                onChainRequested: { engine.act("openMasterChain", []); window.showPanel("racks", true) }
            }
            ArrangePanel {
                id: arrangePanel
                visible: window.shown.indexOf("arrange") >= 0
                SplitView.fillHeight: window.firstShown === "arrange"
                SplitView.preferredHeight: 300
                SplitView.minimumHeight: 160
                engine: engine
                onMenuRequested: (items, sx, sy) => menu.open(sx, sy, items)
                onGoToSource: (id) => window.goToSource(id)
            }
        }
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
        Btn { text: "Export"; visible: engine.hasLogic; onClicked: exportDialog.open() }
        Btn { text: Theme.light ? "Dark" : "Light"; onClicked: { Theme.light = !Theme.light; engine.run("localStorage.setItem('phase.theme','" + (Theme.light ? "light" : "dark") + "')") } }
        Btn { text: "Welcome"; visible: engine.hasLogic; onClicked: welcomeDialog.open() }
        Btn { text: "Settings"; visible: engine.hasLogic; onClicked: settingsDialog.open() }
        Item { width: 8; height: 1 }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            color: Theme.dim; font.pixelSize: 13
            text: "step " + engine.step + "   level " + engine.level.toFixed(2) + "   |   " + engine.audio + "   |   " + engine.status
        }
    }
}
