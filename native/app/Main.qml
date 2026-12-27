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
            setAuditions(Qt.application.arguments.indexOf("--no-autosave") < 0)   // (screenshots and tests roll as they come)
            if (logicPath !== "" && (window.arg("--fresh") !== "" || Qt.application.arguments.indexOf("--fresh") >= 0 || !(resumeAfterUpdate() || restoreAutosave()))) run("phase.actions.randomizeAll('acid')")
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
    TipLayer { anchors.fill: parent; z: 90; area: body; blocked: menu.visible }
    Binding { target: Prefs; property: "menuOpen"; value: menu.visible }
    Item { // a click anywhere outside a text field leaves it, so that Space and the other keys work again
        anchors.fill: parent; z: 1000
        PointHandler {
            acceptedButtons: Qt.LeftButton | Qt.MiddleButton | Qt.RightButton
            onActiveChanged: if (active) { window.handY = point.scenePosition.y; window.leaveField(point.scenePosition) }
            onPointChanged: if (active) window.handY = point.scenePosition.y
        }
    }
    property real handY: 0         // where the pressed mouse is
    function leaveField(at) {
        const f = window.activeFocusItem
        if (!f || f.cursorPosition === undefined || f.contains(f.mapFromItem(null, at.x, at.y))) return
        f.focus = false
        // (to the view that was clicked, or the first on screen: never to one that is hidden, its keys would work there unseen)
        for (const id of order) if (shown.indexOf(id) >= 0) { const v = viewOf(id); if (v.contains(v.mapFromItem(null, at.x, at.y))) return v.forceActiveFocus() }
        viewOf(firstShown).forceActiveFocus()
    }
    function viewOf(id) { return id === "mixer" ? mixerPanel : id === "arrange" ? arrangePanel : racksPanel.rack }
    /** The keys go to the view that came; when the one they went to is still on screen, they stay there. */
    function focusView(id) {
        let f = window.activeFocusItem
        for (const v of order) { let up = f; while (up && up !== viewOf(v)) up = up.parent; if (up && shown.indexOf(v) >= 0 && id === undefined) return }
        viewOf(id !== undefined && shown.indexOf(id) >= 0 ? id : firstShown).forceActiveFocus()
    }
    Binding { target: Prefs; property: "knobSensitivity"; value: engine.settings.knobSensitivity || 1 }
    Binding { target: Prefs; property: "straightCables"; value: engine.settings.cableStyle === "straight" }
    Binding { target: Prefs; property: "tidyCables"; value: engine.settings.cableStyle === "tidy" }
    Binding { target: Prefs; property: "ownCableColors"; value: engine.settings.cableColors !== "signal" }
    Binding { target: Prefs; property: "showScope"; value: engine.settings.showScope !== false }
    Binding { target: Prefs; property: "showMeters"; value: engine.settings.showMeters !== false }
    ExportDialog { id: exportDialog; engine: engine }
    SettingsDialog { id: settingsDialog; engine: engine; menu: menu; updater: updater; onUpdateRequested: { close(); updateDialog.open() } }
    StyleManager { id: styleManager; engine: engine }
    Updater { id: updater; objectName: "updater"; engine: engine }
    Timer { interval: 3000; running: engine.hasLogic; onTriggered: { updater.checkAtStart(); if (updater.state === "failed") updateDialog.open() } }
    UpdateDialog { id: updateDialog; updater: updater }
    WelcomeDialog { id: welcomeDialog; engine: engine; onOpenFileRequested: openDialog.open() }
    Component.onCompleted: { focusView(); readHeights(); if (engine.hasLogic) { Help.load(engine); Skin.setCategories(engine.eval("phase.categories")) } Theme.light = arg("--theme=") !== "" ? arg("--theme=") === "light" : (engine.hasLogic && engine.eval("localStorage.getItem('phase.theme')") === "light"); if (arg("--select=") !== "") Qt.callLater(function () { for (const m of engine.layout) if (m.type === arg("--select=")) { racksPanel.rack.selectedId = m.id; break } }); if (arg("--dialog=") === "export") Qt.callLater(exportDialog.open); if (arg("--dialog=") === "styles") Qt.callLater(styleManager.open); if (arg("--dialog=") === "welcome") Qt.callLater(welcomeDialog.open); if (Qt.application.arguments.length <= 2 && engine.hasLogic && engine.eval("phase.welcome.atStartup()") === true) Qt.callLater(welcomeDialog.open); if (arg("--dialog=") === "settings") Qt.callLater(settingsDialog.open); if (Qt.application.arguments.indexOf("--fit") >= 0) fitTimer.start(); if (arg("--focus=") !== "") focusTimer.start(); if (arg("--zoom=") !== "") Qt.callLater(function () { const r = racksPanel.rack; r.zoomAt(Qt.point(r.width / 2, r.height / 2), parseFloat(arg("--zoom="))) }) }   // --dialog=export shows it at start, --fit fits the whole rack (screenshots)

    Timer { id: fitTimer; interval: 700; onTriggered: racksPanel.rack.fit() }   // --fit: after the start-up fit request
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
        onOpenRequested: openDialog.open()
        onSaveRequested: saveDialog.open()
        onExportRequested: exportDialog.open()
        onWelcomeRequested: welcomeDialog.open()
        onSettingsRequested: settingsDialog.open()
        updater: updater
        onUpdateRequested: updateDialog.open()
    }
    // while a dialog is open the main window behind it ignores the mouse, wheel included (scrolling a dialog must not zoom the rack)
    readonly property bool dialogOpen: exportDialog.visible || settingsDialog.visible || welcomeDialog.visible || styleManager.visible || updateDialog.visible

    Shortcut { sequence: "M"; enabled: engine.hasLogic; onActivated: engine.setSetting("metronome", engine.settings.metronome !== true) }
    Shortcut { sequence: "L"; enabled: engine.hasLogic; onActivated: engine.setSetting("cableStyle", Prefs.tidyCables ? "curved" : "tidy") }
    function toggleScope() { engine.setSetting("showScope", !Prefs.showScope) }
    Shortcut { sequence: "W"; enabled: engine.hasLogic; onActivated: window.toggleScope() }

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
        const comes = !add || shown.indexOf(id) < 0
        if (add) {
            let next = shown.indexOf(id) >= 0 ? (shown.length > 1 ? shown.filter(x => x !== id) : shown) : shown.concat([id])
            // too many for this window: the one that has been there longest makes room
            const need = (list) => list.reduce((h, x) => h + minimum[x] + split.gap, -split.gap)
            while (comes && next.length > 1 && split.height > 0 && need(next) > split.height) next = next.slice(1)
            shown = next
        }
        else shown = [id]
        focusView(comes ? id : undefined)
    }
    readonly property var minimum: ({ racks: 150, mixer: 260, arrange: 200 })   // lower, and a view is no use
    // ---- how high Mixer and Arrange are when they share the window: the user's own choice is kept ----
    readonly property var usual: ({ mixer: 380, arrange: 300 })
    /** The most a view can have while the others on screen keep their least. */
    function roomFor(id) { return split.height - shown.filter(x => x !== id).reduce((h, x) => h + minimum[x] + split.gap, 0) }
    function heights() { return { mixer: Math.round(mixerFrame.SplitView.preferredHeight), arrange: Math.round(arrangeFrame.SplitView.preferredHeight) } }
    function keepHeights() { if (engine.hasLogic) engine.run("localStorage.setItem('phase.heights'," + JSON.stringify(JSON.stringify(heights())) + ")") }
    function setHeights(h) { for (const id of ["mixer", "arrange"]) if (h && h[id] >= minimum[id]) (id === "mixer" ? mixerFrame : arrangeFrame).SplitView.preferredHeight = h[id] }
    function usualHeights() { setHeights(usual); keepHeights() }
    function readHeights() { if (!engine.hasLogic) return; try { setHeights(JSON.parse(engine.eval("localStorage.getItem('phase.heights')") || "null")) } catch (e) {} }
    function cyclePanels() {
        const i = order.indexOf(shown.length ? shown[0] : "racks")
        showPanel(order[(i + 1) % order.length], false)
    }
    Connections { target: Prefs; function onRevealAutomation(id) { window.showPanel("arrange", false); revealTimer.lane = id; revealTimer.restart() } }
    Timer { id: revealTimer; property string lane: ""; interval: 80; onTriggered: arrangePanel.revealLane(lane) }   // after the panel has its size
    function goToSource(id) { showPanel("racks", false); racksPanel.focusModule(id) }

    readonly property var categories: engine.hasLogic ? engine.eval("phase.categories") : []
    readonly property real leftWidth: !engine.hasLogic ? 8 : sidebarOpen ? 236 : 56
    function needRack() { if (shown.indexOf("racks") < 0) showPanel("racks", false) }   // something was added from the browser: show where it went

    Rail {
        z: 5   // above the panels, like the top bar (the rack's Shapes can draw past its clip)
        y: topBar.height; height: parent.height - y
        enabled: !window.dialogOpen
        visible: engine.hasLogic && !window.sidebarOpen
        shown: window.shown; categories: window.categories
        onPick: (id, add) => window.showPanel(id, add)
        onOpenAt: (group) => { window.sidebarOpen = true; sidebar.openAt(group) }
    }
    Sidebar {
        id: sidebar
        z: 6   // its large picture of a module lies over the bars beside it
        y: topBar.height; width: window.leftWidth; height: parent.height - y
        enabled: !window.dialogOpen
        visible: engine.hasLogic && window.sidebarOpen
        engine: engine
        categories: window.categories; shown: window.shown
        masterView: engine.rackView === "master"
        onPick: (id, add) => window.showPanel(id, add)
        onToggleSidebar: window.sidebarOpen = false
        onOpenRequested: openDialog.open()
        onStylesRequested: styleManager.open()
        onAddRackFile: (text) => { window.needRack(); racksPanel.addRackFile(text) }
        onAddSnippet: (name) => { window.needRack(); racksPanel.addSnippet(name) }
        onAdd: (type) => { window.needRack(); racksPanel.addModule(type) }
        onDragging: (item, sx, sy) => { ghost.item = item; ghost.x = sx - ghost.width / 2; ghost.y = sy - 14 * ghost.k }
        onDropped: (type, w, sx, sy) => { if (window.shown.indexOf("racks") >= 0) racksPanel.dropModule(type, w, sx, sy) }
    }
    Rectangle { // the module in the hand while dragging from the browser
        id: ghost
        property var item: null
        visible: item !== null; z: 40
        readonly property real k: Math.max(0.2, racksPanel.rack.zoom)
        width: item ? (item.width || 200) * k : 0; height: 504 * k
        color: "transparent"; opacity: 0.85
        Image { anchors.fill: parent; source: ghost.item ? "panels/" + ghost.item.type + ".jpg" : ""; mipmap: true }
    }
    ActionBar {
        id: actionBar
        z: 5
        x: window.leftWidth; y: topBar.height + 6; width: parent.width - x - 8
        enabled: !window.dialogOpen
        visible: engine.hasLogic
        engine: engine; menu: menu
        onStylesRequested: styleManager.open()
    }
    BottomBar {
        id: bottomBar
        z: 5
        x: window.leftWidth; y: parent.height - height - 8; width: parent.width - x - 8
        enabled: !window.dialogOpen
        visible: engine.hasLogic
        engine: engine
        onMenuRequested: (items, sx, sy) => menu.open(sx, sy, items)
        onScopeToggled: window.toggleScope()
    }

    Item {
        id: body
        enabled: !window.dialogOpen
        x: window.leftWidth; y: engine.hasLogic ? actionBar.y + actionBar.height + 8 : 56
        width: parent.width - x - 8; height: (engine.hasLogic ? bottomBar.y : parent.height) - y - 8

        SplitView {
            id: split
            readonly property int gap: 10
            anchors.fill: parent
            orientation: Qt.Vertical
            handle: Item { // the edge between two views: drag it up or down, a double click puts the usual height back
                id: edge
                objectName: "split-handle"
                implicitHeight: split.gap
                EdgeGrip { anchors.centerIn: parent; active: edge.SplitHandle.pressed; hovered: edge.SplitHandle.hovered }
                HoverHandler { cursorShape: Qt.SizeVerCursor }
                property real lastPress: 0
                property bool again: false
                property var was: null
                SplitHandle.onPressedChanged: { // (the SplitView keeps the clicks to itself, so a double click is counted here)
                    if (SplitHandle.pressed) { const t = Date.now(); again = t - lastPress < Qt.styleHints.mouseDoubleClickInterval; lastPress = t; was = window.heights() }
                    else if (window.handY < body.y + 70 && window.firstShown === "racks" && edge.y < racksPanel.height + 20) { // drawn all the way up: the racks close
                        const h = was
                        Qt.callLater(() => { window.showPanel("racks", true); window.setHeights(h); window.keepHeights() })
                    }
                    else if (again) { again = false; Qt.callLater(window.usualHeights) }
                }
            }
            onResizingChanged: if (!resizing) window.keepHeights()

            PanelFrame {
                visible: window.shown.indexOf("racks") >= 0
                bare: true
                SplitView.fillHeight: window.firstShown === "racks"
                SplitView.preferredHeight: 360
                SplitView.minimumHeight: window.minimum.racks
                RacksPanel {
                    id: racksPanel
                    anchors.fill: parent
                    engine: engine
                    closable: window.shown.length > 1
                    onCloseRequested: window.showPanel("racks", true)
                    onMenuRequested: (items, sx, sy) => menu.open(sx, sy, items)
                }
            }
            PanelFrame {
                id: mixerFrame
                visible: window.shown.indexOf("mixer") >= 0
                title: "Mixer"
                onCloseRequested: window.showPanel("mixer", true)
                SplitView.fillHeight: window.firstShown === "mixer"
                SplitView.preferredHeight: window.usual.mixer
                SplitView.minimumHeight: window.minimum.mixer
                SplitView.maximumHeight: window.firstShown === "mixer" ? Infinity : Math.max(window.minimum.mixer, window.roomFor("mixer") - (window.shown.indexOf("arrange") >= 0 ? arrangeFrame.height - window.minimum.arrange : 0))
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
                id: arrangeFrame
                visible: window.shown.indexOf("arrange") >= 0
                title: "Arrange"
                onCloseRequested: window.showPanel("arrange", true)
                SplitView.fillHeight: window.firstShown === "arrange"
                SplitView.preferredHeight: window.usual.arrange
                SplitView.minimumHeight: window.minimum.arrange
                SplitView.maximumHeight: window.firstShown === "arrange" ? Infinity : Math.max(window.minimum.arrange, window.roomFor("arrange"))
                ArrangePanel {
                    id: arrangePanel
                    anchors.fill: parent
                    engine: engine
                    onMenuRequested: (items, sx, sy) => menu.open(sx, sy, items)
                    onGoToSource: (id) => window.goToSource(id)
                }
            }
        }
        MouseArea { // Mixer or Arrange alone: its upper edge can be drawn down, and the racks come into the room above it
            id: topEdge
            objectName: "top-edge"
            property string view: ""
            property real from: 0
            visible: pressed || (engine.hasLogic && window.shown.length === 1 && window.firstShown !== "racks" && split.height >= window.minimum.racks + window.minimum[window.firstShown] + split.gap)
            z: 3; y: -9; width: parent.width; height: 12
            hoverEnabled: true; cursorShape: Qt.SizeVerCursor; preventStealing: true
            onPressed: (e) => { view = window.firstShown; from = e.y }
            onPositionChanged: (e) => {
                if (!pressed) return
                const down = mapToItem(body, 0, e.y).y - (y + from)
                if (window.shown.length === 1) { if (down < 24) return; window.showPanel("racks", true) }
                const frame = view === "mixer" ? mixerFrame : arrangeFrame
                frame.SplitView.preferredHeight = Math.max(window.minimum[view], Math.min(window.roomFor(view), body.height - down))
            }
            onReleased: if (window.shown.length > 1) window.keepHeights()
            EdgeGrip { anchors.horizontalCenter: parent.horizontalCenter; y: 3; visible: window.shown.length === 1; active: topEdge.pressed; hovered: topEdge.containsMouse }
        }
    }
}
