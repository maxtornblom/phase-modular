import QtQuick

// Above the panels: the styles in a row, and under them what makes or changes a track, and its parts.
Item {
    id: root
    property var engine
    property var menu
    property string partMode: "replace"
    signal stylesRequested

    readonly property var g: engine.globals
    readonly property var styles: engine.hasLogic && Prefs.stylesRev >= 0 ? engine.eval("phase.genres()") : []
    readonly property string genreLabel: { for (const s of styles) if (s.id === g.genre) return s.label; return g.genre || "" }
    // the kinds a style comes in (drum & bass: calm, rolling ...), and the one Random keeps to: "" = any of them
    readonly property var kinds: engine.hasLogic && Prefs.stylesRev >= 0 && g.genre ? engine.eval("phase.kinds(" + JSON.stringify(g.genre) + ")") : []
    readonly property string kind: { const c = (engine.settings.kinds || {})[g.genre]; for (const k of kinds) if (k.id === c) return c; return "" }
    readonly property string kindLabel: { for (const k of kinds) if (k.id === kind) return k.label; return "Any kind" }
    function setKind(id) {
        const all = Object.assign({}, engine.settings.kinds || {})
        if (id === "") delete all[g.genre]; else all[g.genre] = id
        engine.setSetting("kinds", all)
        engine.expectStyle(g.genre)   // (a good take of that kind, ready for the next press)
    }
    height: 44 + card.height
    readonly property bool tight: width < 990   // a small window: the last buttons keep only their icon

    // ---- style tabs ----
    Flickable {
        id: tabsFlick
        width: parent.width - 40; height: 38
        contentWidth: tabs.width; clip: true; boundsBehavior: Flickable.StopAtBounds
        interactive: contentWidth > width
        Row {
            id: tabs
            Repeater {
                model: root.styles
                Item { // a style: its colour is a line under the name, long and bright for the one in use
                    id: tab
                    required property var modelData
                    objectName: "style-" + modelData.id
                    readonly property bool on: modelData.id === root.g.genre
                    height: 38; width: tl.implicitWidth + 28
                    onOnChanged: if (on) Qt.callLater(tabsFlick.reveal)
                    Text { id: tl; x: 14; y: 8; text: tab.modelData.label; color: tab.on || tm.containsMouse ? Theme.text : Theme.dim; font.pixelSize: 13; font.weight: Font.Medium }
                    Rectangle {
                        x: 14; y: 30; height: 3; radius: 1.5; color: tab.modelData.color; opacity: tab.on ? 1 : 0.55
                        width: tab.on ? tl.implicitWidth : tm.containsMouse ? 20 : 8
                        Behavior on width { NumberAnimation { duration: 160; easing.type: Easing.OutQuad } }
                    }
                    MouseArea { id: tm; anchors.fill: parent; hoverEnabled: true; onContainsMouseChanged: root.engine.expectStyle(containsMouse ? tab.modelData.id : ""); cursorShape: Qt.PointingHandCursor; onClicked: root.engine.run("phase.actions.randomizeAll('" + tab.modelData.id + "')") }
                }
            }
        }
        onWidthChanged: Qt.callLater(reveal)
        onContentWidthChanged: Qt.callLater(reveal)
        function reveal() {   // scroll just far enough to show the chosen tab
            for (const t of tabs.children)
                if (t.on === true) contentX = Math.max(0, Math.min(contentWidth - width, Math.max(t.x + t.width + 40 - width, Math.min(contentX, t.x - 30))))
        }
        WheelHandler { acceptedDevices: PointerDevice.AllDevices; onWheel: (e) => { tabsFlick.contentX = Math.max(0, Math.min(tabsFlick.contentWidth - tabsFlick.width, tabsFlick.contentX - e.angleDelta.y - e.angleDelta.x)) } }
    }
    Rectangle { // the tabs fade out where they run under the button
        visible: tabsFlick.contentX + tabsFlick.width < tabsFlick.contentWidth - 1
        x: tabsFlick.width - width; width: 40; height: 38
        gradient: Gradient { orientation: Gradient.Horizontal; GradientStop { position: 0; color: Qt.alpha(Theme.bg, 0) } GradientStop { position: 1; color: Theme.bg } }
    }
    Rectangle {
        anchors.right: parent.right; y: 1; width: 28; height: 26; radius: 8
        color: sg.containsMouse ? Theme.hover : "transparent"
        Icon { anchors.centerIn: parent; name: "settings"; size: 15; color: Theme.dim }
        Tip { text: "Styles: hide, add or change"; shown: sg.containsMouse }
        MouseArea { id: sg; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.stylesRequested() }
    }

    Rectangle {
        id: card
        y: 44; width: parent.width; height: 112; radius: 16; color: Theme.panel

        // ---- the track ----
        Rectangle { // roll a new one: the die, and the style it rolls
            id: roll
            objectName: "random"
            x: 8; y: 8; height: 44; width: Math.max(188, rollName.x + rollName.width + 20 + (kindBox.visible ? kindBox.width - (root.tight ? 10 : 6) : 0)); radius: 22
            color: rm.containsMouse ? Theme.hover : Theme.screen
            Behavior on color { ColorAnimation { duration: 90 } }
            Rectangle {
                x: 4; y: 4; width: 36; height: 36; radius: 18
                color: rm.pressed ? Qt.darker(Theme.accent, 1.15) : Theme.accent
                Icon { id: die; anchors.centerIn: parent; name: "dice"; size: 20; color: "white" }
                RotationAnimation { id: spin; target: die; from: 0; to: 180; duration: 260; easing.type: Easing.OutBack }
            }
            Text { x: 50; y: 6; text: root.tight && root.kind !== "" ? root.kindLabel : "Random"; color: Theme.dim; font.pixelSize: 11 }
            Text { id: rollName; x: 50; y: 19; text: root.genreLabel; color: Theme.text; font.pixelSize: 14; font.weight: Font.DemiBold }
            Tip { text: "A new track in this style (R)"; shown: rm.containsMouse }
            MouseArea { id: rm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: { spin.restart(); root.engine.run("phase.actions.randomizeAll()") } }
            Rectangle { // which kind of this style Random makes
                id: kindBox
                objectName: "kind"
                visible: root.kinds.length > 1
                anchors { right: parent.right; rightMargin: 6; verticalCenter: parent.verticalCenter }
                height: 32; width: kindRow.width + (root.tight ? 10 : 22); radius: Math.min(width, height) / 2
                color: km.containsMouse ? Theme.hover : Theme.surface
                Row {
                    id: kindRow; anchors.centerIn: parent; spacing: 5
                    Text { visible: !root.tight; anchors.verticalCenter: parent.verticalCenter; text: root.kindLabel; color: root.kind !== "" ? Theme.text : Theme.dim; font.pixelSize: 12; font.weight: Font.Medium }
                    Icon { anchors.verticalCenter: parent.verticalCenter; name: "chevron"; size: 12; color: Theme.dim }
                }
                Tip { text: "Which kind of " + root.genreLabel + " Random makes"; shown: km.containsMouse }
                MouseArea {
                    id: km; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        const p = kindBox.mapToItem(null, 0, kindBox.height + 4)
                        root.menu.open(p.x, p.y, [{ heading: "Random makes" }].concat([{ id: "", label: "Any kind" }].concat(root.kinds).map(k => ({ label: k.label, checked: k.id === root.kind, run: () => root.setKind(k.id) }))))
                    }
                }
            }
        }
        Row { // change the one there is
            anchors.left: roll.right; anchors.leftMargin: 10; y: 8; height: 44
            component Act: Item {
                id: b
                property string text: ""
                property string icon: ""
                property string tip: ""
                signal clicked
                width: row.width + 24; height: 44
                readonly property color ink: bm.pressed ? Qt.darker(Theme.accent, 1.15) : bm.containsMouse ? Theme.accent : Theme.text
                Row {
                    id: row; anchors.centerIn: parent; spacing: 8
                    Icon { anchors.verticalCenter: parent.verticalCenter; name: b.icon; size: 18; color: b.ink }
                    Text { visible: b.text !== ""; anchors.verticalCenter: parent.verticalCenter; text: b.text; color: b.ink; font.pixelSize: 13; font.weight: Font.Medium }
                }
                Tip { text: b.tip; shown: bm.containsMouse }
                MouseArea { id: bm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: b.clicked() }
            }
            component Split: Item { width: 13; height: 44; Rectangle { anchors.centerIn: parent; width: 1; height: 22; color: Theme.ringOff } }
            Act { objectName: "variation"; icon: "shuffle"; text: "Variation"; tip: "The same track, played a little differently (N)"; onClicked: root.engine.run("phase.actions.variation()") }
            Act { objectName: "random-knobs"; icon: "gauge"; text: "Random knobs"; tip: "New knob positions, same modules and cables (K)"; onClicked: root.engine.run("phase.actions.randomKnobs()") }
            Split {}
            Act { objectName: "undo"; icon: "undo"; tip: "Undo (Ctrl+Z)"; onClicked: root.engine.run("phase.actions.undo()") }
            Act { objectName: "redo"; icon: "redo"; tip: "Redo (Ctrl+Shift+Z)"; onClicked: root.engine.run("phase.actions.redo()") }
            Split {}
            Act { objectName: "clear"; icon: "trash"; text: root.tight ? "" : "Clear"; tip: "Clear: empty this rack"; onClicked: root.engine.run("phase.actions.clearRack()") }
        }
        Rectangle { // what a click on a part does: the knob slides over the choice
            id: mode
            anchors.right: parent.right; anchors.rightMargin: 8; y: 13; width: 3 * 68 + 6; height: 34; radius: 17; color: Theme.screen
            readonly property var modes: [{ m: "replace", l: "Replace", t: "A click on a part rolls that part again" }, { m: "add", l: "Add", t: "A click on a part adds another one" }, { m: "solo", l: "Solo", t: "A click on a part keeps only that part" }]
            Rectangle { x: 3 + 68 * mode.modes.findIndex(o => o.m === root.partMode); y: 3; width: 68; height: 28; radius: 14; color: Theme.selected; Behavior on x { NumberAnimation { duration: 140; easing.type: Easing.OutQuad } } }
            Row {
                x: 3; height: parent.height
                Repeater {
                    model: mode.modes
                    Item {
                        required property var modelData
                        objectName: "mode-" + modelData.m
                        width: 68; height: 34
                        Text { anchors.centerIn: parent; text: modelData.l; color: root.partMode === modelData.m || mdm.containsMouse ? Theme.text : Theme.dim; font.pixelSize: 12; font.weight: Font.Medium }
                        Tip { text: modelData.t; shown: mdm.containsMouse }
                        MouseArea { id: mdm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.partMode = modelData.m }
                    }
                }
            }
        }

        // ---- its parts ----
        Rectangle {
            x: 8; y: 60; width: parent.width - 16; height: 44; radius: 14; color: Theme.screen
            Row {
                id: parts
                x: 6; width: parent.width - 12; height: parent.height
            // `t`: a whole part (rollPart); `v`: one voice (rollVoice)
            readonly property var list: [
                { t: "drums", l: "Drums", c: "#f0564a", has: ["drums", "drumseq"] },
                { v: "kick", l: "Kick", c: "#f7a8a0", has: ["kick", "deepkick", "hardkick"] },
                { v: "snare", l: "Snare", c: "#a9a9b0", has: ["snare", "asnare"] },
                { v: "clap", l: "Clap", c: "#8fdbe8", has: ["clap", "aclap"] },
                { v: "hat", l: "Hat", c: "#eddc5a", has: ["hat", "metal"] },
                { v: "perc", l: "Perc", c: "#eba6ee", has: ["perc", "perc4", "fmdrum"] },
                { t: "bass", l: "Bass", c: "#f9b27c", has: ["bass", "acid"] },
                { t: "lead", l: "Lead", c: "#97dc8c", has: ["lead"] },
                { t: "pad", l: "Pad", c: "#8fe3c4", has: ["pad"] },
                { v: "atmos", l: "Atmos", c: "#b5a898", has: ["noise", "drone"] },
                { t: "sequencer", l: "Seq", c: "#9db8f5", has: ["sequencer"] }
            ]
            function roll(p, mode) { root.engine.act(p.t ? "rollPart" : "rollVoice", [p.t || p.v, mode]) }
                Repeater {
                    model: parts.list
                    Item {
                        id: part
                        required property var modelData
                        required property int index
                        objectName: "part-" + (modelData.t || modelData.v)
                        // the modules of this part in the shown rack: the line under the name lights up with every note and hit
                        readonly property var mine: { const o = {}; for (const m of root.engine.layout) if (modelData.has.indexOf(m.type) >= 0 && m.rack === root.engine.rackView) o[m.id] = true; return o }
                        readonly property bool present: { for (const id in mine) return true; return false }
                        property real glow: 0
                        NumberAnimation { id: fade; target: part; property: "glow"; from: 1; to: 0; duration: 240; easing.type: Easing.OutQuad }
                        Connections { target: root.engine; function onActivity(id, v) { if (part.mine[id] === true) fade.restart() } }
                        width: parts.width / parts.list.length; height: 44
                        Rectangle { visible: part.index > 0; y: 13; width: 1; height: 18; color: Theme.ringOff; opacity: 0.6 }
                        Rectangle { anchors.fill: parent; anchors.margins: 4; radius: 10; color: Theme.surface; opacity: pmx.pressed ? 1 : pmx.containsMouse ? 0.7 : 0; Behavior on opacity { NumberAnimation { duration: 90 } } }
                        Text { anchors.horizontalCenter: parent.horizontalCenter; y: 10; text: part.modelData.l; color: part.present ? Theme.text : Theme.faint; font.pixelSize: 13; font.weight: Font.Medium }
                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter; y: 31; height: 3; radius: 1.5
                            width: part.present ? 18 + (parent.width - 46) * part.glow : 4
                            color: part.present ? part.modelData.c : Theme.ringOff; opacity: part.present ? 0.6 + 0.4 * part.glow : 1
                        }
                        Tip { text: (root.partMode === "add" ? "Add another: " : root.partMode === "solo" ? "Only: " : part.present ? "A new take: " : "Roll in: ") + part.modelData.l; shown: pmx.containsMouse }
                        MouseArea {
                            id: pmx; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                            onClicked: (m) => {
                                const p = part.modelData
                                if (m.button === Qt.RightButton) {
                                    const at = mapToItem(null, m.x, m.y)
                                    root.menu.open(at.x, at.y, [{ heading: p.l }, { label: "Replace this part", run: () => parts.roll(p, "replace") }, { label: "Add another one", run: () => parts.roll(p, "add") }, { label: "Only this part", run: () => parts.roll(p, "solo") }])
                                } else parts.roll(p, root.partMode)
                            }
                        }
                    }
                }
            }
        }
    }
}
