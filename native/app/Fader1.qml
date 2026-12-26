import QtQuick
import QtQuick.Controls
import "lettering.mjs" as Lettering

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
    property string finish: "plain"     // the cap's pictures (see Knob)
    property color lettering: Skin.text2
    objectName: "fader1"
    width: 46; height: 158
    readonly property real topY: 28
    readonly property real run: 116

    RackText { width: parent.width; horizontalAlignment: Text.AlignHCenter; y: 2; text: area.containsMouse || area.pressed ? root.text : Lettering.sentence(root.label); color: root.lettering; font.pixelSize: 11; font.weight: Font.DemiBold }
    Rectangle { visible: root.automated; x: parent.width / 2 + 12; y: 4; width: 9; height: 9; radius: 4.5; color: Skin.led; border.width: 1.5; border.color: Skin.ink }
    Repeater { // the printed scale
        model: 11
        Rectangle { required property int index; readonly property bool main: index % 5 === 0; x: root.width / 2 - 20 + (main ? 0 : 3); y: root.topY + 8 + index * (root.run - 16) / 10 - height / 2; width: main ? 7 : 4; height: main ? 1.6 : 1.1; color: root.lettering; opacity: main ? 0.9 : 0.55 }
    }
    Rectangle { x: root.width / 2 - 3.5; y: root.topY; width: 7; height: root.run; radius: 3.5; color: "#0B0B0C"; border.width: 1; border.color: "#77808080" }   // the slot
    Image {
        id: handle
        x: root.width / 2 - 15; width: 30; height: 18; mipmap: true
        source: "art/cap-" + root.finish + ".png"
        y: root.topY + 0.5 + (1 - Math.max(0, Math.min(1, root.n))) * (root.run - 17)
    }
    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true; cursorShape: Qt.SizeVerCursor
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        ToolTip.visible: containsMouse && !pressed && root.help !== ""; ToolTip.delay: 700; ToolTip.text: Lettering.sentence(root.label) + ": " + root.text + "\n" + root.help
        property real lastY
        property real at
        property bool spent    // it was double-clicked: the rest of this press turns nothing
        onPressed: (m) => { if (m.button === Qt.RightButton) { const g = mapToItem(null, m.x, m.y); root.menuRequested(g.x, g.y); return } lastY = m.y; spent = false; root.pressedDown(); at = root.n }
        onPositionChanged: (m) => { if (!(m.buttons & Qt.LeftButton) || spent) return; at = Math.max(0, Math.min(1, at + (lastY - m.y) / (root.run - 17) * (m.modifiers & Qt.ShiftModifier ? 0.2 : 1))); lastY = m.y; root.turned(at) }
        onReleased: (m) => { if (m.button === Qt.LeftButton) root.released() }
        onDoubleClicked: { spent = true; root.reset() }
        onWheel: (w) => root.turned(Math.max(0, Math.min(1, root.n + (w.angleDelta.y > 0 ? 0.025 : -0.025))))
    }
}
