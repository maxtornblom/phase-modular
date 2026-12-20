import QtQuick
import QtQuick.Shapes
import QtQuick.Controls

// A rotary knob like the web app's: a 270 degree arc, drag vertically (Shift = fine), wheel, double-click = default.
Item {
    id: root
    property string label: ""
    property real value: 0
    property real minimum: 0
    property real maximum: 1
    property real def: 0
    property bool exp: false
    property bool isInt: false
    property string unit: ""
    property string help: ""
    property color color: Theme.text2
    property bool hero: false            // the module's main knob: a filled accent cap, like a lit button
    signal moved(real v)
    signal pressedDown

    objectName: "knob"
    width: 54
    height: 66
    property bool active: false

    readonly property real n: clamp01(exp ? Math.log(value / minimum) / Math.log(maximum / minimum) : (value - minimum) / (maximum - minimum))
    readonly property real cx: 27
    readonly property real cy: hero ? 24 : 19
    readonly property real trackR: hero ? 21 : 15   // the main knob is drawn bigger, in the same 54 x 66 cell
    readonly property real capR: hero ? 17 : 11

    function clamp01(x) { return isNaN(x) ? 0 : Math.max(0, Math.min(1, x)) }

    function emitNorm(nn) {
        const c = clamp01(nn)
        let v = exp ? minimum * Math.pow(maximum / minimum, c) : minimum + c * (maximum - minimum)
        v = isInt ? Math.round(v) : Math.round(v * 10000) / 10000
        moved(v)
    }

    function fmt(v) {
        if (isInt) return String(Math.round(v))
        if (unit === "Hz") return v >= 1000 ? (v / 1000).toFixed(1) + "k" : String(Math.round(v))
        if (unit === "s") return v < 1 ? Math.round(v * 1000) + "ms" : v.toFixed(2) + "s"
        if (unit === "dB") return v.toFixed(1)
        if (unit === "ct") return Math.round(v) + "c"
        if (Math.abs(v) <= 1) return String(Math.round(v * 100))
        return v.toFixed(1)
    }

    Shape {
        preferredRendererType: Shape.CurveRenderer
        ShapePath { // track
            strokeColor: Theme.light ? "#d5d7db" : "#3a3d45"; strokeWidth: 3.5; fillColor: "transparent"; capStyle: ShapePath.RoundCap
            PathAngleArc { centerX: root.cx; centerY: root.cy; radiusX: root.trackR; radiusY: root.trackR; startAngle: 135; sweepAngle: 270 }
        }
        ShapePath { // value
            strokeColor: area.containsMouse || root.active ? Theme.accent : Theme.light ? "#5b5f66" : "#a9adb5"; strokeWidth: 3.5; fillColor: "transparent"; capStyle: ShapePath.RoundCap
            PathAngleArc { centerX: root.cx; centerY: root.cy; radiusX: root.trackR; radiusY: root.trackR; startAngle: 135; sweepAngle: 270 * root.n }
        }
    }
    RackText { x: root.cx - root.trackR - 4; y: root.cy + root.trackR * 0.62; text: "−"; color: Theme.faint; font.pixelSize: 9; font.weight: Font.Bold }   // ends of the arc
    RackText { x: root.cx + root.trackR - 1; y: root.cy + root.trackR * 0.62; text: "+"; color: Theme.faint; font.pixelSize: 9; font.weight: Font.Bold }
    Rectangle { // cap
        x: root.cx - root.capR; y: root.cy - root.capR; width: 2 * root.capR; height: 2 * root.capR; radius: root.capR
        color: root.hero ? Theme.accent : Theme.light ? (area.containsMouse || root.active ? "#33363d" : "#1c1e22") : (area.containsMouse || root.active ? Theme.surface : Theme.well)
        border.width: root.hero ? 0 : 1; border.color: area.containsMouse || root.active ? Theme.border : Theme.line
    }
    Item { // pointer
        x: root.cx; y: root.cy
        rotation: -135 + 270 * root.n
        Rectangle { x: -1.25; y: -root.capR + 1; width: 2.5; height: root.capR * 0.6; radius: 1; color: root.hero ? "#1c1e22" : "#ffffff" }
    }
    RackText {
        y: root.hero ? 50 : 40; width: root.width
        horizontalAlignment: Text.AlignHCenter
        text: root.active || area.containsMouse ? root.fmt(root.value) : root.label
        color: root.active || area.containsMouse ? Theme.accent : Theme.text2
        font.pixelSize: 10
        font.weight: Font.Bold
        font.letterSpacing: 0.6
        elide: Text.ElideRight
    }

    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.SizeVerCursor
        ToolTip.visible: containsMouse && !pressed && root.help !== ""
        ToolTip.delay: 700
        ToolTip.text: root.label + ": " + root.fmt(root.value) + "\n" + root.help + "\nDrag or scroll to change, double-click to reset"
        property real lastY
        onPressed: (m) => { lastY = mapToItem(null, m.x, m.y).y; root.active = true; root.pressedDown() }
        onReleased: root.active = false
        onCanceled: root.active = false
        onPositionChanged: (m) => {
            if (!pressed) return
            const y = mapToItem(null, m.x, m.y).y
            root.emitNorm(root.n + (lastY - y) / ((m.modifiers & Qt.ShiftModifier) ? 700 : 160 / Prefs.knobSensitivity))
            lastY = y
        }
        onDoubleClicked: root.moved(root.def)
    }
    WheelHandler {
        acceptedDevices: PointerDevice.AllDevices   // wheel events from some systems (Wayland) are not reported as Mouse/TouchPad
        onWheel: (e) => {
            const step = root.isInt ? 1 / Math.max(1, root.maximum - root.minimum) : (e.modifiers & Qt.ShiftModifier) ? 0.005 : 0.025
            root.emitNorm(root.n + (e.angleDelta.y > 0 ? step : -step))
        }
    }
}
