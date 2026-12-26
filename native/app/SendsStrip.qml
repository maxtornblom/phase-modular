import QtQuick

// The reverb and the delay that the channels share: how they sound, and how loud they come back.
Rectangle {
    id: root
    property var engine
    property var values: ({})
    signal menuRequested(var items, real sx, real sy)
    readonly property bool beside: height < 372          // low: the two next to each other
    readonly property var times: [["0.25", "1/16"], ["0.5", "1/8"], ["0.75", "3/16"], ["1", "1/4"], ["1.5", "3/8"], ["2", "1/2"]]

    width: beside ? 268 : 138; radius: 14; color: Theme.panel

    function read() { if (engine) values = engine.valuesOf("strip:fx") }
    function num(key, d) { return values[key] !== undefined ? Number(values[key]) : d }
    function set(key, v) { engine.setParam("strip:fx", key, v) }
    MixerLanes {
        id: lanes
        engine: root.engine
        keys: Object.keys(root.knobNames)
        place: (k) => ["strip:fx", k]
        onTurned: (id, param, v) => { const o = Object.assign({}, root.values); o[param] = v; root.values = o }
        onRested: root.read()
    }
    readonly property var knobNames: ({ revDamp: ["Reverb damping", 0.4], revPre: ["Reverb pre-delay", 0.02], revLevel: ["Reverb level", 1], dlyFeedback: ["Delay feedback", 0.45], dlyTone: ["Delay tone", 3500], dlyLevel: ["Delay level", 1] })
    Component.onCompleted: read()
    Connections {
        target: root.engine
        function onParamChanged(id, key, value) { if (id === "strip:fx") root.read() }
        function onStructureChanged() { root.read() }
    }
    // a new size builds the room anew, too much work for every step of a drag: it is set when the knob is let go
    property real sizeAt: NaN
    function commitSize() { settle.stop(); if (!isNaN(sizeAt)) { const v = sizeAt; sizeAt = NaN; if (v !== num("revSize", 3)) set("revSize", v) } }
    Timer { id: settle; interval: 350; onTriggered: root.commitSize() }     // (the wheel has no letting go)

    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: (p) => { const g = root.mapToItem(null, p.position.x, p.position.y), key = lanes.keyAt(root, p.position.x, p.position.y), k = root.knobNames[key]; root.menuRequested(k ? lanes.menu(key, "Sends · " + k[0], () => root.set(key, k[1])) : [{ heading: "Sends" }, { label: "Reset reverb and delay", run: () => root.engine.act("resetChannel", ["fx"]) }], g.x, g.y) }
    }

    Text { x: 12; y: 9; text: "Sends"; color: Theme.text; font.pixelSize: 13; font.weight: Font.DemiBold }
    component Box: Rectangle {
        property alias title: head.text
        default property alias knobs: grid.data
        width: 122; height: 160; radius: 8; color: Theme.screen
        Text { id: head; x: 10; y: 7; color: Theme.text2; font.pixelSize: 12; font.weight: Font.DemiBold }
        Grid { id: grid; x: 3; y: 26; columns: 2; rowSpacing: 2 }
    }
    Box {
        id: rev
        x: 8; y: 33; title: "Reverb"
        MixerStrip.ChannelKnob { objectName: "mx-revsize"; label: "Size"; unit: "s"; minimum: 0.3; maximum: 10; def: 3; exp: true; value: isNaN(root.sizeAt) ? root.num("revSize", 3) : root.sizeAt; onMoved: (v) => { root.sizeAt = v; if (!turning) settle.restart() } onReleased: root.commitSize() }
        MixerStrip.ChannelKnob { autoKey: "revDamp"; automated: lanes.has("revDamp"); onGrabbed: lanes.hold("revDamp", true); onReleased: lanes.hold("revDamp", false); label: "Damping"; def: 0.4; value: root.num("revDamp", 0.4); onMoved: (v) => root.set("revDamp", v) }
        MixerStrip.ChannelKnob { autoKey: "revPre"; automated: lanes.has("revPre"); onGrabbed: lanes.hold("revPre", true); onReleased: lanes.hold("revPre", false); label: "Pre-delay"; unit: "s"; maximum: 0.2; def: 0.02; value: root.num("revPre", 0.02); onMoved: (v) => root.set("revPre", v) }
        MixerStrip.ChannelKnob { autoKey: "revLevel"; automated: lanes.has("revLevel"); onGrabbed: lanes.hold("revLevel", true); onReleased: lanes.hold("revLevel", false); label: "Level"; maximum: 2; def: 1; value: root.num("revLevel", 1); onMoved: (v) => root.set("revLevel", v) }
    }
    Box {
        x: root.beside ? 138 : 8; y: root.beside ? 33 : rev.y + rev.height + 6; title: "Delay"
        Item {
            width: 58; height: 64
            readonly property string at: String(root.values.dlyTime !== undefined ? root.values.dlyTime : "0.75")
            readonly property int index: Math.max(0, root.times.findIndex(t => Number(t[0]) === Number(at)))
            Rectangle {
                x: 6; y: 10; width: 46; height: 28; radius: 8; color: tm.containsMouse ? Theme.hover : Theme.surface
                Text { anchors.centerIn: parent; text: root.times[parent.parent.index][1]; color: Theme.text; font.pixelSize: 12; font.weight: Font.DemiBold }
            }
            Text { anchors.horizontalCenter: parent.horizontalCenter; y: 48; text: "Time"; color: tm.containsMouse ? Theme.accent : Theme.text2; font.pixelSize: 12; font.weight: Font.Medium }
            MouseArea {
                id: tm
                anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                onClicked: { const g = mapToItem(null, 0, 42), at = parent.index; root.menuRequested([{ heading: "Delay time" }].concat(root.times.map((t, i) => ({ label: t[1], checked: i === at, run: () => root.set("dlyTime", t[0]) }))), g.x, g.y) }
                onWheel: (w) => { const i = Math.max(0, Math.min(root.times.length - 1, parent.index + Math.sign(w.angleDelta.y))); if (i !== parent.index) root.set("dlyTime", root.times[i][0]) }
            }
        }
        MixerStrip.ChannelKnob { autoKey: "dlyFeedback"; automated: lanes.has("dlyFeedback"); onGrabbed: lanes.hold("dlyFeedback", true); onReleased: lanes.hold("dlyFeedback", false); label: "Feedback"; maximum: 0.76; def: 0.45; value: root.num("dlyFeedback", 0.45); onMoved: (v) => root.set("dlyFeedback", v) }
        MixerStrip.ChannelKnob { autoKey: "dlyTone"; automated: lanes.has("dlyTone"); onGrabbed: lanes.hold("dlyTone", true); onReleased: lanes.hold("dlyTone", false); label: "Tone"; unit: "Hz"; minimum: 400; maximum: 12000; def: 3500; exp: true; value: root.num("dlyTone", 3500); onMoved: (v) => root.set("dlyTone", v) }
        MixerStrip.ChannelKnob { autoKey: "dlyLevel"; automated: lanes.has("dlyLevel"); onGrabbed: lanes.hold("dlyLevel", true); onReleased: lanes.hold("dlyLevel", false); label: "Level"; maximum: 2; def: 1; value: root.num("dlyLevel", 1); onMoved: (v) => root.set("dlyLevel", v) }
    }
}
