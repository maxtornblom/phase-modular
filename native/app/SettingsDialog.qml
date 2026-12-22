import QtQuick
import QtQuick.Controls

// Settings: audio device, monitor level, export length, generation and file options.
Item {
    id: root
    property var engine
    property var menu
    property var audio: ({})
    readonly property var s: engine ? engine.settings : ({})
    visible: false
    anchors.fill: parent
    z: 60

    function open() { audio = engine.audioInfo(); visible = true; flick.contentY = 0 }
    function close() { visible = false }
    function setAudio(c) { audio = engine.setAudio(c) }
    function list(a) { return (a || []).map(v => ({ value: v, label: String(v) })) }

    Rectangle { anchors.fill: parent; color: Theme.scrim; MouseArea { anchors.fill: parent; onClicked: root.close(); onWheel: (w) => { w.accepted = true } } }   // scrolling in a dialog must not reach the rack behind it

    component Row2: Item {
        id: r
        property string label: ""
        property string hint: ""
        default property alias content: slot.data
        width: parent ? parent.width : 0
        height: Math.max(44, hintText.visible ? 22 + hintText.implicitHeight + 8 : 44)
        Text { x: 0; y: 6; width: parent.width - 240; text: r.label; color: Theme.text2; font.pixelSize: 13 }
        Text { id: hintText; x: 0; y: 24; width: parent.width - 250; visible: r.hint !== ""; text: r.hint; color: Theme.faint; font.pixelSize: 11; wrapMode: Text.WordWrap }
        Row { id: slot; anchors.right: parent.right; y: 0; spacing: 8 }
    }
    component Section: Text { width: parent.width; topPadding: 14; text: ""; color: "#ff5a1f"; font.pixelSize: 11; font.weight: Font.DemiBold; font.letterSpacing: 1 }
    component Switch2: Rectangle {
        id: sw
        property bool on: false
        signal toggled(bool v)
        width: 40; height: 22; radius: 11; y: 4
        color: on ? "#ff5a1f" : Theme.hover
        Rectangle { x: sw.on ? 20 : 2; y: 2; width: 18; height: 18; radius: 9; color: "white"; Behavior on x { NumberAnimation { duration: 90 } } }
        MouseArea { anchors.fill: parent; onClicked: sw.toggled(!sw.on) }
    }

    Rectangle {
        anchors.centerIn: parent
        width: 560; height: Math.min(parent.height - 60, 680); radius: 12
        color: Theme.bg; border.width: 1; border.color: Theme.hover
        MouseArea { anchors.fill: parent }

        Text { id: title; x: 24; y: 18; text: "SETTINGS"; color: Theme.text; font.pixelSize: 16; font.weight: Font.DemiBold; font.letterSpacing: 1 }
        Flickable {
            id: flick
            x: 24; y: 52; width: parent.width - 48; height: parent.height - 52 - 60
            contentHeight: body.implicitHeight; clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
            Column {
                id: body
                width: flick.width - 12
                Section { text: "AUDIO" }
                Row2 {
                    label: "Audio driver"; visible: (root.audio.types || []).length > 1; height: visible ? 44 : 0
                    Choice { label: ""; menu: root.menu; current: root.audio.driver; options: (root.audio.types || []).map(t => ({ value: t.driver, label: t.driver })); onPicked: (v) => root.setAudio({ driver: v }) }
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
                Text { visible: !!root.audio.error; width: parent.width; text: root.audio.error || ""; color: "#ff6b6b"; font.pixelSize: 11; wrapMode: Text.WordWrap }
                Row2 {
                    label: "Output level"; hint: "Monitor level. Not included in exports; the patch master volume is."
                    DragNumber { label: "LEVEL"; value: (root.s.outputLevel === undefined ? 1 : root.s.outputLevel) * 100; suffix: "%"; dflt: 100; onMoved: (v) => root.engine.setSetting("outputLevel", v / 100) }
                }
                Row2 {
                    label: "Default export length"
                    Choice { menu: root.menu; current: root.s.exportBars; options: [4, 8, 16, 32, 64].map(n => ({ value: n, label: n + " bars" })).concat([{ value: "song", label: "Arrangement" }]); onPicked: (v) => root.engine.setSetting("exportBars", v) }
                }

                Section { text: "GENERATION" }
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

                Section { text: "INTERFACE" }
                Row2 {
                    label: "Knob sensitivity"
                    DragNumber { label: "SPEED"; value: (root.s.knobSensitivity || 1) * 100; from: 25; to: 400; suffix: "%"; dflt: 100; onMoved: (v) => root.engine.setSetting("knobSensitivity", v / 100) }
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

                Section { text: "FILES" }
                Row2 {
                    label: "Autosave the patch and restore it on launch"
                    Switch2 { on: root.s.autosave !== false; onToggled: (v) => root.engine.setSetting("autosave", v) }
                }
            }
        }
        Row {
            anchors.right: parent.right; anchors.rightMargin: 24; anchors.bottom: parent.bottom; anchors.bottomMargin: 14; spacing: 8
            Btn { text: "Reset to defaults"; onClicked: root.engine.resetSettings() }
            Btn { text: "Close"; accent: true; onClicked: root.close() }
        }
    }
    Keys.onEscapePressed: root.close()
}
