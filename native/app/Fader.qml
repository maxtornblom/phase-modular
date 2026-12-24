import QtQuick

// A dB fader like the web Mixer's: travel is linear in dB (top 0 dB, bottom -60 dB, the very bottom is silence), a dB
// scale on the left, a cap on a slot, the stereo level on the right. Drag (Shift = fine), wheel, double-click = 0 dB.
Item {
    id: root
    objectName: "fader"
    property real value: 1          // gain, 0..1
    property real meterLevel: 0     // 0..1 gain-like level shown by the meter (the left bar, or both)
    property real meterLevelR: -1   // the right bar when >= 0 (a panned strip); -1 = both bars show meterLevel
    signal moved(real gain)

    readonly property real floorDb: -60
    readonly property var scale: [0, -6, -12, -18, -24, -36, -48]
    function toPos(g) { return g <= 0 ? 0 : Math.min(1, Math.max(0, 1 - 20 * Math.log(g) / Math.LN10 / floorDb)) }
    function toGain(p) { return p <= 0.005 ? 0 : Math.pow(10, (1 - p) * floorDb / 20) }
    function set(p) { moved(Math.round(toGain(Math.min(1, Math.max(0, p))) * 1000) / 1000) }
    readonly property real pos: toPos(value)

    implicitWidth: 78
    implicitHeight: 220

    Repeater { // dB scale; only every other number where it is low
        model: root.scale
        Text {
            required property real modelData
            required property int index
            visible: root.height > 190 || (root.height > 90 ? index % 2 === 0 : index === 0 || index === 6)
            x: 0; y: 9 + modelData / root.floorDb * (root.height - 18) - height / 2
            text: modelData === 0 ? "0" : String(-modelData)
            color: Theme.dim; font.pixelSize: 11; font.features: ({ "tnum": 1 })
        }
    }
    Rectangle { // the slot, filled up to the cap
        id: slot
        x: 40; y: 0; width: 4; height: root.height; radius: 2; color: Theme.ringOff
        Rectangle { anchors.bottom: parent.bottom; width: 4; radius: 2; height: root.pos * (root.height - 18) + 9; color: Theme.dim }
    }
    Repeater { // the level, left and right, in the accent colour; red at the very top
        model: 2
        Rectangle {
            required property int index
            readonly property real v: root.toPos(index === 1 && root.meterLevelR >= 0 ? root.meterLevelR : root.meterLevel)
            x: 66 + index * 7; width: 4; height: root.height; radius: 2; color: Theme.ringOff
            Rectangle { anchors.bottom: parent.bottom; width: 4; radius: 2; height: parent.v * parent.height; color: parent.v > 0.985 ? "#FF3B30" : Theme.accent }
        }
    }
    Rectangle { // the cap
        id: thumb
        x: slot.x + 2 - width / 2; y: (1 - root.pos) * (root.height - height); width: 32; height: 18; radius: 5
        color: grab.pressed || grab.containsMouse ? Qt.lighter(Theme.text, 1.1) : Theme.text
        Rectangle { anchors.centerIn: parent; width: 20; height: 2.5; radius: 1; color: Theme.accent }
    }

    MouseArea {
        id: grab
        anchors.fill: parent; hoverEnabled: true
        property real startY
        property real startPos
        onDoubleClicked: root.moved(1)
        onPressed: (m) => {
            const clicked = 1 - m.y / root.height
            // a click on the track jumps there; a grab near the thumb drags from where it is
            const start = Math.abs(clicked - root.pos) < 0.06 ? root.pos : clicked
            if (start !== root.pos) root.set(start)
            startY = m.y; startPos = start
        }
        onPositionChanged: (m) => {
            if (!pressed) return
            root.set(startPos + (startY - m.y) / root.height * ((m.modifiers & Qt.ShiftModifier) ? 0.2 : 1))
        }
        onWheel: (w) => root.set(root.pos + (w.angleDelta.y > 0 ? 1 : -1) * ((w.modifiers & Qt.ShiftModifier) ? 0.005 : 0.02))
    }
}
