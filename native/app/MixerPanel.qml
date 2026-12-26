import QtQuick

// The Mixer: a strip per part, one for the rest, one per rack when there are several; at the right the shared reverb and delay, and the Master.
Rectangle {
    id: root
    property var engine
    color: Theme.bg
    signal menuRequested(var items, real sx, real sy)
    signal goToSource(string id)
    signal chainRequested

    readonly property var tracks: engine && engine.mixer.tracks ? engine.mixer.tracks : []
    readonly property var racks: engine && engine.mixer.racks ? engine.mixer.racks : []
    readonly property var master: engine ? engine.master : ({})
    readonly property bool anySolo: tracks.some(t => t.solo)
    readonly property bool rackSolo: racks.some(r => r.solo)
    readonly property var varies: { const s = {}; if (engine) for (const m of engine.layout) if (m.variantType) s[m.id] = true; return s }
    // while the list changes a strip may be there for a moment without its channel
    readonly property var none: ({ id: "", type: "rest", label: "", color: "#888888", rack: "", off: false, solo: false, locked: false, hasPan: false, fader: null, variants: [] })
    property string openId: ""       // the strip with its drawer out: one at a time
    function toggle(id) { openId = openId === id ? "" : id }

    // ---- one clock for all meters; it stops once they are all at rest ----
    property bool settled: true
    Connections {
        target: root.engine
        function onChanged() {
            const on = root.engine.playing
            if (on && !root.wasPlaying) { root.settled = false; root.eachStrip(s => s.loudest = 0); ms.loudest = 0 }
            root.wasPlaying = on
        }
    }
    property bool wasPlaying: false
    function eachStrip(f) { for (const r of [parts, rackStrips]) for (let i = 0; i < r.count; i++) { const s = r.itemAt(i); if (s) f(s) } }
    FrameAnimation {
        running: root.visible && Prefs.showMeters && !!root.engine && (root.engine.playing || !root.settled)
        onTriggered: {
            const now = Date.now(), playing = root.engine.playing
            let still = true
            root.eachStrip(s => { s.tick(now); still = still && s.still })
            mf.meter.feed(playing ? root.engine.levelL : 0, playing ? root.engine.levelR : 0, now)
            if (playing) ms.loudest = Math.max(ms.loudest, root.engine.peak)
            root.settled = !playing && still && mf.meter.still
        }
    }

    Flickable {
        id: flick
        objectName: "mx-flick"
        anchors { fill: parent; leftMargin: 10; topMargin: 6; bottomMargin: 12; rightMargin: side.width + 18 }
        contentWidth: row.width
        contentHeight: height
        clip: true
        interactive: false          // a drag belongs to the faders and knobs: scroll with the wheel or the bar below
        readonly property real most: Math.max(0, contentWidth - width)
        onMostChanged: { if (contentX > most) contentX = most; Qt.callLater(showOpen) }
        function showOpen() {
            if (root.openId === "") return
            root.eachStrip(s => { if (s.open) { if (s.x + s.width > contentX + width) contentX = Math.min(most, s.x + s.width - width); if (s.x < contentX) contentX = s.x } })
        }
        function scroll(d) { contentX = Math.max(0, Math.min(most, contentX + d)) }
        MouseArea { // under the strips: the wheel where no knob takes it
            width: Math.max(row.width, flick.width); height: flick.height; acceptedButtons: Qt.NoButton
            onWheel: (w) => flick.scroll(-(w.pixelDelta.x || w.pixelDelta.y || w.angleDelta.x || w.angleDelta.y))
        }

        Row {
            id: row
            height: flick.height
            spacing: 6

            Repeater {
                id: parts
                model: root.tracks.length    // (a number: the strips stay when something about them changes)
                MixerStrip {
                    required property int index
                    objectName: "mx-strip-" + track.id
                    height: row.height
                    engine: root.engine; track: root.tracks[index] || root.none
                    open: track.id !== "" && root.openId === track.id
                    quiet: root.anySolo && !track.solo
                    rackLine: root.racks.length > 0
                    canVary: root.varies[track.id] === true
                    onOpenToggled: root.toggle(track.id)
                    onMenuRequested: (items, sx, sy) => root.menuRequested(items, sx, sy)
                    onGoToSource: (id) => root.goToSource(id)
                }
            }
            Rectangle { // add a part
                width: 52; height: row.height; radius: 14; color: hAdd.hovered ? Theme.panel : "transparent"
                border.width: 1.5; border.color: Theme.line
                HoverHandler { id: hAdd; cursorShape: Qt.PointingHandCursor }
                Rectangle { anchors.centerIn: parent; width: 32; height: 32; radius: 16; color: hAdd.hovered ? Theme.accent : Theme.surface; Icon { anchors.centerIn: parent; name: "plus"; size: 16; color: hAdd.hovered ? "white" : Theme.text } }
                Tip { text: "Add a part"; shown: hAdd.hovered }
                MouseArea {
                    anchors.fill: parent
                    onClicked: (m) => { const g = mapToItem(null, m.x, m.y); root.menuRequested([{ heading: "Add a part" }, { label: "Drum Machine", run: () => root.engine.act("rollPart", ["drums", "add"]) }, { label: "Bass", run: () => root.engine.act("rollPart", ["bass", "add"]) }, { label: "Lead Synth", run: () => root.engine.act("rollPart", ["lead", "add"]) }, { label: "Pad", run: () => root.engine.act("rollPart", ["pad", "add"]) }], g.x, g.y) }
                }
            }
            Item { visible: root.racks.length > 0; width: 6; height: row.height }
            Repeater {
                id: rackStrips
                model: root.racks.length
                RackStrip {
                    required property int index
                    objectName: "mx-strip-" + track.id
                    height: row.height
                    engine: root.engine; rack: root.racks[index] || root.none
                    open: rack.id !== "" && root.openId === rack.id
                    quiet: root.rackSolo && !rack.solo
                    rackLine: true
                    onOpenToggled: root.toggle(rack.id)
                    onMenuRequested: (items, sx, sy) => root.menuRequested(items, sx, sy)
                }
            }
            Loader { active: !side.sends; visible: active; height: row.height; sourceComponent: SendsStrip { height: row.height; engine: root.engine; onMenuRequested: (items, sx, sy) => root.menuRequested(items, sx, sy) } }
        }
    }
    Rectangle { // where the strips are scrolled to
        id: rail
        visible: flick.most > 1
        x: flick.x; y: root.height - 9; width: flick.width; height: 5; radius: 2.5; color: Theme.panel
        Rectangle {
            readonly property real room: rail.width - width
            width: Math.max(40, rail.width * flick.width / Math.max(1, flick.contentWidth)); height: 5; radius: 2.5
            x: flick.most > 0 ? flick.contentX / flick.most * room : 0; color: thumb.containsMouse || thumb.pressed ? Theme.dim : Theme.selected
            MouseArea {
                id: thumb
                anchors.fill: parent; anchors.margins: -4; hoverEnabled: true
                property real grab
                onPressed: (m) => grab = m.x
                onPositionChanged: (m) => { if (pressed) flick.scroll((m.x - grab) * flick.most / Math.max(1, parent.room)) }
            }
        }
    }

    Row { // pinned to the right
        id: side
        readonly property bool sends: root.width >= (root.height < 390 ? 1080 : 860)    // in a narrow window they scroll along with the strips
        anchors { right: parent.right; rightMargin: 10; top: parent.top; topMargin: 6; bottom: parent.bottom; bottomMargin: 12 }
        spacing: 6
        Loader { active: side.sends; visible: active; height: side.height; sourceComponent: SendsStrip { height: side.height; engine: root.engine; onMenuRequested: (items, sx, sy) => root.menuRequested(items, sx, sy) } }
        Rectangle { // the master
            id: ms
            objectName: "mx-master"
            width: 116; height: side.height; radius: 14; color: Theme.panel
            property real turned: NaN    // where the song has put the volume, while it plays
            readonly property real volume: !isNaN(turned) ? turned : root.master.volume !== undefined ? Number(root.master.volume) : 0.8
            MixerLanes {
                id: masterLanes
                engine: root.engine
                keys: ["volume"]
                place: (k) => ["strip:master", k]
                onTurned: (id, param, v) => ms.turned = v
                onRested: ms.turned = NaN
            }
            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: (p) => { const g = ms.mapToItem(null, p.position.x, p.position.y); if (masterLanes.keyAt(ms, p.position.x, p.position.y) !== "") root.menuRequested(masterLanes.menu("volume", "Master · Volume", () => ms.setVolume(0.8)), g.x, g.y) }
            }
            property real loudest: 0
            function dbText(g) { return g <= 0.001 ? "-inf" : (20 * Math.log(g) / Math.LN10).toFixed(1) }
            function setVolume(g) { root.engine.act("setMaster", [{ volume: g }]) }
            Rectangle { x: 9; y: 9; width: 4; height: 17; radius: 2; color: Theme.accent }
            Text { x: 19; y: 9; text: "Master"; color: Theme.text; font.pixelSize: 13; font.weight: Font.DemiBold }
            // laid out like the strips, so that all scales line up
            readonly property bool low: height < 330
            Rectangle {
                id: hold
                x: 8; y: (root.racks.length ? 42 : 33) - (ms.low ? 3 : 0); width: parent.width - 16; height: ms.low ? 22 : 44; radius: 8; color: Theme.screen
                Text { visible: !ms.low; x: 6; y: 3; text: "Peak"; color: Theme.faint; font.pixelSize: 9; font.weight: Font.DemiBold }
                MixerStrip.PeakNumber { objectName: "mx-master-peak"; anchors { fill: parent; margins: ms.low ? 1 : 3; topMargin: ms.low ? 1 : 14 } loud: true; size: ms.low ? 12 : 16; peak: ms.loudest; onCleared: ms.loudest = 0 }
            }
            Rectangle {
                x: 8; y: hold.y + hold.height + 5; width: parent.width - 16; height: fx.y - (ms.low ? 0 : 29) - y - 6; radius: 8; color: Theme.screen
                MixerStrip.NumberCell {
                    autoKey: "volume"; automated: masterLanes.has("volume")
                    x: 8; y: ms.low ? 9 : 13; width: parent.width - 16; drags: false; lit: true; size: 13
                    value: ms.volume; from: 0; to: 1; def: 1; grain: 0.0001; shown: ms.dbText(ms.volume) + (ms.volume > 0.001 ? " dB" : ""); tip: "The level in dB. Click to type it"
                    parse: (s) => { const t = s.trim().replace(",", ".").replace("−", "-"), n = parseFloat(t); return /^-\s*(inf|∞)/i.test(t) ? 0 : n <= -60 ? 0 : Math.pow(10, n / 20) }
                    onMoved: (v) => ms.setVolume(v)
                }
                Fader { id: mf; objectName: "mx-master-fader"; autoKey: "volume"; onGrabbed: masterLanes.hold("volume", true); onLetGo: masterLanes.hold("volume", false); finish: "drums"; x: 5; y: ms.low ? 40 : 48; width: parent.width - 14; height: Math.max(20, parent.height - y - 4); value: ms.volume; onMoved: (g) => ms.setVolume(g) }
            }
            Text { // how much the glue compressor takes away
                visible: !ms.low
                y: fx.y - 24; width: parent.width; horizontalAlignment: Text.AlignHCenter; text: "GR " + (-Math.abs(root.engine ? root.engine.reduction : 0)).toFixed(1) + " dB"; color: Theme.dim; font.pixelSize: 11; font.features: ({ "tnum": 1 })
            }
            MixerStrip.PillButton { id: fx; x: 8; y: parent.height - 34; width: parent.width - 16; text: "Effects"; tip: "The master chain, patched like any other rack"; onClicked: root.chainRequested() }
        }
    }
}
