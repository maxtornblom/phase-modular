import QtQuick

// The strip of folder tabs above the rack: Rack 1, extra racks, "+", and the tools and the Master chain at the right end. The tab in
// front has the colour of the canvas under it. Each rack has an on/off and a solo button.
Rectangle {
    id: root
    property var engine
    property var rack
    signal menuRequested(var items, real sx, real sy)
    property bool closable: false  // there is another view beside the racks
    signal closeRequested
    property string renaming: ""   // the rack whose name is being typed
    height: 38
    color: Theme.group
    topLeftRadius: 12; topRightRadius: 12

    component Tab: Rectangle {
        property bool current: false
        property bool hovered: false
        y: 5; height: 33; topLeftRadius: 6; topRightRadius: 6
        color: current ? Theme.panel : hovered ? Theme.hover : "transparent"
    }

    Flickable { // the racks scroll sideways when there are many
        id: strip
        x: 6; width: Math.min(tabs.width, right.x - 14); height: parent.height
        contentWidth: tabs.width; clip: true; boundsBehavior: Flickable.StopAtBounds; interactive: contentWidth > width
        function reveal() { // the rack in front stays in sight, with a bit of its neighbour (or the + after the last)
            for (const t of tabs.children) if (t.current === true) contentX = Math.max(0, Math.min(contentWidth - width, Math.max(t.x + t.width + 34 - width, Math.min(contentX, t.x - 30))))
        }
        onWidthChanged: Qt.callLater(reveal)
        onContentWidthChanged: Qt.callLater(reveal)
        Connections { target: root.engine; function onStructureChanged() { Qt.callLater(strip.reveal) } }
        WheelHandler { acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad; onWheel: (e) => strip.contentX = Math.max(0, Math.min(strip.contentWidth - strip.width, strip.contentX - e.angleDelta.y - e.angleDelta.x)) }
    Row {
        id: tabs
        spacing: 2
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
                Rectangle { x: 12; y: 27; width: 52; height: 2; radius: 1; color: Theme.line; Rectangle { width: parent.width * tab.kick; height: 2; radius: 1; color: "#3fc25a" } }

                Row {
                    id: row
                    x: 12; anchors.verticalCenter: parent.verticalCenter; spacing: 5
                    Loader { // its name, being typed
                        active: root.renaming === tab.modelData.id
                        visible: active
                        anchors.verticalCenter: parent.verticalCenter
                        sourceComponent: TextInput {
                            objectName: "rack-name"
                            width: Math.max(70, contentWidth + 8); color: Theme.text; font.pixelSize: 12; font.weight: Font.DemiBold; selectByMouse: true; selectionColor: Theme.accent; maximumLength: 40
                            text: tab.modelData.name
                            property bool done: false
                            function finish(keep) { if (done) return; done = true; const id = tab.modelData.id, old = tab.modelData.name, name = text.trim(); root.renaming = ""; if (keep && name !== "" && name !== old) root.engine.act("renameRack", [id, name]) }
                            Component.onCompleted: { forceActiveFocus(); selectAll() }
                            onAccepted: finish(true)
                            Keys.onEscapePressed: finish(false)
                            onActiveFocusChanged: if (!activeFocus) finish(true)
                        }
                    }
                    Text { visible: root.renaming !== tab.modelData.id; anchors.verticalCenter: parent.verticalCenter; rightPadding: 5; text: tab.modelData.name; color: tab.modelData.off ? Theme.faint : tab.current ? Theme.text : Theme.dim; font.pixelSize: 12; font.weight: Font.DemiBold }
                    Rectangle { // on / off
                        anchors.verticalCenter: parent.verticalCenter
                        width: 20; height: 19; radius: 6
                        color: tab.modelData.off ? (hOff.hovered ? Theme.pressed : Theme.surface) : hOff.hovered ? Qt.lighter(Theme.accent, 1.12) : Theme.accent
                        HoverHandler { id: hOff }
                        Icon { anchors.centerIn: parent; name: "power"; size: 13; color: tab.modelData.off ? Theme.dim : "#1b1b1e" }
                        MouseArea { anchors.fill: parent; onClicked: root.engine.act("toggleTrackOff", ["rack:" + tab.modelData.id]) }
                    }
                    Rectangle { // solo
                        anchors.verticalCenter: parent.verticalCenter
                        width: 20; height: 19; radius: 6
                        color: tab.modelData.solo ? Theme.accent : hSo.hovered ? Theme.pressed : Theme.surface
                        HoverHandler { id: hSo }
                        Text { anchors.centerIn: parent; text: "S"; color: tab.modelData.solo ? "white" : Theme.text; font.pixelSize: 10; font.weight: Font.DemiBold }
                        MouseArea { anchors.fill: parent; onClicked: (m) => root.engine.act("toggleTrackSolo", ["rack:" + tab.modelData.id, (m.modifiers & (Qt.ControlModifier | Qt.MetaModifier)) !== 0]) }
                    }
                    Item { // its level, once there are more racks to balance: drag up and down, scroll, double-click for 0 dB
                        id: lv
                        objectName: "tab-level"
                        visible: root.engine.racks.length > 1
                        anchors.verticalCenter: parent.verticalCenter; width: 32; height: 19
                        readonly property string strip: "strip:rack:" + tab.modelData.id
                        property real gain: 1
                        function read() { const v = root.engine.valuesOf(strip).gain; gain = v === undefined ? 1 : Number(v) }
                        readonly property real db: gain <= 0.001 ? -60 : 20 * Math.log(gain) / Math.LN10
                        function put(d) { root.engine.setParam(strip, "gain", d <= -60 ? 0 : Math.round(Math.pow(10, Math.min(6, d) / 20) * 10000) / 10000) }
                        Component.onCompleted: read()
                        MixerLanes { // the song may turn it
                            id: auto
                            engine: root.engine
                            keys: ["level"]
                            place: (k) => [lv.strip, "gain"]
                            onTurned: (id, param, v) => lv.gain = v
                            onRested: lv.read()
                        }
                        MixerStrip.AutoDot { visible: auto.any; x: parent.width - 3; y: 1 }
                        Connections {
                            target: root.engine
                            function onStructureChanged() { lv.read() }
                            function onParamChanged(id, key, value) { if (id === lv.strip && key === "gain") lv.gain = Number(value) }
                        }
                        Text { anchors.centerIn: parent; text: lv.gain <= 0.001 ? "-inf" : lv.db.toFixed(1).replace("-0.0", "0.0"); color: lvm.containsMouse || lvm.pressed ? Theme.accent : Theme.dim; font.pixelSize: 11; font.weight: Font.Medium; font.features: ({ "tnum": 1 }) }
                        Tip { text: "Level of this rack in dB: drag up or down, Shift for fine, double-click for 0"; shown: lvm.containsMouse && !lvm.pressed }
                        MouseArea {
                            id: lvm
                            anchors.fill: parent; hoverEnabled: true; preventStealing: true; cursorShape: Qt.SizeVerCursor
                            property real lastY
                            property real at
                            property bool spent    // it was double-clicked: the rest of this press turns nothing
                            onPressedChanged: if (!pressed) auto.hold("level", false)
                            onPressed: (m) => { spent = false; auto.hold("level", true); lastY = m.y; at = lv.db }
                            onPositionChanged: (m) => { if (!pressed || spent || m.y === lastY) return; at = Math.max(-60, Math.min(6, at + (lastY - m.y) * (m.modifiers & Qt.ShiftModifier ? 0.05 : 0.25))); lastY = m.y; lv.put(at) }
                            onDoubleClicked: { spent = true; lv.put(0) }
                            onWheel: (w) => lv.put(Math.max(-60, lv.db + Math.sign(w.angleDelta.y || w.angleDelta.x) * (w.modifiers & Qt.ShiftModifier ? 0.1 : 1)))
                        }
                    }
                }
                MouseArea {
                    anchors.fill: parent; z: -1
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    objectName: "tab-area"
                    onDoubleClicked: (m) => { if (m.button === Qt.LeftButton) root.renaming = tab.modelData.id }
                    onClicked: (m) => {
                        if (m.button === Qt.RightButton) {
                            const g = mapToItem(null, m.x, m.y)
                            const id = tab.modelData.id
                            const items = [{ heading: tab.modelData.name }, { label: "Rename", hint: "double-click", run: () => root.renaming = id }, root.engine.racks.length > 1 ? { label: auto.any ? "Show the level's lane" : "Automate the level", run: () => auto.reveal("level") } : { sep: true }, { label: "Duplicate rack", run: () => root.engine.act("duplicateRack", [id]) }]
                            if (id !== "main") items.push({ label: "Delete rack", danger: true, run: () => root.engine.act("removeRack", [id]) })
                            root.menuRequested(items, g.x, g.y)
                        } else root.engine.act("showRack", [tab.modelData.id])
                    }
                }
            }
        }
        Rectangle { // add a rack
            y: 7; width: 26; height: 26; radius: 8; color: hPlus.containsMouse ? Theme.hover : "transparent"
            Icon { anchors.centerIn: parent; name: "plus"; size: 15; color: Theme.dim }
            Tip { text: "Another rack"; shown: hPlus.containsMouse }
            MouseArea { id: hPlus; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.engine.act("addRack", []) }
        }
    }
    }

    Row {
        id: right
        anchors.right: parent.right; anchors.rightMargin: 6; spacing: 2
        RackTools { y: 8; visible: !!root.rack; rack: root.rack; tight: root.width < 860 }
        Item { width: 13; height: 38; Rectangle { anchors.centerIn: parent; width: 1; height: 18; color: Theme.border } }
        Rectangle { // remove the master chain again
            visible: root.engine && root.engine.rackView === "master" && root.engine.hasChain
            y: 7; width: rmLabel.width + 20; height: 26; radius: 8; color: hR.containsMouse ? Theme.hover : "transparent"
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
        Item { // away with the racks, the other view gets the room
            objectName: "racks-close"
            visible: root.closable; width: 30; height: 38
            Icon { anchors.centerIn: parent; name: "x"; size: 13; color: xm.containsMouse ? Theme.accent : Theme.dim }
            Tip { text: "Close the racks (Ctrl+Shift+1)"; shown: xm.containsMouse }
            MouseArea { id: xm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.closeRequested() }
        }
    }
}
