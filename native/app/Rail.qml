import QtQuick

// The left column folded away: the view buttons and one icon per group of the module browser (a click opens it there).
Rectangle {
    id: root
    property var shown: []
    property var categories: []
    signal pick(string id, bool add)
    signal openAt(string group)

    width: 44
    color: Theme.bg

    component RailBtn: Rectangle {
        property string icon: ""
        property string tip: ""
        property bool on: false
        signal clicked(var mouse)
        width: 32; height: 30; radius: 5
        color: on ? Theme.group : m.containsMouse ? Theme.hover : "transparent"
        Icon { anchors.centerIn: parent; name: parent.icon; size: 18; color: parent.on || m.containsMouse ? Theme.text : Theme.dim }
        Tip { text: parent.tip; shown: m.containsMouse }
        MouseArea { id: m; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: (e) => parent.clicked(e) }
    }
    component Gap: Item { width: 32; height: 9; Rectangle { anchors.centerIn: parent; width: 20; height: 1; color: Theme.border } }

    Column {
        x: 6; y: 6; spacing: 3
        RailBtn { icon: "sidebar"; tip: "Module browser (Ctrl+\\)"; onClicked: root.openAt("") }
        Gap {}
        Repeater {
            model: [{ id: "racks", icon: "patch", tip: "Racks (Ctrl+1)" }, { id: "mixer", icon: "mixer", tip: "Mixer (Ctrl+2)" }, { id: "arrange", icon: "arrange", tip: "Arrange (Ctrl+3)" }]
            RailBtn { required property var modelData; icon: modelData.icon; tip: modelData.tip; on: root.shown.indexOf(modelData.id) >= 0
                onClicked: (e) => root.pick(modelData.id, (e.modifiers & (Qt.ControlModifier | Qt.ShiftModifier | Qt.MetaModifier)) !== 0) }
        }
        Gap {}
        Repeater {
            model: [{ id: "projects", icon: "open", label: "Projects" }, { id: "sounds", icon: "star", label: "Sounds" }, { id: "styles", icon: "dice", label: "Styles" }].concat(root.categories)
            RailBtn { required property var modelData; icon: modelData.icon; tip: modelData.label; onClicked: root.openAt(modelData.id) }
        }
    }
}
