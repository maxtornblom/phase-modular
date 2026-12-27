import QtQuick

// A flat popup menu in the app's look. open(x, y, items): items are {heading}, {sep: true} or {label, hint, danger, disabled, checked, swatch, run}; `swatch` is a colour shown before the label.
Item {
    id: root
    objectName: "contextmenu"
    anchors.fill: parent
    visible: false
    z: 100

    property var items: []
    property real mx: 0
    property real my: 0

    function open(x, y, list) {
        items = list
        mx = Math.min(x, width - 230)
        my = Math.max(8, Math.min(y, height - Math.min(list.length * 28 + 16, height - 16)))
        visible = true
    }
    function close() { visible = false }

    Shortcut { sequence: "Escape"; enabled: root.visible; onActivated: root.close() }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onPressed: root.close(); onWheel: (w) => { w.accepted = true } } // click away closes

    Rectangle {
        x: root.mx; y: root.my
        width: 220; height: Math.min(col.height + 12, root.height - root.my - 8)
        radius: 12
        color: Theme.panel
        border.width: 1; border.color: Theme.border

        Flickable {
            anchors { fill: parent; margins: 6 }
            contentHeight: col.height
            clip: true
            boundsBehavior: Flickable.StopAtBounds
        Column {
            id: col
            width: parent.width
            Repeater {
                model: root.items
                Item {
                    id: row
                    required property var modelData
                    width: col.width
                    objectName: "menu-" + (modelData.label || "")
                    height: modelData.sep ? 9 : modelData.heading !== undefined ? 24 : 28

                    Rectangle { visible: row.modelData.sep === true; x: 4; y: 4; width: parent.width - 8; height: 1; color: Theme.line }
                    Text { visible: row.modelData.heading !== undefined; x: 8; y: 6; text: row.modelData.heading || ""; color: Theme.dim; font.pixelSize: 11; font.weight: Font.DemiBold }
                    Rectangle {
                        visible: row.modelData.label !== undefined
                        anchors.fill: parent; radius: 8
                        color: mouse.containsMouse && !row.modelData.disabled ? Theme.hover : "transparent"
                        Rectangle { visible: row.modelData.swatch !== undefined; x: 8; anchors.verticalCenter: parent.verticalCenter; width: 12; height: 12; radius: 4; color: row.modelData.swatch || "transparent"; border.width: row.modelData.swatch ? 0 : 1; border.color: Theme.faint }
                        Text {
                            x: row.modelData.swatch !== undefined ? 28 : 8; anchors.verticalCenter: parent.verticalCenter
                            text: (row.modelData.checked ? "✓ " : "") + (row.modelData.label || "")
                            color: row.modelData.disabled ? Theme.faint : row.modelData.danger ? "#ff6b6b" : Theme.text
                            font.pixelSize: 12
                        }
                        Text { anchors { right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter } text: row.modelData.hint || ""; color: Theme.faint; font.pixelSize: 11 }
                        MouseArea {
                            id: mouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: if (!row.modelData.disabled && row.modelData.run) { root.close(); row.modelData.run() }
                        }
                    }
                }
            }
        }
        }
    }
}
