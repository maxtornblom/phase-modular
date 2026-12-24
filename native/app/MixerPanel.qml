import QtQuick

// The Mixer: one strip per part, a "+" column to add a part, and the Master strip on the right.
Rectangle {
    id: root
    property var engine
    color: Theme.bg
    signal menuRequested(var items, real sx, real sy)
    signal goToSource(string id)
    signal chainRequested

    readonly property var tracks: engine && engine.mixer.tracks ? engine.mixer.tracks : []
    readonly property var master: engine ? engine.master : ({})

    Flickable {
        anchors { fill: parent; leftMargin: 10; topMargin: 6; bottomMargin: 10; rightMargin: 148 }
        contentWidth: row.width
        contentHeight: height
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        Row {
            id: row
            height: parent.height
            spacing: 8

            Repeater {
                model: root.tracks
                MixerStrip {
                    required property var modelData
                    required property int index
                    height: row.height
                    engine: root.engine; track: modelData; number: index + 1
                    onMenuRequested: (items, sx, sy) => root.menuRequested(items, sx, sy)
                    onGoToSource: (id) => root.goToSource(id)
                }
            }

            Rectangle { // add a part
                width: 96; height: row.height; radius: 16; color: hAdd.hovered ? Theme.panel : "transparent"
                border.width: 1.5; border.color: Theme.line
                HoverHandler { id: hAdd; cursorShape: Qt.PointingHandCursor }
                Column {
                    anchors.centerIn: parent; spacing: 10
                    Rectangle { anchors.horizontalCenter: parent.horizontalCenter; width: 38; height: 38; radius: 19; color: hAdd.hovered ? Theme.accent : Theme.surface; Icon { anchors.centerIn: parent; name: "plus"; size: 18; color: hAdd.hovered ? "white" : Theme.text } }
                    Text { anchors.horizontalCenter: parent.horizontalCenter; text: "Add a part"; color: hAdd.hovered ? Theme.text : Theme.dim; font.pixelSize: 12; font.weight: Font.Medium }
                }
                MouseArea {
                    anchors.fill: parent
                    onClicked: (m) => { const g = mapToItem(null, m.x, m.y); root.menuRequested([{ heading: "Add a part" }, { label: "Drum Machine", run: () => root.engine.act("rollPart", ["drums", "add"]) }, { label: "Bass", run: () => root.engine.act("rollPart", ["bass", "add"]) }, { label: "Lead Synth", run: () => root.engine.act("rollPart", ["lead", "add"]) }, { label: "Pad", run: () => root.engine.act("rollPart", ["pad", "add"]) }], g.x, g.y) }
                }
            }

        }
    }
    Rectangle { // the master strip, pinned to the right
        id: ms
        anchors { right: parent.right; rightMargin: 10; top: parent.top; topMargin: 6; bottom: parent.bottom; bottomMargin: 10 }
        width: 128; radius: 16; color: Theme.panel
        property real volume: root.master.volume !== undefined ? Number(root.master.volume) : 0.8
        property real kick: 0
        property real kickR: 0
        property real hold: 0
        property real holdAt: 0
        function dbText(g) { return g <= 0.0001 ? "-inf" : (20 * Math.log(g) / Math.LN10).toFixed(1) }
        FrameAnimation {
            running: root.visible
            onTriggered: {
                const p = root.engine.peak, now = Date.now()
                ms.kick = Math.max(ms.kick * 0.92, root.engine.levelL)
                ms.kickR = Math.max(ms.kickR * 0.92, root.engine.levelR)
                if (p >= ms.hold || now - ms.holdAt > 1500) { ms.hold = p; ms.holdAt = now }
            }
        }
        Text { x: 14; y: 12; text: "Master"; color: Theme.text; font.pixelSize: 15; font.weight: Font.DemiBold }
        Rectangle { x: 14; y: 35; height: 3; radius: 1.5; width: 18 + (ms.width - 46) * Math.min(1, ms.kick); color: Theme.accent }
        Rectangle {
            x: 8; y: 58; width: parent.width - 16; height: parent.height - y - 58; radius: 12; color: Theme.screen
            Text { y: 8; width: parent.width; horizontalAlignment: Text.AlignHCenter; text: ms.dbText(ms.volume) + (ms.volume > 0.0001 ? " dB" : ""); color: Theme.text; font.pixelSize: 13; font.weight: Font.Medium; font.features: ({ "tnum": 1 }) }
            Text { // the highest peak of the last moment
                y: 28; width: parent.width; horizontalAlignment: Text.AlignHCenter; text: "Peak " + ms.dbText(ms.hold); color: ms.hold >= 0.99 ? "#FF3B30" : Theme.dim; font.pixelSize: 11; font.features: ({ "tnum": 1 })
            }
            Fader {
                anchors.horizontalCenter: parent.horizontalCenter; anchors.horizontalCenterOffset: -2; y: 62; width: 78; height: Math.max(20, parent.height - y - 12)
                value: ms.volume; meterLevel: ms.kick; meterLevelR: ms.kickR
                onMoved: (g) => root.engine.act("setMaster", [{ volume: g }])
            }
        }
        Rectangle {
            x: 8; y: parent.height - 48; width: parent.width - 16; height: 38; radius: 19; color: hCh.hovered ? Theme.hover : Theme.surface
            HoverHandler { id: hCh; cursorShape: Qt.PointingHandCursor }
            Text { anchors.centerIn: parent; text: "Effects"; color: Theme.text; font.pixelSize: 13; font.weight: Font.Medium }
            Tip { text: "The master chain, patched like any other rack"; shown: hCh.hovered }
            MouseArea { anchors.fill: parent; onClicked: root.chainRequested() }
        }
    }
}
