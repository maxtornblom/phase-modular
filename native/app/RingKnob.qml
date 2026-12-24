import QtQuick
import QtQuick.Shapes

// A slim ring knob for the window: the ring shows the value, the name under it turns into the number while it is touched.
Item {
    id: root
    property string label: ""
    property alias value: hand.value
    property alias minimum: hand.minimum
    property alias maximum: hand.maximum
    property alias def: hand.def
    property alias exp: hand.exp
    property alias unit: hand.unit
    property bool strong: false              // the ring in the accent colour
    signal moved(real v)
    width: 58; height: 66
    // the older knob does the work (drag, wheel, double-click, menu), unseen
    MasterKnob { id: hand; opacity: 0; anchors.horizontalCenter: parent.horizontalCenter; label: ""; onMoved: (v) => root.moved(v) }
    HoverHandler { id: over }
    readonly property bool hot: over.hovered || hand.active
    Shape {
        id: ring
        anchors.horizontalCenter: parent.horizontalCenter; y: 4; width: 40; height: 40
        preferredRendererType: Shape.CurveRenderer
        ShapePath { strokeColor: Theme.ringOff; strokeWidth: 3.5; fillColor: "transparent"; capStyle: ShapePath.RoundCap; PathAngleArc { centerX: 20; centerY: 20; radiusX: 17.5; radiusY: 17.5; startAngle: 135; sweepAngle: 270 } }
        ShapePath { strokeColor: hand.n < 0.004 ? "transparent" : root.strong || root.hot ? Theme.accent : Theme.text; strokeWidth: 3.5; fillColor: "transparent"; capStyle: ShapePath.RoundCap; PathAngleArc { centerX: 20; centerY: 20; radiusX: 17.5; radiusY: 17.5; startAngle: 135; sweepAngle: 270 * hand.n } }
        Rectangle {
            x: 7; y: 7; width: 26; height: 26; radius: 13; color: root.hot ? Theme.hover : Theme.surface
            Rectangle { x: 12; y: 3; width: 2; height: 7; radius: 1; color: Theme.text; transform: Rotation { origin.x: 1; origin.y: 10; angle: -135 + 270 * hand.n } }
        }
    }
    Text { anchors.horizontalCenter: parent.horizontalCenter; y: 48; color: root.hot ? Theme.accent : Theme.text2; font.pixelSize: 12; font.weight: Font.Medium; text: root.hot ? hand.fmt(hand.value) : root.label }
}
