import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs

// Style manager: show or hide styles, make your own from a built-in one (name, tempo, swing, density), import and export.
Sheet {
    id: root
    objectName: "style-manager"
    property var engine
    property var styles: []
    property string selected: ""
    property string note: ""
    readonly property var sel: { for (const s of styles) if (s.id === selected) return s; return null }
    z: 65
    title: "Styles"
    hint: "Hide the ones you do not use, or make your own from a built-in one"
    sheetWidth: 620; pageHeight: 560
    extras: [
        Btn { text: "Make my own"; enabled: root.sel !== null; onClicked: { const s = root.sel; root.selected = root.call("save", [{ label: s.label + " (mine)", base: s.base, bpm: s.bpm, swing: s.swing, density: s.density }]) } },
        Btn { text: "Import…"; onClicked: importDialog.open() },
        Btn { text: "Export…"; onClicked: exportDialog.open() },
        Text { height: 30; verticalAlignment: Text.AlignVCenter; text: root.note; color: Theme.dim; font.pixelSize: 12; leftPadding: 8 }
    ]
    actions: Btn { text: "Done"; accent: true; onClicked: root.close() }

    function refresh() { styles = engine.eval("phase.styles.list()"); Prefs.stylesRev++ }
    function place(y, follow) { // the list (by name) stays where it was; a style just made or renamed may have landed elsewhere: go there
        list.forceLayout()
        list.contentY = Math.max(0, Math.min(y, list.contentHeight - list.height))
        const at = styles.findIndex(s => s.id === selected)
        if (follow && at >= 0) list.positionViewAtIndex(at, ListView.Contain)
    }
    function open() { note = ""; selected = ""; styles = engine.eval("phase.styles.list()"); visible = true }
    function call(fn, args) { const y = list.contentY; const r = engine.call("styles." + fn, args); refresh(); Qt.callLater(place, y, fn === "save"); return r }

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

    Rectangle { // the list, on a card
        x: 16; y: 16; width: parent.width - 32; height: parent.height - 32 - (edit.visible ? edit.height + 10 : 0); radius: 12; color: Theme.panel
        ListView {
            id: list
            objectName: "style-list"
            anchors.fill: parent; anchors.margins: 6
            clip: true; spacing: 1; model: root.styles
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
            delegate: Rectangle {
                required property var modelData
                width: list.width - 10; height: 32; radius: 8
                color: root.selected === modelData.id ? Theme.selected : rowMouse.containsMouse ? Theme.hover : "transparent"
                MouseArea { id: rowMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.selected = modelData.id }
                Tick { x: 8; anchors.verticalCenter: parent.verticalCenter; on: !modelData.hidden; onToggled: root.call("setHidden", [modelData.id, !modelData.hidden]) }
                Text { x: 38; anchors.verticalCenter: parent.verticalCenter; text: modelData.label + (modelData.custom ? "  (mine)" : ""); color: modelData.hidden ? Theme.faint : Theme.text; font.pixelSize: 13 }
                Text { anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter; text: modelData.bpm[0] + "–" + modelData.bpm[1] + " BPM"; color: Theme.dim; font.pixelSize: 11 }
            }
        }
    }

    Rectangle { // the selected style, when it is your own
        id: edit
        visible: root.sel !== null && root.sel.custom
        x: 16; anchors.bottom: parent.bottom; anchors.bottomMargin: 16; width: parent.width - 32; height: 88; radius: 12; color: Theme.panel
        Row {
            x: 12; y: 10; spacing: 6
            Rectangle {
                width: 220; height: 28; radius: 8; color: Theme.surface; border.width: nameIn.activeFocus ? 1 : 0; border.color: Theme.border
                TextInput {
                    id: nameIn
                    anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 10; verticalAlignment: TextInput.AlignVCenter
                    color: Theme.text; font.pixelSize: 12; clip: true; selectByMouse: true
                    text: root.sel ? root.sel.label : ""
                    onEditingFinished: if (root.sel && text.trim() !== "") root.call("save", [{ id: root.sel.id, label: text, base: root.sel.base }])
                }
            }
            DragNumber { label: "Tempo from"; value: root.sel ? root.sel.bpm[0] : 0; from: 60; to: 200; onMoved: (v) => root.call("save", [{ id: root.sel.id, label: root.sel.label, base: root.sel.base, bpm: [v, Math.max(v, root.sel.bpm[1])] }]) }
            DragNumber { label: "to"; value: root.sel ? root.sel.bpm[1] : 0; from: 60; to: 200; onMoved: (v) => root.call("save", [{ id: root.sel.id, label: root.sel.label, base: root.sel.base, bpm: [Math.min(v, root.sel.bpm[0]), v] }]) }
        }
        Row {
            x: 12; y: 48; spacing: 6
            DragNumber { label: "Most swing"; value: root.sel ? root.sel.swing[1] * 100 : 0; suffix: "%"; onMoved: (v) => root.call("save", [{ id: root.sel.id, label: root.sel.label, base: root.sel.base, swing: [Math.min(root.sel.swing[0], v / 100), v / 100] }]) }
            DragNumber { label: "Most notes"; value: root.sel ? root.sel.density[1] * 100 : 0; suffix: "%"; onMoved: (v) => root.call("save", [{ id: root.sel.id, label: root.sel.label, base: root.sel.base, density: [Math.min(root.sel.density[0], v / 100), v / 100] }]) }
            Btn { height: 28; text: "Delete style"; onClicked: { const id = root.sel.id; root.selected = ""; root.call("remove", [id]) } }
        }
    }
}
