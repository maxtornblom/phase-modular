import QtQuick

// The mark on an edge that can be dragged: always to be seen, clearer under the mouse, orange in the hand.
Rectangle {
    property bool active: false
    property bool hovered: false
    width: active || hovered ? 90 : 56; height: 4; radius: 2
    color: active ? Theme.accent : hovered ? Theme.text : Theme.dim
    Behavior on width { NumberAnimation { duration: 120; easing.type: Easing.OutQuad } }
    Behavior on color { ColorAnimation { duration: 90 } }
}
