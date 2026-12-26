import QtQuick
import QtQuick.Controls
import "lettering.mjs" as Lettering

// A knob seen from above: a fluted body with a printed scale (art/knob-*, art/big-*) and a pointer line that turns. A switch
// of a few positions is a chicken-head pointer with a dot at each stop. The pictures are drawn by scripts/draw-rack-art.py,
// one set per finish; `finish`, `lettering` and `pointer` pick the colours (the defaults suit the charcoal window).
// Drag vertically (Shift = fine), wheel, double-click = default.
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
    property color color: Skin.text2
    property bool hero: false            // the main knob: drawn bigger
    property string finish: "plain"      // which set of pictures: a family of Skin.finishes, or "plain"
    property color lettering: Skin.text2    // lettering and dots
    property color pointer: Skin.ringOn // the line on the cap
    signal moved(real v)
    signal pressedDown
    signal released
    signal menuRequested(real sx, real sy)   // right button: the owner opens the knob's menu
    property bool automated: false           // a dot in the corner
    // panels with a face of their own: a knob of this radius (0 = the usual sizes)
    property real dial: 0
    property color ring: "transparent"       // (not drawn in this look)
    property bool labelAbove: false
    property bool listOnClick: false         // a switch of many positions: a click opens the list (menuRequested) instead of stepping
    property string face: ""                 // on a module panel: "knob", "hero" (the main one) or "big"
    readonly property bool selector: face !== "" && texts.length > 0 && texts.length <= 7   // few positions: a dot at each
    readonly property bool bipolar: minimum < 0 && maximum > 0 && !exp
    property var texts: []                   // names of the positions of a switch drawn as a dial
    property real ghost: NaN                 // the automation value right now (a marker on the arc while the song plays), NaN = none

    objectName: "knob"
    width: dial > 0 ? Math.max(66, 2 * dial + 40) : face === "hero" ? 86 : face === "big" ? 70 : face !== "" ? 58 : 54
    height: dial > 0 ? 2 * dial + 42 : face !== "" ? cy + trackR + 16 : 66
    property bool active: false

    readonly property real n: clamp01(exp ? Math.log(value / minimum) / Math.log(maximum / minimum) : (value - minimum) / (maximum - minimum))
    readonly property real cx: width / 2
    readonly property real cy: dial > 0 ? dial + 14 : face === "hero" ? 44 : face === "big" ? 36 : face !== "" ? 28 : hero ? 24 : 19
    readonly property real bodyR: dial > 0 ? dial * 0.88 : face === "hero" ? 30 : face === "big" ? 23.5 : hero ? 19 : 15.6
    readonly property bool large: bodyR > 20
    readonly property real trackR: bodyR * (large ? 1.32 : 1.42)      // out to the ends of the scale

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

    Image { // the body with its shadow and scale: a shared picture
        readonly property real size: root.large ? 84 * root.bodyR / 30 : 48 * root.bodyR / 15.6
        x: root.cx - size / 2; y: root.cy - size / 2; width: size; height: size
        source: "art/" + (root.selector ? "skirt-" : root.large ? "big-" : "knob-") + root.finish + ".png"
        mipmap: true
    }
    Image { // the pointer of a selector
        visible: root.selector
        readonly property real size: 48 * root.bodyR / 15.6
        x: root.cx - size / 2; y: root.cy - size / 2; width: size; height: size
        source: root.selector ? "art/head-" + root.finish + ".png" : ""
        mipmap: true; antialiasing: true
        rotation: -135 + 270 * root.n
    }
    Item { // the pointer line, from near the middle to the rim
        visible: !root.selector
        x: root.cx; y: root.cy
        rotation: -135 + 270 * root.n
        Rectangle { antialiasing: true; width: Math.max(2.3, root.bodyR * 0.1); x: -width / 2; y: -root.bodyR * 0.97; height: root.bodyR * 0.72; radius: width * 0.3; color: root.pointer }
    }
    Repeater { // a selector's positions
        model: root.selector ? root.texts : []
        Rectangle {
            required property string modelData
            required property int index
            readonly property real a: (-135 + 270 * index / Math.max(1, root.texts.length - 1)) * Math.PI / 180
            readonly property bool on: index === Math.round(root.value)
            width: on ? 4 : 2.6; height: width; radius: width / 2
            x: root.cx + Math.sin(a) * (root.bodyR + 5) - width / 2; y: root.cy - Math.cos(a) * (root.bodyR + 5) - height / 2
            color: root.lettering; opacity: on ? 1 : 0.7
        }
    }
    Item { // ghost marker: where the automation lane is right now
        visible: !isNaN(root.ghost)
        x: root.cx; y: root.cy
        rotation: -135 + 270 * root.ghostN
        Rectangle { x: -3.5; y: -root.bodyR - 6; width: 7; height: 9; radius: 2; color: Skin.led; border.width: 1; border.color: Skin.ink }
    }
    Rectangle { // automated: a small lamp
        objectName: "knob-auto-dot"
        visible: root.automated
        width: 8; height: 8; radius: 4
        x: root.cx + root.bodyR * 0.85; y: root.cy - root.bodyR * 0.85 - 8
        color: Skin.led; border.width: 1.5; border.color: Skin.ink
    }
    RackText {
        y: root.labelAbove ? root.cy - root.trackR - 15 : root.cy + (root.face !== "" || root.dial > 0 ? root.trackR + 0.5 : root.bodyR + 5); width: root.width
        horizontalAlignment: Text.AlignHCenter
        text: Lettering.sentence(root.active || area.containsMouse ? root.fmt(root.value) : root.label)
        color: root.lettering
        font.pixelSize: 11
        font.weight: Font.DemiBold
        elide: Text.ElideRight
    }

    MouseArea {
        id: area
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        hoverEnabled: true
        cursorShape: Qt.SizeVerCursor
        ToolTip.visible: containsMouse && !pressed && root.help !== ""
        ToolTip.delay: 700
        ToolTip.text: Lettering.sentence(root.label) + ": " + Lettering.sentence(root.fmt(root.value)) + "\n" + root.help + "\nDrag or scroll to change, double-click to reset"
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
