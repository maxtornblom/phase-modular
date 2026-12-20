import QtQuick

// The drum machine's step grid: 6 lanes by the pattern length, click a cell to toggle it. Steps are numbered on top, grouped
// in fours, and the playing column is lit in the accent colour.
Item {
    id: root
    property var pattern: ({})   // {length, lanes: {kick: {w: [...], v: [...]}, ...}}
    property color color: Theme.accent
    property int playing: -1
    signal toggled(string lane, int step)

    readonly property var lanes: ["kick", "snare", "clap", "chh", "ohh", "perc"]
    property var labels: ["BD", "SD", "CP", "CH", "OH", "PC"]   // (CHORD ARP: the chord notes R 3 5 ^R ^3 ^5)
    readonly property int length: pattern.length !== undefined ? pattern.length : 16
    readonly property real gap: 4                                  // extra space between groups of four
    readonly property real cellW: (width - 28 - gap * (Math.ceil(length / 4) - 1)) / Math.max(1, length)
    readonly property int curStep: playing >= 0 ? playing % length : -1
    function cx(step) { return 26 + step * cellW + Math.floor(step / 4) * gap }

    height: 114

    Rectangle { anchors.fill: parent; anchors.topMargin: -2; anchors.bottomMargin: -4; anchors.leftMargin: -6; anchors.rightMargin: -6; radius: 6; color: Theme.well; border.width: 1; border.color: Theme.line }

    Repeater { // step numbers and their little lamps
        model: root.length
        Item {
            required property int index
            x: root.cx(index); width: root.cellW; height: 12
            RackText { anchors.horizontalCenter: parent.horizontalCenter; y: 0; text: index + 1; color: index % 4 === 0 ? Theme.text2 : Theme.faint; font.pixelSize: 8; font.weight: index % 4 === 0 ? Font.Bold : Font.Normal }
            Rectangle { anchors.horizontalCenter: parent.horizontalCenter; y: 9; width: 4; height: 4; radius: 2; color: root.curStep === index ? Theme.accent : Theme.line }
        }
    }
    Repeater {
        model: 6
        RackText { required property int index; x: 0; y: 16 + index * 16; height: 13; text: root.labels[index]; color: Theme.faint; font.pixelSize: 9; font.weight: Font.Bold; verticalAlignment: Text.AlignVCenter }
    }

    Rectangle { // playhead column
        visible: root.curStep >= 0
        x: root.cx(root.curStep) - 2; y: 12
        width: root.cellW + 3; height: 6 * 16 + 2; radius: 3
        color: Qt.rgba(1, 0.35, 0.12, 0.2)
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
            x: root.cx(step)
            y: 16 + lane * 16
            width: root.cellW - 2; height: 13; radius: 3
            color: w > 0 ? root.color : Theme.pressed
            opacity: w > 0 ? 0.4 + 0.6 * w : 1
            border.width: w > 0 ? 0 : 1; border.color: Theme.line
            HoverHandler { id: hc; cursorShape: Qt.PointingHandCursor }
            Rectangle { anchors.fill: parent; radius: 3; color: "white"; opacity: hc.hovered ? 0.22 : 0 }
            MouseArea { anchors.fill: parent; onClicked: root.toggled(root.lanes[parent.lane], parent.step) }
        }
    }
}
