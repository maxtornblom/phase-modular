import QtQuick
import QtQuick.Shapes

// The slim header over the whole window: name, tempo, transport, position, feel and harmony, files, light / dark.
Rectangle {
    id: root
    property var engine
    property var menu
    signal openRequested
    signal saveRequested
    signal exportRequested
    signal welcomeRequested
    signal settingsRequested
    property var updater
    signal updateRequested

    readonly property var g: engine.globals
    readonly property var scales: engine.hasLogic ? engine.eval("phase.scales") : []
    readonly property var noteNames: engine.hasLogic ? engine.eval("phase.noteNames") : []
    readonly property int step: engine.playing ? Math.max(0, engine.step) : 0
    readonly property int beat: Math.floor((step % 16) / 4)
    readonly property real room: width - (update.visible ? update.width + 8 : 0)
    readonly property bool tight: room < 1250   // a small window: the least used fields give way

    height: 60
    color: Theme.topbar
    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.line }

    // ---- small pieces ----
    component Glass: Rectangle { // things that belong together share one panel
        anchors.verticalCenter: parent ? parent.verticalCenter : undefined
        height: 44; radius: 14; color: Theme.screen
    }
    component Split: Rectangle { anchors.verticalCenter: parent ? parent.verticalCenter : undefined; width: 1; height: 22; color: Theme.ringOff }
    component Drag: MouseArea { // drag up and down (Shift = fine), scroll, double-click for the usual value
        id: d
        property real value: 0
        property real from: 0
        property real to: 100
        property real dflt: 0
        property real y0
        property real v0
        property bool spent    // it was double-clicked: the rest of this press turns nothing
        signal moved(real v)
        function send(v) { moved(Math.max(from, Math.min(to, Math.round(v)))) }
        anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.SizeVerCursor
        onPressed: (m) => { y0 = m.y; v0 = value; spent = false }
        onPositionChanged: (m) => { if (pressed && !spent) send(v0 + (y0 - m.y) / (m.modifiers & Qt.ShiftModifier ? 8 : 2)) }
        onDoubleClicked: { spent = true; moved(dflt) }
        onWheel: (w) => send(value + (w.angleDelta.y > 0 ? 1 : -1))
    }
    component Cell: Item { // a small name over its value
        id: c
        property string label: ""
        property string shown: ""
        property bool hot: false
        height: 44
        Text { x: 12; y: 6; text: c.label; color: Theme.dim; font.pixelSize: 11 }
        Text { x: 12; y: 20; width: c.width - 16; elide: Text.ElideRight; text: c.shown; color: c.hot ? Theme.accent : Theme.text; font.pixelSize: 13; font.weight: Font.Medium; font.features: ({ "tnum": 1 }) }
    }
    component Amount: Cell { // per cent, with a thin line that shows it
        id: am
        property string key: ""
        readonly property real v: root.g[key] || 0
        width: 66; shown: Math.round(v * 100) + "%"; hot: ad.containsMouse || ad.pressed
        Rectangle { x: 12; y: 38; width: 42; height: 2; radius: 1; color: Theme.ringOff; Rectangle { width: parent.width * Math.min(1, am.v); height: 2; radius: 1; color: Theme.accent } }
        Drag { id: ad; value: am.v * 100; onMoved: (v) => { const p = {}; p[am.key] = v / 100; root.engine.act("setGlobal", [p]) } }
    }
    component Pick: Cell { // a click opens the list (the shared context menu)
        id: s
        property var options: []
        property var current
        signal picked(var value)
        shown: { for (const o of options) if (o.value === current) return o.label; return "" }
        hot: sm.containsMouse
        MouseArea {
            id: sm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
            onClicked: { const p = s.mapToItem(null, 0, s.height + 4); root.menu.open(p.x, p.y, s.options.map(o => ({ label: o.label, checked: o.value === s.current, run: () => s.picked(o.value) }))) }
        }
    }
    component Bare: Item { // an icon without a button around it; a dot under it while it is on
        id: b
        property string icon: ""
        property string tip: ""
        property bool on: false
        property bool faint: false
        signal clicked
        anchors.verticalCenter: parent ? parent.verticalCenter : undefined
        width: 32; height: 40
        Icon { anchors.centerIn: parent; name: b.icon; size: 18; color: bm.containsMouse || b.on ? Theme.accent : b.faint ? Theme.faint : Theme.text }
        Rectangle { visible: b.on; anchors.horizontalCenter: parent.horizontalCenter; y: 34; width: 4; height: 4; radius: 2; color: Theme.accent }
        Tip { text: b.tip; shown: bm.containsMouse }
        MouseArea { id: bm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: b.clicked() }
    }

    Row {
        x: 14; height: parent.height; spacing: 10
        Item {
            anchors.verticalCenter: parent.verticalCenter
            width: root.tight ? 108 : 116; height: 30
            Logo { anchors.verticalCenter: parent.verticalCenter; size: 20; opacity: lgm.containsMouse ? 0.7 : 1 }
            MouseArea { id: lgm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.welcomeRequested() }
        }

        Item { // play: a disc in a ring, the ring fills with the bar
            objectName: "play"
            anchors.verticalCenter: parent.verticalCenter
            width: 46; height: 46
            Shape {
                anchors.fill: parent
                preferredRendererType: Shape.CurveRenderer
                ShapePath { strokeColor: Theme.ringOff; strokeWidth: 2.5; fillColor: "transparent"; PathAngleArc { centerX: 23; centerY: 23; radiusX: 21; radiusY: 21; startAngle: 0; sweepAngle: 360 } }
                ShapePath { strokeColor: root.engine.playing ? Theme.accent : "transparent"; strokeWidth: 2.5; fillColor: "transparent"; capStyle: ShapePath.RoundCap; PathAngleArc { centerX: 23; centerY: 23; radiusX: 21; radiusY: 21; startAngle: -90; sweepAngle: 360 * (root.step % 16 + 1) / 16 } }
            }
            Rectangle {
                anchors.centerIn: parent; width: 34; height: 34; radius: 17
                color: pm.pressed ? Qt.darker(Theme.accent, 1.15) : pm.containsMouse ? Qt.lighter(Theme.accent, 1.1) : Theme.accent
                Icon { anchors.centerIn: parent; anchors.horizontalCenterOffset: root.engine.playing ? 0 : 1; name: root.engine.playing ? "stop" : "play"; size: 18; color: "white" }
            }
            Tip { text: root.engine.playing ? "Stop (Space)" : "Play (Space)"; shown: pm.containsMouse }
            MouseArea { id: pm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.engine.playing ? root.engine.stop() : root.engine.play() }
        }

        Glass { // the screen: tempo, the bar as the two waves, the place, metronome and recording
            width: screen.width + 10
            Row {
                id: screen
                height: parent.height
                Item {
                    width: 96; height: 44
                    Text { id: bpmText; x: 14; anchors.verticalCenter: parent.verticalCenter; text: Math.round(root.g.bpm || 120); color: bpm.containsMouse || bpm.pressed ? Theme.accent : Theme.text; font.pixelSize: 24; font.weight: Font.Medium; font.letterSpacing: -0.6; font.features: ({ "tnum": 1 }) }
                    Text { anchors.left: bpmText.right; anchors.leftMargin: 5; anchors.baseline: bpmText.baseline; text: "bpm"; color: Theme.dim; font.pixelSize: 11 }
                    Drag { id: bpm; value: root.g.bpm || 120; from: 60; to: 200; dflt: 128; onMoved: (v) => root.engine.act("setGlobal", [{ bpm: v }]) }
                }
                Waves { anchors.verticalCenter: parent.verticalCenter; width: root.tight ? 96 : 128; height: 30; step: root.engine.playing ? root.step % 16 : -1 }
                Text { // bar.beat.step
                    anchors.verticalCenter: parent.verticalCenter; width: 56; horizontalAlignment: Text.AlignHCenter
                    font.pixelSize: 13; font.weight: Font.Medium; font.features: ({ "tnum": 1 }); color: root.engine.playing ? Theme.text : Theme.faint
                    text: (Math.floor(root.step / 16) + 1) + "." + (root.beat + 1) + "." + (root.step % 4 + 1)
                }
                Split {}
                Item { width: 4; height: 1 }
                Bare { icon: "metronome"; tip: "Metronome (M): a click on every beat, not in recordings"; on: root.engine.settings.metronome === true; onClicked: root.engine.setSetting("metronome", root.engine.settings.metronome !== true) }
                Bare { icon: "record"; tip: "Export to a file (Ctrl+E)"; onClicked: root.exportRequested() }
            }
        }

        Glass { // how it is played and in which harmony
            width: music.width + 4
            Row {
                id: music
                x: 2; height: parent.height
                Amount { visible: root.room >= 1190; label: "Swing"; key: "swing" }
                Amount { visible: root.room >= 1190; label: "Groove"; key: "groove" }
                Split { visible: root.room >= 1190 }
                Pick { width: 48; label: "Key"; current: root.g.key; options: root.noteNames.map((n, i) => ({ value: i, label: n })); onPicked: (v) => root.engine.act("setGlobal", [{ key: v }]) }
                Pick { width: 104; label: "Scale"; current: root.g.scale; options: root.scales.map(x => ({ value: x.id, label: x.label })); onPicked: (v) => root.engine.act("setGlobal", [{ scale: v }]) }
                Split {}
                Cell { // the chords: click for new ones, the lock keeps them
                    id: chords
                    readonly property var h: root.engine.harmony
                    width: root.tight ? 104 : 124
                    label: "Chords, " + (h.barsPerChord || 2) + (h.barsPerChord === 1 ? " bar" : " bars"); hot: cm.containsMouse && !h.locked
                    shown: h.labels && h.labels.length ? h.labels.join("   ") : "none"
                    Tip { text: "Chords: click for new ones"; shown: cm.containsMouse }
                    MouseArea { id: cm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: if (!chords.h.locked) root.engine.act("regenerateHarmony", []) }
                }
                Bare { width: 34; icon: chords.h.locked ? "lock" : "unlock"; faint: true; on: chords.h.locked === true; tip: chords.h.locked ? "The chords are kept" : "Keep these chords"; onClicked: root.engine.act("toggleHarmonyLock", []) }
            }
        }
    }
    Row {
        anchors.right: parent.right; anchors.rightMargin: 14; height: parent.height; spacing: 2
        Rectangle { // only there when a new version is out
            id: update
            objectName: "update-button"
            visible: root.updater ? root.updater.offered : false
            anchors.verticalCenter: parent.verticalCenter
            width: upText.implicitWidth + 28; height: 32; radius: 16; color: upm.containsMouse ? Qt.lighter(Theme.accent, 1.1) : Theme.accent
            Text { id: upText; anchors.centerIn: parent; text: root.updater ? "Update to " + root.updater.latest : ""; color: "#141519"; font.pixelSize: 13; font.weight: Font.DemiBold }
            Tip { text: "A new version of PHASE is out"; shown: upm.containsMouse }
            MouseArea { id: upm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.updateRequested() }
        }
        Bare { icon: "save"; tip: "Save (Ctrl+S)"; onClicked: root.saveRequested() }
        Bare { icon: "open"; tip: "Open (Ctrl+O)"; onClicked: root.openRequested() }
        Bare { icon: "download"; tip: "Export (Ctrl+E)"; onClicked: root.exportRequested() }
        Bare { icon: "settings"; tip: "Settings"; onClicked: root.settingsRequested() }
        Item { width: 8; height: 1 }
        Rectangle { // light or dark: the knob slides over the one that is on
            anchors.verticalCenter: parent.verticalCenter
            width: 56; height: 30; radius: 15; color: Theme.screen
            Rectangle { x: Theme.light ? 3 : 29; y: 3; width: 24; height: 24; radius: 12; color: Theme.surface; Behavior on x { NumberAnimation { duration: 130; easing.type: Easing.OutQuad } } }
            Icon { x: 8; anchors.verticalCenter: parent.verticalCenter; name: "sun"; size: 14; color: Theme.light ? Theme.text : Theme.faint }
            Icon { x: 34; anchors.verticalCenter: parent.verticalCenter; name: "moon"; size: 14; color: Theme.light ? Theme.faint : Theme.text }
            Tip { text: Theme.light ? "Dark" : "Light"; shown: thm.containsMouse }
            MouseArea { id: thm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: { Theme.light = !Theme.light; root.engine.run("localStorage.setItem('phase.theme','" + (Theme.light ? "light" : "dark") + "')") } }
        }
    }
}
