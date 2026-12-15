import QtQuick

// The module list on the left: click to add a module in the middle of the rack. (Drag-to-place comes later.)
Rectangle {
    id: root
    property var generators: []
    property var effects: []
    property bool masterView: false   // the master chain only takes effects
    signal add(string type)

    color: "#202226"
    border.width: 0

    Flickable {
        anchors.fill: parent
        contentHeight: col.height + 20
        clip: true
        Column {
            id: col
            x: 10; y: 10; width: root.width - 20
            spacing: 2

            Repeater {
                model: [{ h: "Generators", list: root.masterView ? [] : root.generators }, { h: "Effects", list: root.effects }]
                Column {
                    required property var modelData
                    width: col.width
                    visible: modelData.list.length > 0
                    Text { text: modelData.h.toUpperCase(); color: "#6a6e76"; font.pixelSize: 10; font.letterSpacing: 1; height: 26; verticalAlignment: Text.AlignVCenter }
                    Repeater {
                        model: modelData.list
                        Rectangle {
                            required property var modelData
                            width: col.width; height: 30; radius: 6
                            color: m.containsMouse ? "#2e3136" : "transparent"
                            Rectangle { x: 6; y: 7; width: 4; height: 16; radius: 2; color: modelData.color }
                            Text { x: 20; anchors.verticalCenter: parent.verticalCenter; text: modelData.label; color: "#d8dbe0"; font.pixelSize: 13 }
                            MouseArea { id: m; anchors.fill: parent; hoverEnabled: true; onClicked: root.add(modelData.type) }
                        }
                    }
                }
            }
        }
    }
}
