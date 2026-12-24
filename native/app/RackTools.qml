import QtQuick
import QtQuick.Controls

// The tools of the rack, at the right end of the strip above it: pointer, zoom, fit, tidy, cables, note, cable strength.
Row {
    id: root
    property var rack
    property bool tight: false     // little room: without the cable strength
    spacing: 2

    component TbBtn: Rectangle {
        id: tbb
        property string text: ""
        property string icon: ""
        property bool on: false
        signal clicked
        width: Math.max(28, tl.implicitWidth + 16); height: 26; radius: 7
        color: on ? Theme.accent : tm.containsMouse ? Theme.hover : "transparent"
        Text { id: tl; visible: tbb.icon === ""; anchors.centerIn: parent; text: tbb.text; color: tbb.on ? "white" : Theme.text; font.pixelSize: 13 }
        Icon { visible: tbb.icon !== ""; anchors.centerIn: parent; name: tbb.icon; size: 16; color: tbb.on ? "white" : Theme.text }
        readonly property bool hovered: tm.containsMouse
        MouseArea { id: tm; anchors.fill: parent; hoverEnabled: true; onClicked: tbb.clicked() }
    }
    TbBtn { icon: "cursor"; on: root.rack.tool === "select"; onClicked: root.rack.tool = "select"; ToolTip.visible: hovered; ToolTip.delay: 600; ToolTip.text: "Select: drag on empty canvas to select several (V)" }
    TbBtn { icon: "hand"; on: root.rack.tool === "hand"; onClicked: root.rack.tool = "hand"; ToolTip.visible: hovered; ToolTip.delay: 600; ToolTip.text: "Hand: drag to pan (H). Middle button or Alt+drag always pans" }
    Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 1; height: 18; color: Theme.border }
    TbBtn { icon: "minus"; onClicked: root.rack.zoomAt(Qt.point(root.rack.width / 2, root.rack.height / 2), root.rack.zoom / 1.2) }
    Text { anchors.verticalCenter: parent.verticalCenter; width: 44; horizontalAlignment: Text.AlignHCenter; text: Math.round(root.rack.zoom * 100) + "%"; color: Theme.dim; font.pixelSize: 11 }
    TbBtn { icon: "plus"; onClicked: root.rack.zoomAt(Qt.point(root.rack.width / 2, root.rack.height / 2), root.rack.zoom * 1.2) }
    TbBtn { icon: "fit"; onClicked: { root.rack.userMoved = false; root.rack.fit() } }
    TbBtn { icon: "tidy"; onClicked: root.rack.tidy(); ToolTip.visible: hovered; ToolTip.delay: 600; ToolTip.text: "Tidy: lay the modules out in rows (T)" }
    TbBtn { icon: Prefs.tidyCables ? "lanes" : "hang"; onClicked: root.rack.engine.setSetting("cableStyle", Prefs.tidyCables ? "curved" : "tidy"); ToolTip.visible: hovered; ToolTip.delay: 600; ToolTip.text: Prefs.tidyCables ? "Let the cables hang (L)" : "Tidy cables: each in its own lane between the rows (L)" }
    Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 1; height: 18; color: Theme.border }
    TbBtn { icon: "file"; onClicked: root.rack.addNote() }
    Item { // cable opacity
        visible: !root.tight
        anchors.verticalCenter: parent.verticalCenter; width: 134; height: 30
        Text { x: 2; anchors.verticalCenter: parent.verticalCenter; text: "~"; color: Theme.dim; font.pixelSize: 16 }
        Rectangle { x: 22; anchors.verticalCenter: parent.verticalCenter; width: 70; height: 3; radius: 2; color: Theme.border
            Rectangle { width: parent.width * ((Prefs.cableAlpha - 0.2) / 0.8); height: parent.height; radius: 2; color: Theme.text }
            Rectangle { x: parent.width * ((Prefs.cableAlpha - 0.2) / 0.8) - 6; anchors.verticalCenter: parent.verticalCenter; width: 12; height: 12; radius: 6; color: Theme.text }
            MouseArea { anchors.fill: parent; anchors.margins: -8; function set(m) { Prefs.cableAlpha = 0.2 + 0.8 * Math.max(0, Math.min(1, m.x / width)) } onPressed: (m) => set(m); onPositionChanged: (m) => { if (pressed) set(m) } }
        }
        Text { x: 100; anchors.verticalCenter: parent.verticalCenter; text: Math.round(Prefs.cableAlpha * 100) + "%"; color: Theme.dim; font.pixelSize: 11 }
    }
}
