import QtQuick
import QtQuick.Controls

// One Mixer channel: title and remove button, the part chip with its dB box, variations, the fader with a meter,
// and the on/off number and solo buttons at the bottom.
Rectangle {
    id: root
    property var engine
    property var track           // {id, type, label, color, rack, off, solo, variants: [{id, name}]}
    property int number: 1
    signal menuRequested(var items, real sx, real sy)
    signal goToSource(string id)

    width: 230
    color: "transparent"
    radius: 8
    Rectangle { anchors.right: parent.right; y: 10; width: 1; height: parent.height - 20; color: Theme.line }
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

    Column {
        anchors { fill: parent; margins: 12 }
        spacing: 8

        Item { // head
            width: parent.width; height: 36
            Column {
                anchors { horizontalCenter: parent.horizontalCenter; verticalCenter: parent.verticalCenter }
                Text { text: root.track.label; color: Theme.text; font.pixelSize: 17; font.weight: Font.Bold; elide: Text.ElideRight; horizontalAlignment: Text.AlignHCenter; width: root.width - 70
                    MouseArea { anchors.fill: parent; onDoubleClicked: root.goToSource(root.track.id) } }
                Text { visible: root.track.rack !== ""; text: root.track.rack; color: Theme.faint; font.pixelSize: 10; font.capitalization: Font.AllUppercase; font.letterSpacing: 0.5 }
            }
            Rectangle {
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                width: 24; height: 24; radius: 12; color: xm.containsMouse ? Theme.hover : "transparent"
                Text { anchors.centerIn: parent; text: "×"; color: Theme.dim; font.pixelSize: 16 }
                MouseArea { id: xm; anchors.fill: parent; hoverEnabled: true; onClicked: root.engine.act("removeModule", [root.track.id]) }
            }
        }

        Row {
            width: parent.width; height: parent.height - 36 - 42 - 16
            spacing: 10

            Column { // left: chip, variations
                width: parent.width - 78; spacing: 6
                Rectangle {
                    width: parent.width; height: 34; radius: 8
                    color: Qt.rgba(Qt.color(root.track.color).r, Qt.color(root.track.color).g, Qt.color(root.track.color).b, 0.4)
                    border.width: 0
                    Text { x: 10; anchors.verticalCenter: parent.verticalCenter; text: root.track.label; color: Theme.text; font.pixelSize: 13; font.weight: Font.Bold; elide: Text.ElideRight; width: parent.width - 34 }
                    Rectangle { anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter } width: 10; height: 10; radius: 5; color: root.track.off ? Theme.faint : "#ff4d4d" }
                    MouseArea { anchors.fill: parent; onClicked: root.goToSource(root.track.id) }

                }
                Repeater {
                    model: root.track.variants
                    Rectangle {
                        required property var modelData
                        width: parent.width; height: 30; radius: 6; color: Theme.surface
                        Text { x: 8; anchors.verticalCenter: parent.verticalCenter; text: "⇄ " + modelData.name; color: Theme.text2; font.pixelSize: 11 }
                        Canvas { // the fade shape
                            anchors { right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter } width: 30; height: 10
                            onPaint: { const g = getContext("2d"); g.clearRect(0, 0, width, height); g.strokeStyle = Theme.faint; g.lineWidth = 1.4; g.beginPath(); g.moveTo(1, 9); g.lineTo(7, 2); g.lineTo(23, 2); g.lineTo(29, 9); g.stroke() }
                        }
                        TapHandler {
                            acceptedButtons: Qt.RightButton
                            onTapped: (p) => { const g = parent.mapToItem(null, p.position.x, p.position.y); root.menuRequested([{ heading: modelData.name }, { label: "Delete variation", danger: true, run: () => root.engine.act("removeVariant", [root.track.id, modelData.id]) }], g.x, g.y) }
                        }
                    }
                }
                Rectangle { // + Variation
                    width: parent.width; height: 30; radius: 6; color: hV.hovered ? Theme.surface2 : "transparent"
                    border.width: 1; border.color: hV.hovered ? Theme.border : Theme.pressed
                    HoverHandler { id: hV; cursorShape: Qt.PointingHandCursor }
                    Text { anchors.centerIn: parent; text: "+ Variation"; color: hV.hovered ? Theme.text : Theme.dim; font.pixelSize: 11 }
                    MouseArea { anchors.fill: parent; onClicked: root.engine.act("addVariant", [root.track.id]) }
                }
            }

            Column { // right: dB box and the fader
                width: 68; height: parent.height; spacing: 6
                Rectangle {
                    width: parent.width; height: 26; radius: 5; color: Theme.surface2
                    Text { anchors.centerIn: parent; text: root.dbText(root.level); color: Theme.text; font.pixelSize: 12 }
                }
                Item { // pan: a slim slider; drag, wheel, double-click = centre
                    visible: root.track.hasPan === true
                    width: parent.width; height: visible ? 22 : 0
                    objectName: "mx-pan-" + root.track.id
                    property real n: (root.pan + 1) / 2
                    function setN(v) { root.engine.setParam(root.track.id, "pan", Math.round((Math.max(0, Math.min(1, v)) * 2 - 1) * 100) / 100) }
                    Rectangle { x: 0; y: 4; width: parent.width; height: 14; radius: 7; color: Theme.surface2 }
                    Rectangle { x: parent.width / 2 - 1; y: 4; width: 2; height: 14; color: Theme.hover }
                    Rectangle { x: parent.n * (parent.width - 6); y: 4; width: 6; height: 14; radius: 3; color: root.pan === 0 ? Theme.text2 : Theme.accent }
                    Text { anchors.centerIn: parent; text: root.panText(root.pan); color: Theme.text; font.pixelSize: 10 }
                    MouseArea {
                        id: panArea
                        anchors.fill: parent; hoverEnabled: true
                        ToolTip.visible: containsMouse && !pressed; ToolTip.delay: 700
                        ToolTip.text: "Pan: " + root.panText(root.pan) + "\nStereo position: left, centre or right\nDrag or scroll to change, double-click to centre"
                        onPressed: (m) => parent.setN(m.x / width)
                        onPositionChanged: (m) => { if (pressed) parent.setN(m.x / width) }
                        onDoubleClicked: root.engine.setParam(root.track.id, "pan", 0)
                        onWheel: (w) => parent.setN(parent.n + (w.angleDelta.y > 0 ? 0.04 : -0.04))
                    }
                }
                Fader {
                    width: parent.width; height: parent.height - 32 - (root.track.hasPan === true ? 28 : 0)
                    value: root.level; meterLevel: root.pan === 0 ? root.shown : Math.min(1, root.shown * Math.SQRT2 * Math.cos(root.theta))
                    meterLevelR: root.pan === 0 ? -1 : Math.min(1, root.shown * Math.SQRT2 * Math.sin(root.theta))
                    onMoved: (g) => root.engine.setParam(root.faderId, root.faderKnob, g)
                }
            }
        }

        Row { // foot: the number switches the part on and off, S solos
            width: parent.width; height: 34; spacing: 8
            Rectangle {
                width: parent.width - 42; height: 34; radius: 8
                color: root.track.off ? (hOn.hovered ? Theme.hover : Theme.surface2) : (hOn.hovered ? Qt.lighter(Theme.accent, 1.12) : Theme.accent)
                objectName: "mx-on"
                HoverHandler { id: hOn; cursorShape: Qt.PointingHandCursor }
                Text { anchors.centerIn: parent; text: root.number; color: Theme.text; font.pixelSize: 15; font.weight: Font.DemiBold }
                MouseArea { anchors.fill: parent; onClicked: root.engine.act("toggleTrackOff", [root.track.id]) }
            }
            Rectangle {
                objectName: "mx-solo-" + root.track.id
                width: 34; height: 34; radius: 8
                color: root.track.solo ? (hS.hovered ? Qt.lighter(Theme.accent, 1.12) : Theme.accent) : (hS.hovered ? Theme.hover : Theme.surface2)
                HoverHandler { id: hS; cursorShape: Qt.PointingHandCursor }
                Text { anchors.centerIn: parent; text: "S"; color: root.track.solo ? "white" : Theme.text2; font.pixelSize: 13; font.weight: Font.Bold }
                MouseArea { anchors.fill: parent; onClicked: (m) => root.engine.act("toggleTrackSolo", [root.track.id, (m.modifiers & (Qt.ControlModifier | Qt.MetaModifier)) !== 0]) }
            }
        }
    }
}
