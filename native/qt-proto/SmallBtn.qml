import QtQuick

// A compact toolbar button; `checked` shows the active state, `enabled: false` greys it out.
Rectangle {
    id: root
    property alias text: label.text
    property bool checked: false
    property bool accentText: false   // checked shows orange text (LOOP / ARRANGE) instead of a filled button
    signal clicked

    width: Math.max(36, label.implicitWidth + 22)
    height: 24
    radius: 4
    border.width: 1
    border.color: checked && accentText ? Theme.accent : checked ? Theme.border : Theme.line
    opacity: enabled ? 1 : 0.4
    color: checked && !accentText ? Theme.selected : mouse.containsMouse && enabled ? Theme.hover : "transparent"

    Text { id: label; anchors.centerIn: parent; color: root.checked && root.accentText ? Theme.accent : Theme.text; font.pixelSize: 11; font.weight: root.checked ? Font.DemiBold : Font.Normal }
    MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; enabled: root.enabled; onClicked: root.clicked() }
}
