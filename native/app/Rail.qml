import QtQuick

// The left column folded away: the same bar of icons, first the views, then the groups of the module list (a click opens it there).
Rectangle {
    id: root
    property var shown: []
    property var categories: []
    signal pick(string id, bool add)
    signal openAt(string group)

    width: 56
    color: Theme.bg

    component RailBtn: Item {
        id: rb
        property string icon: ""
        property string tip: ""
        property bool on: false
        signal clicked(var mouse)
        width: 44; height: 38
        Rectangle { visible: rb.on; x: 4; y: 1; width: 36; height: 36; radius: 12; color: Theme.selected; Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 3; height: 16; radius: 1.5; color: Theme.accent } }
        Icon { anchors.centerIn: parent; name: rb.icon; size: 19; color: m.containsMouse ? Theme.accent : rb.on ? Theme.text : Theme.dim }
        Tip { text: rb.tip; shown: m.containsMouse }
        MouseArea { id: m; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: (e) => rb.clicked(e) }
    }

    Rectangle {
        x: 6; y: 10; width: 44; height: views.height + 8; radius: 16; color: Theme.panel
        Column {
            id: views
            y: 4
            RailBtn { icon: "sidebar"; tip: "Module list (Ctrl+\\)"; onClicked: root.openAt("") }
            Repeater {
                model: [{ id: "racks", icon: "patch", tip: "Racks (Ctrl+1)" }, { id: "mixer", icon: "mixer", tip: "Mixer (Ctrl+2)" }, { id: "arrange", icon: "arrange", tip: "Arrange (Ctrl+3)" }]
                RailBtn { required property var modelData; icon: modelData.icon; tip: modelData.tip; on: root.shown.indexOf(modelData.id) >= 0
                    onClicked: (e) => root.pick(modelData.id, (e.modifiers & (Qt.ControlModifier | Qt.ShiftModifier | Qt.MetaModifier)) !== 0) }
            }
        }
    }
    Rectangle {
        x: 6; y: views.height + 28; width: 44; height: groups.height + 8; radius: 16; color: Theme.panel
        Column {
            id: groups
            y: 4
            Repeater {
                model: [{ id: "projects", icon: "open", label: "Projects" }, { id: "sounds", icon: "star", label: "Sounds" }, { id: "styles", icon: "dice", label: "Styles" }].concat(root.categories)
                RailBtn { required property var modelData; icon: modelData.icon; tip: modelData.label; onClicked: root.openAt(modelData.id) }
            }
        }
    }
}
