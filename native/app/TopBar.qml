import QtQuick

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

    readonly property var g: engine.globals
    readonly property var scales: engine.hasLogic ? engine.eval("phase.scales") : []
    readonly property var noteNames: engine.hasLogic ? engine.eval("phase.noteNames") : []
    readonly property int step: engine.playing ? Math.max(0, engine.step) : 0
    readonly property int beat: Math.floor((step % 16) / 4)
    readonly property bool tight: width < 1240   // a small window: the least used fields give way

    height: 46
    color: Theme.topbar
    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.line }

    // ---- small pieces ----
    component Field: Rectangle {  // a value that can be dragged, scrolled or reset, its name in front of it
        id: f
        property string label: ""
        property real value: 0
        property real from: 0
        property real to: 100
        property real dflt: NaN
        property string suffix: ""
        signal moved(real v)
        anchors.verticalCenter: parent ? parent.verticalCenter : undefined
        height: 28; width: fr.implicitWidth + 22; radius: 5
        color: fm.containsMouse || fm.pressed ? Theme.hover : Theme.surface
        Row {
            id: fr; anchors.centerIn: parent; spacing: 6
            Text { visible: f.label !== ""; anchors.verticalCenter: parent.verticalCenter; text: f.label; color: Theme.dim; font.pixelSize: 11 }
            Text { anchors.verticalCenter: parent.verticalCenter; width: f.label === "" ? implicitWidth : 28; horizontalAlignment: Text.AlignRight; text: Math.round(f.value) + f.suffix; color: Theme.text; font.pixelSize: 12; font.weight: Font.DemiBold; font.features: ({ "tnum": 1 }) }
        }
        MouseArea {
            id: fm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.SizeVerCursor
            property real y0; property real v0
            onPressed: (m) => { y0 = m.y; v0 = f.value }
            onPositionChanged: (m) => { if (pressed) f.moved(Math.max(f.from, Math.min(f.to, Math.round(v0 + (y0 - m.y) / (m.modifiers & Qt.ShiftModifier ? 8 : 2))))) }
            onDoubleClicked: if (!isNaN(f.dflt)) f.moved(f.dflt)
            onWheel: (w) => f.moved(Math.max(f.from, Math.min(f.to, Math.round(f.value + (w.angleDelta.y > 0 ? 1 : -1)))))
        }
    }
    component Select: Rectangle {  // a drop-down (the list is the shared context menu)
        id: s
        property var options: []
        property var current
        signal picked(var value)
        readonly property string shown: { for (const o of options) if (o.value === current) return o.label; return "" }
        anchors.verticalCenter: parent ? parent.verticalCenter : undefined
        height: 28; radius: 5
        color: sm.containsMouse ? Theme.hover : Theme.surface
        Text { x: 10; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 30; text: s.shown; color: Theme.text; font.pixelSize: 12; font.weight: Font.Medium; elide: Text.ElideRight }
        Icon { anchors.right: parent.right; anchors.rightMargin: 7; anchors.verticalCenter: parent.verticalCenter; name: "chevron"; size: 12; color: Theme.dim }
        MouseArea {
            id: sm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
            onClicked: { const p = s.mapToItem(null, 0, s.height + 2); root.menu.open(p.x, p.y, s.options.map(o => ({ label: o.label, checked: o.value === s.current, run: () => s.picked(o.value) }))) }
        }
    }
    component IconBtn: Rectangle {
        id: ib
        property string icon: ""
        property bool on: false
        property color ink: Theme.text
        property real iconSize: 17
        property string tip: ""
        signal clicked
        anchors.verticalCenter: parent ? parent.verticalCenter : undefined
        width: 30; height: 28; radius: 5
        property color fill: "transparent"      // a lit button
        color: fill.a > 0 ? fill : on ? Theme.selected : im.containsMouse ? Theme.hover : Theme.surface
        Icon { anchors.centerIn: parent; name: ib.icon; size: ib.iconSize; color: ib.ink }
        Tip { text: ib.tip; shown: im.containsMouse }
        MouseArea { id: im; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: ib.clicked() }
    }

    Row {
        x: 12; height: parent.height; spacing: 6
        Item {
            anchors.verticalCenter: parent.verticalCenter
            width: 118; height: 30
            Logo { id: logo; anchors.verticalCenter: parent.verticalCenter; size: 19; opacity: lgm.containsMouse ? 0.7 : 1 }
            MouseArea { id: lgm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.welcomeRequested() }
        }
        Field { width: 66; value: root.g.bpm || 120; from: 80; to: 180; dflt: 128; onMoved: (v) => root.engine.act("setGlobal", [{ bpm: v }]) }
        Item { width: 4; height: 1 }
        IconBtn { icon: "play"; iconSize: 16; tip: "Play (Space)"; fill: root.engine.playing ? Theme.accent : "transparent"; ink: root.engine.playing ? "white" : Theme.text; onClicked: root.engine.playing ? root.engine.stop() : root.engine.play() }
        IconBtn { icon: "stop"; iconSize: 15; tip: "Stop"; ink: root.engine.playing ? Theme.text : Theme.faint; onClicked: if (root.engine.playing) root.engine.stop() }
        IconBtn { icon: "metronome"; tip: "Metronome (M): a click on every beat, not in recordings"; on: root.engine.settings.metronome === true; onClicked: root.engine.setSetting("metronome", root.engine.settings.metronome !== true) }
        IconBtn { icon: "record"; iconSize: 21; tip: "Record to a file"; onClicked: root.exportRequested() }
        Item { width: 4; height: 1 }
        Rectangle { // position: bar.beat.step, a lamp per beat of the bar and one per bar of the 4-bar phrase
            anchors.verticalCenter: parent.verticalCenter
            width: root.tight ? 154 : 170; height: 28; radius: 5; color: Theme.surface
            Text { x: 12; anchors.verticalCenter: parent.verticalCenter; font.pixelSize: 12; font.weight: Font.DemiBold; font.features: ({ "tnum": 1 }); color: Theme.text
                text: (Math.floor(root.step / 16) + 1) + ". " + (root.beat + 1) + ". " + (root.step % 4 + 1) }
            Row {
                anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter; spacing: 2
                Repeater { model: 4
                    Rectangle { required property int index; width: 5; height: 8
                        color: root.engine.playing && root.beat === index ? Theme.accent : root.engine.playing && index < root.beat ? Theme.faint : Theme.pressed } }
                Item { width: 6; height: 1 }
                Repeater { model: 4
                    Rectangle { required property int index; width: 9; height: 8
                        color: root.engine.playing && Math.floor(root.step / 16) % 4 === index ? Theme.accent : Theme.pressed } }
            }
        }
        Item { width: 4; height: 1 }
        Field { visible: !root.tight; label: "Swing"; suffix: "%"; value: (root.g.swing || 0) * 100; dflt: 0; onMoved: (v) => root.engine.act("setGlobal", [{ swing: v / 100 }]) }
        Field { visible: !root.tight; label: "Groove"; suffix: "%"; value: (root.g.groove || 0) * 100; dflt: 0; onMoved: (v) => root.engine.act("setGlobal", [{ groove: v / 100 }]) }
        Select { width: 54; current: root.g.key; options: root.noteNames.map((n, i) => ({ value: i, label: n })); onPicked: (v) => root.engine.act("setGlobal", [{ key: v }]) }
        Select { width: 112; current: root.g.scale; options: root.scales.map(x => ({ value: x.id, label: x.label })); onPicked: (v) => root.engine.act("setGlobal", [{ scale: v }]) }
        Rectangle { // the chords: click for new ones, the lock keeps them
            id: chords
            readonly property var h: root.engine.harmony
            anchors.verticalCenter: parent.verticalCenter
            width: root.tight ? 116 : 156; height: 28; radius: 5; color: cm.containsMouse ? Theme.hover : Theme.surface
            Text { x: 10; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 40; elide: Text.ElideRight; color: chords.h.locked ? Theme.dim : Theme.text; font.pixelSize: 12; font.weight: Font.Medium
                text: (chords.h.labels && chords.h.labels.length ? chords.h.labels.join(" · ") : "no chords") + "  /" + (chords.h.barsPerChord || 2) + " bar" }
            Tip { text: "Chords: click for new ones"; shown: cm.containsMouse }
            MouseArea { id: cm; anchors.fill: parent; anchors.rightMargin: 28; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: if (!chords.h.locked) root.engine.act("regenerateHarmony", []) }
            Rectangle {
                anchors.right: parent.right; anchors.rightMargin: 3; anchors.verticalCenter: parent.verticalCenter; width: 24; height: 22; radius: 4
                color: chords.h.locked ? Theme.accent : lm.containsMouse ? Theme.pressed : "transparent"
                Icon { anchors.centerIn: parent; name: chords.h.locked ? "lock" : "unlock"; size: 13; color: chords.h.locked ? "white" : Theme.dim }
                MouseArea { id: lm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.engine.act("toggleHarmonyLock", []) }
            }
        }
    }
    Row {
        anchors.right: parent.right; anchors.rightMargin: 12; height: parent.height; spacing: 4
        IconBtn { icon: "save"; tip: "Save (Ctrl+S)"; onClicked: root.saveRequested() }
        IconBtn { icon: "open"; tip: "Open (Ctrl+O)"; onClicked: root.openRequested() }
        IconBtn { icon: "download"; tip: "Export (Ctrl+E)"; onClicked: root.exportRequested() }
        IconBtn { icon: "settings"; tip: "Settings"; onClicked: root.settingsRequested() }
        Item { width: 4; height: 1 }
        IconBtn { icon: "sun"; tip: "Light"; color: Theme.light ? Theme.surface : "transparent"; ink: Theme.light ? Theme.text : Theme.dim; onClicked: { Theme.light = true; root.engine.run("localStorage.setItem('phase.theme','light')") } }
        IconBtn { icon: "moon"; tip: "Dark"; color: !Theme.light ? Theme.surface : "transparent"; ink: !Theme.light ? Theme.text : Theme.dim; onClicked: { Theme.light = false; root.engine.run("localStorage.setItem('phase.theme','dark')") } }
    }
}
