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
        spacing: root.size * 0.4
        anchors.verticalCenter: parent.verticalCenter
        Item {
            // the mark is drawn in a 34 x 24 box (room for the stroke) and scaled to the requested height
            width: 34 * root.size / 24; height: root.size
            anchors.verticalCenter: parent.verticalCenter
            Shape {
                width: 34; height: 24
                scale: root.size / 24; transformOrigin: Item.TopLeft
                antialiasing: true
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    strokeColor: Qt.rgba(Theme.text.r, Theme.text.g, Theme.text.b, 0.85); strokeWidth: 3; fillColor: "transparent"; capStyle: ShapePath.RoundCap
                    PathSvg { path: "M2 12 C7 24 12 24 17 12 C22 0 27 0 32 12" }
                }
                ShapePath {
                    strokeColor: Theme.accent; strokeWidth: 3; fillColor: "transparent"; capStyle: ShapePath.RoundCap
                    PathSvg { path: "M2 12 C7 0 12 0 17 12 C22 24 27 24 32 12" }
                }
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
