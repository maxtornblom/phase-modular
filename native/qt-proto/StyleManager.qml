import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs

// Style manager: show or hide styles, make your own from a built-in one (name, tempo, swing, density), import and export.
Item {
    id: root
    property var engine
    property var styles: []
    property string selected: ""
    property string note: ""
    readonly property var sel: { for (const s of styles) if (s.id === selected) return s; return null }
    visible: false
    anchors.fill: parent
    z: 65

    function refresh() { styles = engine.eval("phase.styles.list()"); Prefs.stylesRev++ }
    function open() { note = ""; selected = ""; styles = engine.eval("phase.styles.list()"); visible = true }
    function close() { visible = false }
    function call(fn, args) { const r = engine.call("styles." + fn, args); refresh(); return r }

    Rectangle { anchors.fill: parent; color: Theme.scrim; MouseArea { anchors.fill: parent; onClicked: root.close(); onWheel: (w) => { w.accepted = true } } }   // scrolling in a dialog must not reach the rack behind it

    FileDialog {
        id: importDialog
        title: "Import styles"
        nameFilters: ["Style files (*.json)", "All files (*)"]
        onAccepted: {
            try { const n = root.call("importText", [engine.readTextFile(selectedFile)]); root.note = n + " style" + (n === 1 ? "" : "s") + " imported" }
            catch (e) { root.note = "Not a style file" }
        }
    }
    FileDialog {
        id: exportDialog
        title: "Export styles"
        fileMode: FileDialog.SaveFile
        defaultSuffix: "json"
        nameFilters: ["Style files (*.json)"]
        onAccepted: { const err = engine.writeTextFile(selectedFile, engine.eval("phase.styles.exportText()")); root.note = err === "" ? "Exported" : err }
    }

    Rectangle {
        anchors.centerIn: parent
        width: 620; height: Math.min(parent.height - 60, 620); radius: 12
        color: Theme.bg; border.width: 1; border.color: Theme.hover
        MouseArea { anchors.fill: parent }

        Text { x: 24; y: 18; text: "STYLES"; color: Theme.text; font.pixelSize: 16; font.weight: Font.DemiBold; font.letterSpacing: 1 }
        Text { x: 100; y: 21; text: "Hide styles you do not use, or make your own from a built-in one."; color: Theme.faint; font.pixelSize: 11 }

        ListView {
            id: list
            x: 24; y: 52; width: parent.width - 48; height: parent.height - 52 - (root.sel && root.sel.custom ? 200 : 70) - 10
            clip: true; spacing: 2; model: root.styles
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
            delegate: Rectangle {
                required property var modelData
                width: list.width - 10; height: 34; radius: 6
                color: root.selected === modelData.id ? Theme.selected : rowMouse.containsMouse ? Theme.surface2 : "transparent"
                MouseArea { id: rowMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.selected = modelData.id }
                Rectangle { // shown / hidden
                    x: 8; anchors.verticalCenter: parent.verticalCenter; width: 20; height: 20; radius: 4
                    color: modelData.hidden ? Theme.hover : "#ff5a1f"
                    Text { anchors.centerIn: parent; text: modelData.hidden ? "" : "✓"; color: "white"; font.pixelSize: 12 }
                    MouseArea { anchors.fill: parent; onClicked: root.call("setHidden", [modelData.id, !modelData.hidden]) }
                }
                Text { x: 40; anchors.verticalCenter: parent.verticalCenter; text: modelData.label + (modelData.custom ? "  · mine" : ""); color: modelData.hidden ? Theme.faint : Theme.text; font.pixelSize: 13 }
                Text { anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter; text: modelData.bpm[0] + "–" + modelData.bpm[1] + " BPM"; color: Theme.faint; font.pixelSize: 11 }
            }
        }

        Column { // editor for the selected custom style
            visible: root.sel !== null && root.sel.custom
            x: 24; y: parent.height - 270; width: parent.width - 48; spacing: 8
            Text { text: "EDIT " + (root.sel ? root.sel.label.toUpperCase() : ""); color: "#ff5a1f"; font.pixelSize: 11; font.weight: Font.DemiBold; font.letterSpacing: 1 }
            Row {
                spacing: 8
                Rectangle {
                    width: 200; height: 36; radius: 8; color: Theme.surface; border.width: 1; border.color: nameIn.activeFocus ? "#ff5a1f" : Theme.hover
                    TextInput {
                        id: nameIn
                        anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 10; verticalAlignment: TextInput.AlignVCenter
                        color: Theme.text; font.pixelSize: 14; clip: true
                        text: root.sel ? root.sel.label : ""
                        onEditingFinished: if (root.sel && text.trim() !== "") root.call("save", [{ id: root.sel.id, label: text, base: root.sel.base }])
                    }
                }
                DragNumber { label: "BPM FROM"; value: root.sel ? root.sel.bpm[0] : 0; from: 60; to: 200; onMoved: (v) => root.call("save", [{ id: root.sel.id, label: root.sel.label, base: root.sel.base, bpm: [v, Math.max(v, root.sel.bpm[1])] }]) }
                DragNumber { label: "BPM TO"; value: root.sel ? root.sel.bpm[1] : 0; from: 60; to: 200; onMoved: (v) => root.call("save", [{ id: root.sel.id, label: root.sel.label, base: root.sel.base, bpm: [Math.min(v, root.sel.bpm[0]), v] }]) }
            }
            Row {
                spacing: 8
                DragNumber { label: "SWING MAX"; value: root.sel ? root.sel.swing[1] * 100 : 0; suffix: "%"; onMoved: (v) => root.call("save", [{ id: root.sel.id, label: root.sel.label, base: root.sel.base, swing: [Math.min(root.sel.swing[0], v / 100), v / 100] }]) }
                DragNumber { label: "DENSITY MAX"; value: root.sel ? root.sel.density[1] * 100 : 0; suffix: "%"; onMoved: (v) => root.call("save", [{ id: root.sel.id, label: root.sel.label, base: root.sel.base, density: [Math.min(root.sel.density[0], v / 100), v / 100] }]) }
                Btn { text: "Delete style"; onClicked: { const id = root.sel.id; root.selected = ""; root.call("remove", [id]) } }
            }
        }

        Row {
            x: 24; anchors.bottom: parent.bottom; anchors.bottomMargin: 14; spacing: 8
            Btn { text: "Make my own"; enabled: root.sel !== null; opacity: enabled ? 1 : 0.5; onClicked: { const s = root.sel; root.selected = root.call("save", [{ label: s.label + " (mine)", base: s.base, bpm: s.bpm, swing: s.swing, density: s.density }]) } }
            Btn { text: "Import…"; onClicked: importDialog.open() }
            Btn { text: "Export…"; onClicked: exportDialog.open() }
            Text { anchors.verticalCenter: parent.verticalCenter; text: root.note; color: Theme.dim; font.pixelSize: 12; leftPadding: 8 }
        }
        Btn { anchors.right: parent.right; anchors.rightMargin: 24; anchors.bottom: parent.bottom; anchors.bottomMargin: 14; text: "Close"; accent: true; onClicked: root.close() }
    }
    Keys.onEscapePressed: root.close()
}
