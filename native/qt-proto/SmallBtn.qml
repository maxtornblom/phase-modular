import QtQuick

// A compact toolbar button; `checked` shows the active state, `enabled: false` greys it out.
Rectangle {
    id: root
    property alias text: label.text
    property bool checked: false
    signal clicked

    width: Math.max(40, label.implicitWidth + 20)
    height: 28
    radius: 6
    opacity: enabled ? 1 : 0.4
    color: checked ? "#ff5a1f" : mouse.containsMouse && enabled ? Theme.hover : Theme.surface2

    Text { id: label; anchors.centerIn: parent; color: root.checked ? "white" : Theme.text; font.pixelSize: 12; font.weight: Font.DemiBold }
    MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; enabled: root.enabled; onClicked: root.clicked() }
}
