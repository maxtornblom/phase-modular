import QtQuick

// The strip of folder tabs above the rack: Rack 1, extra racks, "+", and the Master chain at the right end. The tab in
// front has the colour of the canvas under it. Each rack has an on/off and a solo button.
Rectangle {
    id: root
    property var engine
    signal menuRequested(var items, real sx, real sy)
    height: 34
    color: Theme.group
    topLeftRadius: 7; topRightRadius: 7

    component Tab: Rectangle {
        property bool current: false
        property bool hovered: false
        y: 5; height: 29; topLeftRadius: 6; topRightRadius: 6
        color: current ? Theme.panel : hovered ? Theme.hover : "transparent"
    }

    Row {
        id: tabs
        x: 6; spacing: 2
        Repeater {
            model: root.engine ? root.engine.racks : []
            Tab {
                id: tab
                required property var modelData
                current: root.engine.rackView === modelData.id
                hovered: hT.hovered
                width: row.width + 20
                HoverHandler { id: hT; cursorShape: Qt.PointingHandCursor }
                // the rack's notes and hits kick the meter up, it falls back by itself
                readonly property var mine: { const ids = {}; for (const m of root.engine.layout) if ((m.rack || "main") === modelData.id) ids[m.id] = true; return ids }
                property real kick: 0
                Connections { target: root.engine; enabled: Prefs.showMeters; function onActivity(id, v) { if (tab.mine[id] && !tab.modelData.off) tab.kick = Math.max(tab.kick, Math.min(1, 0.3 + Math.abs(v) * 0.4)) } }
                FrameAnimation { running: tab.kick > 0; onTriggered: tab.kick = tab.kick < 0.02 ? 0 : tab.kick * 0.9 }
                Rectangle { x: 12; y: 24; width: 52; height: 2; radius: 1; color: Theme.line; Rectangle { width: parent.width * tab.kick; height: 2; radius: 1; color: "#3fc25a" } }

                Row {
                    id: row
                    x: 12; anchors.verticalCenter: parent.verticalCenter; spacing: 5
                    Text { anchors.verticalCenter: parent.verticalCenter; rightPadding: 5; text: tab.modelData.name; color: tab.modelData.off ? Theme.faint : tab.current ? Theme.text : Theme.dim; font.pixelSize: 12; font.weight: Font.DemiBold }
                    Rectangle { // on / off
                        anchors.verticalCenter: parent.verticalCenter
                        width: 20; height: 19; radius: 4
                        color: tab.modelData.off ? (hOff.hovered ? Theme.pressed : Theme.surface) : hOff.hovered ? Qt.lighter(Theme.accent, 1.12) : Theme.accent
                        HoverHandler { id: hOff }
                        Icon { anchors.centerIn: parent; name: "power"; size: 13; color: tab.modelData.off ? Theme.dim : "#1b1b1e" }
                        MouseArea { anchors.fill: parent; onClicked: root.engine.act("toggleTrackOff", ["rack:" + tab.modelData.id]) }
                    }
                    Rectangle { // solo
                        anchors.verticalCenter: parent.verticalCenter
                        width: 20; height: 19; radius: 4
                        color: tab.modelData.solo ? Theme.accent : hSo.hovered ? Theme.pressed : Theme.surface
                        HoverHandler { id: hSo }
                        Text { anchors.centerIn: parent; text: "S"; color: tab.modelData.solo ? "white" : Theme.text; font.pixelSize: 10; font.weight: Font.DemiBold }
                        MouseArea { anchors.fill: parent; onClicked: (m) => root.engine.act("toggleTrackSolo", ["rack:" + tab.modelData.id, (m.modifiers & (Qt.ControlModifier | Qt.MetaModifier)) !== 0]) }
                    }
                }
                MouseArea {
                    anchors.fill: parent; z: -1
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    onClicked: (m) => {
                        if (m.button === Qt.RightButton) {
                            const g = mapToItem(null, m.x, m.y)
                            const id = tab.modelData.id
                            const items = [{ heading: tab.modelData.name }, { label: "Duplicate rack", run: () => root.engine.act("duplicateRack", [id]) }]
                            if (id !== "main") items.push({ label: "Delete rack", danger: true, run: () => root.engine.act("removeRack", [id]) })
                            root.menuRequested(items, g.x, g.y)
                        } else root.engine.act("showRack", [tab.modelData.id])
                    }
                }
            }
        }
        Rectangle { // add a rack
            y: 6; width: 26; height: 24; radius: 5; color: hPlus.containsMouse ? Theme.hover : "transparent"
            Icon { anchors.centerIn: parent; name: "plus"; size: 15; color: Theme.dim }
            Tip { text: "Another rack"; shown: hPlus.containsMouse }
            MouseArea { id: hPlus; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.engine.act("addRack", []) }
        }
    }

    Row {
        anchors.right: parent.right; anchors.rightMargin: 6; spacing: 2
        Rectangle { // remove the master chain again
            visible: root.engine && root.engine.rackView === "master" && root.engine.hasChain
            y: 6; width: rmLabel.width + 20; height: 23; radius: 5; color: hR.containsMouse ? Theme.hover : "transparent"
            Text { id: rmLabel; anchors.centerIn: parent; text: "Remove chain"; color: "#e5484d"; font.pixelSize: 12; font.weight: Font.Medium }
            MouseArea { id: hR; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.engine.act("closeMasterChain", []) }
        }
        Tab { // the master chain
            current: root.engine && root.engine.rackView === "master"
            hovered: hM.containsMouse
            width: masterLabel.width + 28
            Text { id: masterLabel; anchors.centerIn: parent; text: "Master"; color: parent.current ? Theme.text : Theme.dim; font.pixelSize: 12; font.weight: Font.DemiBold }
            MouseArea { id: hM; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.engine.act("openMasterChain", []) }
        }
    }
}
