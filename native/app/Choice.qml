import QtQuick

// A labelled drop-down: click to pick from `options` ([{value, label}]); the list is drawn by the shared ContextMenu.
Rectangle {
    id: root
    property string label: ""
    property var options: []
    property var current
    property var menu
    signal picked(var value)
    readonly property string shown: { for (const o of options) if (o.value === current) return o.label; return "" }

    width: Math.min(300, Math.max(72, txt.implicitWidth + 36)); height: 36; radius: 8
    color: mouse.containsMouse ? Theme.hover : Theme.surface

    RackText { x: 10; y: 4; text: root.label; color: Theme.faint; font.pixelSize: 12; font.weight: Font.DemiBold }
    RackText { id: txt; x: 10; y: root.label === "" ? 9 : 15; width: root.width - 36; elide: Text.ElideRight; text: root.shown; color: Theme.text; font.pixelSize: 15; font.weight: Font.DemiBold }
    RackText { anchors.right: parent.right; anchors.rightMargin: 8; y: root.label === "" ? 9 : 15; text: "▾"; color: Theme.faint; font.pixelSize: 12 }
    MouseArea {
        id: mouse
        anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
        onClicked: {
            const g = root.mapToItem(null, 0, root.height + 2)
            root.menu.open(g.x, g.y, root.options.map(o => ({ label: o.label, checked: o.value === root.current, run: () => root.picked(o.value) })))
        }
    }
}
