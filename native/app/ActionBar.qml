import QtQuick

// Above the panels: the style tabs, and the card the chosen tab opens into with the random buttons and the parts.
Item {
    id: root
    property var engine
    property var menu
    property string partMode: "replace"
    signal stylesRequested

    readonly property var g: engine.globals
    readonly property var styles: engine.hasLogic && Prefs.stylesRev >= 0 ? engine.eval("phase.genres()") : []
    readonly property string genreLabel: { for (const s of styles) if (s.id === g.genre) return s.label; return g.genre || "" }
    height: 30 + card.height
    readonly property bool tight: width < 990   // a small window: the last buttons keep only their icon

    component ActBtn: Rectangle {
        id: b
        property string text: ""
        property string icon: ""
        property string tip: ""
        signal clicked
        width: Math.max(32, row.implicitWidth + (text === "" ? 14 : 36)); height: 28; radius: 5
        color: bm.pressed ? Theme.pressed : bm.containsMouse ? Theme.hover : Theme.surface
        Row {
            id: row; anchors.centerIn: parent; spacing: 7
            Icon { anchors.verticalCenter: parent.verticalCenter; name: b.icon; size: 16; color: Theme.text }
            Text { visible: b.text !== ""; anchors.verticalCenter: parent.verticalCenter; text: b.text; color: Theme.text; font.pixelSize: 12; font.weight: Font.DemiBold }
        }
        Tip { text: b.tip; shown: bm.containsMouse }
        MouseArea { id: bm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: b.clicked() }
    }

    // ---- style tabs ----
    Flickable {
        id: tabsFlick
        width: parent.width - 36; height: 30
        contentWidth: tabs.width; clip: true; boundsBehavior: Flickable.StopAtBounds
        interactive: contentWidth > width
        Row {
            id: tabs
            Repeater {
                model: root.styles
                Rectangle {
                    id: tab
                    required property var modelData
                    readonly property bool on: modelData.id === root.g.genre
                    height: 30; width: tl.implicitWidth + 36; topLeftRadius: 7; topRightRadius: 7
                    color: on ? Theme.panel : "transparent"
                    onOnChanged: if (on) Qt.callLater(tabsFlick.reveal)
                    Row {
                        anchors.centerIn: parent; spacing: 7
                        Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 7; height: 7; radius: 1.5; color: tab.modelData.color }
                        Text { id: tl; anchors.verticalCenter: parent.verticalCenter; text: tab.modelData.label; color: tab.on || tm.containsMouse ? Theme.text : Theme.dim; font.pixelSize: 12; font.weight: tab.on ? Font.DemiBold : Font.Medium }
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
        x: tabsFlick.width - width; width: 40; height: 30
        gradient: Gradient { orientation: Gradient.Horizontal; GradientStop { position: 0; color: Qt.alpha(Theme.bg, 0) } GradientStop { position: 1; color: Theme.bg } }
    }
    Rectangle {
        anchors.right: parent.right; y: 1; width: 28; height: 26; radius: 5
        color: sg.containsMouse ? Theme.hover : "transparent"
        Icon { anchors.centerIn: parent; name: "settings"; size: 15; color: Theme.dim }
        Tip { text: "Styles: hide, add or change"; shown: sg.containsMouse }
        MouseArea { id: sg; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.stylesRequested() }
    }

    Rectangle {
        id: card
        y: 30; width: parent.width; height: 80; radius: 7; color: Theme.panel

        // ---- actions ----
        Row {
            x: 10; y: 9; spacing: 8
            Rectangle {
                width: Math.max(200, rr.implicitWidth + 40); height: 28; radius: 5; color: rm.pressed ? Qt.darker(Theme.accent, 1.15) : rm.containsMouse ? Qt.lighter(Theme.accent, 1.1) : Theme.accent
                Row { id: rr; anchors.centerIn: parent; spacing: 7
                    Icon { anchors.verticalCenter: parent.verticalCenter; name: "dice"; size: 16; color: "white" }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: "Random " + root.genreLabel.toLowerCase(); color: "white"; font.pixelSize: 12; font.weight: Font.DemiBold }
                }
                Tip { text: "A new track in this style (R)"; shown: rm.containsMouse }
                MouseArea { id: rm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.engine.run("phase.actions.randomizeAll()") }
            }
            ActBtn { icon: "shuffle"; text: "Variation"; tip: "The same track, played a little differently (N)"; onClicked: root.engine.run("phase.actions.variation()") }
            ActBtn { icon: "gauge"; text: "Random knobs"; tip: "New knob positions, same modules and cables (K)"; onClicked: root.engine.run("phase.actions.randomKnobs()") }
            ActBtn { icon: "undo"; text: root.tight ? "" : "Undo"; tip: "Undo (Ctrl+Z)"; onClicked: root.engine.run("phase.actions.undo()") }
            ActBtn { icon: "redo"; tip: "Redo (Ctrl+Shift+Z)"; onClicked: root.engine.run("phase.actions.redo()") }
            ActBtn { icon: "trash"; text: root.tight ? "" : "Clear"; tip: "Clear: empty this rack"; onClicked: root.engine.run("phase.actions.clearRack()") }
        }
        Row {
            anchors.right: parent.right; anchors.rightMargin: 10; y: 9; spacing: 4
            Text { height: 28; verticalAlignment: Text.AlignVCenter; text: "Mode"; color: Theme.dim; font.pixelSize: 12; rightPadding: 6 }
            Repeater {
                model: [{ m: "replace", l: "Replace", t: "A part button rolls that part again" }, { m: "add", l: "Add", t: "A part button adds another one" }, { m: "solo", l: "Solo", t: "A part button keeps only that part" }]
                Rectangle {
                    required property var modelData
                    readonly property bool on: root.partMode === modelData.m
                    width: ml.implicitWidth + 30; height: 28; radius: 5
                    color: on ? Theme.selected : mdm.containsMouse ? Theme.hover : Theme.surface
                    Text { id: ml; anchors.centerIn: parent; text: modelData.l; color: Theme.text; font.pixelSize: 12; font.weight: Font.DemiBold }
                    Tip { text: modelData.t; shown: mdm.containsMouse }
                    MouseArea { id: mdm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.partMode = modelData.m }
                }
            }
        }

        // ---- parts ----
        Text { x: 10; y: 43; height: 28; verticalAlignment: Text.AlignVCenter; text: "Parts"; color: Theme.dim; font.pixelSize: 12 }
        Row {
            id: parts
            x: 56; y: 43; width: parent.width - x - 10; spacing: 6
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
                Rectangle {
                    id: part
                    required property var modelData
                    objectName: "part-" + (modelData.t || modelData.v)
                    readonly property bool present: { for (const m of root.engine.layout) if (modelData.has.indexOf(m.type) >= 0 && m.rack === root.engine.rackView) return true; return false }
                    width: (parts.width - parts.spacing * (parts.list.length - 1)) / parts.list.length; height: 28; radius: 5
                    color: pmx.pressed ? Theme.pressed : pmx.containsMouse ? Theme.hover : Theme.surface
                    Row {
                        anchors.centerIn: parent; spacing: 8
                        Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 7; height: 7; radius: 1.5; color: part.present ? part.modelData.c : "transparent"; border.width: part.present ? 0 : 1.2; border.color: part.modelData.c }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: part.modelData.l; color: part.present ? Theme.text : Theme.dim; font.pixelSize: 12; font.weight: Font.DemiBold }
                    }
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
