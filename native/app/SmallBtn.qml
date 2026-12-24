import QtQuick

// A compact toolbar button; `checked` shows the active state, `enabled: false` greys it out.
Rectangle {
    id: root
    property alias text: label.text
    property string icon: ""          // an icon instead of the text; `text` is then the tooltip
    property bool checked: false
    property bool accentText: false   // checked shows orange text (LOOP / ARRANGE) instead of a filled button
    signal clicked

    width: icon !== "" ? 32 : Math.max(36, label.implicitWidth + 20)
    height: 30
    radius: 15
    opacity: enabled ? 1 : 0.4
    color: checked && !accentText ? Theme.selected : mouse.containsMouse && enabled ? Theme.hover : Theme.surface

    Icon { visible: root.icon !== ""; anchors.centerIn: parent; name: root.icon; size: 16; color: Theme.text }
    Tip { text: root.icon !== "" ? root.text : ""; shown: mouse.containsMouse }
    Text { id: label; visible: root.icon === ""; anchors.centerIn: parent; color: root.checked && root.accentText ? Theme.accent : Theme.text; font.pixelSize: 12; font.weight: root.checked ? Font.DemiBold : Font.Medium }
    MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; enabled: root.enabled; onClicked: root.clicked() }
}
