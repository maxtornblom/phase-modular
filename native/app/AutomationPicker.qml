import "lettering.mjs" as Lettering
import QtQuick
import QtQuick.Controls

// Pick a knob to automate: every knob of the rack, by module, with a search field.
Popup {
    id: root
    property var engine
    property var all: []            // [{module, param, label, group, color, taken}]
    property var rows: []           // what the list shows: {heading, color} and knobs
    property int at: 0              // the row Enter takes
    signal picked(string module, string param)

    function openAt(sx, sy, word) {
        all = engine.call("arrangement.automatable", []) || []
        field.text = word || ""
        filter()
        const p = parent
        x = Math.max(8, Math.min(sx, p.width - width - 8))
        y = Math.max(8, Math.min(sy, p.height - height - 8))
        open()
        field.forceActiveFocus()
        field.selectAll()
    }
    function filter() {
        const words = field.text.toLowerCase().split(" ").filter(w => w !== "")
        const out = []
        let group = null
        for (const k of all) {
            const text = (k.group + " " + k.label).toLowerCase()
            if (!words.every(w => text.indexOf(w) >= 0)) continue
            if (k.group !== group) { group = k.group; out.push({ heading: k.group, color: k.color }) }
            out.push({ module: k.module, param: k.param, label: Lettering.sentence(k.label), taken: k.taken })
        }
        rows = out
        at = out.length > 1 ? 1 : 0
        list.positionViewAtBeginning()
    }
    function step(d) {
        let i = at + d
        while (i >= 0 && i < rows.length && rows[i].heading !== undefined) i += d
        if (i >= 0 && i < rows.length) { at = i; list.positionViewAtIndex(i, ListView.Contain) }
    }
    function take(i) {
        const r = rows[i]
        if (!r || r.heading !== undefined) return
        close()
        picked(r.module, r.param)
    }

    parent: Overlay.overlay
    width: 270; height: Math.min(400, parent ? parent.height - 16 : 400)
    padding: 8
    focus: true
    background: Rectangle { radius: 12; color: Theme.panel; border.width: 1; border.color: Theme.border }

    Rectangle {
        id: box
        width: parent.width; height: 32; radius: 16; color: Theme.surface; border.width: field.activeFocus ? 1.5 : 0; border.color: Theme.accent
        Icon { x: 10; anchors.verticalCenter: parent.verticalCenter; name: "search"; size: 13; color: Theme.dim }
        TextInput {
            id: field
            objectName: "auto-search"
            x: 32; width: parent.width - 42; height: parent.height; verticalAlignment: TextInput.AlignVCenter
            color: Theme.text; font.pixelSize: 13; clip: true; selectByMouse: true; selectionColor: Theme.accent
            onTextEdited: root.filter()
            onAccepted: root.take(root.at)
            Keys.onDownPressed: root.step(1)
            Keys.onUpPressed: root.step(-1)
            Text { visible: !parent.text; text: "Find a knob to automate"; color: Theme.dim; font.pixelSize: 13; anchors.verticalCenter: parent.verticalCenter }
        }
    }
    ListView {
        id: list
        y: 38; width: parent.width; height: parent.height - 38
        clip: true; boundsBehavior: Flickable.StopAtBounds
        model: root.rows
        delegate: Item {
            required property var modelData
            required property int index
            width: list.width; height: modelData.heading !== undefined ? 28 : 26
            Rectangle { visible: modelData.heading !== undefined; x: 8; y: 9; width: 4; height: 14; radius: 2; color: modelData.color || "transparent" }
            Text { visible: modelData.heading !== undefined; x: 18; y: 8; text: modelData.heading || ""; color: Theme.dim; font.pixelSize: 11; font.weight: Font.DemiBold }
            Rectangle {
                visible: modelData.heading === undefined
                anchors.fill: parent; radius: 8; color: root.at === index ? Theme.hover : "transparent"
                Text { x: 18; anchors.verticalCenter: parent.verticalCenter; text: modelData.label || ""; color: Theme.text; font.pixelSize: 12 }
                Text { visible: modelData.taken === true; anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter; text: "has a lane"; color: Theme.faint; font.pixelSize: 11 }
                MouseArea { anchors.fill: parent; hoverEnabled: true; onEntered: root.at = index; onClicked: root.take(index) }
            }
        }
        Text { visible: root.rows.length === 0; anchors.centerIn: parent; text: "No knob of that name"; color: Theme.dim; font.pixelSize: 12 }
    }
}
