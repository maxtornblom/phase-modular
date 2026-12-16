import QtQuick
import QtQuick.Shapes
import Phase

// The PHASE mark: two sine waves a half-turn out of phase, with the name beside it.
Item {
    id: root
    property real size: 20              // height of the mark
    property bool withName: true
    property color nameColor: Theme.text
    implicitWidth: row.implicitWidth
    implicitHeight: size

    Row {
        id: row
        spacing: root.size * 0.45
        anchors.verticalCenter: parent.verticalCenter
        Shape {
            width: root.size * 1.7; height: root.size
            preferredRendererType: Shape.CurveRenderer
            anchors.verticalCenter: parent.verticalCenter
            layer.enabled: true; layer.samples: 4
            transform: Scale { xScale: root.size * 1.7 / 34; yScale: root.size / 20 }
            ShapePath {
                strokeColor: Qt.rgba(Theme.text.r, Theme.text.g, Theme.text.b, 0.85); strokeWidth: 3; fillColor: "transparent"; capStyle: ShapePath.RoundCap
                PathSvg { path: "M2 10 C7 22 12 22 17 10 C22 -2 27 -2 32 10" }
            }
            ShapePath {
                strokeColor: Theme.accent; strokeWidth: 3; fillColor: "transparent"; capStyle: ShapePath.RoundCap
                PathSvg { path: "M2 10 C7 -2 12 -2 17 10 C22 22 27 22 32 10" }
            }
        }
        Text {
            visible: root.withName
            anchors.verticalCenter: parent.verticalCenter
            text: "PHASE"; color: root.nameColor
            font.pixelSize: root.size * 0.7; font.weight: Font.Bold; font.letterSpacing: root.size * 0.12
        }
    }
}
