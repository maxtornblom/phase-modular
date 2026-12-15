import QtQuick

// One stacked panel: a rounded frame with a slim header (title, close) over its content, like the web app's panels.
Rectangle {
    id: root
    property string title: ""
    property bool bare: false          // no header (the rack)
    signal closeRequested
    default property alias content: body.data

    radius: 10
    color: Theme.panel
    border.width: 1; border.color: Theme.line
    clip: true

    Item {
        id: head
        visible: !root.bare
        width: parent.width; height: root.bare ? 0 : 26
        Text { x: 10; anchors.verticalCenter: parent.verticalCenter; text: root.title; color: Theme.dim; font.pixelSize: 11; font.letterSpacing: 1.3 }
        Text { anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter; text: "×"; color: xm.containsMouse ? Theme.text : Theme.dim; font.pixelSize: 16
            MouseArea { id: xm; anchors.fill: parent; anchors.margins: -6; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.closeRequested() } }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.line }
    }
    Item { id: body; y: head.height; width: parent.width; height: parent.height - head.height; clip: true }
}
