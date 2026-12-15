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
    color: mouse.pressed ? "#3a3d44" : accent ? "#ff5a1f" : mouse.containsMouse ? "#33363d" : "#2a2d33"

    Text { id: label; anchors.centerIn: parent; color: "white"; font.pixelSize: 15 }
    MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; onClicked: root.clicked() }
}
