import QtQuick
import QtQuick.Dialogs

// The module list on the left: click to add a module in the middle of the rack. (Drag-to-place comes later.)
Rectangle {
    id: root
    property var generators: []
    property var effects: []
    property var engine
    property var userPresets: []
    property string presetName: ""
    property var snippets: []
    property string savedTab: "racks"   // "racks" | "sounds": the Racks tab lists saved racks, the Sounds tab saved sounds and single parts
    readonly property var shownSnippets: snippets.filter(s => savedTab === "racks" ? s.kind === "rack" : s.kind !== "rack")
    function refreshSnippets() { snippets = engine && engine.hasLogic ? engine.eval("phase.snippets.list()") : [] }
    Connections { target: Prefs; function onSnippetsRevChanged() { root.refreshSnippets() } }
    function refreshPresets() { userPresets = engine && engine.hasLogic ? engine.eval("phase.presets.list()") : [] }
    onVisibleChanged: if (visible) { refreshPresets(); refreshSnippets() }
    Component.onCompleted: { refreshPresets(); refreshSnippets() }
    signal addSnippet(string name)
    signal addRackFile(string text)   // the text of a rack file chosen with Import rack
    property string note: ""
    FileDialog {
        id: exportRackDialog
        title: "Save this rack as a file"
        fileMode: FileDialog.SaveFile
        defaultSuffix: "json"
        nameFilters: ["PHASE rack (*.rack.json *.json)"]
        onAccepted: { const text = root.engine.eval("phase.snippets.rackFileText()"); root.note = text ? root.engine.writeTextFile(selectedFile, text) || "Rack saved" : "Nothing to save" }
    }
    FileDialog {
        id: importRackDialog
        title: "Add a rack file to this rack"
        nameFilters: ["PHASE rack (*.json)", "All files (*)"]
        onAccepted: root.addRackFile(root.engine.readTextFile(selectedFile))
    }
    property string query: ""
    function hit(label) { return query === "" || label.toLowerCase().indexOf(query.toLowerCase()) >= 0 }
    property bool masterView: false   // the master chain only takes effects
    signal add(string type)                                   // a click: add in the middle of the rack
    signal dropped(string type, real width, real sx, real sy)  // a drag released at this window position
    signal dragging(var item, real sx, real sy)                // null item = no drag in progress

    color: Theme.panel
    border.width: 0

    Flickable {
        anchors.fill: parent
        contentHeight: col.height + 20
        clip: true
        interactive: contentHeight > height   // never steal a drag from a list item when everything fits
        Column {
            id: col
            x: 10; y: 10; width: root.width - 20
            spacing: 2

            Rectangle { // search
                width: col.width; height: 32; radius: 8; color: Theme.surface; border.width: 1; border.color: searchIn.activeFocus ? Theme.border : Theme.line
                Icon { x: 10; anchors.verticalCenter: parent.verticalCenter; name: "search"; size: 14; color: Theme.dim }
                TextInput {
                    id: searchIn
                    x: 32; width: parent.width - 42; anchors.verticalCenter: parent.verticalCenter
                    color: Theme.text; font.pixelSize: 13; clip: true
                    onTextEdited: root.query = text
                    Keys.onEscapePressed: { text = ""; root.query = ""; focus = false }
                    Text { visible: !parent.text && !parent.activeFocus; text: "Search"; color: Theme.dim; font.pixelSize: 13 }
                }
            }
            Item { width: 1; height: 8 }

            Repeater {
                model: [{ h: "Generators", list: root.masterView ? [] : root.generators.filter(g => root.hit(g.label)) }, { h: "Effects", list: root.effects.filter(g => root.hit(g.label)) }]
                Column {
                    required property var modelData
                    width: col.width
                    visible: modelData.list.length > 0
                    Text { text: modelData.h.toUpperCase(); color: Theme.faint; font.pixelSize: 10; font.letterSpacing: 1; height: 26; verticalAlignment: Text.AlignVCenter }
                    Repeater {
                        model: modelData.list
                        Rectangle {
                            required property var modelData
                            objectName: "sbitem-" + modelData.type
                            width: col.width; height: 30; radius: 6
                            color: m.containsMouse ? Theme.selected : "transparent"
                            Rectangle { x: 6; y: 7; width: 4; height: 16; radius: 2; color: modelData.color }
                            Text { x: 20; anchors.verticalCenter: parent.verticalCenter; text: modelData.label; color: Theme.text2; font.pixelSize: 13 }
                            Text { anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter; text: modelData.short || ""; color: Theme.faint; font.pixelSize: 9; font.letterSpacing: 0.8 }
                            MouseArea {
                                id: m
                                anchors.fill: parent
                                hoverEnabled: true
                                preventStealing: true   // the list scrolls now, so it must not take the drag from the item; cursorShape: Qt.PointingHandCursor
                                property point press
                                property bool moved: false
                                onPressed: (e) => { press = mapToItem(null, e.x, e.y); moved = false }
                                onPositionChanged: (e) => {
                                    if (!pressed) return
                                    const g = mapToItem(null, e.x, e.y)
                                    if (!moved && Math.hypot(g.x - press.x, g.y - press.y) > 6) moved = true
                                    if (moved) root.dragging(modelData, g.x, g.y)
                                }
                                onReleased: (e) => {
                                    const g = mapToItem(null, e.x, e.y)
                                    root.dragging(null, 0, 0)
                                    if (moved) root.dropped(modelData.type, modelData.width, g.x, g.y)
                                    else root.add(modelData.type)
                                }
                            }
                        }
                    }
                }
            }

            Column { // saved parts and racks
                width: col.width
                Row {
                    height: 34
                    Text { text: "SAVED"; color: Theme.faint; font.pixelSize: 10; font.letterSpacing: 1; height: 34; verticalAlignment: Text.AlignBottom; bottomPadding: 4; width: col.width - 92 }
                    Rectangle {
                        visible: root.savedTab === "racks"
                        y: 6; width: 92; height: 24; radius: 6; color: sr.containsMouse ? Theme.hover : Theme.surface2
                        Text { anchors.centerIn: parent; text: "Save this rack"; color: Theme.text; font.pixelSize: 10 }
                        MouseArea { id: sr; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: { root.engine.call("snippets.saveRack", ["Rack " + (root.snippets.length + 1)]); Prefs.snippetsRev++ } }
                    }
                }
                Row {   // Racks | Sounds
                    spacing: 4; height: 28
                    Repeater {
                        model: [{ t: "Racks", v: "racks" }, { t: "Sounds", v: "sounds" }]
                        Rectangle {
                            required property var modelData
                            objectName: "saved-tab-" + modelData.v
                            width: (col.width - 4) / 2; height: 24; radius: 6
                            color: root.savedTab === modelData.v ? Theme.selected : (tm.containsMouse ? Theme.hover : Theme.surface2)
                            Text { anchors.centerIn: parent; text: modelData.t; color: root.savedTab === modelData.v ? Theme.text : Theme.text2; font.pixelSize: 10; font.weight: root.savedTab === modelData.v ? Font.DemiBold : Font.Normal }
                            MouseArea { id: tm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.savedTab = modelData.v }
                        }
                    }
                }
                Row {
                    visible: root.savedTab === "racks"
                    spacing: 4; height: root.savedTab === "racks" ? 28 : 0
                    Repeater {
                        model: [{ t: "Export rack…", f: 0 }, { t: "Import rack…", f: 1 }]
                        Rectangle {
                            required property var modelData
                            width: (col.width - 4) / 2; height: 24; radius: 6; color: fm.containsMouse ? Theme.hover : Theme.surface2
                            Text { anchors.centerIn: parent; text: modelData.t; color: Theme.text; font.pixelSize: 10 }
                            MouseArea { id: fm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: modelData.f === 0 ? exportRackDialog.open() : importRackDialog.open() }
                        }
                    }
                }
                Text { visible: root.note !== ""; text: root.note; color: Theme.dim; font.pixelSize: 10; width: col.width; wrapMode: Text.WordWrap }
                Text { visible: root.shownSnippets.length === 0; text: root.savedTab === "racks" ? "Nothing saved yet. Use Save this rack." : "Right-click a module, then Save sound."; color: Theme.faint; font.pixelSize: 11; wrapMode: Text.WordWrap; width: col.width }
                Repeater {
                    model: root.shownSnippets
                    Rectangle {
                        required property var modelData
                        width: col.width; height: 28; radius: 6
                        color: sm.containsMouse ? Theme.selected : "transparent"
                        Text { x: 10; anchors.verticalCenter: parent.verticalCenter; text: (modelData.kind === "rack" ? "▦ " : modelData.kind === "sound" ? "♫ " : "◆ ") + modelData.name; color: Theme.text2; font.pixelSize: 12; elide: Text.ElideRight; width: parent.width - 40 }
                        MouseArea { id: sm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.addSnippet(modelData.name) }
                        Text {
                            anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
                            text: "×"; color: sx.containsMouse ? "#ff6b6b" : Theme.faint; font.pixelSize: 16
                            MouseArea { id: sx; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: { root.engine.call("snippets.remove", [modelData.name]); Prefs.snippetsRev++ } }
                        }
                    }
                }
            }

            Column { // factory machines and the user's stored racks
                width: col.width
                visible: !root.masterView
                Text { text: "GENRE PRESETS"; color: Theme.faint; font.pixelSize: 10; font.letterSpacing: 1; height: 34; verticalAlignment: Text.AlignBottom; bottomPadding: 4 }
                Repeater {
                    model: root.engine && root.engine.hasLogic ? root.engine.eval("phase.genres()").filter(g => root.hit(g.label)) : []
                    Rectangle {
                        required property var modelData
                        width: col.width; height: 28; radius: 6
                        color: gm.containsMouse ? Theme.selected : "transparent"
                        Text { x: 10; anchors.verticalCenter: parent.verticalCenter; text: modelData.label; color: Theme.text2; font.pixelSize: 12; elide: Text.ElideRight; width: parent.width - 16 }
                        MouseArea { id: gm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.engine.act("loadFactoryPreset", [modelData.id]) }
                    }
                }
                Text { text: "MY PRESETS"; color: Theme.faint; font.pixelSize: 10; font.letterSpacing: 1; height: 34; verticalAlignment: Text.AlignBottom; bottomPadding: 4 }
                Row {
                    spacing: 4
                    Rectangle {
                        width: col.width - 52; height: 28; radius: 6; color: Theme.surface; border.width: 1; border.color: nameIn.activeFocus ? "#ff5a1f" : Theme.hover
                        TextInput {
                            id: nameIn
                            anchors.fill: parent; anchors.leftMargin: 8; anchors.rightMargin: 8; verticalAlignment: TextInput.AlignVCenter
                            color: Theme.text; font.pixelSize: 12; clip: true
                            text: root.presetName; onTextEdited: root.presetName = text
                            onAccepted: { root.userPresets = root.engine.call("presets.save", [text]); root.presetName = ""; focus = false }
                            Text { visible: !parent.text && !parent.activeFocus; text: "Name"; color: Theme.faint; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter }
                        }
                    }
                    Rectangle {
                        width: 44; height: 28; radius: 6; color: sv.containsMouse ? Theme.hover : Theme.surface2
                        Text { anchors.centerIn: parent; text: "Save"; color: Theme.text; font.pixelSize: 11 }
                        MouseArea { id: sv; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: { root.userPresets = root.engine.call("presets.save", [root.presetName]); root.presetName = ""; nameIn.focus = false } }
                    }
                }
                Text { visible: root.userPresets.length === 0; text: "Nothing stored yet."; color: Theme.faint; font.pixelSize: 11; topPadding: 6 }
                Repeater {
                    model: root.userPresets
                    Rectangle {
                        required property var modelData
                        width: col.width; height: 28; radius: 6
                        color: um.containsMouse ? Theme.selected : "transparent"
                        Text { x: 10; anchors.verticalCenter: parent.verticalCenter; text: modelData; color: Theme.text2; font.pixelSize: 12; elide: Text.ElideRight; width: parent.width - 40 }
                        MouseArea { id: um; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.engine.act("presets.load", [modelData]) }
                        Text {
                            anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
                            text: "×"; color: xm.containsMouse ? "#ff6b6b" : Theme.faint; font.pixelSize: 16
                            MouseArea { id: xm; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.userPresets = root.engine.call("presets.remove", [modelData]) }
                        }
                    }
                }
            }
        }
    }
}
