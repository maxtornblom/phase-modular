import QtQuick
import QtQuick.Controls

// Settings: audio device, monitor level, export length, generation and file options.
Sheet {
    id: root
    property var engine
    property var menu
    property var audio: ({})
    property var updater
    signal updateRequested
    readonly property var s: engine ? engine.settings : ({})
    objectName: "settings"
    z: 60
    title: "Settings"
    sheetWidth: 600; pageHeight: 640
    extras: Btn { text: "Reset to defaults"; onClicked: root.engine.resetSettings() }
    actions: Btn { text: "Done"; accent: true; onClicked: root.close() }

    function open() { audio = engine.audioInfo(); visible = true; flick.contentY = 0 }
    function setAudio(c) { audio = engine.setAudio(c) }
    function list(a) { return (a || []).map(v => ({ value: v, label: String(v) })) }

    component Row2: Item {
        id: r
        property string label: ""
        property string hint: ""
        default property alias content: slot.data
        width: parent ? parent.width : 0
        height: hint !== "" ? 40 + hintText.implicitHeight : 44
        Rectangle { visible: r.y > 0; x: 14; width: parent.width - 28; height: 1; color: Theme.line }
        Text { x: 14; y: r.hint !== "" ? 11 : 14; width: parent.width - slot.width - 44; text: r.label; color: Theme.text; font.pixelSize: 13; elide: Text.ElideRight }
        Text { id: hintText; x: 14; y: 30; width: parent.width - slot.width - 44; visible: r.hint !== ""; text: r.hint; color: Theme.dim; font.pixelSize: 11; wrapMode: Text.WordWrap }
        Row { id: slot; anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter; spacing: 8 }
    }
    component Section: Column {   // a heading and a white card with its rows
        id: sec
        property string text: ""
        default property alias rows: card.data
        width: parent.width; spacing: 7
        Text { x: 2; text: sec.text; color: Theme.dim; font.pixelSize: 12; font.weight: Font.DemiBold }
        Rectangle {
            width: parent.width; height: card.height; radius: 12; color: Theme.panel
            Column { id: card; width: parent.width }
        }
    }
    component Switch2: Rectangle {
        id: sw
        property bool on: false
        signal toggled(bool v)
        width: 36; height: 20; radius: 10
        color: on ? Theme.accent : sm.containsMouse ? Theme.border : Theme.selected
        Rectangle { x: sw.on ? 18 : 2; y: 2; width: 16; height: 16; radius: 10; color: "white"; Behavior on x { NumberAnimation { duration: 90 } } }
        MouseArea { id: sm; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: sw.toggled(!sw.on) }
    }

    Flickable {
        id: flick
        objectName: "settings-page"
        anchors.fill: parent
        contentHeight: body.implicitHeight + 32; clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
        Column {
            id: body
            x: 16; y: 16; width: flick.width - 32; spacing: 18
            Section {
                text: "Audio"
                Row2 {
                    label: "Audio driver"; visible: (root.audio.types || []).length > 1
                    Choice { menu: root.menu; current: root.audio.driver; options: (root.audio.types || []).map(t => ({ value: t.driver, label: t.driver })); onPicked: (v) => root.setAudio({ driver: v }) }
                }
                Row2 {
                    label: "Output device"
                    Choice {
                        menu: root.menu; current: root.audio.device
                        options: { for (const t of (root.audio.types || [])) if (t.driver === root.audio.driver) return root.list(t.devices); return [] }
                        onPicked: (v) => root.setAudio({ device: v })
                    }
                }
                Row2 { label: "Sample rate"; Choice { menu: root.menu; current: root.audio.sampleRate; options: root.list(root.audio.sampleRates).map(o => ({ value: o.value, label: o.value + " Hz" })); onPicked: (v) => root.setAudio({ sampleRate: v }) } }
                Row2 {
                    label: "Buffer size"
                    hint: (root.audio.latencyMs ? "About " + root.audio.latencyMs.toFixed(1) + " ms output latency. " : "") + "Raise it if the sound crackles."
                    Choice { menu: root.menu; current: root.audio.bufferSize; options: root.list(root.audio.bufferSizes).map(o => ({ value: o.value, label: o.value + " samples" })); onPicked: (v) => root.setAudio({ bufferSize: v }) }
                }
                Text { visible: !!root.audio.error; x: 14; bottomPadding: 10; width: parent.width - 28; text: root.audio.error || ""; color: "#ff6b6b"; font.pixelSize: 11; wrapMode: Text.WordWrap }
                Row2 {
                    label: "Output level"; hint: "Monitor level. Not included in exports; the patch master volume is."
                    DragNumber { value: (root.s.outputLevel === undefined ? 1 : root.s.outputLevel) * 100; suffix: "%"; dflt: 100; onMoved: (v) => root.engine.setSetting("outputLevel", v / 100) }
                }
                Row2 {
                    label: "Default export length"
                    Choice { menu: root.menu; current: root.s.exportBars; options: [4, 8, 16, 32, 64].map(n => ({ value: n, label: n + " bars" })).concat([{ value: "song", label: "Arrangement" }]); onPicked: (v) => root.engine.setSetting("exportBars", v) }
                }
            }
            Section {
                text: "Generation"
                Row2 {
                    label: "Startup genre"
                    Choice { menu: root.menu; current: root.s.startupGenre; options: root.engine.hasLogic ? root.engine.eval("phase.genres()").map(g => ({ value: g.id, label: g.label })) : []; onPicked: (v) => root.engine.setSetting("startupGenre", v) }
                }
                Row2 {
                    label: "Bars per new arrangement part"
                    Choice { menu: root.menu; current: root.s.partBars; options: [4, 8, 16, 32].map(n => ({ value: n, label: n + " bars" })); onPicked: (v) => root.engine.setSetting("partBars", v) }
                }
                Row2 {
                    label: "Random respects harmony lock"; hint: "Off: Random rerolls key, scale and chords even when locked"
                    Switch2 { on: root.s.randomizeRespectsHarmonyLock === true; onToggled: (v) => root.engine.setSetting("randomizeRespectsHarmonyLock", v) }
                }
            }
            Section {
                text: "Interface"
                Row2 {
                    label: "Knob sensitivity"
                    DragNumber { value: (root.s.knobSensitivity || 1) * 100; from: 25; to: 400; suffix: "%"; dflt: 100; onMoved: (v) => root.engine.setSetting("knobSensitivity", v / 100) }
                }
                Row2 {
                    label: "Cable style"
                    Choice { menu: root.menu; current: root.s.cableStyle || "curved"; options: [{ value: "curved", label: "Curved" }, { value: "straight", label: "Straight" }, { value: "tidy", label: "Tidy lanes" }]; onPicked: (v) => root.engine.setSetting("cableStyle", v) }
                }
                Row2 {
                    label: "Cable colours"; hint: "By signal: orange audio, blue notes, green clock, red gates, purple modulation"
                    Choice { menu: root.menu; current: root.s.cableColors || "each"; options: [{ value: "each", label: "Each its own" }, { value: "signal", label: "By signal" }]; onPicked: (v) => root.engine.setSetting("cableColors", v) }
                }
                Row2 {
                    label: "Show activity meters"
                    Switch2 { on: root.s.showMeters !== false; onToggled: (v) => root.engine.setSetting("showMeters", v) }
                }
                Row2 {
                    label: "Show the sound display"; hint: "The scope and spectrum in the bottom bar (W)"
                    Switch2 { on: root.s.showScope !== false; onToggled: (v) => root.engine.setSetting("showScope", v) }
                }
            }
            Section {
                text: "Files"
                Row2 {
                    label: "Autosave the patch and restore it on launch"
                    Switch2 { on: root.s.autosave !== false; onToggled: (v) => root.engine.setSetting("autosave", v) }
                }
            }
            Section {
                text: "Updates"
                Row2 {
                    label: "Look for a new version when PHASE starts"; hint: "Asks GitHub for the newest version. Nothing about you or your music is sent, and nothing is installed until you say so"
                    Switch2 { on: root.s.checkUpdates !== false; onToggled: (v) => root.engine.setSetting("checkUpdates", v) }
                }
                Row2 {
                    label: "You have PHASE " + (root.updater ? root.updater.version : "")
                    hint: !root.updater ? "" : root.updater.offered ? "Version " + root.updater.latest + " is out" : root.updater.state === "checking" ? "Looking..." : root.updater.state === "current" ? "This is the newest version" : root.updater.state === "checkfailed" ? root.updater.message : ""
                    Btn { text: root.updater && root.updater.offered ? "Update..." : "Look now"; onClicked: root.updater.offered ? root.updateRequested() : root.updater.check() }
                }
            }
        }
    }
}
