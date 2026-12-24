import QtQuick

// The drum machine's step grid: 6 lanes by the pattern length, click a cell to toggle it. Steps are numbered on top, grouped
// in fours, with a lamp bar that lights as the step plays.
Item {
    id: root
    property var pattern: ({})   // {length, lanes: {kick: {w: [...], v: [...]}, ...}}
    property color color: Skin.accent
    property int playing: -1
    property color mark: Skin.lit   // the step playing now
    signal toggled(string lane, int step)

    readonly property var lanes: ["kick", "snare", "clap", "chh", "ohh", "perc"]
    property var labels: ["BD", "SD", "CP", "CH", "OH", "PC"]   // (CHORD ARP: the chord notes R 3 5 ^R ^3 ^5)
    readonly property int length: pattern.length !== undefined ? pattern.length : 16
    readonly property real gap: 6                                  // extra space between groups of four
    readonly property real cellW: (width - 28 - gap * (Math.ceil(length / 4) - 1)) / Math.max(1, length)
    readonly property int curStep: playing >= 0 ? playing % length : -1
    readonly property real laneH: (height - 24) / 6
    function cx(step) { return 28 + step * cellW + Math.floor(step / 4) * gap }

    Repeater { // step numbers and their lamps
        model: root.length
        Item {
            required property int index
            x: root.cx(index); width: root.cellW
            RackText { anchors.horizontalCenter: parent.horizontalCenter; y: 0; text: index + 1; color: index % 4 === 0 ? Skin.text : Skin.dim; font.pixelSize: 10; font.weight: Font.Bold }
            Rectangle { x: parent.width / 2 - 4; y: 14; width: 6; height: 5; radius: 2.5; color: root.curStep === index ? Skin.led : Skin.cell }
        }
    }
    Repeater {
        model: 6
        Item {
            required property int index
            y: 24 + index * root.laneH; width: root.width; height: root.laneH
            RackText { x: 0; height: parent.height; text: root.labels[index]; color: Skin.text; font.pixelSize: 11; font.weight: Font.DemiBold; verticalAlignment: Text.AlignVCenter }
        }
    }
    Repeater {
        model: root.length * 6
        Rectangle {
            required property int index
            readonly property int step: index % root.length
            readonly property int lane: Math.floor(index / root.length)
            readonly property real w: {
                const l = root.pattern.lanes ? root.pattern.lanes[root.lanes[lane]] : null
                return l && l.w ? l.w[step] : 0
            }
            readonly property bool now: root.curStep === step
            x: root.cx(step) + 1
            y: 24 + lane * root.laneH + 3
            width: root.cellW - 3; height: root.laneH - 6; radius: 2.5
            color: hc.hovered || now ? Skin.cellLine : Skin.cell
            Rectangle { anchors.fill: parent; radius: 2.5; color: parent.now ? root.mark : Skin.cellOn; opacity: parent.w > 0 ? 0.35 + 0.65 * parent.w : 0 }   // how likely / loud the step is
            HoverHandler { id: hc; cursorShape: Qt.PointingHandCursor }
            MouseArea { anchors.fill: parent; onClicked: root.toggled(root.lanes[parent.lane], parent.step) }
        }
    }
}
