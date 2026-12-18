import QtQuick

// The drum machine's step grid: 6 lanes by the pattern length, click a cell to toggle it. The playing step is lit.
Item {
    id: root
    property var pattern: ({})   // {length, lanes: {kick: {w: [...], v: [...]}, ...}}
    property color color: "#ff6b6b"
    property int playing: -1
    signal toggled(string lane, int step)

    readonly property var lanes: ["kick", "snare", "clap", "chh", "ohh", "perc"]
    readonly property var labels: ["BD", "SD", "CP", "CH", "OH", "PC"]
    readonly property int length: pattern.length !== undefined ? pattern.length : 16
    readonly property real cellW: (width - 24) / Math.max(1, length)

    height: 6 * 14 - 2

    Repeater {
        model: 6
        RackText { required property int index; x: 0; y: index * 14; height: 12; text: root.labels[index]; color: Theme.faint; font.pixelSize: 10; verticalAlignment: Text.AlignVCenter }
    }

    Rectangle { // playhead column
        visible: root.playing >= 0
        x: 24 + (root.playing % root.length) * root.cellW; y: -1
        width: root.cellW - 1; height: root.height + 2; radius: 2
        color: "#24ffffff"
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
            x: 24 + step * root.cellW
            y: lane * 14
            width: root.cellW - 2; height: 12; radius: 2
            color: w > 0 ? root.color : (step % 4 === 0 ? Theme.pressed : Theme.selected)
            opacity: w > 0 ? 0.25 + 0.75 * w : 1
            HoverHandler { id: hc; cursorShape: Qt.PointingHandCursor }
            Rectangle { anchors.fill: parent; radius: 2; color: "white"; opacity: hc.hovered ? 0.22 : 0 }
            MouseArea { anchors.fill: parent; onClicked: root.toggled(root.lanes[parent.lane], parent.step) }
        }
    }
}
