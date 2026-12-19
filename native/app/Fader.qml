import QtQuick

// A dB fader like the web Mixer's: travel is linear in dB (top 0 dB, bottom -60 dB, the very bottom is silence), a stereo
// meter on the left, a dB scale and a triangle thumb. Drag (Shift = fine), wheel, double-click = 0 dB.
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

    implicitWidth: 64
    implicitHeight: 220

    Item { // meter: two thin bars, a colour ramp with a cover that shrinks as the level rises
        id: meter
        x: 0; y: 0; width: 12; height: parent.height
        Repeater {
            model: 2
            Item {
                required property int index
                x: index * 6; width: 5; height: meter.height
                Rectangle {
                    anchors.fill: parent; radius: 1
                    gradient: Gradient {
                        GradientStop { position: 0.0; color: "#ff4d4d" }
                        GradientStop { position: 0.12; color: "#f5d442" }
                        GradientStop { position: 0.3; color: "#4cd964" }
                        GradientStop { position: 1.0; color: "#2f9e44" }
                    }
                }
                Rectangle { // cover
                    width: parent.width; height: (1 - root.toPos(index === 1 && root.meterLevelR >= 0 ? root.meterLevelR : root.meterLevel)) * parent.height; radius: 1
                    color: Theme.bg
                }
            }
        }
    }

    Repeater { // dB scale
        model: root.scale
        Text {
            required property real modelData
            x: 18; y: modelData / root.floorDb * (root.height - 10) - 5
            text: modelData === 0 ? "0" : String(-modelData)
            color: Theme.faint; font.pixelSize: 9
        }
    }

    Rectangle { // the track the thumb rides
        x: root.width - 14; y: 0; width: 2; height: root.height; radius: 1; color: Theme.hover
    }
    Canvas { // triangle thumb
        id: thumb
        x: root.width - 22; y: (1 - root.pos) * (root.height - 14); width: 18; height: 14
        onPaint: {
            const g = getContext("2d")
            g.clearRect(0, 0, width, height)
            g.fillStyle = Theme.text
            g.beginPath(); g.moveTo(width, 0); g.lineTo(0, height / 2); g.lineTo(width, height); g.closePath(); g.fill()
        }
    }

    MouseArea {
        anchors.fill: parent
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
