import QtQuick
import QtQuick.Controls

// One mixer channel: the name over its colour, the variations, a window with level, pan and fader, a switch and solo at the foot.
Rectangle {
    id: root
    property var engine
    property var track           // {id, type, label, color, rack, off, solo, variants: [{id, name}]}
    property int number: 1
    signal menuRequested(var items, real sx, real sy)
    signal goToSource(string id)

    width: 206
    color: Theme.panel
    radius: 16
    opacity: track.off ? 0.55 : 1

    HoverHandler { id: hover }

    // the fader level is a knob value of the part
    property real level: 0.8
    readonly property string faderId: track.fader ? track.fader.id : track.id // (a part of several modules has a mixer of its own)
    readonly property string faderKnob: track.fader ? track.fader.param : "level"
    Component.onCompleted: { const v = engine.valuesOf(faderId)[faderKnob]; level = v !== undefined ? Number(v) : 0.8; const p = engine.valuesOf(track.id).pan; pan = p !== undefined ? Number(p) : 0 }
    Connections {
        target: root.engine
        function onParamChanged(id, key, value) { if (id === root.faderId && key === root.faderKnob) root.level = Number(value); else if (id === root.track.id && key === "pan") root.pan = Number(value) }
        function onActivity(id, v) { if (id === root.track.id) root.kick = Math.max(root.kick, Math.min(1, 0.3 + Math.abs(v) * 0.35)) }
    }
    // the pan (-1..1), only on parts whose module has one
    property real pan: 0
    readonly property real theta: (pan + 1) * Math.PI / 4
    function panText(p) { const a = Math.round(Math.abs(p) * 100); return a === 0 ? "C" : (p < 0 ? "L" : "R") + a }
    // the meter: notes kick it up, it falls back each frame; it follows the fader
    property real kick: 0
    property real shown: 0
    FrameAnimation { running: root.visible; onTriggered: { root.kick *= 0.9; root.shown = Math.min(1, root.kick * root.level / 0.8) } }

    function dbText(g) { return g <= 0.001 ? "-inf" : (20 * Math.log(g) / Math.LN10).toFixed(1) }

    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: (p) => {
            const g = root.mapToItem(null, p.position.x, p.position.y), id = root.track.id
            root.menuRequested([
                { heading: root.track.label },
                { label: "Go to source", run: () => root.goToSource(id) },
                { label: "Add variation", run: () => root.engine.act("addVariant", [id]) },
                { sep: true },
                { label: "Solo", checked: root.track.solo, run: () => root.engine.act("toggleTrackSolo", [id]) },
                { label: "Off", checked: root.track.off, run: () => root.engine.act("toggleTrackOff", [id]) },
                { sep: true },
                { label: "Remove from the rack", danger: true, run: () => root.engine.act("removeModule", [id]) }
            ], g.x, g.y)
        }
    }

    // ---- head: the name, and the part's colour as a line that grows with every note ----
    Text {
        id: name
        x: 14; y: 12; width: parent.width - 58; elide: Text.ElideRight; text: root.track.label; color: nm.containsMouse ? Theme.accent : Theme.text; font.pixelSize: 15; font.weight: Font.DemiBold
        MouseArea { id: nm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.goToSource(root.track.id) }
        Tip { text: "Show it in the rack"; shown: nm.containsMouse }
    }
    Rectangle { x: 14; y: 35; height: 3; radius: 1.5; width: 18 + (root.width - 46) * root.shown; color: root.track.off ? Theme.ringOff : root.track.color }
    Text { visible: root.track.rack !== ""; x: 14; y: 42; text: root.track.rack; color: Theme.dim; font.pixelSize: 11 }
    Item { // remove
        anchors.right: parent.right; anchors.rightMargin: 8; y: 6; width: 30; height: 30; opacity: hover.hovered ? 1 : 0
        Icon { anchors.centerIn: parent; name: "x"; size: 14; color: xm.containsMouse ? "#e5484d" : Theme.dim }
        Tip { text: "Remove from the rack"; shown: xm.containsMouse }
        MouseArea { id: xm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.engine.act("removeModule", [root.track.id]) }
    }

    // ---- left: its variations ----
    Flickable {
        x: 8; y: 62; width: 92; height: parent.height - y - 60
        contentHeight: vars.height; clip: true; boundsBehavior: Flickable.StopAtBounds; interactive: contentHeight > height
        Column {
            id: vars
            width: parent.width; spacing: 2
            Text { x: 6; text: "Variations"; color: Theme.dim; font.pixelSize: 11; bottomPadding: 4 }
            Repeater {
                model: root.track.variants
                Rectangle {
                    required property var modelData
                    width: vars.width; height: 28; radius: 8; color: hVar.hovered ? Theme.surface : "transparent"
                    HoverHandler { id: hVar }
                    Rectangle { x: 6; anchors.verticalCenter: parent.verticalCenter; width: 4; height: 12; radius: 2; color: root.track.color }
                    Text { x: 16; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 20; elide: Text.ElideRight; text: modelData.name; color: Theme.text2; font.pixelSize: 13; font.weight: Font.Medium }
                    TapHandler {
                        acceptedButtons: Qt.RightButton
                        onTapped: (p) => { const g = parent.mapToItem(null, p.position.x, p.position.y); root.menuRequested([{ heading: modelData.name }, { label: "Delete variation", danger: true, run: () => root.engine.act("removeVariant", [root.track.id, modelData.id]) }], g.x, g.y) }
                    }
                }
            }
            Item { // one more
                width: vars.width; height: 28
                Icon { x: 3; anchors.verticalCenter: parent.verticalCenter; name: "plus"; size: 12; color: addText.color }
                Text { id: addText; x: 18; anchors.verticalCenter: parent.verticalCenter; text: "Add one"; color: av.containsMouse ? Theme.accent : Theme.dim; font.pixelSize: 13; font.weight: Font.Medium }
                MouseArea { id: av; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.engine.act("addVariant", [root.track.id]) }
            }
        }
    }

    // ---- right: level, pan, fader, in a window of their own ----
    Rectangle {
        id: glass
        anchors.right: parent.right; anchors.rightMargin: 8; y: 58; width: 94; height: parent.height - y - 58; radius: 12; color: Theme.screen
        Text { y: 8; width: parent.width; horizontalAlignment: Text.AlignHCenter; text: root.dbText(root.level) + (root.level > 0.001 ? " dB" : ""); color: Theme.text; font.pixelSize: 13; font.weight: Font.Medium; font.features: ({ "tnum": 1 }) }
        Item { // pan: from the middle to one side; drag, wheel, double-click = centre
            visible: root.track.hasPan === true
            x: 10; y: 28; width: parent.width - 20; height: visible ? 24 : 0
            objectName: "mx-pan-" + root.track.id
            property real n: (root.pan + 1) / 2
            function setN(v) { root.engine.setParam(root.track.id, "pan", Math.round((Math.max(0, Math.min(1, v)) * 2 - 1) * 100) / 100) }
            Rectangle { y: 18; width: parent.width; height: 3; radius: 1.5; color: Theme.ringOff }
            Rectangle { y: 18; x: Math.min(parent.width / 2, parent.n * parent.width); width: Math.abs(parent.n - 0.5) * parent.width; height: 3; radius: 1.5; color: Theme.accent }
            Rectangle { x: parent.n * (parent.width - 4); y: 14; width: 4; height: 11; radius: 2; color: Theme.text }
            Text { anchors.horizontalCenter: parent.horizontalCenter; y: 0; text: root.panText(root.pan) === "C" ? "Centre" : (root.pan < 0 ? "Left " : "Right ") + Math.round(Math.abs(root.pan) * 100); color: panArea.containsMouse ? Theme.accent : Theme.dim; font.pixelSize: 11 }
            Tip { text: "Pan: drag or scroll, double-click for the centre"; shown: panArea.containsMouse && !panArea.pressed }
            MouseArea {
                id: panArea
                anchors.fill: parent; hoverEnabled: true
                onPressed: (m) => parent.setN(m.x / width)
                onPositionChanged: (m) => { if (pressed) parent.setN(m.x / width) }
                onDoubleClicked: root.engine.setParam(root.track.id, "pan", 0)
                onWheel: (w) => parent.setN(parent.n + (w.angleDelta.y > 0 ? 0.04 : -0.04))
            }
        }
        Fader {
            x: 9; y: root.track.hasPan === true ? 62 : 34; width: 78; height: Math.max(20, parent.height - y - 12)
            value: root.level; meterLevel: root.pan === 0 ? root.shown : Math.min(1, root.shown * Math.SQRT2 * Math.cos(root.theta))
            meterLevelR: root.pan === 0 ? -1 : Math.min(1, root.shown * Math.SQRT2 * Math.sin(root.theta))
            onMoved: (g) => root.engine.setParam(root.faderId, root.faderKnob, g)
        }
    }

    // ---- foot: on or off, and solo ----
    Row {
        x: 8; y: parent.height - 48; width: parent.width - 16; height: 38; spacing: 6
        Rectangle {
            objectName: "mx-on"
            width: parent.width - 78; height: 38; radius: 19; color: hOn.hovered ? Theme.hover : Theme.surface
            HoverHandler { id: hOn; cursorShape: Qt.PointingHandCursor }
            Rectangle { // the switch
                x: 9; anchors.verticalCenter: parent.verticalCenter; width: 36; height: 20; radius: 10; color: root.track.off ? Theme.ringOff : Theme.accent
                Rectangle { y: 3; x: root.track.off ? 3 : 19; width: 14; height: 14; radius: 7; color: "#FFFFFF" }
            }
            Text { x: 53; anchors.verticalCenter: parent.verticalCenter; text: root.track.off ? "Off" : "On"; color: Theme.text; font.pixelSize: 13; font.weight: Font.Medium }
            MouseArea { anchors.fill: parent; onClicked: root.engine.act("toggleTrackOff", [root.track.id]) }
        }
        Rectangle {
            objectName: "mx-solo-" + root.track.id
            width: 72; height: 38; radius: 19
            color: root.track.solo ? Theme.accent : hS.hovered ? Theme.hover : Theme.surface
            HoverHandler { id: hS; cursorShape: Qt.PointingHandCursor }
            Text { anchors.centerIn: parent; text: "Solo"; color: root.track.solo ? "white" : Theme.text; font.pixelSize: 13; font.weight: Font.Medium }
            Tip { text: "Only this part. Ctrl+click for several"; shown: hS.hovered }
            MouseArea { anchors.fill: parent; onClicked: (m) => root.engine.act("toggleTrackSolo", [root.track.id, (m.modifiers & (Qt.ControlModifier | Qt.MetaModifier)) !== 0]) }
        }
    }
}
