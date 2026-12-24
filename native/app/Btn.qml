import QtQuick

// A button in a popup window, flat like those of the top bar; `accent` is the one thing the window is for.
Rectangle {
    id: root
    property alias text: label.text
    property bool accent: false
    signal clicked

    width: Math.max(64, label.implicitWidth + 24)
    height: 30
    radius: 8
    opacity: enabled ? 1 : 0.4
    color: accent ? (mouse.pressed ? "#d9460f" : mouse.containsMouse ? "#ff7340" : Theme.accent) : mouse.pressed ? Theme.pressed : mouse.containsMouse ? Theme.hover : Theme.surface

    Text { id: label; anchors.centerIn: parent; color: root.accent ? "white" : Theme.text; font.pixelSize: 12; font.weight: root.accent ? Font.DemiBold : Font.Medium }
    MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.clicked() }
}
