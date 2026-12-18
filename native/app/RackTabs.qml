import QtQuick

// Rack tabs above the rack: Rack 1, extra racks, "+", and the Master chain. Each tab has an on/off dot and a solo button.
Row {
    id: root
    property var engine
    spacing: 6

    signal menuRequested(var items, real sx, real sy)

    Repeater {
        model: root.engine ? root.engine.racks : []
        Rectangle {
            id: tab
            required property var modelData
            readonly property bool current: root.engine.rackView === modelData.id
            width: row.width + 18; height: 30; radius: 9
            color: hT.hovered && !current ? Theme.hover : Theme.surface
            HoverHandler { id: hT; cursorShape: Qt.PointingHandCursor }
            border.width: current ? 1.5 : 1
            border.color: current ? "#ff5a1f" : hT.hovered ? Theme.border : Theme.pressed
            opacity: modelData.off ? 0.6 : 1

            Row {
                id: row
                x: 12; anchors.verticalCenter: parent.verticalCenter; spacing: 7
                Text { anchors.verticalCenter: parent.verticalCenter; text: tab.modelData.name; color: tab.current ? Theme.text : Theme.dim; font.pixelSize: 12; font.weight: Font.DemiBold; font.strikeout: tab.modelData.off }
                Rectangle { // on/off dot
                    anchors.verticalCenter: parent.verticalCenter
                    width: 14; height: 14; radius: 7
                    color: tab.modelData.off ? (hOff.hovered ? Theme.hover : "transparent") : (hOff.hovered ? Qt.lighter("#ff5a1f", 1.2) : "#ff5a1f")
                    HoverHandler { id: hOff }
                    border.width: 1.5; border.color: tab.modelData.off ? Theme.faint : "#ff5a1f"
                    MouseArea { anchors.fill: parent; onClicked: root.engine.act("toggleTrackOff", ["rack:" + tab.modelData.id]) }
                }
                Rectangle { // solo
                    anchors.verticalCenter: parent.verticalCenter
                    width: 20; height: 20; radius: 5
                    color: tab.modelData.solo ? "#ff5a1f" : hSo.hovered ? Theme.pressed : Theme.hover
                    HoverHandler { id: hSo }
                    Text { anchors.centerIn: parent; text: "S"; color: tab.modelData.solo ? "white" : Theme.dim; font.pixelSize: 10; font.weight: Font.Bold }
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
        width: 30; height: 30; radius: 9; color: hPlus.hovered ? Theme.hover : "transparent"
        HoverHandler { id: hPlus; cursorShape: Qt.PointingHandCursor }
        border.width: 1; border.color: hPlus.hovered ? Theme.border : Theme.pressed
        Text { anchors.centerIn: parent; text: "+"; color: Theme.dim; font.pixelSize: 16 }
        MouseArea { anchors.fill: parent; onClicked: root.engine.act("addRack", []) }
    }

    Rectangle { // the master chain
        readonly property bool current: root.engine && root.engine.rackView === "master"
        width: masterLabel.width + 24; height: 30; radius: 9; color: hM.hovered ? Theme.hover : Theme.surface
        HoverHandler { id: hM; cursorShape: Qt.PointingHandCursor }
        border.width: current ? 1.5 : 1; border.color: current ? "#ff5a1f" : Theme.pressed
        Text { id: masterLabel; anchors.centerIn: parent; text: "Master"; color: parent.current ? Theme.text : Theme.dim; font.pixelSize: 12; font.weight: Font.DemiBold }
        MouseArea { anchors.fill: parent; onClicked: root.engine.act("openMasterChain", []) }
    }
    Rectangle { // remove the master chain again
        visible: root.engine && root.engine.rackView === "master" && root.engine.hasChain
        width: rmLabel.width + 20; height: 30; radius: 9; color: Theme.surface; border.width: 1; border.color: Theme.pressed
        Text { id: rmLabel; anchors.centerIn: parent; text: "Remove chain"; color: "#ff6b6b"; font.pixelSize: 12 }
        MouseArea { anchors.fill: parent; onClicked: root.engine.act("closeMasterChain", []) }
    }
}
