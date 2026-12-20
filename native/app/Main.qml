import QtQuick
import QtQuick.Window
import QtQuick.Controls
import QtQuick.Dialogs
import Phase

Window {
    // --size=1920x1080 opens at that size (screenshots)
    width: arg("--size=") !== "" ? parseInt(arg("--size=").split("x")[0]) : 1400
    height: arg("--size=") !== "" ? parseInt(arg("--size=").split("x")[1]) : 860
    visible: true
    title: "PHASE"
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
            if (Qt.application.arguments.indexOf("--no-autosave") >= 0) setAutosaveAllowed(false)   // screenshots and tests: never replace the user's rack
            openAudio()
            if (logicPath !== "" && (window.arg("--fresh") !== "" || Qt.application.arguments.indexOf("--fresh") >= 0 || !restoreAutosave())) run("phase.actions.randomizeAll('acid')")
            if (window.arg("--run=") !== "") run(window.arg("--run="))   // e.g. --run=phase.song.autoArrangeSong()
        }
        logicPath: window.arg("--logic=") !== "" ? window.arg("--logic=") : window.patchArg() === "" ? defaultLogic() : ""
        patchPath: window.arg("--logic=") === "" ? window.patchArg() : ""
    }

    property url currentFile: ""   // the file Ctrl+S saves to

    FileDialog {
        id: openDialog
        title: "Open a patch"
        nameFilters: ["PHASE patches (*.json)", "All files (*)"]
        onAccepted: { const err = engine.openFile(selectedFile); if (err !== "") console.warn(err); else window.currentFile = selectedFile }
    }
    FileDialog {
        id: saveDialog
        title: "Save the patch"
        fileMode: FileDialog.SaveFile
        defaultSuffix: "json"
        nameFilters: ["PHASE patches (*.json)"]
        onAccepted: { const err = engine.saveFile(selectedFile); if (err !== "") console.warn(err); else window.currentFile = selectedFile }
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
    Component.onCompleted: { if (engine.hasLogic) Help.load(engine); Theme.light = arg("--theme=") !== "" ? arg("--theme=") === "light" : (engine.hasLogic && engine.eval("localStorage.getItem('phase.theme')") === "light"); if (arg("--select=") !== "") Qt.callLater(function () { for (const m of engine.layout) if (m.type === arg("--select=")) { racksPanel.rack.selectedId = m.id; break } }); if (arg("--dialog=") === "export") Qt.callLater(exportDialog.open); if (arg("--dialog=") === "styles") Qt.callLater(styleManager.open); if (arg("--dialog=") === "welcome") Qt.callLater(welcomeDialog.open); if (Qt.application.arguments.length <= 2 && engine.hasLogic && engine.eval("phase.welcome.atStartup()") === true) Qt.callLater(welcomeDialog.open); if (arg("--dialog=") === "settings") Qt.callLater(settingsDialog.open); if (Qt.application.arguments.indexOf("--fit") >= 0) fitTimer.start(); if (arg("--focus=") !== "") focusTimer.start(); if (arg("--zoom=") !== "") Qt.callLater(function () { const r = racksPanel.rack; r.zoomAt(Qt.point(r.width / 2, r.height / 2), parseFloat(arg("--zoom="))) }) }   // --dialog=export shows it at start, --fit fits the whole rack (screenshots)

    Timer { id: fitTimer; interval: 700; onTriggered: racksPanel.rack.fit(0.4) }   // --fit: after the start-up fit request
    Timer { // --focus=bass: zoom to the first module of that type and select it (screenshots)
        id: focusTimer; interval: 800
        onTriggered: { for (const m of engine.layout) if (m.type === arg("--focus=")) { racksPanel.rack.zoomToModule(m.id); racksPanel.rack.select(m.id, false); break } }
    }
    TopBar {
        id: topBar
        z: 5   // above the rack: the rack's Shapes (cables, knob arcs) can draw past its clip; dialogs and menus are higher still
        enabled: !window.dialogOpen
        engine: engine; menu: menu
        width: parent.width
        visible: engine.hasLogic
        arrangeShown: window.shown.indexOf("arrange") >= 0
        onOpenRequested: openDialog.open()
        onSaveRequested: saveDialog.open()
        onExportRequested: exportDialog.open()
        onWelcomeRequested: welcomeDialog.open()
        onSettingsRequested: settingsDialog.open()
        onStylesRequested: styleManager.open()
        onArrangeToggled: window.showPanel("arrange", true)
    }
    property string partMode: topBar.partMode
    // while a dialog is open the main window behind it ignores the mouse, wheel included (scrolling a dialog must not zoom the rack)
    readonly property bool dialogOpen: exportDialog.visible || settingsDialog.visible || welcomeDialog.visible || styleManager.visible

    BottomBar { z: 5; anchors.bottom: parent.bottom; width: parent.width; engine: engine; visible: engine.hasLogic }

    Shortcut { sequence: "Ctrl+1"; onActivated: window.showPanel("racks", false) }
    Shortcut { sequence: "Ctrl+2"; onActivated: window.showPanel("mixer", false) }
    Shortcut { sequence: "Ctrl+3"; onActivated: window.showPanel("arrange", false) }
    Shortcut { sequence: "Ctrl+Shift+1"; onActivated: window.showPanel("racks", true) }
    Shortcut { sequence: "Ctrl+Shift+2"; onActivated: window.showPanel("mixer", true) }
    Shortcut { sequence: "Ctrl+Shift+3"; onActivated: window.showPanel("arrange", true) }
    Shortcut { sequence: "Tab"; onActivated: window.cyclePanels() }
    Shortcut { sequence: "Ctrl+\\"; onActivated: window.sidebarOpen = !window.sidebarOpen }
    Shortcut { sequence: "Space"; onActivated: engine.playing ? engine.stop() : engine.play() }
    Shortcut { sequence: "Shift+Space"; onActivated: engine.playing ? engine.stop() : engine.play(true) }   // continue from where it stopped
    Shortcut { sequence: "Ctrl+S"; enabled: engine.hasLogic; onActivated: window.currentFile.toString() !== "" ? engine.saveFile(window.currentFile) : saveDialog.open() }
    Shortcut { sequence: "Ctrl+Shift+S"; enabled: engine.hasLogic; onActivated: saveDialog.open() }
    Shortcut { sequence: "Ctrl+O"; enabled: engine.hasLogic; onActivated: openDialog.open() }
    Shortcut { sequence: "Ctrl+E"; enabled: engine.hasLogic; onActivated: exportDialog.open() }
    Shortcut { sequence: "K"; enabled: engine.hasLogic; onActivated: engine.run("phase.actions.randomKnobs()") }
    Shortcut { sequence: "Ctrl+Shift+Z"; enabled: engine.hasLogic; onActivated: engine.run("phase.actions.redo()") }
    Shortcut { sequence: "Ctrl+Z"; enabled: engine.hasLogic; onActivated: engine.run("phase.actions.undo()") }
    Shortcut { sequence: "Ctrl+Y"; enabled: engine.hasLogic; onActivated: engine.run("phase.actions.redo()") }
    Shortcut { sequence: "R"; enabled: engine.hasLogic; onActivated: engine.run("phase.actions.randomizeAll()") }
    Shortcut { sequence: "N"; enabled: engine.hasLogic; onActivated: engine.run("phase.actions.variation()") }

    // ---- panels: the rail picks Racks / Mixer / Arrange; several can be stacked with Ctrl+click or Ctrl+Shift+1..3 ----
    property var shown: arg("--panels=") !== "" ? arg("--panels=").split(",") : ["racks"]   // --panels=racks,mixer opens several
    property bool sidebarOpen: arg("--sidebar=") !== "closed"   // --sidebar=closed starts with the module browser hidden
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
        enabled: !window.dialogOpen
        x: 0; y: engine.hasLogic ? 156 : 56
        width: parent.width; height: parent.height - y - (engine.hasLogic ? 88 : 0)

        Rail {
            z: 5   // above the panels, like the top bar (the rack's Shapes can draw past its clip)
            height: parent.height
            visible: engine.hasLogic
            shown: window.shown; sidebarOpen: window.sidebarOpen
            onPick: (id, add) => window.showPanel(id, add)
            onToggleSidebar: window.sidebarOpen = !window.sidebarOpen
        }

        Item { width: 8; height: 1 }
        SplitView {
            id: split
            width: parent.width - (engine.hasLogic ? 48 : 0) - 16; height: parent.height - 8
            orientation: Qt.Vertical
            handle: Rectangle { implicitHeight: 8; color: "transparent"; Rectangle { anchors.centerIn: parent; width: 60; height: 3; radius: 2; color: SplitHandle.pressed ? Theme.accent : SplitHandle.hovered ? Theme.border : "transparent" } }

            PanelFrame {
                visible: window.shown.indexOf("racks") >= 0
                bare: true
                SplitView.fillHeight: window.firstShown === "racks"
                SplitView.preferredHeight: 360
                SplitView.minimumHeight: 150
                RacksPanel {
                    id: racksPanel
                    anchors.fill: parent
                    engine: engine; sidebarOpen: window.sidebarOpen
                    onMenuRequested: (items, sx, sy) => menu.open(sx, sy, items)
                }
            }
            PanelFrame {
                visible: window.shown.indexOf("mixer") >= 0
                title: "MIXER"
                onCloseRequested: window.showPanel("mixer", true)
                SplitView.fillHeight: window.firstShown === "mixer"
                SplitView.preferredHeight: 380
                SplitView.minimumHeight: 260
                MixerPanel {
                    id: mixerPanel
                    anchors.fill: parent
                    engine: engine
                    onMenuRequested: (items, sx, sy) => menu.open(sx, sy, items)
                    onGoToSource: (id) => window.goToSource(id)
                    onChainRequested: { engine.act("openMasterChain", []); window.showPanel("racks", true) }
                }
            }
            PanelFrame {
                visible: window.shown.indexOf("arrange") >= 0
                title: "ARRANGE"
                onCloseRequested: window.showPanel("arrange", true)
                SplitView.fillHeight: window.firstShown === "arrange"
                SplitView.preferredHeight: 300
                SplitView.minimumHeight: 160
                ArrangePanel {
                    id: arrangePanel
                    anchors.fill: parent
                    engine: engine
                    onMenuRequested: (items, sx, sy) => menu.open(sx, sy, items)
                    onGoToSource: (id) => window.goToSource(id)
                }
            }
        }
    }
}
