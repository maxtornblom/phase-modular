import QtQuick

// A labelled number: drag vertically (Shift = fine), scroll, or double-click to reset. Emits `moved` with the new value.
Rectangle {
    id: root
    property string label: ""
    property real value: 0
    property real from: 0
    property real to: 100
    property real dflt: NaN
    property string suffix: ""
    signal moved(real v)

    width: 78; height: 36; radius: 8
    color: mouse.containsMouse || mouse.pressed ? Theme.hover : Theme.surface

    RackText { x: 10; y: 4; text: root.label; color: Theme.faint; font.pixelSize: 9; font.weight: Font.DemiBold }
    RackText { x: 10; y: 15; text: Math.round(root.value) + root.suffix; color: Theme.text; font.pixelSize: 15; font.weight: Font.DemiBold }

    function clamp(v) { return Math.max(from, Math.min(to, Math.round(v))) }
    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        property real y0: 0
        property real v0: 0
        onPressed: (m) => { y0 = m.y; v0 = root.value }
        onPositionChanged: (m) => { if (pressed) root.moved(root.clamp(v0 + (y0 - m.y) / (m.modifiers & Qt.ShiftModifier ? 8 : 2))) }
        onDoubleClicked: if (!isNaN(root.dflt)) root.moved(root.dflt)
        onWheel: (w) => root.moved(root.clamp(root.value + (w.angleDelta.y > 0 ? 1 : -1)))
    }
}
