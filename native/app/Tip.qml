import QtQuick
import QtQuick.Controls

// A tooltip for a hand-drawn button: `shown` is the button's hover.
Item {
    id: root
    property string text: ""
    property bool shown: false
    ToolTip.visible: shown && text !== ""
    ToolTip.delay: 600
    ToolTip.text: text
    anchors.fill: parent
}
