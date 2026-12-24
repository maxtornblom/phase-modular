import QtQuick
import QtQuick.Shapes
import "routes.mjs" as Routes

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

    readonly property string line: {
        if (path !== "") return path
        if (Prefs.straightCables) return "M" + x1 + " " + y1 + "L" + x2 + " " + y2
        const h = Routes.hang(x1, y1, x2, y2)
        return "M" + x1 + " " + y1 + "C" + h[0] + " " + h[1] + " " + h[2] + " " + h[3] + " " + x2 + " " + y2
    }
    opacity: Prefs.cableAlpha

    Shape {
        // Shape sizes itself to its path, so these coordinates are in the parent's (world) space.
        preferredRendererType: Shape.CurveRenderer
        ShapePath { // its darker edge
            strokeColor: root.highlight ? Skin.canvasInk : Qt.darker(root.lineColor, root.patterned ? 3 : 1.9)
            strokeWidth: root.highlight ? 10 : 7
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
            PathSvg { path: root.line }
        }
        ShapePath {
            strokeColor: root.highlight ? Qt.lighter(root.lineColor, 1.35) : root.lineColor
            strokeWidth: root.highlight ? 6.5 : 4.6
            strokeStyle: root.patterned ? ShapePath.DashLine : ShapePath.SolidLine
            dashPattern: root.kind === "clock" ? [0.7, 2] : root.kind === "note" ? [3.3, 1.7] : root.kind === "gate" ? [1.4, 1.2] : [2, 1.7]
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
            PathSvg { path: root.line }
        }
    }
    Repeater {
        model: root.plugs ? [[root.x1, root.y1], [root.x2, root.y2]] : []
        Rectangle { // a plug over the jack: a ring in the cable's colour round the metal tip
            required property var modelData
            x: modelData[0] - 10.5; y: modelData[1] - 10.5; width: 21; height: 21; radius: 10.5
            color: root.lineColor; border.width: 1.2; border.color: Qt.darker(root.lineColor, 1.9)
            Rectangle { anchors.centerIn: parent; width: 13; height: 13; radius: 6.5; color: "#1A1B1D"; Rectangle { anchors.centerIn: parent; width: 5.4; height: 5.4; radius: 2.7; color: "#8E9093" } }
        }
    }
}
