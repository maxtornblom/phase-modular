import QtQuick

// One stacked panel: a rounded frame with a slim header (title, close) over its content, like the web app's panels.
Rectangle {
    id: root
    property string title: ""
    objectName: "frame-" + (title === "" ? "racks" : title.toLowerCase())
    property bool bare: false          // no header (the rack)
    signal closeRequested
    default property alias content: body.data

    radius: 12
    color: bare ? Theme.panel : Theme.bg
    border.width: bare ? 1 : 0; border.color: Theme.line
    clip: true

    Item {
        id: head
        visible: !root.bare
        width: parent.width; height: root.bare ? 0 : 34
        Text { x: 12; anchors.verticalCenter: parent.verticalCenter; text: root.title; color: Theme.text; font.pixelSize: 15; font.weight: Font.DemiBold }
        Icon {
            anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter; name: "x"; size: 13; color: xm.containsMouse ? Theme.accent : Theme.dim
            MouseArea { id: xm; anchors.fill: parent; anchors.margins: -8; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.closeRequested() }
        }
    }
    Item { id: body; y: head.height; width: parent.width; height: parent.height - head.height; clip: true }
}
