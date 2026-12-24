import QtQuick
import QtQuick.Shapes

// The print on the two acid panels: frames round the groups of small knobs, a line from the big cutoff down to its jack, the
// field under the outputs. The controls are placed by OWN in src/core/faces.ts (the numbers here follow it) and drawn by ModuleBox.
Item {
    id: face
    property string type: "acid"
    readonly property bool synth: type === "acid"
    property color lettering: Skin.ink
    property color field: Skin.ink

    Shape {
        visible: face.synth
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: face.lettering; strokeWidth: 1.2; fillColor: "transparent"; joinStyle: ShapePath.RoundJoin
            PathSvg {
                path: "M102 276H36Q30 276 30 282V414Q30 420 36 420H240Q246 420 246 414V282Q246 276 240 276H174 "
                    + "M406 276H326Q320 276 320 282V414Q320 420 326 420H530Q536 420 536 414V282Q536 276 530 276H448 "
                    + "M280 196V428"
            }
        }
    }
    RackText { visible: face.synth; x: 98; width: 80; y: 268; horizontalAlignment: Text.AlignHCenter; text: "Envelope"; color: face.lettering; font.pixelSize: 12; font.weight: Font.DemiBold }
    RackText { visible: face.synth; x: 387; width: 80; y: 268; horizontalAlignment: Text.AlignHCenter; text: "Tone"; color: face.lettering; font.pixelSize: 12; font.weight: Font.DemiBold }
    Rectangle { x: face.synth ? 467 : 426; y: 426; width: face.synth ? 60 : 194; height: 54; radius: 4; color: face.field }   // under the outputs
}
