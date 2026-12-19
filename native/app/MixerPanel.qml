import QtQuick

// The Mixer: one strip per part, a dashed "+" column to add a part, and the Master strip on the right.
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
        anchors { fill: parent; margins: 10; rightMargin: 170 }
        contentWidth: row.width
        contentHeight: height
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        Row {
            id: row
            height: parent.height
            spacing: 2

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
                width: 90; height: row.height; radius: 8; color: hAdd.hovered ? Theme.surface2 : "transparent"
                border.width: 1; border.color: hAdd.hovered ? Theme.border : Theme.pressed
                HoverHandler { id: hAdd; cursorShape: Qt.PointingHandCursor }
                Text { anchors.centerIn: parent; text: "+"; color: hAdd.hovered ? Theme.text : Theme.dim; font.pixelSize: 28 }
                MouseArea {
                    anchors.fill: parent
                    onClicked: (m) => { const g = mapToItem(null, m.x, m.y); root.menuRequested([{ heading: "Add a part" }, { label: "Drum Machine", run: () => root.engine.act("rollPart", ["drums", "add"]) }, { label: "Bass", run: () => root.engine.act("rollPart", ["bass", "add"]) }, { label: "Lead Synth", run: () => root.engine.act("rollPart", ["lead", "add"]) }, { label: "Pad", run: () => root.engine.act("rollPart", ["pad", "add"]) }], g.x, g.y) }
                }
            }

        }
    }
    Rectangle { // the master strip, pinned to the right
        id: ms
    anchors { right: parent.right; rightMargin: 10; top: parent.top; topMargin: 10; bottom: parent.bottom; bottomMargin: 10 }
        width: 150; radius: 8; color: "transparent"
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
        Column {
            anchors { fill: parent; margins: 12 }
            spacing: 8
            Text { text: "Master"; width: parent.width; horizontalAlignment: Text.AlignHCenter; color: Theme.text; font.pixelSize: 17; font.weight: Font.Bold; height: 36; verticalAlignment: Text.AlignVCenter }
            Row {
                width: parent.width; height: parent.height - 36 - 42 - 16; spacing: 8
                Item { width: 4; height: 1 }
                Column {
                    width: 70; height: parent.height; spacing: 6
                    Rectangle { width: parent.width; height: 26; radius: 5; color: Theme.surface2; Text { anchors.centerIn: parent; text: ms.dbText(ms.volume); color: Theme.text; font.pixelSize: 12 } }
                    Rectangle { width: parent.width; height: 22; radius: 5; color: Theme.surface; border.width: 1; border.color: ms.hold >= 0.99 ? "#ff4d4d" : "transparent"
                        Text { anchors.centerIn: parent; text: ms.dbText(ms.hold); color: ms.hold >= 0.99 ? "#ff4d4d" : Theme.dim; font.pixelSize: 11 } }
                    Fader {
                        width: parent.width; height: parent.height - 60
                        value: ms.volume; meterLevel: ms.kick; meterLevelR: ms.kickR
                        onMoved: (g) => root.engine.act("setMaster", [{ volume: g }])
                    }
                }
            }
            Rectangle {
                width: parent.width; height: 34; radius: 8; color: hCh.hovered ? Theme.hover : Theme.surface2
                HoverHandler { id: hCh; cursorShape: Qt.PointingHandCursor }
                Text { anchors.centerIn: parent; text: "Chain"; color: Theme.text; font.pixelSize: 13 }
                MouseArea { anchors.fill: parent; onClicked: root.chainRequested() }
            }
        }
    }
}
