import QtQuick

// One module: a flat panel with an accent bar, a title and its jacks. Knobs and widgets come in later steps.
Rectangle {
    id: root
    required property var info // {id, type, label, color, x, y, w, h, ports: [{id, label, dir, type, x, y}]}
    property var engine // emits activity(id, value)

    property real glow: 0   // 1 right after the module does something, fades to 0
    property int value: -1  // last event value: the step, or the beat for the clock
    readonly property bool hasSteps: ["drums", "bass", "lead", "sequencer"].indexOf(info.type) >= 0

    NumberAnimation { id: fade; target: root; property: "glow"; from: 1; to: 0; duration: 240; easing.type: Easing.OutQuad }
    Connections {
        target: root.engine
        function onActivity(id, v) {
            if (id !== root.info.id) return
            root.value = v
            fade.restart()
        }
    }

    x: info.x
    y: info.y
    width: info.w
    height: info.h
    radius: 6
    color: "#23262b"
    border.width: 1
    border.color: "#3a3d44"

    readonly property var signalColors: ({ audio: "#f08a1c", note: "#1f9fd0", mod: "#9a5fd0", clock: "#2fae55" })

    Rectangle { // accent bar along the top edge
        x: 10; y: -1; width: parent.width - 20; height: 3
        radius: 2
        color: info.color
    }

    Rectangle { // activity LED
        x: 12; y: 12; width: 8; height: 8; radius: 4
        color: info.color
        opacity: 0.18 + 0.82 * root.glow
    }

    Row { // the 16 steps; the playing one is lit
        visible: root.hasSteps
        x: 12; y: root.height - 22; spacing: 2
        Repeater {
            model: 16
            Rectangle {
                required property int index
                width: (root.width - 24 - 15 * 2) / 16; height: 8; radius: 2
                color: root.value >= 0 && index === root.value % 16 ? root.info.color : "#33363d"
            }
        }
    }

    Row { // the clock's four beats
        visible: root.info.type === "clock"
        x: 12; y: root.height - 22; spacing: 6
        Repeater {
            model: 4
            Rectangle {
                required property int index
                width: 10; height: 10; radius: 5
                color: root.value === index ? root.info.color : "#33363d"
            }
        }
    }

    Text {
        anchors { right: parent.right; rightMargin: 12; top: parent.top; topMargin: 8 }
        text: info.label.toLowerCase()
        color: "#f0f0f0"
        font.pixelSize: 14
        font.weight: Font.DemiBold
    }

    // Stress test (--knobs): about as many knob-like items as a real module will carry (cap, pointer, label per knob).
    Repeater {
        model: Qt.application.arguments.indexOf("--knobs") >= 0 ? Math.min(20, Math.floor((root.width - 24) / 52) * Math.floor((root.height - 70) / 56)) : 0
        Item {
            required property int index
            readonly property int perRow: Math.floor((root.width - 24) / 52)
            x: 14 + (index % perRow) * 52
            y: 40 + Math.floor(index / perRow) * 56
            width: 44; height: 50
            Rectangle { x: 5; y: 0; width: 34; height: 34; radius: 17; color: "#1d1f23"; border.width: 2; border.color: "#3a3d44" }
            Rectangle { x: 21; y: 4; width: 2; height: 12; radius: 1; color: root.info.color; transformOrigin: Item.Bottom; rotation: -120 + 240 * ((index * 37) % 100) / 100 }
            Text { y: 38; width: 44; horizontalAlignment: Text.AlignHCenter; text: "KNOB" + index; color: "#7d8089"; font.pixelSize: 8 }
        }
    }

    Repeater {
        model: info.ports
        Rectangle { // jack
            required property var modelData
            x: modelData.x - 7
            y: modelData.y - 7
            width: 14; height: 14; radius: 7
            color: "#0a0a0c"
            border.width: 2.5
            border.color: Qt.darker(root.signalColors[modelData.type], 1.6)
            Rectangle { // signal light: output jacks glow when their module is active
                anchors.centerIn: parent
                width: 8; height: 8; radius: 4
                color: root.signalColors[modelData.type]
                opacity: modelData.dir === "out" ? root.glow : 0
            }
        }
    }
}
