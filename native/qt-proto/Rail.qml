import QtQuick

// The icon rail on the far left: Racks, Mixer, Arrange, and the module list toggle. Click shows one panel,
// Ctrl+click (or Shift) adds it next to the others.
Rectangle {
    id: root
    property var shown: []
    property bool sidebarOpen: true
    signal pick(string id, bool add)
    signal toggleSidebar

    width: 48
    color: Theme.well

    Column {
        x: 4; y: 8; spacing: 6
        Repeater {
            model: [{ id: "sidebar", tip: "Module list (Ctrl+\\)" }, { id: "racks", tip: "Racks (Ctrl+1)" }, { id: "mixer", tip: "Mixer (Ctrl+2)" }, { id: "arrange", tip: "Arrange (Ctrl+3)" }]
            Rectangle {
                id: btn
                required property var modelData
                readonly property bool on: modelData.id === "sidebar" ? root.sidebarOpen : root.shown.indexOf(modelData.id) >= 0
                width: 40; height: 40; radius: 10
                color: on ? Theme.selected : (m.containsMouse ? Theme.surface : "transparent")
                border.width: on && modelData.id !== "sidebar" ? 1 : 0; border.color: "#ff5a1f"

                Canvas { // drawn icons
                    anchors.centerIn: parent; width: 22; height: 22
                    property bool on: btn.on
                    onOnChanged: requestPaint()
                    onPaint: {
                        const g = getContext("2d"); g.clearRect(0, 0, 22, 22)
                        g.strokeStyle = btn.on ? Theme.text : Theme.dim; g.fillStyle = g.strokeStyle; g.lineWidth = 1.6
                        const id = btn.modelData.id
                        if (id === "sidebar") { g.strokeRect(2, 3, 18, 16); g.beginPath(); g.moveTo(8, 3); g.lineTo(8, 19); g.stroke() }
                        else if (id === "racks") { for (const [x, y] of [[2, 2], [12, 2], [2, 12], [12, 12]]) g.strokeRect(x, y, 8, 8) }
                        else if (id === "mixer") { for (const x of [4, 10, 16]) { g.beginPath(); g.moveTo(x, 3); g.lineTo(x, 19); g.stroke(); g.fillRect(x - 3, 6 + (x % 7), 6, 3) } }
                        else { for (const [y, w] of [[4, 14], [10, 18], [16, 10]]) g.fillRect(2, y, w, 3) }
                    }
                }
                MouseArea {
                    id: m
                    anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: (e) => { if (modelData.id === "sidebar") root.toggleSidebar(); else root.pick(modelData.id, (e.modifiers & (Qt.ControlModifier | Qt.ShiftModifier | Qt.MetaModifier)) !== 0) }
                }
            }
        }
    }
}
