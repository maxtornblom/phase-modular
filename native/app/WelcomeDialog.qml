import QtQuick
import QtQuick.Controls

// Welcome: start something new, open a file, or pick a recent rack or a demo.
Sheet {
    id: root
    property var engine
    signal openFileRequested
    property var cards: ({ recent: [], demos: [] })
    property string tab: "demos"
    property bool atStartup: true
    z: 70
    sheetWidth: 980; pageHeight: 610
    head: Logo { anchors.verticalCenter: parent.verticalCenter; size: 20 }
    extras: Tick { text: "Show at startup"; on: root.atStartup; onToggled: (v) => { root.atStartup = v; engine.call("welcome.setAtStartup", [v]) } }
    actions: Btn { text: "Continue"; onClicked: root.close() }

    function open() {
        cards = engine.call("welcome.list", [])
        atStartup = engine.eval("phase.welcome.atStartup()") === true
        tab = cards.recent.length ? "recent" : "demos"
        visible = true
    }
    function go(fn) { fn(); close() }

        Rectangle { // what's new
            id: news
            x: 16; y: 16; width: 210; height: parent.height - 32; radius: 7; color: Theme.panel
            Column {
                x: 16; y: 16; width: parent.width - 32; spacing: 10
                Text { text: "What's new"; color: Theme.text; font.pixelSize: 16; font.weight: Font.DemiBold }
                Text { width: parent.width; wrapMode: Text.WordWrap; color: Theme.text2; font.pixelSize: 13; text: "A hundred modules. New ones shape gates and envelopes, talk, stutter, freeze and loop: look for Gargle, Stairwell, Frost, Big Air and Round Tape in the left column." }
                Text { width: parent.width; wrapMode: Text.WordWrap; color: Theme.faint; font.pixelSize: 12; text: "Click beside the search field and Space plays again. Noise and drones now wait for Play.\n\nTip: pick a style, press Random, then use the part buttons to change one part at a time." }
            }
        }

        Item {
            x: news.width + 32; y: 16; width: parent.width - news.width - 48; height: parent.height - 32
            Row {
                id: starts
                 spacing: 10; width: parent.width
                Repeater {
                    model: [{ t: "New project", s: "An empty rack", primary: true }, { t: "Random track", s: "A whole track in one style" }, { t: "Open file", s: "Project or rack" }]
                    Rectangle {
                        required property var modelData
                        required property int index
                        width: (starts.width - 20) / 3; height: 60; radius: 7
                        color: modelData.primary ? "#ff5a1f" : am.containsMouse ? Theme.hover : Theme.panel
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
                y: 76; spacing: 4
                Repeater {
                    model: [{ id: "recent", l: "Recent" }, { id: "demos", l: "Demos" }]
                    Rectangle {
                        required property var modelData
                        width: tl.implicitWidth + 24; height: 28; radius: 5
                        color: root.tab === modelData.id ? Theme.selected : "transparent"
                        Text { id: tl; anchors.centerIn: parent; text: modelData.l; color: root.tab === modelData.id ? Theme.text : Theme.dim; font.pixelSize: 13 }
                        MouseArea { anchors.fill: parent; onClicked: root.tab = modelData.id }
                    }
                }
            }
            Flickable {
                y: 114; width: parent.width; height: parent.height - 114
                contentHeight: grid.height; clip: true
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                Text { visible: root.cards[root.tab].length === 0; width: parent.width; wrapMode: Text.WordWrap; color: Theme.faint; font.pixelSize: 12; text: "Nothing saved yet. Store a project from the left column (Projects) and it shows up here." }
                Flow {
                    id: grid
                    width: parent.width - 12; spacing: 10
                    Repeater {
                        model: root.cards[root.tab]
                        Rectangle {
                            required property var modelData
                            required property int index
                            width: (grid.width - 20) / 3; height: 142; radius: 7
                            color: cm.containsMouse ? Theme.hover : Theme.panel
                            RackThumb { x: 1; y: 1; width: parent.width - 2; height: 92; rack: modelData.thumb }
                            Text { x: 12; y: 98; width: parent.width - 24; text: modelData.name; color: Theme.text; font.pixelSize: 13; font.weight: Font.DemiBold; elide: Text.ElideRight }
                            Text { x: 12; y: 117; width: parent.width - 24; text: modelData.sub; color: Theme.dim; font.pixelSize: 10; elide: Text.ElideRight }
                            MouseArea { id: cm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.go(() => engine.act("welcome.load", [root.tab, index])) }
                        }
                    }
                }
            }
        }
}
