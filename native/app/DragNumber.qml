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

    height: 28; width: Math.max(64, row.implicitWidth + 22); radius: 8
    color: mouse.containsMouse || mouse.pressed ? Theme.hover : Theme.surface

    Row {
        id: row
        anchors.centerIn: parent; spacing: 6
        Text { visible: root.label !== ""; anchors.verticalCenter: parent.verticalCenter; text: root.label; color: Theme.dim; font.pixelSize: 11 }
        Text { anchors.verticalCenter: parent.verticalCenter; text: Math.round(root.value) + root.suffix; color: Theme.text; font.pixelSize: 12; font.weight: Font.DemiBold }
    }

    function clamp(v) { return Math.max(from, Math.min(to, Math.round(v))) }
    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true; cursorShape: Qt.SizeVerCursor
        property real y0: 0
        property real v0: 0
        property bool spent: false    // it was double-clicked: the rest of this press turns nothing
        onPressed: (m) => { y0 = m.y; v0 = root.value; spent = false }
        onPositionChanged: (m) => { if (pressed && !spent) root.moved(root.clamp(v0 + (y0 - m.y) / (m.modifiers & Qt.ShiftModifier ? 8 : 2))) }
        onDoubleClicked: if (!isNaN(root.dflt)) { spent = true; root.moved(root.dflt) }
        onWheel: (w) => root.moved(root.clamp(root.value + (w.angleDelta.y > 0 ? 1 : -1)))
    }
}
