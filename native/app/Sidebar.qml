import QtQuick
import QtQuick.Dialogs

// The left column: buttons for the views, a search field, and groups that fold open: your projects and saved sounds, the
// styles, then every module by kind. A click on a module adds it in the middle of the rack, a drag places it.
Rectangle {
    id: root
    objectName: "sidebar"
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
    Component.onCompleted: { refreshPresets(); refreshSnippets(); readOpen() }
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
    property var categories: []
    property var shown: []              // the views on screen
    signal pick(string id, bool add)
    signal toggleSidebar
    signal openRequested
    signal stylesRequested

    readonly property bool searching: query !== ""
    property var openGroups: ({ seq: true })
    function toggle(id) { const o = Object.assign({}, openGroups); o[id] = !o[id]; openGroups = o; if (engine && engine.hasLogic) engine.run("localStorage.setItem('phase.browser'," + JSON.stringify(JSON.stringify(o)) + ")") }
    function openAt(id) { if (id === "") return; if (!openGroups[id]) toggle(id); Qt.callLater(() => { for (const c of col.children) if (c.gid === id) flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, c.y)) }) }
    function readOpen() { try { const o = JSON.parse(engine.eval("localStorage.getItem('phase.browser')")); if (o) openGroups = o } catch (e) {} }

    color: Theme.bg

    component Heading: Rectangle {  // the row of a group: icon, name, how many, and a plus where there is something to add
        id: hd
        property string gid: ""
        property string icon: ""
        property string label: ""
        property int count: -1
        property string addTip: ""      // set = show the plus
        readonly property bool open: root.searching || !!root.openGroups[gid]
        signal addClicked
        width: col.width; height: 34; radius: 5
        color: hm.containsMouse ? Theme.hover : open ? Theme.group : "transparent"
        Icon { x: 11; anchors.verticalCenter: parent.verticalCenter; name: hd.icon; size: 17; color: Theme.text }
        Text { x: 40; anchors.verticalCenter: parent.verticalCenter; text: hd.label; color: Theme.text; font.pixelSize: 12; font.weight: Font.DemiBold }
        Text { visible: hd.count >= 0; anchors.right: parent.right; anchors.rightMargin: hd.addTip !== "" ? 34 : 12; anchors.verticalCenter: parent.verticalCenter; text: hd.count; color: Theme.dim; font.pixelSize: 11 }
        MouseArea { id: hm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.toggle(hd.gid) }
        Rectangle {
            visible: hd.addTip !== ""
            anchors.right: parent.right; anchors.rightMargin: 5; anchors.verticalCenter: parent.verticalCenter; width: 24; height: 24; radius: 4
            color: pm.containsMouse ? Theme.pressed : "transparent"
            Icon { anchors.centerIn: parent; name: "plus"; size: 16; color: Theme.text }
            Tip { text: hd.addTip; shown: pm.containsMouse }
            MouseArea { id: pm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: hd.addClicked() }
        }
    }
    component Entry: Rectangle {    // one line in a group: a coloured square and a name
        id: en
        property string label: ""
        property color dot: "transparent"
        property bool on: false
        property bool removable: false
        property string tip: ""
        signal clicked
        signal removed
        width: col.width; height: 28; radius: 5
        color: on ? Theme.group : em.containsMouse || xm.containsMouse ? Theme.hover : "transparent"
        Rectangle { x: 28; anchors.verticalCenter: parent.verticalCenter; width: 7; height: 7; radius: 1.5; color: en.dot }
        Text { x: 45; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 45 - (en.removable ? 26 : 8); elide: Text.ElideRight; text: en.label; color: Theme.text2; font.pixelSize: 12; font.weight: en.on ? Font.DemiBold : Font.Medium }
        Tip { text: en.tip; shown: em.containsMouse }
        MouseArea { id: em; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: en.clicked() }
        Icon {
            visible: en.removable && (em.containsMouse || xm.containsMouse)
            anchors.right: parent.right; anchors.rightMargin: 9; anchors.verticalCenter: parent.verticalCenter; name: "x"; size: 13; color: xm.containsMouse ? "#e5484d" : Theme.dim
            MouseArea { id: xm; anchors.fill: parent; anchors.margins: -5; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: en.removed() }
        }
    }
    component Small: Rectangle {    // a flat button inside a group
        id: sb
        property string text: ""
        signal clicked
        height: 26; radius: 5; color: sbm.containsMouse ? Theme.hover : Theme.surface
        Text { anchors.centerIn: parent; text: sb.text; color: Theme.text; font.pixelSize: 11; font.weight: Font.Medium }
        MouseArea { id: sbm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: sb.clicked() }
    }
    component Hint: Text { width: col.width - 40; x: 28; topPadding: 6; bottomPadding: 6; color: Theme.faint; font.pixelSize: 11; wrapMode: Text.WordWrap }

    // ---- views ----
    Row {
        x: 10; y: 6; spacing: 4
        Repeater {
            model: [{ id: "racks", icon: "patch", tip: "Racks (Ctrl+1)" }, { id: "mixer", icon: "mixer", tip: "Mixer (Ctrl+2)" }, { id: "arrange", icon: "arrange", tip: "Arrange (Ctrl+3)" }]
            Rectangle {
                id: vb
                required property var modelData
                objectName: "view-" + modelData.id
                readonly property bool on: root.shown.indexOf(modelData.id) >= 0
                width: 40; height: 28; radius: 5; color: on ? Theme.group : vm.containsMouse ? Theme.hover : "transparent"
                Icon { anchors.centerIn: parent; name: vb.modelData.icon; size: 18; color: vb.on || vm.containsMouse ? Theme.text : Theme.dim }
                Tip { text: vb.modelData.tip + ". Ctrl+click shows it beside the others"; shown: vm.containsMouse }
                MouseArea { id: vm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: (e) => root.pick(vb.modelData.id, (e.modifiers & (Qt.ControlModifier | Qt.ShiftModifier | Qt.MetaModifier)) !== 0) }
            }
        }
    }
    Rectangle {
        anchors.right: parent.right; anchors.rightMargin: 8; y: 6; width: 30; height: 28; radius: 5; color: cb.containsMouse ? Theme.hover : Theme.surface
        Icon { anchors.centerIn: parent; name: "sidebar"; size: 16; color: Theme.text }
        Tip { text: "Fold away (Ctrl+\\)"; shown: cb.containsMouse }
        MouseArea { id: cb; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.toggleSidebar() }
    }

    Rectangle { // search
        x: 10; y: 42; width: root.width - 18; height: 32; radius: 5; color: Theme.surface; border.width: searchIn.activeFocus ? 1 : 0; border.color: Theme.border
        Icon { x: 10; anchors.verticalCenter: parent.verticalCenter; name: "search"; size: 16; color: Theme.dim }
        TextInput {
            id: searchIn
            objectName: "search"
            x: 34; width: parent.width - 58; height: parent.height; verticalAlignment: TextInput.AlignVCenter
            color: Theme.text; font.pixelSize: 12; clip: true; selectByMouse: true
            text: root.query
            onTextEdited: root.query = text
            onAccepted: focus = false
            Keys.onEscapePressed: { root.query = ""; focus = false }
            Text { visible: !parent.text && !parent.activeFocus; anchors.verticalCenter: parent.verticalCenter; text: "Search"; color: Theme.dim; font.pixelSize: 12 }
        }
        Icon {
            visible: root.searching; anchors.right: parent.right; anchors.rightMargin: 9; anchors.verticalCenter: parent.verticalCenter; name: "x"; size: 13; color: Theme.dim
            MouseArea { anchors.fill: parent; anchors.margins: -5; cursorShape: Qt.PointingHandCursor; onClicked: root.query = "" }
        }
    }

    Flickable {
        id: flick
        x: 10; y: 82; width: root.width - 18; height: root.height - y
        contentHeight: col.height + 20
        clip: true; boundsBehavior: Flickable.StopAtBounds
        interactive: contentHeight > height   // never steal a drag from a list item when everything fits
        Column {
            id: col
            width: flick.width - 6
            spacing: 3

            Column { // projects: whole racks stored under a name
                readonly property string gid: "projects"
                readonly property var list: root.userPresets.filter(n => root.hit(n))
                width: col.width; spacing: 1
                visible: !root.masterView && (!root.searching || list.length > 0)
                Heading { id: hp; gid: "projects"; icon: "open"; label: "Projects"; count: root.userPresets.length; addTip: "Store this project"; onAddClicked: { root.userPresets = root.engine.call("presets.save", [root.presetName]); root.presetName = ""; if (!open) root.toggle(gid) } }
                Column {
                    visible: hp.open; width: col.width; spacing: 1
                    Item {
                        visible: !root.searching; width: col.width; height: 34
                        Rectangle {
                            x: 24; y: 4; width: parent.width - 24 - 62; height: 26; radius: 5; color: Theme.surface; border.width: nameIn.activeFocus ? 1 : 0; border.color: Theme.accent
                            TextInput {
                                id: nameIn
                                anchors.fill: parent; anchors.leftMargin: 8; anchors.rightMargin: 8; verticalAlignment: TextInput.AlignVCenter
                                color: Theme.text; font.pixelSize: 12; clip: true
                                text: root.presetName; onTextEdited: root.presetName = text
                                onAccepted: { root.userPresets = root.engine.call("presets.save", [text]); root.presetName = ""; focus = false }
                                Text { visible: !parent.text && !parent.activeFocus; text: "Name"; color: Theme.faint; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter }
                            }
                        }
                        Small { anchors.right: parent.right; y: 4; width: 56; text: "Store"; onClicked: { root.userPresets = root.engine.call("presets.save", [root.presetName]); root.presetName = ""; nameIn.focus = false } }
                    }
                    Repeater { model: parent.visible ? root.userPresets.filter(n => root.hit(n)) : []
                        Entry { required property var modelData; label: modelData; dot: Theme.faint; removable: true; onClicked: root.engine.act("presets.load", [modelData]); onRemoved: root.userPresets = root.engine.call("presets.remove", [modelData]) } }
                    Small { visible: !root.searching; x: 24; width: col.width - 24; text: "Open a file…"; onClicked: root.openRequested() }
                }
            }

            Column { // saved racks, parts and sounds
                readonly property string gid: "sounds"
                width: col.width; spacing: 1
                visible: !root.searching || root.snippets.some(s => root.hit(s.name))
                Heading { id: hs; gid: "sounds"; icon: "star"; label: "Sounds"; count: root.snippets.length; addTip: "Save this rack"; onAddClicked: { root.engine.call("snippets.saveRack", ["Rack " + (root.snippets.length + 1)]); Prefs.snippetsRev++; root.savedTab = "racks"; if (!open) root.toggle(gid) } }
                Column {
                    visible: hs.open; width: col.width; spacing: 3; topPadding: 3
                    Row {   // Racks | Sounds
                        visible: !root.searching; x: 24; spacing: 4
                        Repeater {
                            model: [{ t: "Racks", v: "racks" }, { t: "Sounds", v: "sounds" }]
                            Rectangle {
                                required property var modelData
                                objectName: "saved-tab-" + modelData.v
                                width: (col.width - 28) / 2; height: 26; radius: 5
                                color: root.savedTab === modelData.v ? Theme.selected : (tm.containsMouse ? Theme.hover : Theme.surface)
                                Text { anchors.centerIn: parent; text: modelData.t; color: Theme.text; font.pixelSize: 11; font.weight: root.savedTab === modelData.v ? Font.DemiBold : Font.Medium }
                                MouseArea { id: tm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.savedTab = modelData.v }
                            }
                        }
                    }
                    Row {
                        visible: !root.searching && root.savedTab === "racks"; x: 24; spacing: 4
                        Small { width: (col.width - 28) / 2; text: "Export…"; onClicked: exportRackDialog.open() }
                        Small { width: (col.width - 28) / 2; text: "Import…"; onClicked: importRackDialog.open() }
                    }
                    Hint { visible: root.note !== ""; text: root.note }
                    Hint { visible: !root.searching && root.shownSnippets.length === 0; text: root.savedTab === "racks" ? "No racks saved yet. The + above saves this one." : "Right-click a module, then Save sound." }
                    Repeater { model: root.searching ? root.snippets.filter(s => root.hit(s.name)) : root.shownSnippets
                        Entry { required property var modelData; label: modelData.name; dot: modelData.kind === "rack" ? "#5c8df6" : modelData.kind === "sound" ? "#3fd36a" : "#f9b27c"; removable: true; onClicked: root.addSnippet(modelData.name); onRemoved: { root.engine.call("snippets.remove", [modelData.name]); Prefs.snippetsRev++ } } }
                }
            }

            Column { // the styles, each with its factory rack
                id: stylesGroup
                readonly property string gid: "styles"
                readonly property var all: root.engine && root.engine.hasLogic && Prefs.stylesRev >= 0 ? root.engine.eval("phase.genres()") : []
                readonly property var list: all.filter(g => root.hit(g.label))
                width: col.width; spacing: 1
                visible: !root.masterView && list.length > 0
                Heading { id: ht; gid: "styles"; icon: "dice"; label: "Styles"; count: stylesGroup.all.length; addTip: "Add or change styles"; onAddClicked: root.stylesRequested() }
                Repeater { model: ht.open ? stylesGroup.list : []
                    Entry { required property var modelData; label: modelData.label; dot: modelData.color; on: root.engine.globals.genre === modelData.id; tip: "Load this style's factory rack"; onClicked: root.engine.act("loadFactoryPreset", [modelData.id]) } }
            }

            Repeater { // the modules, by kind
                model: root.categories
                Column {
                    id: group
                    required property var modelData
                    readonly property string gid: modelData.id
                    readonly property var list: modelData.list.filter(m => root.hit(m.label) && (!root.masterView || m.effect))
                    width: col.width; spacing: 1
                    visible: list.length > 0
                    Heading { id: hg; gid: group.gid; icon: group.modelData.icon; label: group.modelData.label; count: group.list.length }
                    Repeater {
                        model: hg.open ? group.list : []
                        Rectangle {
                            required property var modelData
                            objectName: "sbitem-" + modelData.type
                            width: col.width; height: 28; radius: 5
                            color: m.containsMouse ? Theme.hover : "transparent"
                            Rectangle { x: 28; anchors.verticalCenter: parent.verticalCenter; width: 7; height: 7; radius: 1.5; color: modelData.color }
                            Text { x: 45; anchors.verticalCenter: parent.verticalCenter; text: modelData.label; color: Theme.text2; font.pixelSize: 12; font.weight: Font.Medium }
                            MouseArea {
                                id: m
                                anchors.fill: parent
                                hoverEnabled: true
                                preventStealing: true   // the list scrolls, so it must not take the drag from the item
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
        }
    }
    Rectangle { // how far down the list is
        visible: flick.contentHeight > flick.height
        anchors.right: parent.right; anchors.rightMargin: 3; width: 4; radius: 2; color: Theme.border
        y: flick.y + flick.contentY / flick.contentHeight * flick.height; height: Math.max(30, flick.height * flick.height / flick.contentHeight - 6)
    }
}
