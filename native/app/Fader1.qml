import QtQuick
import QtQuick.Controls

// A vertical slider on a module panel (envelope stages, mixer levels): the label above, ticks beside the slot.
Item {
    id: root
    property string label: ""
    property string help: ""
    property real n: 0          // 0..1
    property string text: ""    // the value, shown while the mouse is on it
    property bool automated: false
    signal turned(real n)
    signal released
    signal pressedDown
    signal reset
    signal menuRequested(real sx, real sy)
    objectName: "fader1"
    width: 46; height: 158
    readonly property real topY: 28
    readonly property real run: 116

    RackText { width: parent.width; horizontalAlignment: Text.AlignHCenter; y: 2; text: area.containsMouse || area.pressed ? root.text : root.label; color: area.containsMouse ? Theme.accent : Theme.text; font.pixelSize: 10; font.weight: Font.Bold }
    Rectangle { visible: root.automated; x: parent.width / 2 + 12; y: 4; width: 6; height: 6; radius: 3; color: Theme.accent }
    Repeater {
        model: 3
        Rectangle { required property int index; x: root.width / 2 - 19; y: root.topY + 8 + index * (root.run - 16) / 2; width: 6; height: 1; color: Theme.ring }
    }
    Rectangle { x: root.width / 2 - 5.5; y: root.topY; width: 11; height: root.run; radius: 2; color: Theme.display; border.width: 1; border.color: Theme.displayLine }
    Rectangle { x: root.width / 2 - 1.5; width: 3; radius: 1; color: Theme.ringOn; y: handle.y + 4; height: root.topY + root.run - 6 - y }
    Rectangle { x: root.width / 2 - 1; width: 2; color: Theme.ring; y: root.topY + 5; height: Math.max(0, handle.y - y) }
    Rectangle {
        id: handle
        x: root.width / 2 - 13; width: 26; height: 11; radius: 2
        y: root.topY + 3 + (1 - Math.max(0, Math.min(1, root.n))) * (root.run - 17)
        color: Theme.cap; border.width: 1; border.color: area.containsMouse ? Theme.accent : Theme.light ? Theme.cap : "#4a4d55"
        Rectangle { anchors.centerIn: parent; width: 16; height: 2; color: "#ffffff" }
    }
    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true; cursorShape: Qt.SizeVerCursor
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        ToolTip.visible: containsMouse && !pressed && root.help !== ""; ToolTip.delay: 700; ToolTip.text: root.label + ": " + root.text + "\n" + root.help
        property real lastY
        property real at
        onPressed: (m) => { if (m.button === Qt.RightButton) { const g = mapToItem(null, m.x, m.y); root.menuRequested(g.x, g.y); return } lastY = m.y; at = root.n; root.pressedDown() }
        onPositionChanged: (m) => { if (!(m.buttons & Qt.LeftButton)) return; at = Math.max(0, Math.min(1, at + (lastY - m.y) / (root.run - 17) * (m.modifiers & Qt.ShiftModifier ? 0.2 : 1))); lastY = m.y; root.turned(at) }
        onReleased: (m) => { if (m.button === Qt.LeftButton) root.released() }
        onDoubleClicked: root.reset()
        onWheel: (w) => root.turned(Math.max(0, Math.min(1, root.n + (w.angleDelta.y > 0 ? 0.025 : -0.025))))
    }
}
