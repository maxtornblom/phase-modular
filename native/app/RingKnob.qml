import QtQuick

// A knob for the window (the Mixer, the bottom bar), drawn with the pictures of the modules' knobs. The name under it turns into
// the number while it is touched.
Item {
    id: root
    property string label: ""
    property alias value: hand.value
    property alias minimum: hand.minimum
    property alias maximum: hand.maximum
    property alias def: hand.def
    property alias exp: hand.exp
    property alias unit: hand.unit
    property string finish: "plain"          // a set of the modules' knob pictures (see Knob)
    readonly property alias turning: hand.active
    signal moved(real v)
    signal released
    signal grabbed           // before anything is read: the hand takes over from the song
    width: 58; height: 66
    // the older knob does the work (drag, wheel, double-click, menu), unseen
    MasterKnob { id: hand; opacity: 0; ownMenu: false; anchors.horizontalCenter: parent.horizontalCenter; label: ""; onMoved: (v) => root.moved(v); onReleased: root.released(); onPressedDown: root.grabbed() }
    HoverHandler { id: over }
    readonly property bool hot: over.hovered || hand.active
    Image { // the fluted body with its scale
        anchors.horizontalCenter: parent.horizontalCenter; y: 0; width: 48; height: 48; mipmap: true
        source: "art/knob-" + root.finish + ".png"
        Item {
            x: 24; y: 24; rotation: -135 + 270 * hand.n
            Rectangle { antialiasing: true; x: -1.2; y: -15; width: 2.4; height: 11; radius: 0.7; color: Skin.ringOn }
        }
    }
    Text { anchors.horizontalCenter: parent.horizontalCenter; y: 48; color: root.hot ? Theme.accent : Theme.text2; font.pixelSize: 12; font.weight: Font.Medium; text: root.hot ? hand.fmt(hand.value) : root.label }
}
