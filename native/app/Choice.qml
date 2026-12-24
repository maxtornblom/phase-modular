import QtQuick

// A drop-down: click to pick from `options` ([{value, label}]); the list is drawn by the shared ContextMenu.
Rectangle {
    id: root
    property var options: []
    property var current
    property var menu
    signal picked(var value)
    readonly property string shown: { for (const o of options) if (o.value === current) return o.label; return "" }

    width: Math.min(280, Math.max(110, txt.implicitWidth + 36)); height: 28; radius: 8
    color: mouse.containsMouse ? Theme.hover : Theme.surface

    Text { id: txt; x: 10; anchors.verticalCenter: parent.verticalCenter; width: root.width - 34; elide: Text.ElideRight; text: root.shown; color: Theme.text; font.pixelSize: 12; font.weight: Font.Medium }
    Icon { anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter; name: "chevron"; size: 12; color: Theme.dim }
    MouseArea {
        id: mouse
        anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
        onClicked: {
            const g = root.mapToItem(null, 0, root.height + 2)
            root.menu.open(g.x, g.y, root.options.map(o => ({ label: o.label, checked: o.value === root.current, run: () => root.picked(o.value) })))
        }
    }
}
