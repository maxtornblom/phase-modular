import QtQuick

// The pad's chord progression: the playing chord is lit; click a chord to step its degree (right-click goes back),
// the last button cycles how many bars each chord lasts.
Item {
    id: root
    property var engine
    property color color: "#ffffff"
    readonly property var harmony: engine ? engine.harmony : ({})
    readonly property var labels: harmony.labels ? harmony.labels : []
    readonly property int bars: harmony.barsPerChord ? harmony.barsPerChord : 2
    readonly property bool locked: harmony.locked === true
    readonly property int current: labels.length ? Math.floor(Math.max(0, (engine ? engine.step : 0) - 2) / (16 * bars)) % labels.length : -1
    height: 22

    Row {
        spacing: 3
        Repeater {
            model: root.labels
            Rectangle {
                required property var modelData
                required property int index
                width: 34; height: 22; radius: 2.5
                color: index === root.current ? Skin.led : Skin.cell
                opacity: root.locked ? 0.6 : 1
                RackText { anchors.centerIn: parent; text: modelData; color: index === root.current ? Skin.ink : Skin.text; font.pixelSize: 12 }
                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    enabled: !root.locked
                    onClicked: (m) => root.engine.act("stepChord", [index, m.button === Qt.RightButton ? -1 : 1])
                }
            }
        }
        Rectangle {
            width: 30; height: 22; radius: 2.5; color: Skin.cell; opacity: root.locked ? 0.6 : 1
            RackText { anchors.centerIn: parent; text: root.bars + "b"; color: Skin.dim; font.pixelSize: 11 }
            MouseArea { anchors.fill: parent; enabled: !root.locked; onClicked: root.engine.act("cycleBarsPerChord", []) }
        }
    }
}
