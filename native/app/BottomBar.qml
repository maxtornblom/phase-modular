import QtQuick

// Under the panels: the master, the sound display and the engine status. With the display switched off the bar folds to
// one slim line, the master knobs become small values, and the panels get the room.
Rectangle {
    id: root
    property var engine
    readonly property var m: engine.master
    readonly property bool scopeShown: Prefs.showScope
    readonly property bool tight: !scopeShown && width < 1060   // one line in a small window: only the status that matters while playing
    signal scopeToggled
    signal menuRequested(var items, real sx, real sy)
    height: scopeShown ? 86 : 42
    radius: 12
    color: Theme.panel

    readonly property var controls: [
        { k: "volume", s: "Volume", lo: 0, hi: 1, d: 0.8, exp: false, unit: "" },
        { k: "lowcut", s: "Low cut", lo: 10, hi: 400, d: 25, exp: true, unit: "Hz" },
        { k: "highcut", s: "High cut", lo: 1000, hi: 20000, d: 18000, exp: true, unit: "Hz" },
        { k: "drive", s: "Drive", lo: 0, hi: 1, d: 0.1, exp: false, unit: "" },
        { k: "glue", s: "Glue", lo: 0, hi: 1, d: 0.4, exp: false, unit: "" }
    ]
    property var turned: ({})        // where the song has put them, while it plays
    function valueOf(c) { return turned[c.k] !== undefined ? turned[c.k] : m[c.k] !== undefined ? m[c.k] : c.d }
    MixerLanes {
        id: lanes
        engine: root.engine
        keys: root.controls.map(c => c.k)
        place: (k) => ["strip:master", k]
        onTurned: (id, param, v) => { const o = Object.assign({}, root.turned); o[param] = v; root.turned = o }
        onRested: root.turned = ({})
    }
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: (p) => {
            const key = lanes.keyAt(root, p.position.x, p.position.y), c = root.controls.find(x => x.k === key), g = root.mapToItem(null, p.position.x, p.position.y)
            if (c) root.menuRequested(lanes.menu(key, "Master · " + c.s, () => root.set(c, c.d)), g.x, g.y)
        }
    }
    function set(c, v) { const p = {}; p[c.k] = v; engine.act("setMaster", [p]) }

    Row { // the master as knobs
        id: knobs
        visible: root.scopeShown
        x: 8; anchors.verticalCenter: parent.verticalCenter; spacing: 4
        Repeater {
            model: root.controls
            RingKnob {
                required property var modelData
                label: modelData.s; finish: modelData.k === "volume" ? "drums" : "plain"; minimum: modelData.lo; maximum: modelData.hi; def: modelData.d; exp: modelData.exp; unit: modelData.unit
                value: root.valueOf(modelData)
                onMoved: (v) => root.set(modelData, v)
                objectName: "master-" + modelData.k
                readonly property string autoKey: modelData.k
                onGrabbed: lanes.hold(modelData.k, true)
                onReleased: lanes.hold(modelData.k, false)
                MixerStrip.AutoDot { visible: lanes.has(parent.modelData.k); x: parent.width / 2 + 17; y: 3 }
            }
        }
    }
    Row { // the master on one line: drag up and down, scroll, or double-click for the usual value
        id: values
        visible: !root.scopeShown
        x: 10; anchors.verticalCenter: parent.verticalCenter; spacing: 5
        Text { height: 26; verticalAlignment: Text.AlignVCenter; text: "Master"; color: Theme.dim; font.pixelSize: 12; rightPadding: 4 }
        Repeater {
            model: root.controls
            Rectangle {
                id: mv
                required property var modelData
                readonly property string autoKey: modelData.k
                MixerStrip.AutoDot { visible: lanes.has(mv.modelData.k); x: parent.width - 8; y: 3; z: 1 }
                readonly property real v: root.valueOf(modelData)
                readonly property real pos: modelData.exp ? Math.log(v / modelData.lo) / Math.log(modelData.hi / modelData.lo) : (v - modelData.lo) / (modelData.hi - modelData.lo)
                function at(p) { const q = Math.max(0, Math.min(1, p)); return modelData.exp ? modelData.lo * Math.pow(modelData.hi / modelData.lo, q) : modelData.lo + (modelData.hi - modelData.lo) * q }
                width: 112; height: 28; radius: 8; clip: true
                color: mm.containsMouse || mm.pressed ? Theme.hover : Theme.surface
                Rectangle { anchors.bottom: parent.bottom; x: 0; height: 2; width: parent.width * Math.max(0, Math.min(1, mv.pos)); color: Theme.accent }
                Text { x: 8; anchors.verticalCenter: parent.verticalCenter; text: mv.modelData.s; color: Theme.dim; font.pixelSize: 12 }
                Text { anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter; color: Theme.text; font.pixelSize: 12; font.weight: Font.DemiBold
                    text: mv.modelData.unit === "Hz" ? (mv.v >= 1000 ? (mv.v / 1000).toFixed(1) + " k" : Math.round(mv.v) + " Hz") : Math.round(mv.v * 100) + "%" }
                MouseArea {
                    id: mm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.SizeVerCursor
                    property real y0; property real p0
                    property bool spent    // it was double-clicked: the rest of this press turns nothing
                    onPressedChanged: if (!pressed) lanes.hold(mv.modelData.k, false)
                    onPressed: (e) => { spent = false; lanes.hold(mv.modelData.k, true); y0 = e.y; p0 = mv.pos }
                    onPositionChanged: (e) => { if (pressed && !spent) root.set(mv.modelData, mv.at(p0 + (y0 - e.y) / (e.modifiers & Qt.ShiftModifier ? 800 : 160))) }
                    onDoubleClicked: { spent = true; root.set(mv.modelData, mv.modelData.d) }
                    onWheel: (w) => root.set(mv.modelData, mv.at(mv.pos + (w.angleDelta.y > 0 ? 0.02 : -0.02)))
                }
            }
        }
    }

    Loader { // the sound display: spectrum bands under an oscilloscope line. Not there at all while it is switched off
        active: root.scopeShown
        anchors { left: knobs.right; leftMargin: 14; right: status.left; rightMargin: 14; verticalCenter: parent.verticalCenter }
        height: 64
        sourceComponent: Rectangle {
            objectName: "scope"
            radius: 10; color: Theme.screen
            Visualizer {
                anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 10; anchors.topMargin: 5; anchors.bottomMargin: 7
                engine: root.engine
                accent: Theme.accent; rest: Theme.ringOff
                ink: Theme.light ? Qt.rgba(28 / 255, 30 / 255, 34 / 255, 0.8) : Qt.rgba(240 / 255, 240 / 255, 240 / 255, 0.85)
            }
        }
    }

    // the fast numbers, a few times a second: the most voices since the last look, so short hits still count
    property int voicesShown: 0
    property int voicesPeak: 0
    property real reductionShown: 0
    Connections { target: root.engine; function onChanged() { root.voicesPeak = Math.max(root.voicesPeak, root.engine.voices) } }
    Timer {
        interval: 300; running: root.visible; repeat: true; triggeredOnStart: true
        onTriggered: { root.voicesShown = Math.max(root.voicesPeak, root.engine.voices); root.voicesPeak = root.engine.voices; root.reductionShown = root.engine.reduction }
    }

    Row {
        id: status
        anchors { right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter }
        spacing: 12
        Grid {
            anchors.verticalCenter: parent.verticalCenter
            columns: root.scopeShown ? 3 : 6; columnSpacing: 14; rowSpacing: 6
            component S: Row {
                id: cell
                property string t: ""
                property string widest: t     // the longest text it may show: its place keeps that width, so nothing moves when a number changes
                property color c: Theme.dim
                property color dotColor: "transparent"
                spacing: 6
                Rectangle { visible: parent.dotColor.a > 0; anchors.verticalCenter: parent.verticalCenter; width: 7; height: 7; radius: 3.5; color: parent.dotColor }
                TextMetrics { id: tm; text: cell.widest; font: label.font }
                Text { id: label; width: Math.ceil(tm.advanceWidth) + 2; text: cell.t; color: cell.c; font.pixelSize: 12; font.weight: Font.Medium; font.features: ({ "tnum": 1 }) }
            }
            S { dotColor: root.engine.playing ? "#3fc25a" : Theme.border; widest: "Playing"; t: root.engine.playing ? "Playing" : "Ready" }
            S { visible: !root.tight; t: (root.engine.sampleRate / 1000).toFixed(1) + " kHz" }
            S { visible: !root.tight; t: root.engine.latencyMs.toFixed(0) + " ms" }
            S { visible: !root.tight; widest: "000 voices"; t: root.voicesShown + (root.voicesShown === 1 ? " voice" : " voices") }
            S { widest: "000 drops"; t: root.engine.xruns + " drops"; c: root.engine.xruns > 0 ? "#e5484d" : Theme.dim }
            S { visible: !root.tight; widest: "GR -00.0 dB"; t: "GR " + root.reductionShown.toFixed(1) + " dB" }
        }
        Rectangle { // show or hide the sound display
            objectName: "scope-toggle"
            anchors.verticalCenter: parent.verticalCenter
            width: 30; height: 26; radius: 8
            color: root.scopeShown ? Theme.selected : tg.containsMouse ? Theme.hover : Theme.surface
            Icon { anchors.centerIn: parent; name: "wave"; size: 16; color: Theme.text }
            Tip { text: (root.scopeShown ? "Hide" : "Show") + " the sound display (W)"; shown: tg.containsMouse }
            MouseArea { id: tg; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.scopeToggled() }
        }
    }
}
