import QtQuick

// A small tick box, with its label when it has one.
Item {
    id: root
    property bool on: false
    property string text: ""
    signal toggled(bool v)
    width: 18 + (text !== "" ? 8 + label.implicitWidth : 0); height: 18
    Rectangle {
        width: 18; height: 18; radius: 5
        color: root.on ? Theme.accent : m.containsMouse ? Theme.hover : Theme.surface; border.width: root.on ? 0 : 1; border.color: Theme.border
        Text { anchors.centerIn: parent; visible: root.on; text: "✓"; color: "white"; font.pixelSize: 12 }
    }
    Text { id: label; x: 26; anchors.verticalCenter: parent.verticalCenter; text: root.text; color: Theme.text2; font.pixelSize: 12 }
    MouseArea { id: m; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.toggled(!root.on) }
}
