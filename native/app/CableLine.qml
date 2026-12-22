import QtQuick
import QtQuick.Shapes

// One cable between two jacks, drawn as a GPU curve: hanging, straight, or along the lanes given in `path` (routes.mjs).
Item {
    id: root
    property real x1
    property real y1
    property real x2
    property real y2
    property string path: ""   // an SVG path in rack units; empty = hanging or straight
    property color lineColor: "#f08a1c"
    property bool dashed: false
    property bool plugs: true          // the coloured ends in the jacks
    property bool highlight: false
    property string kind: ""           // audio, note, mod, clock or gate: told apart by the dashes when cables are coloured by signal
    readonly property bool patterned: dashed || (!Prefs.ownCableColors && (kind === "clock" || kind === "note" || kind === "gate"))

    readonly property real sag: Math.min(170, Math.hypot(x2 - x1, y2 - y1) * 0.3) + 30
    readonly property string line: {
        if (path !== "") return path
        if (Prefs.straightCables) return "M" + x1 + " " + y1 + "L" + x2 + " " + y2
        const dx = (x2 - x1) * 0.25
        return "M" + x1 + " " + y1 + "C" + (x1 + dx) + " " + (y1 + sag) + " " + (x2 - dx) + " " + (y2 + sag) + " " + x2 + " " + y2
    }
    opacity: Prefs.cableAlpha

    Shape {
        // Shape sizes itself to its path, so these coordinates are in the parent's (world) space.
        preferredRendererType: Shape.CurveRenderer
        ShapePath { // a soft shadow for contrast
            strokeColor: Theme.light ? (root.path !== "" ? "#40000000" : "#5c000000") : "#8c000000"
            strokeWidth: 5
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
            PathSvg { path: root.line }
        }
        ShapePath {
            strokeColor: root.highlight ? Qt.lighter(root.lineColor, 1.35) : root.lineColor
            strokeWidth: root.highlight ? 4.5 : 3
            strokeStyle: root.patterned ? ShapePath.DashLine : ShapePath.SolidLine
            dashPattern: root.kind === "clock" ? [0.7, 2] : root.kind === "note" ? [3.3, 1.7] : root.kind === "gate" ? [1.4, 1.2] : [2, 1.7]
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
            PathSvg { path: root.line }
        }
    }
    Repeater {
        model: root.plugs ? [[root.x1, root.y1], [root.x2, root.y2]] : []
        Rectangle { required property var modelData; x: modelData[0] - 5; y: modelData[1] - 5; width: 10; height: 10; radius: 5; color: root.lineColor; Rectangle { anchors.centerIn: parent; width: 4; height: 4; radius: 2; color: "#99000000" } }
    }
}
