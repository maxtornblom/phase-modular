import QtQuick
import QtQuick.Dialogs
import QtQuick.Window
import "lettering.mjs" as Lettering

// The left column: the views, a search field, a bar with an icon per group (your projects and saved sounds, the styles,
// then every kind of module), and beside it what is in the group. A click on a module adds it in the middle of the rack, a drag places it.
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

    property bool pictures: true        // cards with pictures, or a list of names
    function setPictures(on) { pictures = on; look = null; flick.contentY = 0; if (engine && engine.hasLogic) engine.run("localStorage.setItem('phase.pictures','" + (on ? "1" : "0") + "')") }
    readonly property bool searching: query !== ""
    // ---- the group on show: "projects", "sounds", "styles" or a kind of module ----
    property string chosen: "seq"
    readonly property var kinds: categories.filter(c => !masterView || c.list.some(m => m.effect))
    readonly property var groups: (masterView ? [{ id: "sounds", icon: "star", label: "Sounds" }]
        : [{ id: "projects", icon: "open", label: "Projects" }, { id: "sounds", icon: "star", label: "Sounds" }, { id: "styles", icon: "dice", label: "Styles" }]).concat(kinds)
    readonly property string group: groups.some(g => g.id === chosen) ? chosen : kinds.length ? kinds[0].id : "sounds"
    readonly property var groupInfo: groups.find(g => g.id === group) || ({ label: "" })
    // cards: two beside each other where both panels are narrow, else one over the whole width
    function shotWidth(m) { return 106 * (m.width || 200) / 504 }
    readonly property var wide: { const o = {}, half = (col.width - 4) / 2 - 8; for (let i = 0; i < modules.length; ++i) { const n = modules[i + 1]; if (shotWidth(modules[i]) <= half && n && shotWidth(n) <= half) ++i; else o[modules[i].type] = true } return o }
    readonly property var styles: engine && engine.hasLogic && Prefs.stylesRev >= 0 ? engine.eval("phase.genres()") : []
    readonly property var modules: { const out = []; for (const c of kinds) if (searching || c.id === group) for (const m of c.list) if (hit(m.label) && (!masterView || m.effect)) out.push(m); return out }
    function openAt(id) { if (id === "") return; chosen = id; query = ""; flick.contentY = 0; if (engine && engine.hasLogic) engine.run("localStorage.setItem('phase.group'," + JSON.stringify(id) + ")") }
    function readOpen() { if (engine && engine.hasLogic) { chosen = engine.eval("localStorage.getItem('phase.group')") || "seq"; pictures = engine.eval("localStorage.getItem('phase.pictures')") !== "0" } }
    onSearchingChanged: flick.contentY = 0

    color: Theme.bg

    component Entry: Item { // one line: a name, its colour as a line under it like the styles above the rack
        id: en
        property string label: ""
        property color dot: "transparent"
        property bool on: false
        property bool removable: false
        property string tip: ""
        signal clicked
        signal removed
        width: col.width; height: 36
        Rectangle { anchors.fill: parent; radius: 10; color: Theme.group; opacity: em.containsMouse || xm.containsMouse ? 1 : 0; Behavior on opacity { NumberAnimation { duration: 90 } } }
        Text { id: enName; x: 8; y: 7; width: parent.width - 8 - (en.removable ? 24 : 6); elide: Text.ElideRight; text: en.label; color: en.on ? Theme.text : Theme.text2; font.pixelSize: 13; font.weight: Font.Medium }
        Rectangle { x: 8; y: 27; height: 3; radius: 1.5; color: en.dot; opacity: en.on ? 1 : 0.6; width: en.on ? Math.min(enName.implicitWidth, enName.width) : em.containsMouse ? 20 : 8; Behavior on width { NumberAnimation { duration: 160; easing.type: Easing.OutQuad } } }
        Tip { text: en.tip; shown: em.containsMouse }
        MouseArea { id: em; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: en.clicked() }
        Icon {
            visible: en.removable && (em.containsMouse || xm.containsMouse)
            anchors.right: parent.right; anchors.rightMargin: 7; anchors.verticalCenter: parent.verticalCenter; name: "x"; size: 14; color: xm.containsMouse ? "#e5484d" : Theme.dim
            MouseArea { id: xm; anchors.fill: parent; anchors.margins: -5; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: en.removed() }
        }
    }
    component Small: Rectangle { // a quiet button in the list
        id: sb
        property string text: ""
        signal clicked
        height: 30; radius: 15; color: sbm.containsMouse ? Theme.hover : Theme.surface
        Text { anchors.centerIn: parent; text: sb.text; color: Theme.text; font.pixelSize: 12; font.weight: Font.Medium }
        MouseArea { id: sbm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: sb.clicked() }
    }
    component Hint: Text { width: col.width - 12; x: 8; topPadding: 6; bottomPadding: 6; color: Theme.dim; font.pixelSize: 12; wrapMode: Text.WordWrap }

    // ---- views: racks, mixer, arrange ----
    Rectangle {
        x: 10; y: 10; width: 3 * 42 + 6; height: 34; radius: 17; color: Theme.panel
        Row {
            x: 3; y: 3
            Repeater {
                model: [{ id: "racks", icon: "patch", tip: "Racks (Ctrl+1)" }, { id: "mixer", icon: "mixer", tip: "Mixer (Ctrl+2)" }, { id: "arrange", icon: "arrange", tip: "Arrange (Ctrl+3)" }]
                Rectangle {
                    id: vb
                    required property var modelData
                    objectName: "view-" + modelData.id
                    readonly property bool on: root.shown.indexOf(modelData.id) >= 0
                    width: 42; height: 28; radius: 14; color: on ? Theme.selected : "transparent"
                    Behavior on color { ColorAnimation { duration: 120 } }
                    Icon { anchors.centerIn: parent; name: vb.modelData.icon; size: 18; color: vb.on ? Theme.text : vm.containsMouse ? Theme.accent : Theme.dim }
                    Tip { text: vb.modelData.tip + ". Ctrl+click shows it beside the others"; shown: vm.containsMouse }
                    MouseArea { id: vm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: (e) => root.pick(vb.modelData.id, (e.modifiers & (Qt.ControlModifier | Qt.ShiftModifier | Qt.MetaModifier)) !== 0) }
                }
            }
        }
    }
    Item { // fold away
        anchors.right: parent.right; anchors.rightMargin: 8; y: 10; width: 34; height: 34
        Icon { anchors.centerIn: parent; name: "sidebar"; size: 18; color: cb.containsMouse ? Theme.accent : Theme.dim }
        Tip { text: "Fold away (Ctrl+\\)"; shown: cb.containsMouse }
        MouseArea { id: cb; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.toggleSidebar() }
    }

    Rectangle { // search
        x: 10; y: 54; width: root.width - 20; height: 36; radius: 18; color: Theme.panel; border.width: searchIn.activeFocus ? 1.5 : 0; border.color: Theme.accent
        Icon { x: 12; anchors.verticalCenter: parent.verticalCenter; name: "search"; size: 16; color: searchIn.activeFocus ? Theme.accent : Theme.dim }
        TextInput {
            id: searchIn
            objectName: "search"
            x: 36; width: parent.width - 62; height: parent.height; verticalAlignment: TextInput.AlignVCenter
            color: Theme.text; font.pixelSize: 13; clip: true; selectByMouse: true
            text: root.query
            onTextEdited: root.query = text
            onAccepted: focus = false
            Keys.onEscapePressed: { root.query = ""; focus = false }
            Text { visible: !parent.text && !parent.activeFocus; anchors.verticalCenter: parent.verticalCenter; text: "Find a module"; color: Theme.dim; font.pixelSize: 13 }
        }
        Icon {
            visible: root.searching; anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter; name: "x"; size: 13; color: Theme.dim
            MouseArea { anchors.fill: parent; anchors.margins: -5; cursorShape: Qt.PointingHandCursor; onClicked: root.query = "" }
        }
    }

    Rectangle { // the groups: an icon each, the orange mark slides to the one on show
        id: groupBar
        x: 10; y: 100; width: 44; height: root.height - y - 8; radius: 16; color: Theme.panel
        readonly property real step: Math.min(44, (height - 25) / Math.max(1, root.groups.length))
        readonly property int own: root.masterView ? 1 : 3          // projects, sounds, styles: a small gap after them
        function rowY(i) { return 6 + i * step + (i >= own ? 13 : 0) }
        Rectangle {
            visible: !root.searching
            readonly property int at: root.groups.findIndex(g => g.id === root.group)
            x: 4; width: 36; height: Math.min(36, groupBar.step); radius: 12; color: Theme.selected
            y: groupBar.rowY(at) + (groupBar.step - height) / 2
            Behavior on y { NumberAnimation { duration: 160; easing.type: Easing.OutQuad } }
            Rectangle { x: 0; anchors.verticalCenter: parent.verticalCenter; width: 3; height: 16; radius: 1.5; color: Theme.accent }
        }
        Rectangle { x: 12; y: groupBar.rowY(groupBar.own) - 7; width: 20; height: 1; color: Theme.ringOff }
        Repeater {
            model: root.groups
            Item {
                id: gb
                required property var modelData
                required property int index
                objectName: "group-" + modelData.id
                y: groupBar.rowY(index); width: 44; height: groupBar.step
                Icon { anchors.centerIn: parent; name: gb.modelData.icon; size: 19; color: gm.containsMouse ? Theme.accent : !root.searching && gb.modelData.id === root.group ? Theme.text : Theme.dim }
                Tip { text: gb.modelData.label; shown: gm.containsMouse }
                MouseArea { id: gm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.openAt(gb.modelData.id) }
            }
        }
    }

    // ---- what is in the group ----
    Item {
        id: title
        x: 62; y: 100; width: root.width - x - 8; height: 34
        readonly property int count: root.searching ? root.modules.length : root.group === "projects" ? root.userPresets.length : root.group === "sounds" ? root.snippets.length : root.group === "styles" ? root.styles.length : root.modules.length
        readonly property string addTip: root.searching ? "" : root.group === "projects" ? "Store this project" : root.group === "sounds" ? "Save this rack" : root.group === "styles" ? "Add or change styles" : ""
        Text { x: 8; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 42; elide: Text.ElideRight; text: (root.searching ? "Found" : root.groupInfo.label) + (title.addTip === "" ? "  " + title.count : ""); fontSizeMode: Text.HorizontalFit; minimumPixelSize: 11; color: Theme.text; font.pixelSize: 14; font.weight: Font.DemiBold }
        Item { // pictures or names
            objectName: "list-style"
            visible: title.addTip === ""
            anchors.right: parent.right; width: 30; height: parent.height
            Icon { anchors.centerIn: parent; name: root.pictures ? "notes2" : "racks"; size: 16; color: lsm.containsMouse ? Theme.accent : Theme.dim }
            Tip { text: root.pictures ? "Only the names" : "Pictures of the modules"; shown: lsm.containsMouse }
            MouseArea { id: lsm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.setPictures(!root.pictures) }
        }
        Rectangle {
            visible: title.addTip !== ""
            anchors.right: parent.right; anchors.rightMargin: 4; anchors.verticalCenter: parent.verticalCenter; width: 26; height: 26; radius: 13
            color: pm.containsMouse ? Theme.accent : Theme.surface
            Icon { anchors.centerIn: parent; name: "plus"; size: 15; color: pm.containsMouse ? "white" : Theme.text }
            Tip { text: title.addTip; shown: pm.containsMouse }
            MouseArea {
                id: pm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                onClicked: {
                    if (root.group === "projects") root.store()
                    else if (root.group === "sounds") { root.engine.call("snippets.saveRack", ["Rack " + (root.snippets.length + 1)]); Prefs.snippetsRev++; root.savedTab = "racks" }
                    else root.stylesRequested()
                }
            }
        }
    }
    function store() { userPresets = engine.call("presets.save", [presetName]); presetName = "" }

    Flickable {
        id: flick
        x: 62; y: 138; width: root.width - x - 8; height: root.height - y - 8
        contentHeight: col.height + 8
        clip: true; boundsBehavior: Flickable.StopAtBounds
        interactive: contentHeight > height   // never steal a drag from a list item when everything fits
        Column {
            id: col
            width: flick.width - 4
            spacing: 2

            Column { // projects: whole racks stored under a name
                visible: !root.masterView && (root.searching ? root.userPresets.some(n => root.hit(n)) : root.group === "projects")
                width: col.width; spacing: 4
                Rectangle {
                    visible: !root.searching
                    x: 2; width: parent.width - 4; height: 32; radius: 16; color: Theme.panel; border.width: nameIn.activeFocus ? 1.5 : 0; border.color: Theme.accent
                    TextInput {
                        id: nameIn
                        anchors.fill: parent; anchors.leftMargin: 12; anchors.rightMargin: 10; verticalAlignment: TextInput.AlignVCenter
                        color: Theme.text; font.pixelSize: 13; clip: true
                        text: root.presetName; onTextEdited: root.presetName = text
                        onAccepted: { root.store(); focus = false }
                        Text { visible: !parent.text && !parent.activeFocus; text: "Project name"; color: Theme.dim; font.pixelSize: 13; anchors.verticalCenter: parent.verticalCenter }
                    }
                }
                Row {
                    visible: !root.searching; x: 2; spacing: 4
                    Small { width: (col.width - 8) / 2; text: "Store"; onClicked: { root.store(); nameIn.focus = false } }
                    Small { width: (col.width - 8) / 2; text: "Open…"; onClicked: root.openRequested() }
                }
                Hint { visible: !root.searching && root.userPresets.length === 0; text: "Nothing stored yet. Give this rack a name and store it." }
                Repeater { model: parent.visible ? root.userPresets.filter(n => root.hit(n)) : []
                    Entry { required property var modelData; label: modelData; dot: Theme.faint; removable: true; onClicked: root.engine.act("presets.load", [modelData]); onRemoved: root.userPresets = root.engine.call("presets.remove", [modelData]) } }
            }

            Column { // saved racks, parts and sounds
                visible: root.searching ? root.snippets.some(s => root.hit(s.name)) : root.group === "sounds"
                width: col.width; spacing: 4
                Rectangle { // Racks | Sounds
                    id: tabs
                    visible: !root.searching; x: 2; width: parent.width - 4; height: 32; radius: 16; color: Theme.panel
                    Rectangle { x: root.savedTab === "racks" ? 3 : parent.width / 2; y: 3; width: parent.width / 2 - 3; height: 26; radius: 13; color: Theme.selected; Behavior on x { NumberAnimation { duration: 140; easing.type: Easing.OutQuad } } }
                    Row {
                        Repeater {
                            model: [{ t: "Racks", v: "racks" }, { t: "Sounds", v: "sounds" }]
                            Item {
                                required property var modelData
                                objectName: "saved-tab-" + modelData.v
                                width: tabs.width / 2; height: 32
                                Text { anchors.centerIn: parent; text: modelData.t; color: root.savedTab === modelData.v ? Theme.text : Theme.dim; font.pixelSize: 12; font.weight: Font.Medium }
                                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.savedTab = modelData.v }
                            }
                        }
                    }
                }
                Row {
                    visible: !root.searching && root.savedTab === "racks"; x: 2; spacing: 4
                    Small { width: (col.width - 8) / 2; text: "Export…"; onClicked: exportRackDialog.open() }
                    Small { width: (col.width - 8) / 2; text: "Import…"; onClicked: importRackDialog.open() }
                }
                Hint { visible: root.note !== "" && !root.searching; text: root.note }
                Hint { visible: !root.searching && root.shownSnippets.length === 0; text: root.savedTab === "racks" ? "No racks saved yet. The + above saves this one." : "Right-click a module, then Save sound." }
                Repeater { model: !parent.visible ? [] : root.searching ? root.snippets.filter(s => root.hit(s.name)) : root.shownSnippets
                    Entry { required property var modelData; label: modelData.name; dot: modelData.kind === "rack" ? "#5c8df6" : modelData.kind === "sound" ? "#3fd36a" : "#f9b27c"; removable: true; onClicked: root.addSnippet(modelData.name); onRemoved: { root.engine.call("snippets.remove", [modelData.name]); Prefs.snippetsRev++ } } }
            }

            Column { // the styles, each with its factory rack
                visible: !root.masterView && (root.searching ? root.styles.some(g => root.hit(g.label)) : root.group === "styles")
                width: col.width; spacing: 0
                Repeater { model: parent.visible ? root.styles.filter(g => root.hit(g.label)) : []
                    Entry { required property var modelData; label: modelData.label; dot: modelData.color; on: root.engine.globals.genre === modelData.id; tip: "Load this style's factory rack"; onClicked: root.engine.act("loadFactoryPreset", [modelData.id]) } }
            }

            Hint { visible: root.searching && root.modules.length === 0; text: "No module has that name." }

            Flow { // the modules: cards with a picture of the panel, or only the names. A click adds one, a drag places it
                width: col.width; spacing: 4
                Repeater {
                    model: root.modules
                    Item {
                        id: item
                        required property var modelData
                        objectName: "sbitem-" + modelData.type
                        readonly property real shotW: Math.min(root.shotWidth(modelData), col.width - 16)
                        width: !root.pictures || root.wide[modelData.type] ? col.width : Math.floor((col.width - 4) / 2)
                        height: root.pictures ? 142 : 34
                        Rectangle { anchors.fill: parent; radius: 10; color: m.containsMouse ? Theme.selected : Theme.panel; opacity: root.pictures || m.containsMouse ? 1 : 0; Behavior on color { ColorAnimation { duration: 90 } } }
                        Image { // (loaded at the very size it has on screen, on whole pixels: scaled any further it would be soft)
                            visible: root.pictures
                            width: Math.round(item.shotW); height: Math.round(item.shotW * 504 / (item.modelData.width || 200)); x: Math.round((item.width - width) / 2); y: 8 + Math.round((106 - height) / 2)
                            sourceSize: Qt.size(Math.round(width * root.dots), Math.round(height * root.dots))
                            Rectangle { anchors.fill: parent; color: "transparent"; border.width: 1; border.color: Theme.light ? "#28000000" : "#2CFFFFFF" }
                            source: root.pictures ? "panels/" + item.modelData.type + ".jpg" : ""; asynchronous: true
                        }
                        Text {
                            x: root.pictures ? 4 : 8; width: parent.width - 2 * x; y: root.pictures ? 120 : 9; elide: Text.ElideRight
                            horizontalAlignment: root.pictures ? Text.AlignHCenter : Text.AlignLeft
                            text: item.modelData.label; color: m.containsMouse ? Theme.text : Theme.text2; font.pixelSize: root.pictures ? 12 : 13; font.weight: Font.Medium; fontSizeMode: Text.HorizontalFit; minimumPixelSize: 11
                        }
                        MouseArea {
                            id: m
                            onContainsMouseChanged: root.point(item, containsMouse)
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
                                if (moved) { root.look = null; root.dragging(item.modelData, g.x, g.y) }
                            }
                            onReleased: (e) => {
                                const g = mapToItem(null, e.x, e.y)
                                root.dragging(null, 0, 0)
                                if (moved) root.dropped(item.modelData.type, item.modelData.width, g.x, g.y)
                                else root.add(item.modelData.type)
                            }
                        }
                    }
                }
            }
        }
    }

    // ---- a large picture and a description beside the list while the mouse rests on a module ----
    readonly property real dots: Screen.devicePixelRatio || 1
    property var look: null        // the module on show
    property real lookY: 0
    property var pointed: null
    function point(item, on) {
        if (on) { pointed = item; if (look) showLook(); else lookTimer.restart() }
        else if (pointed === item) { pointed = null; lookTimer.stop(); lookOff.restart() }
    }
    function showLook() { if (!pointed) return; look = pointed.modelData; lookY = pointed.mapToItem(root, 0, pointed.height / 2).y }
    Timer { id: lookTimer; interval: 380; onTriggered: root.showLook() }
    Timer { id: lookOff; interval: 90; onTriggered: if (!root.pointed) root.look = null }
    Connections { target: flick; function onMovementStarted() { root.look = null } }
    Rectangle { // the picture, and beside it what the module does
        id: card
        objectName: "module-look"
        visible: root.look !== null && root.visible
        readonly property real wide: root.look ? root.look.width || 200 : 200
        readonly property int wordsW: 264
        readonly property int shotH: Math.round(Math.min(588, root.height - 40, (root.Window.width - root.width - 56 - wordsW) * 504 / wide))   // (a little larger than in the rack at 100 %)
        x: root.width + 4; y: Math.round(Math.max(8, Math.min(root.height - height - 8, root.lookY - height / 2))); z: 50
        width: lookShot.width + wordsW + 40; height: Math.max(shotH, words.height) + 24; radius: 16
        color: Theme.panel; border.width: 1; border.color: Theme.border
        Image { // (loaded at the size it is shown, so nothing is scaled a second time)
            id: lookShot
            objectName: "module-look-shot"
            x: 12; y: 12; height: parent.shotH; width: Math.round(height * parent.wide / 504)
            sourceSize: Qt.size(Math.round(width * root.dots), Math.round(height * root.dots))
            source: root.look ? "panels/" + root.look.type + ".jpg" : ""
        }
        component Jacks: Column { // the names of the jacks on one side
            property string title
            property var names: []
            visible: names.length > 0; width: parent.width; spacing: 3
            Text { text: parent.title; color: Theme.dim; font.pixelSize: 11; font.weight: Font.DemiBold }
            Text { width: parent.width; text: parent.names.map(n => Lettering.sentence(n).replace(/ /g, "\u00a0")).join(",  "); color: Theme.text2; font.pixelSize: 12; wrapMode: Text.WordWrap; lineHeight: 1.2 }
        }
        Column {
            id: words
            objectName: "module-look-words"
            readonly property var kind: root.look ? root.categories.find(c => c.list.some(m => m.type === root.look.type)) : null
            x: lookShot.x + lookShot.width + 16; y: 12; width: card.wordsW; spacing: 14
            Column {
                width: parent.width; spacing: 2
                Text { width: parent.width; text: root.look ? root.look.label : ""; color: Theme.text; font.pixelSize: 19; font.weight: Font.DemiBold; wrapMode: Text.WordWrap }
                Text { text: words.kind ? words.kind.label : ""; color: Theme.dim; font.pixelSize: 12; font.weight: Font.Medium }
            }
            Text { objectName: "module-look-about"; width: parent.width; text: root.look ? root.look.about || "" : ""; color: Theme.text; font.pixelSize: 14; wrapMode: Text.WordWrap; lineHeight: 1.25 }
            Column {
                visible: !!(root.look && root.look.tryThis); width: parent.width; spacing: 3
                Text { text: "Try this"; color: Theme.accent; font.pixelSize: 12; font.weight: Font.DemiBold }
                Text { objectName: "module-look-try"; width: parent.width; text: root.look ? root.look.tryThis || "" : ""; color: Theme.text2; font.pixelSize: 13; wrapMode: Text.WordWrap; lineHeight: 1.25 }
            }
            Rectangle { width: parent.width; height: 1; color: Theme.border }
            Jacks { title: "Goes in"; names: root.look && root.look.ins || [] }
            Jacks { title: "Comes out"; names: root.look && root.look.outs || [] }
        }
    }
    Rectangle { // how far down the list is
        visible: flick.contentHeight > flick.height
        anchors.right: parent.right; anchors.rightMargin: 3; width: 3; radius: 1.5; color: Theme.border
        y: flick.y + flick.contentY / flick.contentHeight * flick.height; height: Math.max(30, flick.height * flick.height / flick.contentHeight - 6)
    }
}
