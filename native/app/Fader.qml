import QtQuick

// A dB fader with its scale and the stereo meter beside it, all three on one scale up to +6 dB, so that they line up from strip to strip,
// also where the fader itself ends at 0 dB. The very bottom is silence.
// Drag (Shift = fine), wheel, double-click = 0 dB.
Item {
    id: root
    objectName: "fader"
    property real value: 1          // gain
    property real topGain: 1        // 1 (0 dB), or 2 (+6 dB)
    property alias meter: level
    property string finish: "plain" // the cap's picture, as on the modules (see Fader1)
    signal moved(real gain)
    signal grabbed                   // before anything is read: the hand takes over from the song
    signal letGo
    property string autoKey: ""      // see MixerLanes

    readonly property real topPos: level.posOf(topGain > 1 ? 6 : 0)
    readonly property int capH: 16
    readonly property real span: height - capH      // what the middle of the cap travels
    readonly property real pos: level.pos(value)
    function set(p) { moved(p <= 0.004 ? 0 : Math.min(topGain, Math.round(Math.pow(10, level.dbAt(Math.min(topPos, p)) / 20) * 10000) / 10000)) }
    function nudge(db) { set(level.posOf(Math.max(-60, value <= 0.001 ? -60 : 20 * Math.log(value) / Math.LN10) + db)) }

    implicitWidth: 80
    implicitHeight: 220

    Repeater { // the scale; fewer numbers where it is low
        model: [6, 0, -6, -12, -18, -24, -36, -48]
        Item {
            id: mark
            required property int modelData
            visible: root.span > 200 || (root.span > 110 ? modelData % 12 === 0 || modelData === 6 : root.span > 60 ? modelData === 0 || modelData === -12 || modelData === -36 : modelData === 0)
            y: Math.round(root.capH / 2 + (1 - level.posOf(modelData)) * root.span)
            Text { width: 17; horizontalAlignment: Text.AlignRight; y: -height / 2; text: mark.modelData > 0 ? "+" + mark.modelData : String(Math.abs(mark.modelData)); color: mark.modelData === 0 ? Theme.text2 : Theme.dim; font.pixelSize: 10; font.features: ({ "tnum": 1 }) }
            Rectangle { x: 21; width: 7; height: 1; color: mark.modelData === 0 ? Theme.dim : Theme.ringOff }
        }
    }
    Rectangle { // the slot, cut like those of the modules
        id: slot
        x: 40; y: Math.round(root.capH / 2 + (1 - root.topPos) * root.span) - 3; width: 6; height: Math.round(root.topPos * root.span) + 6; radius: 3
        color: "#0B0B0C"; border.width: 1; border.color: "#77808080"
    }
    LevelMeter {
        id: level
        x: root.width - width; y: root.capH / 2; width: 13; height: root.span; topDb: 6
        visible: Prefs.showMeters
    }
    Image { // the cap with its shadow: the picture the modules use
        objectName: "fader-cap"
        x: 25; y: Math.round((1 - root.pos) * root.span) - 3; width: 36; height: 22; mipmap: true
        source: "art/cap-" + root.finish + ".png"
        Rectangle { x: 4; y: 4; width: 28; height: 13; radius: 2; color: "white"; opacity: grab.pressed ? 0.22 : grab.containsMouse ? 0.12 : 0 }   // lights up under the mouse
    }

    MouseArea {
        id: grab
        anchors.fill: parent; hoverEnabled: true; preventStealing: true
        property real lastY
        property real at    // where the drag has got to
        property bool spent    // it was double-clicked: the rest of this press turns nothing
        onDoubleClicked: { spent = true; root.moved(1) }
        onPressedChanged: if (!pressed) root.letGo()
        onPressed: (m) => {
            spent = false
            root.grabbed()
            const clicked = 1 - (m.y - root.capH / 2) / root.span
            // a click on the track jumps there; a grab near the cap drags from where it is
            at = Math.abs(clicked - root.pos) * root.span <= root.capH ? root.pos : Math.max(0, Math.min(root.topPos, clicked))
            if (at !== root.pos) root.set(at)
            lastY = m.y
        }
        onPositionChanged: (m) => {
            if (!pressed || spent || m.y === lastY) return
            at = Math.max(0, Math.min(root.topPos, at + (lastY - m.y) / root.span * ((m.modifiers & Qt.ShiftModifier) ? 0.15 : 1)))
            lastY = m.y
            root.set(at)
        }
        onWheel: (w) => root.nudge((w.angleDelta.y || w.angleDelta.x) / 120 * ((w.modifiers & Qt.ShiftModifier) ? 0.1 : 1))   // (some systems turn Shift + wheel sideways)
    }
}
