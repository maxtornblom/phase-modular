import QtQuick

// The module list on the left: click to add a module in the middle of the rack. (Drag-to-place comes later.)
Rectangle {
    id: root
    property var generators: []
    property var effects: []
    property bool masterView: false   // the master chain only takes effects
    signal add(string type)                                   // a click: add in the middle of the rack
    signal dropped(string type, real width, real sx, real sy)  // a drag released at this window position
    signal dragging(var item, real sx, real sy)                // null item = no drag in progress

    color: Theme.panel
    border.width: 0

    Flickable {
        anchors.fill: parent
        contentHeight: col.height + 20
        clip: true
        interactive: contentHeight > height   // never steal a drag from a list item when everything fits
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
                    Text { text: modelData.h.toUpperCase(); color: Theme.faint; font.pixelSize: 10; font.letterSpacing: 1; height: 26; verticalAlignment: Text.AlignVCenter }
                    Repeater {
                        model: modelData.list
                        Rectangle {
                            required property var modelData
                            objectName: "sbitem-" + modelData.type
                            width: col.width; height: 30; radius: 6
                            color: m.containsMouse ? Theme.selected : "transparent"
                            Rectangle { x: 6; y: 7; width: 4; height: 16; radius: 2; color: modelData.color }
                            Text { x: 20; anchors.verticalCenter: parent.verticalCenter; text: modelData.label; color: Theme.text2; font.pixelSize: 13 }
                            MouseArea {
                                id: m
                                anchors.fill: parent
                                hoverEnabled: true
                                property point press
                                property bool moved: false
                                onPressed: (e) => { press = mapToItem(null, e.x, e.y); moved = false }
                                onPositionChanged: (e) => {
                                    if (!pressed) return
                                    const g = mapToItem(null, e.x, e.y)
                                    if (!moved && Math.hypot(g.x - press.x, g.y - press.y) > 6) moved = true
                                    if (moved) root.dragging(modelData, g.x, g.y)
                                }
                                onReleased: (e) => {
                                    const g = mapToItem(null, e.x, e.y)
                                    root.dragging(null, 0, 0)
                                    if (moved) root.dropped(modelData.type, modelData.width, g.x, g.y)
                                    else root.add(modelData.type)
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
