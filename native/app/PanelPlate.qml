import QtQuick
import QtQuick.Shapes

// The plate a module's output jacks stand on: a block with its top left corner cut off.
Item {
    id: root
    property color fill: Theme.plate
    property color line: Theme.plateLine
    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: root.line; strokeWidth: 1.4; fillColor: root.fill; joinStyle: ShapePath.RoundJoin
            startX: 13; startY: 0
            PathLine { x: root.width - 3; y: 0 }
            PathQuad { x: root.width; y: 3; controlX: root.width; controlY: 0 }
            PathLine { x: root.width; y: root.height - 3 }
            PathQuad { x: root.width - 3; y: root.height; controlX: root.width; controlY: root.height }
            PathLine { x: 3; y: root.height }
            PathQuad { x: 0; y: root.height - 3; controlX: 0; controlY: root.height }
            PathLine { x: 0; y: 13 }
            PathLine { x: 13; y: 0 }
        }
    }
}
