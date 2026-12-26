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
    signal released
    property bool ownMenu: true              // false: the right button is for what the knob sits on
    signal menuRequested(real sx, real sy)   // right button: the owner opens the knob's menu
    property bool automated: false           // a dot in the corner
    // a dial for panels with a face of their own: a light cap of this radius with tick marks around it (0 = the arc knob)
    property real dial: 0
    property color ring: "transparent"       // the dial's value arc
    property bool labelAbove: false
    property bool listOnClick: false         // a switch of many positions: a click opens the list (menuRequested) instead of stepping
    property string face: ""                 // on a module panel: "knob", "hero" (the main one, lit) or "big"
    readonly property bool selector: face !== "" && texts.length > 0 && texts.length <= 7   // few positions: a dot for each instead of a ring
    readonly property bool bipolar: minimum < 0 && maximum > 0 && !exp
    property var texts: []                   // names of the positions of a switch drawn as a dial
    property real ghost: NaN                 // the automation value right now (a marker on the arc while the song plays), NaN = none

    objectName: "knob"
    width: dial > 0 ? Math.max(66, 2 * dial + 40) : face !== "" ? Math.max(58, 2 * trackR + 10) : 54
    height: dial > 0 ? 2 * dial + 42 : face !== "" ? 2 * trackR + 26 : 66
    property bool active: false

    readonly property real n: clamp01(exp ? Math.log(value / minimum) / Math.log(maximum / minimum) : (value - minimum) / (maximum - minimum))
    readonly property real cx: width / 2
    readonly property real cy: dial > 0 ? dial + 14 : face !== "" ? trackR + 6 : hero ? 24 : 19
    readonly property real trackR: dial > 0 ? dial + (dial > 40 ? 11 : 5) : face === "hero" ? 38 : face === "big" ? 30 : face !== "" ? 22 : hero ? 21 : 15   // the main knob is drawn bigger, in the same 54 x 66 cell
    readonly property real capR: dial > 0 ? dial : face === "hero" ? 29 : face === "big" ? 22 : face !== "" ? 15.5 : hero ? 17 : 11

    readonly property real ghostN: isNaN(ghost) ? 0 : clamp01(exp ? Math.log(Math.max(ghost, minimum) / minimum) / Math.log(maximum / minimum) : (ghost - minimum) / (maximum - minimum))

    function clamp01(x) { return isNaN(x) ? 0 : Math.max(0, Math.min(1, x)) }

    function emitNorm(nn) {
        const c = clamp01(nn)
        let v = exp ? minimum * Math.pow(maximum / minimum, c) : minimum + c * (maximum - minimum)
        v = isInt ? Math.round(v) : Math.round(v * 10000) / 10000
        moved(v)
    }

    function fmt(v) {
        if (texts.length) return texts[Math.max(0, Math.min(texts.length - 1, Math.round(v)))]
        if (isInt) return String(Math.round(v))
        if (unit === "Hz") return v >= 1000 ? (v / 1000).toFixed(1) + "k" : String(Math.round(v))
        if (unit === "s") return v < 1 ? Math.round(v * 1000) + "ms" : v.toFixed(2) + "s"
        if (unit === "dB") return v.toFixed(1)
        if (unit === "ct") return Math.round(v) + "c"
        if (Math.abs(v) <= 1) return String(Math.round(v * 100))
        return v.toFixed(1)
    }

    Shape { // panel knob: the ring, black (or lit) up to the value; from the middle when it goes both ways
        visible: root.face !== "" && !root.selector
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: Theme.ring; strokeWidth: root.face === "hero" ? 3.5 : 3; fillColor: "transparent"; capStyle: ShapePath.FlatCap
            PathAngleArc { centerX: root.cx; centerY: root.cy; radiusX: root.trackR; radiusY: root.trackR; startAngle: 135; sweepAngle: 270 }
        }
        ShapePath {
            strokeColor: root.face === "hero" || area.containsMouse || root.active ? Theme.accent : Theme.ringOn; strokeWidth: root.face === "hero" ? 3.5 : 3; fillColor: "transparent"; capStyle: ShapePath.FlatCap
            PathAngleArc { centerX: root.cx; centerY: root.cy; radiusX: root.trackR; radiusY: root.trackR; startAngle: root.bipolar ? 270 : 135; sweepAngle: root.bipolar ? 270 * (root.n - 0.5) : 270 * root.n }
        }
    }
    Rectangle { visible: root.face !== "" && root.bipolar && !root.selector; x: root.cx - 1; y: root.cy - root.trackR - 4; width: 2; height: 8; color: Theme.ringOn }
    Repeater { // a selector's positions
        model: root.selector ? root.texts : []
        Item {
            required property string modelData
            required property int index
            readonly property real a: (-135 + 270 * index / Math.max(1, root.texts.length - 1)) * Math.PI / 180
            readonly property bool on: index === Math.round(root.value)
            x: root.cx + Math.sin(a) * 21; y: root.cy - Math.cos(a) * 21
            Rectangle { x: -width / 2; y: -width / 2; width: parent.on ? 6 : 4; height: width; radius: width / 2; color: parent.on ? Theme.ringOn : Theme.ring }
            RackText { // the position's initial, when they fit and tell them apart
                visible: root.texts.length <= 4 && new Set(root.texts.map(t => t.charAt(0))).size === root.texts.length
                x: Math.sin(parent.a) * 7.5 - width / 2; y: -Math.cos(parent.a) * 6.5 - height / 2
                text: (/^[\d.]+$/.test(parent.modelData) ? parent.modelData : parent.modelData.charAt(0).toUpperCase()); color: parent.on ? Theme.text : Theme.dim; font.pixelSize: 9; font.weight: Font.Bold
            }
        }
    }
    Shape {
        visible: root.dial === 0 && root.face === ""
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
    RackText { visible: root.dial === 0 && (root.face === "" || (root.bipolar && !root.selector)); x: root.cx - root.trackR - 4; y: root.cy + root.trackR * 0.62; text: "−"; color: Theme.faint; font.pixelSize: 9; font.weight: Font.Bold }   // ends of the arc
    RackText { visible: root.dial === 0 && (root.face === "" || (root.bipolar && !root.selector)); x: root.cx + root.trackR - 1; y: root.cy + root.trackR * 0.62; text: "+"; color: Theme.faint; font.pixelSize: 9; font.weight: Font.Bold }
    Repeater { // dial: tick marks over the turn (a switch has one per position)
        model: root.dial === 0 ? 0 : root.texts.length ? root.texts.length : root.dial > 40 ? 31 : 11
        Item {
            required property int index
            readonly property int last: root.texts.length ? root.texts.length - 1 : root.dial > 40 ? 30 : 10
            readonly property bool major: root.dial <= 40 || index % 5 === 0
            x: root.cx; y: root.cy
            rotation: -135 + 270 * index / Math.max(1, last)
            Rectangle { x: -0.75; y: -root.capR - (parent.major ? 8 : 6.5); width: 1.5; height: parent.major ? 5 : 3.5; color: "#e9e7e0"; opacity: parent.major ? 0.9 : 0.55 }
        }
    }
    Shape { // dial: the value arc outside the ticks
        visible: root.dial > 0 && root.ring.a > 0
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: "#34343a"; strokeWidth: root.dial > 40 ? 5 : 3.5; fillColor: "transparent"; capStyle: ShapePath.FlatCap
            PathAngleArc { centerX: root.cx; centerY: root.cy; radiusX: root.capR + (root.dial > 40 ? 14 : 5); radiusY: radiusX; startAngle: 135; sweepAngle: 270 }
        }
        ShapePath {
            strokeColor: root.ring; strokeWidth: root.dial > 40 ? 5 : 3.5; fillColor: "transparent"; capStyle: ShapePath.FlatCap
            PathAngleArc { centerX: root.cx; centerY: root.cy; radiusX: root.capR + (root.dial > 40 ? 14 : 5); radiusY: radiusX; startAngle: 135; sweepAngle: 270 * root.n }
        }
    }
    Rectangle { // dial: the cap, a soft shadow under it and a rim
        visible: root.dial > 0
        x: root.cx - root.capR; y: root.cy - root.capR + 2.5; width: 2 * root.capR; height: 2 * root.capR; radius: root.capR
        color: "#000000"; opacity: 0.6
    }
    Rectangle {
        visible: root.dial > 0
        x: root.cx - root.capR; y: root.cy - root.capR; width: 2 * root.capR; height: 2 * root.capR; radius: root.capR
        border.width: 1; border.color: area.containsMouse || root.active ? Theme.accent : "#8e8c86"
        gradient: Gradient {
            GradientStop { position: 0; color: "#fbfaf6" }
            GradientStop { position: 1; color: "#c9c7c0" }
        }
        Rectangle {
            anchors.centerIn: parent
            width: parent.width * 0.84; height: width; radius: width / 2
            gradient: Gradient {
                GradientStop { position: 0; color: "#e6e4dd" }
                GradientStop { position: 1; color: "#f6f5f0" }
            }
        }
    }
    Rectangle { // cap
        visible: root.dial === 0
        x: root.cx - root.capR; y: root.cy - root.capR; width: 2 * root.capR; height: 2 * root.capR; radius: root.capR
        color: root.hero || root.face === "hero" ? Theme.accent : root.face !== "" ? Theme.cap : Theme.light ? (area.containsMouse || root.active ? "#33363d" : "#1c1e22") : (area.containsMouse || root.active ? Theme.surface : Theme.well)
        border.width: root.hero || root.face === "hero" ? 0 : 1; border.color: root.face !== "" && !area.containsMouse && !root.active ? (Theme.light ? Theme.cap : "#3a3d44") : area.containsMouse || root.active ? Theme.border : Theme.line
    }
    Item { // pointer
        x: root.cx; y: root.cy
        rotation: -135 + 270 * root.n
        Rectangle { x: -width / 2; y: -root.capR + (root.dial > 0 ? 3 : 1); width: root.dial > 40 ? 3.5 : 2.5; height: root.capR * (root.dial > 0 ? 0.68 : root.face !== "" ? 0.5 : 0.6); radius: 1; color: root.hero || root.dial > 0 ? "#1c1e22" : "#ffffff" }
    }
    Item { // ghost pointer: where the automation lane is right now
        visible: !isNaN(root.ghost)
        x: root.cx; y: root.cy
        rotation: -135 + 270 * root.ghostN
        Rectangle { x: -1.75; y: -root.trackR - 3.5; width: 3.5; height: 7; radius: 1.5; color: Theme.accent; opacity: 0.9 }
    }
    Rectangle { // automated: a dot
        objectName: "knob-auto-dot"
        visible: root.automated
        x: root.dial > 0 ? root.cx + root.capR * 0.75 + 4 : root.width - 10; y: root.dial > 0 ? root.cy - root.capR * 0.75 - 9 : 2; width: 6; height: 6; radius: 3; color: Theme.accent
    }
    RackText {
        y: root.dial > 0 ? (root.labelAbove ? root.cy - root.capR - 36 : root.cy + root.capR + 9) : root.face !== "" ? root.cy + root.trackR * (root.face === "hero" ? 1 : 0.9) + 4 : root.hero ? 50 : 40; width: root.width
        horizontalAlignment: Text.AlignHCenter
        text: root.active || area.containsMouse ? root.fmt(root.value) : root.label
        color: root.active || area.containsMouse ? Theme.accent : root.dial > 0 ? "#f1efe8" : Theme.text2
        font.pixelSize: 10
        font.weight: Font.Bold
        font.letterSpacing: 0.6
        elide: Text.ElideRight
    }

    MouseArea {
        id: area
        anchors.fill: parent
        acceptedButtons: root.ownMenu ? Qt.LeftButton | Qt.RightButton : Qt.LeftButton
        hoverEnabled: true
        cursorShape: Qt.SizeVerCursor
        ToolTip.visible: containsMouse && !pressed && root.help !== ""
        ToolTip.delay: 700
        ToolTip.text: root.label + ": " + root.fmt(root.value) + "\n" + root.help + "\nDrag or scroll to change, double-click to reset"
        property real lastY
        property real at       // where the drag has got to: a stepped knob only follows it a step at a time
        property bool turned
        property bool spent    // it was double-clicked: the rest of this press turns nothing
        onPressed: (m) => {
            if (m.button === Qt.RightButton) { const g = mapToItem(null, m.x, m.y); root.menuRequested(g.x, g.y); return }
            lastY = mapToItem(null, m.x, m.y).y; turned = false; spent = false; root.active = true; root.pressedDown(); at = root.n }   // (pressedDown can bring another value: the knob's own, when the song was turning it)
        onReleased: {
            if (!root.active) return
            root.active = false
            if (root.texts.length && !turned && root.listOnClick) { const g = mapToItem(null, root.cx - 27, root.cy + root.trackR); root.menuRequested(g.x, g.y) }
            else if (root.texts.length && !turned) root.moved(root.value >= root.maximum ? root.minimum : root.value + 1)   // a click steps a switch on
            root.released()
        }
        onCanceled: { if (root.active) { root.active = false; root.released() } }
        onPositionChanged: (m) => {
            if (!pressed || !root.active || spent) return
            const y = mapToItem(null, m.x, m.y).y
            at = root.clamp01(at + (lastY - y) / ((m.modifiers & Qt.ShiftModifier) ? 700 : 160 / Prefs.knobSensitivity))
            if (Math.abs(lastY - y) > 0) turned = true
            root.emitNorm(at)
            lastY = y
        }
        onDoubleClicked: (m) => { if (m.button === Qt.LeftButton && !root.texts.length) { spent = true; root.moved(root.def) } }
    }
    WheelHandler {
        acceptedDevices: PointerDevice.AllDevices   // wheel events from some systems (Wayland) are not reported as Mouse/TouchPad
        onWheel: (e) => {
            const step = root.isInt ? 1 / Math.max(1, root.maximum - root.minimum) : (e.modifiers & Qt.ShiftModifier) ? 0.005 : 0.025
            root.emitNorm(root.n + (e.angleDelta.y > 0 ? step : -step))
        }
    }
}
