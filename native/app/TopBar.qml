import QtQuick

// The top bar of the web app: transport and tempo, style tabs, actions and parts (src/ui/TopBar.tsx).
Rectangle {
    id: root
    property var engine
    property var menu
    property string partMode: "replace"
    property bool arrangeShown: false
    signal openRequested
    signal saveRequested
    signal exportRequested
    signal welcomeRequested
    signal settingsRequested
    signal stylesRequested
    signal arrangeToggled

    readonly property var g: engine.globals
    readonly property var scales: engine.hasLogic ? engine.eval("phase.scales") : []
    readonly property var noteNames: engine.hasLogic ? engine.eval("phase.noteNames") : []
    readonly property var styles: engine.hasLogic && Prefs.stylesRev >= 0 ? engine.eval("phase.genres()") : []
    readonly property string genreLabel: { for (const s of styles) if (s.id === g.genre) return s.label; return g.genre || "" }
    readonly property int step: engine.playing ? Math.max(0, engine.step) : 0

    height: 156
    color: Theme.topbar
    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.line }

    // ---- small pieces ----
    component Field: Item {  // label over a value box that can be dragged, scrolled or reset
        id: f
        property string label: ""
        property real value: 0
        property real from: 0
        property real to: 100
        property real dflt: NaN
        property string suffix: ""
        signal moved(real v)
        width: 48; height: 38
        Text { y: 0; text: f.label; color: Theme.dim; font.pixelSize: 9; font.letterSpacing: 1.1 }
        Rectangle {
            y: 13; width: parent.width; height: 24; radius: 4
            color: fm.containsMouse || fm.pressed ? Theme.hover : Theme.surface; border.width: 1; border.color: Theme.line
            Text { anchors.centerIn: parent; text: Math.round(f.value) + f.suffix; color: Theme.text; font.pixelSize: 12 }
            MouseArea {
                id: fm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.SizeVerCursor
                property real y0; property real v0
                onPressed: (m) => { y0 = m.y; v0 = f.value }
                onPositionChanged: (m) => { if (pressed) f.moved(Math.max(f.from, Math.min(f.to, Math.round(v0 + (y0 - m.y) / (m.modifiers & Qt.ShiftModifier ? 8 : 2))))) }
                onDoubleClicked: if (!isNaN(f.dflt)) f.moved(f.dflt)
                onWheel: (w) => f.moved(Math.max(f.from, Math.min(f.to, Math.round(f.value + (w.angleDelta.y > 0 ? 1 : -1)))))
            }
        }
    }
    component Select: Item {  // label over a drop-down box (the list is the shared context menu)
        id: s
        property string label: ""
        property var options: []
        property var current
        signal picked(var value)
        readonly property string shown: { for (const o of options) if (o.value === current) return o.label; return "" }
        width: boxW; height: 38
        property real boxW: 64
        Text { y: 0; text: s.label; color: Theme.dim; font.pixelSize: 9; font.letterSpacing: 1.1 }
        Rectangle {
            y: 13; width: parent.width; height: 24; radius: 4
            color: sm.containsMouse ? Theme.hover : Theme.surface; border.width: 1; border.color: Theme.line
            Text { x: 8; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 24; text: s.shown; color: Theme.text; font.pixelSize: 12; elide: Text.ElideRight }
            Text { anchors.right: parent.right; anchors.rightMargin: 7; anchors.verticalCenter: parent.verticalCenter; text: "▾"; color: Theme.dim; font.pixelSize: 11 }
            MouseArea {
                id: sm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                onClicked: { const p = s.mapToItem(null, 0, 38); root.menu.open(p.x, p.y, s.options.map(o => ({ label: o.label, checked: o.value === s.current, run: () => s.picked(o.value) }))) }
            }
        }
    }
    component Btn26: Rectangle {  // the bordered buttons of the action rows
        id: b
        property string text: ""
        property string icon: ""
        property bool accent: false
        property bool on: false
        signal clicked
        width: row.implicitWidth + 30; height: 32; radius: 7
        color: accent ? Theme.accent : on ? Theme.selected : bm.containsMouse ? Theme.hover : Theme.surface
        border.width: accent ? 0 : 1; border.color: Theme.line
        opacity: enabled ? 1 : 0.4
        Row {
            id: row; anchors.centerIn: parent; spacing: 6
            Icon { visible: b.icon !== ""; anchors.verticalCenter: parent.verticalCenter; name: b.icon; size: 16; color: b.accent ? "white" : Theme.text }
            Text { anchors.verticalCenter: parent.verticalCenter; text: b.text; color: b.accent ? "white" : Theme.text; font.pixelSize: 13; font.weight: b.accent ? Font.DemiBold : Font.Normal }
        }
        MouseArea { id: bm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: b.clicked() }
    }
    component IconBtn: Rectangle {
        id: ib
        property string icon: ""
        property bool on: false
        property string tip: ""
        signal clicked
        width: 32; height: 32; radius: 6
        color: on ? Theme.selected : im.containsMouse ? Theme.hover : "transparent"
        border.width: 1; border.color: Theme.line
        Icon { anchors.centerIn: parent; name: ib.icon; size: 15; color: Theme.text }
        MouseArea { id: im; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: ib.clicked() }
    }

    // ---- row 1: brand, tempo, transport, feel, key, scale, chords, files ----
    Item {
        id: main
        x: 14; width: parent.width - 28; height: 50
        Row {
            anchors.verticalCenter: parent.verticalCenter; spacing: 12
            Item {
                anchors.verticalCenter: parent.verticalCenter
                width: logo.implicitWidth + 16; height: 32
                Rectangle { anchors.fill: parent; radius: 6; color: bm2.containsMouse ? Theme.surface : "transparent" }
                Logo { id: logo; anchors.centerIn: parent; size: 22 }
                MouseArea { id: bm2; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.welcomeRequested() }
            }
            Field { anchors.verticalCenter: parent.verticalCenter; label: "BPM"; value: root.g.bpm || 120; from: 80; to: 180; dflt: 128; onMoved: (v) => root.engine.act("setGlobal", [{ bpm: v }]) }
            Row {
                anchors.verticalCenter: parent.verticalCenter; spacing: 8
                Rectangle {
                    width: 42; height: 32; radius: 6; color: pm.pressed ? Qt.darker(Theme.accent, 1.2) : pm.containsMouse ? Qt.lighter(Theme.accent, 1.12) : Theme.accent
                    Icon { anchors.centerIn: parent; name: root.engine.playing ? "stop" : "play"; size: 16; color: "white" }
                    MouseArea { id: pm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.engine.playing ? root.engine.stop() : root.engine.play() }
                }
                Rectangle {
                    width: 34; height: 32; radius: 6; color: stm.containsMouse && root.engine.playing ? Theme.hover : Theme.surface; border.width: 1; border.color: stm.containsMouse && root.engine.playing ? Theme.border : Theme.line; opacity: root.engine.playing ? 1 : 0.5
                    Icon { anchors.centerIn: parent; name: "stop"; size: 14; color: stm.containsMouse && root.engine.playing ? Theme.text : Theme.dim }
                    MouseArea { id: stm; anchors.fill: parent; hoverEnabled: true; cursorShape: root.engine.playing ? Qt.PointingHandCursor : Qt.ArrowCursor; onClicked: if (root.engine.playing) root.engine.stop() }
                }
                Rectangle {
                    width: 34; height: 32; radius: 17; color: rcm.containsMouse ? Theme.hover : Theme.surface; border.width: 1; border.color: rcm.containsMouse ? "#e5484d" : Theme.line
                    Icon { anchors.centerIn: parent; name: "record"; size: 16; color: rcm.containsMouse ? "#ff6b70" : "#e5484d" }
                    MouseArea { id: rcm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.exportRequested() }
                }
                Rectangle { // position: bar.beat.step, a lamp per beat of the bar and a lamp per bar of the 4-bar phrase
                    width: posRow.implicitWidth + 24; height: 32; radius: 6; color: Theme.surface; border.width: 1; border.color: Theme.line
                    Row {
                        id: posRow; anchors.centerIn: parent; spacing: 12
                        Text { anchors.verticalCenter: parent.verticalCenter; width: 58; font.family: "monospace"; font.pixelSize: 13; font.weight: Font.DemiBold; color: Theme.text
                            text: (Math.floor(root.step / 16) + 1) + "." + (Math.floor((root.step % 16) / 4) + 1) + "." + (root.step % 4 + 1) }
                        Row {
                            anchors.verticalCenter: parent.verticalCenter; spacing: 2
                            Repeater { model: 4
                                Rectangle { required property int index; width: 6; height: 12; radius: 1
                                    color: root.engine.playing && Math.floor((root.step % 16) / 4) === index ? Theme.accent : index <= Math.floor((root.step % 16) / 4) && root.engine.playing ? Theme.border : Theme.pressed } }
                        }
                        Row {
                            anchors.verticalCenter: parent.verticalCenter; spacing: 2
                            Repeater { model: 4
                                Rectangle { required property int index; width: 12; height: 12; radius: 2
                                    color: root.engine.playing && Math.floor(root.step / 16) % 4 === index ? Theme.accent : Theme.pressed } }
                        }
                    }
                }
            }
            Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 1; height: 38; color: Theme.line }
            Field { anchors.verticalCenter: parent.verticalCenter; label: "SWING"; suffix: "%"; value: (root.g.swing || 0) * 100; dflt: 0; onMoved: (v) => root.engine.act("setGlobal", [{ swing: v / 100 }]) }
            Field { anchors.verticalCenter: parent.verticalCenter; label: "GROOVE"; suffix: "%"; value: (root.g.groove || 0) * 100; dflt: 0; onMoved: (v) => root.engine.act("setGlobal", [{ groove: v / 100 }]) }
            Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 1; height: 38; color: Theme.line }
            Select { anchors.verticalCenter: parent.verticalCenter; label: "KEY"; boxW: 64; current: root.g.key; options: root.noteNames.map((n, i) => ({ value: i, label: n })); onPicked: (v) => root.engine.act("setGlobal", [{ key: v }]) }
            Select { anchors.verticalCenter: parent.verticalCenter; label: "SCALE"; boxW: 112; current: root.g.scale; options: root.scales.map(x => ({ value: x.id, label: x.label })); onPicked: (v) => root.engine.act("setGlobal", [{ scale: v }]) }
            Item {
                id: chords
                anchors.verticalCenter: parent.verticalCenter
                readonly property var h: root.engine.harmony
                width: 168; height: 38
                Text { y: 0; text: "CHORDS"; color: Theme.dim; font.pixelSize: 9; font.letterSpacing: 1.1 }
                Rectangle {
                    y: 13; width: parent.width; height: 24; radius: 4; color: cm.containsMouse ? Theme.hover : Theme.surface; border.width: 1; border.color: Theme.line
                    Text { x: 8; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 36; elide: Text.ElideRight; color: chords.h.locked ? Theme.dim : Theme.text; font.pixelSize: 12
                        text: (chords.h.labels && chords.h.labels.length ? chords.h.labels.join(" · ") : "—") + "  /" + (chords.h.barsPerChord || 2) + "bar" }
                    MouseArea { id: cm; anchors.fill: parent; anchors.rightMargin: 28; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: if (!chords.h.locked) root.engine.act("regenerateHarmony", []) }
                    Rectangle {
                        anchors.right: parent.right; anchors.rightMargin: 3; anchors.verticalCenter: parent.verticalCenter; width: 22; height: 18; radius: 4
                        color: chords.h.locked ? Theme.accent : lm.containsMouse ? Theme.pressed : "transparent"
                        Icon { anchors.centerIn: parent; name: chords.h.locked ? "lock" : "unlock"; size: 12; color: chords.h.locked ? "white" : Theme.dim }
                        MouseArea { id: lm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.engine.act("toggleHarmonyLock", []) }
                    }
                }
            }
        }
        Row {
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; spacing: 8
            IconBtn { icon: "file"; onClicked: root.engine.newPatch() }
            IconBtn { icon: "save"; onClicked: root.saveRequested() }
            IconBtn { icon: "open"; onClicked: root.openRequested() }
            IconBtn { icon: "download"; onClicked: root.exportRequested() }
            Rectangle { // theme switch
                width: 62; height: 32; radius: 6; color: "transparent"; border.width: 1; border.color: Theme.line
                Row {
                    anchors.fill: parent; anchors.margins: 2; spacing: 2
                    Rectangle { width: 28; height: 28; radius: 5; color: Theme.light ? Theme.selected : sunm.containsMouse ? Theme.hover : "transparent"; Icon { anchors.centerIn: parent; name: "sun"; size: 15; color: Theme.text }
                        MouseArea { id: sunm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: { Theme.light = true; root.engine.run("localStorage.setItem('phase.theme','light')") } } }
                    Rectangle { width: 28; height: 28; radius: 5; color: !Theme.light ? Theme.selected : moonm.containsMouse ? Theme.hover : "transparent"; Icon { anchors.centerIn: parent; name: "moon"; size: 15; color: Theme.text }
                        MouseArea { id: moonm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: { Theme.light = false; root.engine.run("localStorage.setItem('phase.theme','dark')") } } }
                }
            }
            IconBtn { icon: "settings"; onClicked: root.settingsRequested() }
        }
    }

    // ---- row 2: style tabs ----
    Item {
        y: 50; x: 14; width: parent.width - 28; height: 30
        Flickable {
            id: tabsFlick
            width: parent.width - 34; height: parent.height
            contentWidth: tabs.width; clip: true; boundsBehavior: Flickable.StopAtBounds
            interactive: contentWidth > width
            Row {
                id: tabs
                spacing: 2
                Repeater {
                    model: root.styles
                    Rectangle {
                        required property var modelData
                        required property int index
                        readonly property bool on: modelData.id === root.g.genre
                        y: 4; height: 26; width: tl.implicitWidth + 32; radius: 6
                        color: on ? Theme.surface : "transparent"
                        Rectangle { visible: parent.on; y: parent.height - 6; width: parent.width; height: 6; color: parent.color }
                        Row {
                            anchors.centerIn: parent; spacing: 6
                            Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 7; height: 7; radius: 2; color: Qt.hsla(((index * 360 / root.styles.length + 12) % 360) / 360, 0.75, 0.58, 1) }
                            Text { id: tl; anchors.verticalCenter: parent.verticalCenter; text: modelData.label; color: parent.parent.on || tm.containsMouse ? Theme.text : Theme.dim; font.pixelSize: 12; font.weight: parent.parent.on ? Font.DemiBold : Font.Normal }
                        }
                        MouseArea { id: tm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.engine.run("phase.actions.randomizeAll('" + modelData.id + "')") }
                    }
                }
            }
            WheelHandler { acceptedDevices: PointerDevice.AllDevices; onWheel: (e) => { tabsFlick.contentX = Math.max(0, Math.min(tabsFlick.contentWidth - tabsFlick.width, tabsFlick.contentX - e.angleDelta.y - e.angleDelta.x)) } }
        }
        Rectangle {
            anchors.right: parent.right; y: 4; width: 26; height: 26; radius: 6
            color: sg.containsMouse ? Theme.hover : "transparent"
            Icon { anchors.centerIn: parent; name: "settings"; size: 14; color: Theme.dim }
            MouseArea { id: sg; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.stylesRequested() }
        }
    }

    // ---- row 3: actions ----
    Item {
        y: 80; x: 14; width: parent.width - 28; height: 40
        Row {
            anchors.verticalCenter: parent.verticalCenter; spacing: 8
            Rectangle {
                width: Math.max(220, rr.implicitWidth + 40); height: 32; radius: 7; color: rm.pressed ? Qt.darker(Theme.accent, 1.15) : rm.containsMouse ? Qt.lighter(Theme.accent, 1.12) : Theme.accent
                Row { id: rr; anchors.centerIn: parent; spacing: 7
                    Icon { anchors.verticalCenter: parent.verticalCenter; name: "dice"; size: 17; color: "white" }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: "Random " + root.genreLabel.toLowerCase(); color: "white"; font.pixelSize: 13; font.weight: Font.DemiBold }
                }
                MouseArea { id: rm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.engine.run("phase.actions.randomizeAll()") }
            }
            Btn26 { icon: "shuffle"; text: "Variation"; onClicked: root.engine.run("phase.actions.variation()") }
            Btn26 { icon: "gauge"; text: "Random knobs"; onClicked: root.engine.run("phase.actions.randomKnobs()") }
            Btn26 { icon: "undo"; text: "Undo"; onClicked: root.engine.run("phase.actions.undo()") }
            Btn26 { icon: "redo"; text: "Redo"; onClicked: root.engine.run("phase.actions.redo()") }
            Btn26 { icon: "trash"; text: "Clear"; onClicked: root.engine.run("phase.actions.clearRack()") }
            Btn26 { icon: "settings"; onClicked: root.stylesRequested() }
        }
        Row {
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; spacing: 10
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: ar.implicitWidth + 28; height: 30; radius: 6; color: root.arrangeShown ? Theme.selected : arm.containsMouse ? Theme.hover : "transparent"; border.width: 1; border.color: Theme.border
                Text { id: ar; anchors.centerIn: parent; text: "ARRANGE"; color: root.arrangeShown || arm.containsMouse ? Theme.text : Theme.dim; font.pixelSize: 12; font.weight: Font.Bold; font.letterSpacing: 1.5 }
                MouseArea { id: arm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.arrangeToggled() }
            }
            Row {
                anchors.verticalCenter: parent.verticalCenter; spacing: 6
                Text { anchors.verticalCenter: parent.verticalCenter; text: "Mode"; color: Theme.dim; font.pixelSize: 11 }
                Row {
                    Repeater {
                        model: [{ m: "replace", l: "Replace" }, { m: "add", l: "Add" }, { m: "solo", l: "Solo" }]
                        Rectangle {
                            required property var modelData
                            required property int index
                            width: ml.implicitWidth + 24; height: 26; radius: 5
                            color: root.partMode === modelData.m ? Theme.selected : mdm.containsMouse ? Theme.hover : Theme.surface; border.width: 1; border.color: root.partMode === modelData.m || mdm.containsMouse ? Theme.border : Theme.line
                            Text { id: ml; anchors.centerIn: parent; text: modelData.l; color: root.partMode === modelData.m || mdm.containsMouse ? Theme.text : Theme.dim; font.pixelSize: 12; font.weight: root.partMode === modelData.m ? Font.DemiBold : Font.Normal }
                            MouseArea { id: mdm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.partMode = modelData.m }
                        }
                    }
                }
            }
        }
    }

    // ---- row 4: parts ----
    Row {
        y: 120; x: 14; height: 36; spacing: 8
        Text { anchors.verticalCenter: parent.verticalCenter; text: "Parts"; color: Theme.dim; font.pixelSize: 11; rightPadding: 2 }
        Repeater {
            model: [{ t: "drums", l: "Drums", c: "#ff6b6b" }, { t: "bass", l: "Bass", c: "#ffb347" }, { t: "lead", l: "Lead", c: "#4cc9f0" }, { t: "pad", l: "Pad", c: "#b388ff" }, { t: "sequencer", l: "Seq", c: "#ffd166" }]
            Rectangle {
                required property var modelData
                readonly property bool present: { for (const m of root.engine.layout) if (m.type === modelData.t && m.rack === root.engine.rackView) return true; return false }
                anchors.verticalCenter: parent.verticalCenter
                width: Math.max(110, pl.implicitWidth + 48); height: 30; radius: 7
                color: pmx.containsMouse ? Theme.hover : Theme.surface; border.width: 1; border.color: Theme.line
                Row {
                    anchors.centerIn: parent; spacing: 8
                    Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 8; height: 8; radius: present ? 2 : 4; color: present ? modelData.c : "transparent"; border.width: present ? 0 : 1.5; border.color: modelData.c }
                    Text { id: pl; anchors.verticalCenter: parent.verticalCenter; text: modelData.l; color: present ? Theme.text : Theme.dim; font.pixelSize: 13 }
                }
                MouseArea {
                    id: pmx; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    onClicked: (m) => {
                        if (m.button === Qt.RightButton) {
                            const g = mapToItem(null, m.x, m.y)
                            root.menu.open(g.x, g.y, [{ heading: modelData.l }, { label: "Replace this part", run: () => root.engine.act("rollPart", [modelData.t, "replace"]) }, { label: "Add another one", run: () => root.engine.act("rollPart", [modelData.t, "add"]) }, { label: "Only this part", run: () => root.engine.act("rollPart", [modelData.t, "solo"]) }])
                        } else root.engine.act("rollPart", [modelData.t, root.partMode])
                    }
                }
            }
        }
    }
}
