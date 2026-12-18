import QtQuick
import QtQuick.Shapes

// One cable between two jacks, drawn as a GPU curve. Same hanging curve as the web app (cablePath in Cables.tsx).
Shape {
    id: root
    property real x1
    property real y1
    property real x2
    property real y2
    property color lineColor: "#f08a1c"
    property bool dashed: false
    property bool highlight: false

    readonly property real dist: Math.hypot(x2 - x1, y2 - y1)
    property string kind: ""   // audio, note, mod, clock or gate: clock cables are dotted, note cables dashed
    property int lane: 0
    opacity: Prefs.cableAlpha
    readonly property real sag: Math.min(140, dist * 0.22) + 18 + (Prefs.tidyCables ? (lane % 6) * 16 : 0)
    readonly property real dx: Math.max(30, Math.abs(x2 - x1) * 0.35)

    preferredRendererType: Shape.CurveRenderer
    // Shape sizes itself to its path, so these coordinates are in the parent's (world) space.
    ShapePath { // dark underlay for contrast
        strokeColor: "#8c000000"
        strokeWidth: 5
        fillColor: "transparent"
        capStyle: ShapePath.RoundCap
        startX: root.x1; startY: root.y1 + 2
        PathCubic {
            control1X: Prefs.straightCables ? root.x1 + (root.x2 - root.x1) / 3 : root.x1 + root.dx; control1Y: Prefs.straightCables ? root.y1 + (root.y2 - root.y1) / 3 + 2 : root.y1 + root.sag + 2
            control2X: Prefs.straightCables ? root.x1 + 2 * (root.x2 - root.x1) / 3 : root.x2 - root.dx; control2Y: Prefs.straightCables ? root.y1 + 2 * (root.y2 - root.y1) / 3 + 2 : root.y2 + root.sag + 2
            x: root.x2; y: root.y2 + 2
        }
    }
    ShapePath {
        strokeColor: root.highlight ? Qt.lighter(root.lineColor, 1.35) : root.lineColor
        strokeWidth: root.highlight ? 4.5 : 3
        strokeStyle: root.dashed || root.kind === "clock" || root.kind === "note" || root.kind === "gate" ? ShapePath.DashLine : ShapePath.SolidLine
        dashPattern: root.kind === "clock" ? [0.7, 2] : root.kind === "note" ? [3.3, 1.7] : root.kind === "gate" ? [1.4, 1.2] : [2, 1.7]
        fillColor: "transparent"
        capStyle: ShapePath.RoundCap
        startX: root.x1; startY: root.y1
        PathCubic {
            control1X: Prefs.straightCables ? root.x1 + (root.x2 - root.x1) / 3 : root.x1 + root.dx; control1Y: Prefs.straightCables ? root.y1 + (root.y2 - root.y1) / 3 : root.y1 + root.sag
            control2X: Prefs.straightCables ? root.x1 + 2 * (root.x2 - root.x1) / 3 : root.x2 - root.dx; control2Y: Prefs.straightCables ? root.y1 + 2 * (root.y2 - root.y1) / 3 : root.y2 + root.sag
            x: root.x2; y: root.y2
        }
    }
}
