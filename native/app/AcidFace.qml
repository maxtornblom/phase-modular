import QtQuick
import QtQuick.Shapes

// The acid synth's own panel: black, a big CUTOFF in the middle with its line down to the CUT jack, the filter envelope on
// the left, resonance and accent on the right, small MODS and TONE knobs below. The controls themselves are placed by
// FACES in src/core/moduleSpecs.ts (the numbers here follow it) and drawn by ModuleBox.
Item {
    id: face
    property string type: "acid"
    readonly property bool synth: type === "acid"
    property real glow: 0
    property bool square: false
    readonly property color ink: "#f1efe8"

    RackText { x: 16; y: 12; text: "PHASE"; color: Theme.dim; font.pixelSize: 11; font.weight: Font.Bold; font.letterSpacing: 2.2 }
    RackText { anchors.horizontalCenter: parent.horizontalCenter; y: 7; text: face.synth ? "ACID SYNTH" : "ACID SEQ"; color: face.ink; font.pixelSize: 19; font.weight: Font.Medium; font.letterSpacing: 3.4 }
    Row { // lit by each note
        anchors { right: parent.right; rightMargin: 16 }
        y: 9; spacing: 6
        RackText { anchors.verticalCenter: parent.verticalCenter; text: "GATE"; color: face.ink; font.pixelSize: 9; font.weight: Font.Bold; font.letterSpacing: 0.6 }
        Rectangle {
            width: 16; height: 16; radius: 8; color: "#3a1510"; border.width: 2; border.color: "#7d7a74"
            Rectangle { anchors.centerIn: parent; width: 10; height: 10; radius: 5; color: Theme.accent; opacity: 0.25 + 0.75 * face.glow }
        }
    }

    Shape { // the wave under the title: the oscillator's shape
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: face.ink; strokeWidth: 1.6; fillColor: "transparent"; joinStyle: ShapePath.RoundJoin
            PathSvg {
                path: {
                    let d = "M16 40"
                    for (let x = 16; x <= face.width - 36; x += 20) d += face.square ? "V36H" + (x + 10) + "V43H" + (x + 20) : "L" + (x + 17) + " 36L" + (x + 20) + " 43"
                    return d
                }
            }
        }
    }

    Shape { // lines: envelope pair, resonance pair, cutoff to its jack, section brackets
        visible: face.synth
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: face.ink; strokeWidth: 1.2; fillColor: "transparent"
            PathSvg {
                path: "M52 112H30V214H60 M52 116H34V210H60 M52 120H38V206H60 "
                    + "M500 112H522V214H492 M500 116H518V210H492 M500 120H514V206H492 "
                    + "M276 222V430 "
                    + "M20 284V276H26 M74 276H254V284 M298 284V276H480 M526 276H532V284"
            }
        }
        ShapePath {
            strokeColor: "transparent"; fillColor: face.ink
            PathAngleArc { centerX: 276; centerY: 220; radiusX: 3; radiusY: 3; startAngle: 0; sweepAngle: 360 }
        }
    }
    RackText { visible: face.synth; x: 30; y: 269; text: "MODS"; color: face.ink; font.pixelSize: 11; font.weight: Font.Bold; font.letterSpacing: 1.2 }
    RackText { visible: face.synth; x: 484; y: 269; text: "TONE"; color: face.ink; font.pixelSize: 11; font.weight: Font.Bold; font.letterSpacing: 1.2 }

    PanelPlate { x: face.synth ? 463 : 424; y: 424; width: face.synth ? 60 : 194; height: 62; fill: face.ink; line: face.ink }   // the outputs' plate
    Rectangle { // the sequencer's maker's plate
        visible: !face.synth
        x: 200; y: 424; width: 204; height: 62; radius: 4; color: "transparent"; border.width: 1; border.color: "#6b6962"
        RackText { anchors.centerIn: parent; text: "SIXTEEN STEPS"; color: face.ink; font.pixelSize: 10; font.weight: Font.Bold; font.letterSpacing: 1.6 }
    }
}
