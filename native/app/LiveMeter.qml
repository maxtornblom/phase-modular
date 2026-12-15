import QtQuick

// A thin bar under a module's title: the LFO's output (-1..1, from the middle) or the compressor's gain reduction (from the left).
Item {
    id: root
    property var engine
    property string moduleId
    property string mode: "bipolar"   // or "reduction"
    property color color: "#ffffff"
    property real value: 0
    height: 6

    FrameAnimation { running: root.visible; onTriggered: root.value = root.engine ? root.engine.meter(root.moduleId) : 0 }

    Rectangle { anchors.fill: parent; radius: 3; color: Theme.surface2 }
    Rectangle {
        radius: 3; color: root.color
        height: parent.height
        readonly property real c: Math.max(-1, Math.min(1, root.value))
        x: root.mode === "bipolar" ? parent.width * (0.5 + Math.min(0, c) * 0.5) : 0
        width: root.mode === "bipolar" ? parent.width * Math.abs(c) * 0.5 : parent.width * Math.min(1, Math.max(0, -root.value / 24))
    }
}
