import QtQuick

// A flat button for the prototype's top strip.
Rectangle {
    id: root
    property alias text: label.text
    property bool accent: false
    signal clicked

    width: Math.max(64, label.implicitWidth + 24)
    height: 36
    radius: 8
    color: mouse.pressed ? Theme.pressed : accent ? "#ff5a1f" : mouse.containsMouse ? Theme.hover : Theme.surface2

    Text { id: label; anchors.centerIn: parent; color: root.accent ? "white" : Theme.text; font.pixelSize: 15 }
    MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.clicked() }
}
