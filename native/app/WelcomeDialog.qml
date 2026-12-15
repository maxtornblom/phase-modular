import QtQuick
import QtQuick.Controls

// Welcome: start something new, open a file, or pick a recent rack or a demo.
Item {
    id: root
    property var engine
    signal openFileRequested
    property var cards: ({ recent: [], demos: [] })
    property string tab: "demos"
    property bool atStartup: true
    visible: false
    anchors.fill: parent
    z: 70

    function open() {
        cards = engine.call("welcome.list", [])
        atStartup = engine.eval("phase.welcome.atStartup()") === true
        tab = cards.recent.length ? "recent" : "demos"
        visible = true
    }
    function close() { visible = false }
    function go(fn) { fn(); close() }

    Rectangle { anchors.fill: parent; color: "#cc000000"; MouseArea { anchors.fill: parent; onClicked: root.close(); onWheel: (w) => { w.accepted = true } } }   // scrolling in a dialog must not reach the rack behind it

    Rectangle {
        anchors.centerIn: parent
        width: Math.min(parent.width - 60, 860); height: Math.min(parent.height - 60, 640); radius: 12
        color: Theme.bg; border.width: 1; border.color: Theme.hover
        MouseArea { anchors.fill: parent }

        Rectangle { // what's new
            id: news
            width: 220; height: parent.height; radius: 12; color: Theme.panel
            Rectangle { x: parent.width - 12; width: 12; height: parent.height; color: parent.color }
            Column {
                x: 20; y: 24; width: parent.width - 40; spacing: 10
                Text { text: "WHAT'S NEW"; color: "#ff5a1f"; font.pixelSize: 11; font.weight: Font.DemiBold; font.letterSpacing: 1 }
                Text { width: parent.width; wrapMode: Text.WordWrap; color: Theme.text2; font.pixelSize: 13; text: "A native interface: it draws on the GPU and stays smooth while it plays. Mixer with variations, Arrange lanes with variation clips and glides, export to WAV, stems and MIDI." }
                Text { width: parent.width; wrapMode: Text.WordWrap; color: Theme.faint; font.pixelSize: 12; text: "Tip: pick a style, press Random, then use the part buttons to change one part at a time." }
            }
        }

        Item {
            x: news.width + 24; y: 20; width: parent.width - news.width - 48; height: parent.height - 40
            Row {
                id: head
                width: parent.width; height: 32
                Rectangle { width: 70; height: 26; radius: 5; color: "#ff5a1f"; Text { anchors.centerIn: parent; text: "PHASE"; color: "white"; font.weight: Font.Bold; font.pixelSize: 13; font.letterSpacing: 1 } }
                Item { width: parent.width - 70 - 24; height: 1 }
                Text { text: "×"; color: Theme.dim; font.pixelSize: 24; MouseArea { anchors.fill: parent; onClicked: root.close(); onWheel: (w) => { w.accepted = true } } }   // scrolling in a dialog must not reach the rack behind it
            }
            Row {
                id: actions
                y: 48; spacing: 10; width: parent.width
                Repeater {
                    model: [{ t: "New project", s: "An empty rack", primary: true }, { t: "Random track", s: "A whole track in one style" }, { t: "Open file", s: "Project or rack" }]
                    Rectangle {
                        required property var modelData
                        required property int index
                        width: (actions.width - 20) / 3; height: 60; radius: 10
                        color: modelData.primary ? "#ff5a1f" : am.containsMouse ? Theme.hover : Theme.surface
                        Column {
                            x: 14; anchors.verticalCenter: parent.verticalCenter
                            Text { text: modelData.t; color: modelData.primary ? "white" : Theme.text; font.pixelSize: 14; font.weight: Font.DemiBold }
                            Text { text: modelData.s; color: modelData.primary ? "#ffe3d6" : Theme.dim; font.pixelSize: 11 }
                        }
                        MouseArea {
                            id: am; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (index === 0) root.go(() => engine.newPatch())
                                else if (index === 1) root.go(() => engine.act("randomizeAll", []))
                                else { root.close(); root.openFileRequested() }
                            }
                        }
                    }
                }
            }
            Row {
                id: tabs
                y: 124; spacing: 4
                Repeater {
                    model: [{ id: "recent", l: "Recent" }, { id: "demos", l: "Demos" }]
                    Rectangle {
                        required property var modelData
                        width: tl.implicitWidth + 24; height: 28; radius: 6
                        color: root.tab === modelData.id ? Theme.selected : "transparent"
                        Text { id: tl; anchors.centerIn: parent; text: modelData.l; color: root.tab === modelData.id ? Theme.text : Theme.dim; font.pixelSize: 13 }
                        MouseArea { anchors.fill: parent; onClicked: root.tab = modelData.id }
                    }
                }
            }
            Flickable {
                y: 160; width: parent.width; height: parent.height - 160 - 50
                contentHeight: grid.height; clip: true
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                Text { visible: root.cards[root.tab].length === 0; width: parent.width; wrapMode: Text.WordWrap; color: Theme.faint; font.pixelSize: 12; text: "Nothing saved yet. Store a rack from the side bar (My presets) and it shows up here." }
                Flow {
                    id: grid
                    width: parent.width - 12; spacing: 10
                    Repeater {
                        model: root.cards[root.tab]
                        Rectangle {
                            required property var modelData
                            required property int index
                            width: (grid.width - 20) / 3; height: 130; radius: 10
                            color: cm.containsMouse ? Theme.selected : Theme.surface
                            Item { // the rack drawn as boxes
                                id: thumb
                                x: 10; y: 10; width: parent.width - 20; height: 66
                                readonly property real k: Math.min(width / Math.max(1, modelData.thumb.w), height / Math.max(1, modelData.thumb.h))
                                Repeater {
                                    model: modelData.thumb.boxes
                                    Rectangle {
                                        required property var modelData
                                        x: (thumb.width - thumb.parent.modelData.thumb.w * thumb.k) / 2 + modelData.x * thumb.k
                                        y: (thumb.height - thumb.parent.modelData.thumb.h * thumb.k) / 2 + modelData.y * thumb.k
                                        width: Math.max(2, modelData.w * thumb.k); height: Math.max(2, modelData.h * thumb.k)
                                        radius: 2; color: Theme.hover; border.width: 1; border.color: Qt.darker(modelData.color, 1.5)
                                        Rectangle { width: parent.width; height: 2; color: modelData.color }
                                    }
                                }
                            }
                            Text { x: 12; y: 84; width: parent.width - 24; text: modelData.name; color: Theme.text; font.pixelSize: 13; font.weight: Font.DemiBold; elide: Text.ElideRight }
                            Text { x: 12; y: 104; width: parent.width - 24; text: modelData.sub; color: Theme.dim; font.pixelSize: 10; elide: Text.ElideRight }
                            MouseArea { id: cm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.go(() => engine.act("welcome.load", [root.tab, index])) }
                        }
                    }
                }
            }
            Row {
                anchors.bottom: parent.bottom; width: parent.width; height: 36
                Item {
                    width: parent.width - 100; height: 36
                    Rectangle { id: box; y: 9; width: 18; height: 18; radius: 4; color: root.atStartup ? "#ff5a1f" : Theme.hover; Text { anchors.centerIn: parent; text: root.atStartup ? "✓" : ""; color: "white"; font.pixelSize: 12 } }
                    Text { x: 28; anchors.verticalCenter: parent.verticalCenter; text: "Show at startup"; color: Theme.text2; font.pixelSize: 12 }
                    MouseArea { anchors.fill: parent; onClicked: { root.atStartup = !root.atStartup; engine.call("welcome.setAtStartup", [root.atStartup]) } }
                }
                Btn { text: "Continue"; accent: true; onClicked: root.close() }
            }
        }
    }
    Keys.onEscapePressed: root.close()
}
