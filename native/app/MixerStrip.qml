import QtQuick

// One mixer channel: name, EQ curve, pan, level with meter, on and solo. A click on the curve opens a drawer beside it with everything else:
// the EQ to drag, compressor, sends, variations. Also drawn for the rest of the rack and for a whole rack (see RackStrip).
Rectangle {
    id: root
    property var engine
    property var track           // a strip of engine.mixer.tracks
    property bool open: false
    property bool quiet: false       // another strip is soloed
    property bool rackLine: false    // room for the rack's name, on all strips alike
    property bool canVary: false
    signal menuRequested(var items, real sx, real sy)
    signal goToSource(string id)
    signal openToggled

    readonly property bool tipClear: true   // its tips stand beside it (Tip.qml)
    readonly property int column: 116
    readonly property int drawer: 204
    readonly property bool part: track.type !== "rest" && track.type !== "rack"
    readonly property string stripId: "strip:" + track.id
    readonly property bool low: height < 330     // a low window: only what a mix cannot do without
    readonly property color tint: track.color

    width: column + (open ? drawer : 0)
    Behavior on width { NumberAnimation { duration: 170; easing.type: Easing.OutCubic } }
    color: Theme.panel
    radius: 14
    clip: true

    // ---- the values: they come as single changes, so that turning a knob never builds the strips anew ----
    property real gain: 1
    property real stripPan: 0
    property real lowcut: 20
    property real lowGain: 0
    property real midGain: 0
    property real midfreq: 1000
    property real highGain: 0
    property real comp: 0
    property real reverb: 0
    property real delay: 0
    property real level: 1           // what the fader turns: the part's own level, or the gain of its strip
    property real pan: 0             // likewise
    readonly property var names: ({ gain: "gain", pan: "stripPan", lowcut: "lowcut", low: "lowGain", mid: "midGain", midfreq: "midfreq", high: "highGain", comp: "comp", reverb: "reverb", delay: "delay" })
    readonly property string faderId: track.fader ? track.fader.id : stripId
    readonly property string faderKnob: track.fader ? track.fader.param : "gain"
    readonly property string panId: track.hasPan === true ? track.id : stripId
    readonly property bool eqTouched: lowcut > 20 || lowGain !== 0 || midGain !== 0 || highGain !== 0
    readonly property bool touched: eqTouched || comp > 0 || reverb > 0 || delay > 0 || gain !== 1 || stripPan !== 0

    function take(id, key, value) {
        if (id === stripId && names[key] !== undefined) root[names[key]] = Number(value)
        if (id === faderId && key === faderKnob) level = Number(value)
        if (id === panId && key === "pan") pan = Number(value)
    }
    function read() {
        if (!engine || track.id === "") return
        // (from the track itself: when it has just changed, the ids above may still be those of the one before)
        const own = "strip:" + track.id, v = engine.valuesOf(own)
        for (const k in names) if (v[k] !== undefined) root[names[k]] = Number(v[k])
        const f = track.fader ? engine.valuesOf(track.fader.id)[track.fader.param] : v.gain, p = engine.valuesOf(track.hasPan === true ? track.id : own).pan
        if (f !== undefined) level = Number(f)
        pan = p !== undefined ? Number(p) : 0
    }
    MixerLanes {
        id: lanes
        engine: root.engine
        keys: ["level", "pan", "lowcut", "low", "mid", "midfreq", "high", "comp", "reverb", "delay"]
        place: (k) => k === "level" ? [root.faderId, root.faderKnob] : k === "pan" ? [root.panId, "pan"] : [root.stripId, k]
        onTurned: (id, param, v) => root.take(id, param, v)
        onRested: root.read()
    }
    readonly property var knobNames: ({ level: ["Level", 1], pan: ["Pan", 0], lowcut: ["Low cut", 20], low: ["EQ low", 0], mid: ["EQ mid", 0], midfreq: ["EQ mid Hz", 1000], high: ["EQ high", 0], comp: ["Compressor", 0], reverb: ["Reverb send", 0], delay: ["Delay send", 0] })
    function set(key, v) { take(stripId, key, v); engine.setParam(stripId, key, v) }
    function setPan(v) { const p = Math.max(-1, Math.min(1, Math.round(v * 100) / 100)); if (p !== pan) engine.setParam(panId, "pan", p) }
    property string shownId: ""
    onOpenChanged: if (!open) lanes.letGo()
    onTrackChanged: { if (track.id !== shownId) { lanes.letGo(); shownId = track.id; loudest = 0; fader.meter.clear() } read() }
    Component.onCompleted: read()
    Connections {
        target: root.engine
        function onParamChanged(id, key, value) { root.take(id, key, value) }
        function onStructureChanged() { root.read() }
    }

    function dbText(g) { return g <= 0.001 ? "-inf" : (20 * Math.log(g) / Math.LN10).toFixed(1) }
    function parseDb(s) { const t = s.trim().toLowerCase().replace(",", ".").replace("−", "-"); if (/^-\s*(inf|∞)/.test(t)) return 0; const n = parseFloat(t); return isNaN(n) ? NaN : n <= -60 ? 0 : Math.pow(10, n / 20) }
    function panText(p) { const a = Math.round(Math.abs(p) * 100); return a === 0 ? "C" : (p < 0 ? "L" : "R") + a }

    // ---- the meter, once per frame from the MixerPanel ----
    property real loudest: 0             // the loudest since the last look at it
    readonly property bool still: fader.meter.still
    function tick(now) { const p = engine.channelPeak(track.id); fader.meter.feed(p.x, p.y, now); loudest = Math.max(loudest, p.x, p.y) }

    // ---- menus ----
    function showMenu(items, from, x, y) { const g = from.mapToItem(null, x, y); menuRequested(items, g.x, g.y) }
    function variationItems() {
        const id = track.id, items = [{ heading: "Variations" }]
        for (const a of [["Add a subtle variation", "subtle"], ["Add a variation", "medium"], ["Add a wild variation", "wild"]]) items.push({ label: a[0], run: () => root.engine.act("addVariant", [id, a[1]]) })
        if (track.variants.length) items.push({ sep: true })
        for (const v of track.variants) items.push({ label: "Delete " + v.name, danger: true, run: () => root.engine.act("removeVariant", [id, v.id]) })
        return items
    }
    function stripMenu(from, x, y, first) {
        const id = track.id, items = (first || []).concat([{ heading: track.label }])
        if (part) items.push({ label: "Show it in the rack", run: () => root.goToSource(id) })
        items.push({ label: "EQ, compressor, sends", checked: open, run: () => root.openToggled() })
        items.push({ sep: true })
        items.push({ label: "On", checked: !track.off, run: () => root.engine.act("toggleTrackOff", [id]) })
        items.push({ label: "Solo", checked: track.solo, hint: "Ctrl+click: several", run: () => root.engine.act("toggleTrackSolo", [id]) })
        if (part) items.push({ label: "Lock", checked: track.locked === true, hint: "Random leaves it", run: () => root.engine.act("toggleLock", [id]) })
        items.push({ label: "Reset channel", disabled: !touched, run: () => root.engine.act("resetChannel", [id]) })
        if (canVary) { items.push({ sep: true }); for (const i of variationItems()) items.push(i) }
        if (part) { items.push({ sep: true }); items.push({ label: "Remove from the rack", danger: true, run: () => root.engine.act("removeModule", [id]) }) }
        showMenu(items, from, x, y)
    }
    TapHandler { acceptedButtons: Qt.RightButton; onTapped: (p) => {
        const x = p.position.x, y = p.position.y, key = lanes.keyAt(root, x, y), k = root.knobNames[key]
        if (!k) return root.stripMenu(root, x, y)
        const at = lanes.place(key)
        root.stripMenu(root, x, y, lanes.menu(key, k[0], () => root.engine.setParam(at[0], at[1], k[1])).concat([{ sep: true }]))   // the knob first, then its channel
    } }

    // ---- small parts, also used by the Sends and Master strips ----
    component AutoDot: Rectangle { objectName: "mx-auto"; width: 5; height: 5; radius: 2.5; color: Theme.accent }   // the song turns this
    component NumberCell: Item { // a number: drag up and down or scroll (Shift = fine), click to type, double-click for the usual value
        id: cell
        property string label: ""
        property real value
        property real from
        property real to
        property real def
        property bool exp: false
        property real step: 0.5              // of the wheel; for `exp` a factor
        property real speed: 0.1             // per pixel
        property real grain: 0.01            // what it is rounded to
        property bool drags: true
        property bool lit: false
        property color ink: lit ? Theme.text : Theme.dim
        property int size: 12
        property string tip: ""
        property string shown: value.toFixed(1)
        property var parse: (s) => parseFloat(s.replace(",", ".").replace("−", "-"))
        property bool typing: false
        property string autoKey: ""          // see MixerLanes
        property bool automated: false
        signal grabbed
        signal letGo
        signal moved(real v)
        function put(v) { if (isNaN(v)) return; const n = Math.max(from, Math.min(to, exp ? Math.round(v) : Math.round(v / grain) * grain)); if (n !== value) moved(n) }
        implicitHeight: label !== "" ? 32 : 20
        Rectangle { anchors.fill: parent; radius: 6; color: cm.containsMouse || cell.typing ? Theme.hover : "transparent" }
        Text { visible: cell.label !== ""; y: 3; width: parent.width; horizontalAlignment: Text.AlignHCenter; text: cell.label; color: Theme.dim; font.pixelSize: 10 }
        Text {
            visible: !cell.typing
            y: cell.label !== "" ? 15 : (parent.height - height) / 2; width: parent.width; horizontalAlignment: Text.AlignHCenter
            text: cell.shown; color: cell.ink; font.pixelSize: cell.size; font.weight: Font.DemiBold; font.features: ({ "tnum": 1 })
        }
        AutoDot { visible: cell.automated; x: parent.width - 7; y: 2 }
        Tip { text: cell.tip; shown: cm.containsMouse && !cm.pressed && !cell.typing }
        MouseArea {
            id: cm
            anchors.fill: parent; hoverEnabled: true; preventStealing: true; cursorShape: cell.drags ? Qt.SizeVerCursor : Qt.IBeamCursor
            property real lastY
            property real at
            property real went
            property bool spent    // it was double-clicked: the rest of this press turns nothing
            onPressedChanged: if (!pressed) cell.letGo()
            onPressed: (m) => { spent = false; cell.grabbed(); lastY = m.y; at = cell.value; went = 0 }
            onPositionChanged: (m) => {
                if (!pressed || spent || !cell.drags) return
                const d = (lastY - m.y) * ((m.modifiers & Qt.ShiftModifier) ? 0.2 : 1)
                lastY = m.y; went += Math.abs(d)
                if (went < 2) return
                at = Math.max(cell.from, Math.min(cell.to, cell.exp ? at * Math.pow(1.02, d) : at + d * cell.speed))
                cell.put(at)
            }
            onClicked: if (went < 2) later.restart()
            onDoubleClicked: { later.stop(); went = 9; spent = true; cell.put(cell.def) }
            onWheel: (w) => {
                const s = Math.sign(w.angleDelta.y || w.angleDelta.x), f = (w.modifiers & Qt.ShiftModifier) ? 0.2 : 1
                cell.put(cell.exp ? (s > 0 ? Math.max(cell.value + 1, cell.value * Math.pow(cell.step, f)) : Math.min(cell.value - 1, cell.value / Math.pow(cell.step, f))) : cell.value + s * cell.step * f)
            }
        }
        Timer { id: later; interval: 230; onTriggered: cell.typing = true }   // (a double-click is not two clicks)
        Loader {
            anchors.fill: parent; active: cell.typing
            sourceComponent: TextInput {
                objectName: "mx-type"
                topPadding: cell.label !== "" ? 14 : 0
                horizontalAlignment: TextInput.AlignHCenter; verticalAlignment: TextInput.AlignVCenter
                color: Theme.text; font.pixelSize: cell.size; font.weight: Font.DemiBold; selectByMouse: true; selectionColor: Theme.accent; maximumLength: 8; clip: true
                property bool done: false
                function finish(keep) { if (done) return; done = true; const v = cell.parse(text); cell.typing = false; if (keep) cell.put(v) }
                Component.onCompleted: { text = cell.shown; forceActiveFocus(); selectAll() }
                onAccepted: finish(true)
                Keys.onEscapePressed: finish(false)
                onActiveFocusChanged: if (!activeFocus) finish(true)
            }
        }
    }
    component PillButton: Rectangle {
        id: pill
        property string text: ""
        property string icon: ""
        property string tip: ""
        property bool lit: false
        property color fill: Theme.selected
        signal clicked(var mouse)
        height: 26; radius: 13; color: lit ? fill : pm.containsMouse ? Theme.hover : Theme.surface
        Row {
            anchors.centerIn: parent; spacing: 5
            Icon { visible: pill.icon !== ""; anchors.verticalCenter: parent.verticalCenter; name: pill.icon !== "" ? pill.icon : "x"; size: 12; color: word.color }
            Text { id: word; anchors.verticalCenter: parent.verticalCenter; text: pill.text; color: pill.lit && pill.fill === Theme.accent ? "white" : pill.lit || pm.containsMouse ? Theme.text : Theme.dim; font.pixelSize: 12; font.weight: Font.DemiBold }
        }
        Tip { text: pill.tip; shown: pm.containsMouse }
        MouseArea { id: pm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: (m) => pill.clicked(m) }
    }
    component ChannelKnob: Item { // a knob like those of the modules, whose number can be typed
        id: ck
        property alias label: ring.label
        property alias value: ring.value
        property alias minimum: ring.minimum
        property alias maximum: ring.maximum
        property alias def: ring.def
        property alias exp: ring.exp
        property alias unit: ring.unit
        readonly property alias turning: ring.turning
        property string tip: ""
        property bool typing: false
        property string autoKey: ""          // see MixerLanes
        property bool automated: false
        signal moved(real v)
        signal released
        signal grabbed
        width: 58; height: 64
        function amount(v) { return unit === "Hz" ? (v >= 1000 ? (v / 1000).toFixed(1) + "k" : String(Math.round(v))) : unit === "s" ? (v < 1 ? String(Math.round(v * 1000)) + "ms" : v.toFixed(1) + "s") : String(Math.round(v * 100)) }
        function parse(s) { const t = s.trim().toLowerCase().replace(",", "."), n = parseFloat(t); return unit === "Hz" ? (/k/.test(t) ? n * 1000 : n) : unit === "s" ? (/ms/.test(t) ? n / 1000 : n) : n / 100 }
        RingKnob { id: ring; anchors.horizontalCenter: parent.horizontalCenter; onMoved: (v) => ck.moved(v); onReleased: ck.released(); onGrabbed: ck.grabbed() }
        AutoDot { visible: ck.automated; x: parent.width / 2 + 17; y: 3 }
        Tip { text: ck.tip; shown: km.containsMouse }
        MouseArea { id: km; y: 47; width: parent.width; height: 17; hoverEnabled: true; cursorShape: Qt.IBeamCursor; onClicked: ck.typing = true }
        Loader {
            y: 46; width: parent.width; height: 19; active: ck.typing
            sourceComponent: Rectangle {
                radius: 6; color: Theme.hover
                TextInput {
                    objectName: "mx-type"
                    anchors.fill: parent; horizontalAlignment: TextInput.AlignHCenter; verticalAlignment: TextInput.AlignVCenter
                    color: Theme.text; font.pixelSize: 12; font.weight: Font.DemiBold; selectByMouse: true; selectionColor: Theme.accent; maximumLength: 8; clip: true
                    property bool done: false
                    function finish(keep) {
                        if (done) return
                        done = true
                        const v = ck.parse(text)
                        ck.typing = false
                        if (keep && !isNaN(v)) { ck.moved(Math.max(ck.minimum, Math.min(ck.maximum, v))); ck.released() }
                    }
                    Component.onCompleted: { text = ck.amount(ck.value); forceActiveFocus(); selectAll() }
                    onAccepted: finish(true)
                    Keys.onEscapePressed: finish(false)
                    onActiveFocusChanged: if (!activeFocus) finish(true)
                }
            }
        }
    }
    component PeakNumber: Item { // the loudest so far, red once it went over
        id: pk
        property real peak
        property bool loud: false            // a red field, not only a red number: for the Master, where it is really cut off
        property int size: 11
        signal cleared
        height: 20
        readonly property bool over: peak >= 1
        Rectangle { anchors.fill: parent; radius: 6; color: pk.over && pk.loud ? "#FF3B30" : pkm.containsMouse ? Theme.hover : "transparent" }
        Text { anchors.centerIn: parent; text: pk.peak <= 0.001 ? "–" : (20 * Math.log(pk.peak) / Math.LN10).toFixed(1); color: pk.over ? (pk.loud ? "white" : "#FF3B30") : Theme.dim; font.pixelSize: pk.size; font.weight: pk.over || pk.loud ? Font.DemiBold : Font.Medium; font.features: ({ "tnum": 1 }) }
        Tip { text: pk.over ? "It went over 0 dB. Click to clear" : "The loudest so far, in dB. Click to clear"; shown: pkm.containsMouse }
        MouseArea { id: pkm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: pk.cleared() }
    }

    // ================ the column that is always there ================
    Item {
        id: main
        width: root.column; height: parent.height
        opacity: root.track.off || root.quiet ? 0.5 : 1

        Rectangle { x: 9; y: 9; width: 4; height: 17; radius: 2; color: root.tint }
        Text {
            id: name
            x: 19; y: 9; width: parent.width - x - 3; elide: Text.ElideRight; text: root.track.label; color: nm.containsMouse && root.part ? Theme.accent : Theme.text; font.pixelSize: 13; font.weight: Font.DemiBold
            MouseArea { id: nm; anchors.fill: parent; hoverEnabled: true; cursorShape: root.part ? Qt.PointingHandCursor : Qt.ArrowCursor; onClicked: if (root.part) root.goToSource(root.track.id) }
            Tip { text: root.part ? (name.truncated ? root.track.label + ". " : "") + "Show it in the rack" : root.track.type === "rest" ? "Everything that belongs to no part" : "All of this rack"; shown: nm.containsMouse }
        }
        Text { visible: root.rackLine; x: 19; y: 25; width: name.width; elide: Text.ElideRight; text: root.track.type === "rack" ? "Whole rack" : root.track.rack; color: Theme.dim; font.pixelSize: 10 }

        Rectangle { // the EQ in small, and what else is on; opens the drawer
            id: small
            objectName: "mx-curve"
            x: 8; y: (root.rackLine ? 42 : 33) - (root.low ? 3 : 0); width: parent.width - 16; height: root.low ? 22 : 44; radius: 8
            color: Theme.screen; border.width: root.open || hc.hovered ? 1.5 : 0; border.color: root.open ? Theme.accent : Theme.border
            HoverHandler { id: hc; cursorShape: Qt.PointingHandCursor }
            EqCurve { anchors.fill: parent; anchors.margins: 3; lowcut: root.lowcut; low: root.lowGain; mid: root.midGain; midfreq: root.midfreq; high: root.highGain; color: root.tint }
            Text { visible: !root.low && !root.touched; x: 6; y: 3; text: "EQ"; color: Theme.faint; font.pixelSize: 9; font.weight: Font.DemiBold }
            Row { // what the curve does not show
                x: 6; y: parent.height - height - 2; spacing: 5; visible: !root.low
                Repeater {
                    model: [{ t: "Comp", on: root.comp > 0 }, { t: "Rev", on: root.reverb > 0 }, { t: "Dly", on: root.delay > 0 }]
                    Text { required property var modelData; visible: modelData.on; text: modelData.t; color: Theme.text2; font.pixelSize: 9; font.weight: Font.DemiBold }
                }
            }
            Rectangle { objectName: "mx-touched"; visible: root.touched || lanes.any; x: parent.width - 11; y: 5; width: 6; height: 6; radius: 3; color: Theme.accent }
            Tip { text: root.open ? "Close" : "EQ, compressor, reverb and delay" + (root.touched ? " (changed)" : ""); shown: hc.hovered }
            MouseArea { anchors.fill: parent; onClicked: root.openToggled() }
        }

        Rectangle { // pan, level, fader
            id: glass
            x: 8; y: small.y + small.height + 5; width: parent.width - 16; height: foot.y - y - 6; radius: 8; color: Theme.screen
            Item {
                id: panBox
                objectName: "mx-pan-" + root.track.id
                x: 8; y: root.low ? 1 : 3; width: parent.width - 16; height: 20
                readonly property real n: (root.pan + 1) / 2
                readonly property string autoKey: "pan"
                AutoDot { visible: lanes.has("pan"); x: 51; y: 1 }
                Rectangle { x: 24; y: 1; width: 1; height: 3; color: Theme.dim }   // the centre
                Rectangle { y: 8; width: 50; height: 5; radius: 2.5; color: "#0B0B0C"; border.width: 1; border.color: "#77808080" }
                Image { x: Math.round(4 + parent.n * 41) - width / 2; y: 10.5 - height / 2; width: 20; height: 12; rotation: 90; mipmap: true; source: "art/cap-plain.png" }
                Text { x: 52; width: parent.width - 52; anchors.verticalCenter: parent.verticalCenter; horizontalAlignment: Text.AlignRight; text: root.panText(root.pan); color: root.pan !== 0 ? Theme.text : Theme.dim; font.pixelSize: 11; font.weight: Font.Medium; font.features: ({ "tnum": 1 }) }
                Tip { text: "Pan: drag or scroll (Shift = fine), double-click for the centre"; shown: panArea.containsMouse && !panArea.pressed }
                MouseArea {
                    id: panArea
                    anchors.fill: parent; hoverEnabled: true; preventStealing: true
                    property real lastX
                    property real at
                    property bool spent    // it was double-clicked: the rest of this press turns nothing
                    onPressedChanged: if (!pressed) lanes.hold("pan", false)
                    onPressed: (m) => { spent = false; lanes.hold("pan", true); if (Math.abs(m.x - parent.n * 50) > 6 && m.x < 58) root.setPan(m.x / 25 - 1); at = root.pan; lastX = m.x }
                    onPositionChanged: (m) => { if (!pressed || spent) return; at = Math.max(-1, Math.min(1, at + (m.x - lastX) / 25 * ((m.modifiers & Qt.ShiftModifier) ? 0.2 : 1))); lastX = m.x; root.setPan(Math.abs(at) < 0.04 ? 0 : at) }
                    onDoubleClicked: { spent = true; root.setPan(0) }
                    onWheel: (w) => root.setPan(root.pan + Math.sign(w.angleDelta.y || w.angleDelta.x) * ((w.modifiers & Qt.ShiftModifier) ? 0.01 : 0.05))
                }
            }
            NumberCell {
                objectName: "mx-db"; autoKey: "level"; automated: lanes.has("level")
                x: 4; y: root.low ? 20 : 25; width: 48; drags: false; lit: true
                value: root.level; from: 0; to: fader.topGain; def: 1; grain: 0.0001; shown: root.dbText(root.level); parse: root.parseDb
                tip: "The level in dB. Click to type it"
                onMoved: (v) => root.engine.setParam(root.faderId, root.faderKnob, v)
            }
            PeakNumber { objectName: "mx-peak"; x: 54; y: root.low ? 20 : 25; width: 43; peak: root.loudest; visible: Prefs.showMeters; onCleared: root.loudest = 0 }
            Fader {
                id: fader
                x: 5; y: root.low ? 40 : 48; width: parent.width - 14; height: Math.max(20, parent.height - y - 4)
                autoKey: "level"
                onGrabbed: lanes.hold("level", true)
                onLetGo: lanes.hold("level", false)
                topGain: root.faderId === root.stripId ? 2 : 1   // (a level knob ends at 0 dB)
                value: root.level
                onMoved: (g) => root.engine.setParam(root.faderId, root.faderKnob, g)
            }
        }

        Column {
            id: foot
            x: 8; y: parent.height - height - 8; width: parent.width - 16; spacing: 5
            PillButton {
                objectName: "mx-variations"
                visible: !root.low; width: parent.width; height: 24; enabled: root.canVary; opacity: root.canVary ? 1 : 0
                text: root.canVary && root.track.variants.length ? "Variations " + root.track.variants.length : "Variations"
                tip: "Other versions of this part, for the Arrange view"
                onClicked: root.showMenu(root.variationItems(), this, 0, height + 3)
            }
            Row {
                spacing: 5
                PillButton { objectName: "mx-on"; width: 47; text: root.track.off ? "Off" : "On"; lit: !root.track.off; tip: root.track.off ? "Switch it on" : "Switch it off"; onClicked: root.engine.act("toggleTrackOff", [root.track.id]) }
                PillButton { objectName: "mx-solo-" + root.track.id; width: 48; text: "Solo"; lit: root.track.solo; fill: Theme.accent; tip: "Only this one. Ctrl+click for several"; onClicked: (m) => root.engine.act("toggleTrackSolo", [root.track.id, (m.modifiers & (Qt.ControlModifier | Qt.MetaModifier)) !== 0]) }
            }
        }
    }

    // ================ the drawer ================
    Loader {
        x: root.column; width: root.drawer; height: parent.height
        active: root.open || root.width > root.column + 1
        sourceComponent: Item {
            id: box
            readonly property int w: root.drawer - 10
            Rectangle {
                id: big
                y: 9; width: box.w; height: Math.max(56, Math.min(root.canVary ? 150 : 230, box.height - (box.height < 260 ? 128 : root.canVary ? 262 : 180))); radius: 8; color: Theme.screen
                EqCurve {
                    objectName: "mx-eq"
                    anchors.fill: parent; anchors.margins: 6; interactive: true
                    lowcut: root.lowcut; low: root.lowGain; mid: root.midGain; midfreq: root.midfreq; high: root.highGain; color: root.tint
                    onMoved: (key, v) => root.set(key, v)
                    property string was: ""
                    onHoldingChanged: {
                        for (const k of was === "mid" ? ["mid", "midfreq"] : was !== "" ? [was] : []) lanes.hold(k, false)
                        for (const k of holding === "mid" ? ["mid", "midfreq"] : holding !== "" ? [holding] : []) lanes.hold(k, true)
                        was = holding
                    }
                }
            }
            Row {
                id: cells
                y: big.y + big.height + 4
                component Eq: NumberCell { automated: lanes.has(autoKey); onGrabbed: lanes.hold(autoKey, true); onLetGo: lanes.hold(autoKey, false); width: box.w / 5; from: -12; to: 12; def: 0; lit: value !== def; shown: (value > 0 ? "+" : "") + value.toFixed(1); tip: "Drag or scroll (Shift = fine), click to type, double-click to reset" }
                component Hz: Eq { exp: true; step: 1.1; shown: value >= 1000 ? (value / 1000).toFixed(value >= 9950 ? 0 : 1) + "k" : String(Math.round(value)); parse: (s) => parseFloat(s.replace(",", ".")) * (/k/i.test(s) ? 1000 : 1) }
                Hz { objectName: "mx-lowcut"; autoKey: "lowcut"; label: "Low cut"; value: root.lowcut; from: 20; to: 500; def: 20; shown: value <= 20 ? "Off" : String(Math.round(value)); onMoved: (v) => root.set("lowcut", v) }
                Eq { objectName: "mx-low"; autoKey: "low"; label: "Low"; value: root.lowGain; onMoved: (v) => root.set("low", v) }
                Eq { objectName: "mx-mid"; autoKey: "mid"; label: "Mid"; value: root.midGain; onMoved: (v) => root.set("mid", v) }
                Hz { autoKey: "midfreq"; label: "Mid Hz"; value: root.midfreq; from: 100; to: 8000; def: 1000; onMoved: (v) => root.set("midfreq", v) }
                Eq { objectName: "mx-high"; autoKey: "high"; label: "High"; value: root.highGain; onMoved: (v) => root.set("high", v) }
            }
            Row {
                id: knobs
                y: cells.y + cells.height + (box.height < 260 ? 0 : 6)
                ChannelKnob { objectName: "mx-comp"; autoKey: "comp"; automated: lanes.has("comp"); onGrabbed: lanes.hold("comp", true); onReleased: lanes.hold("comp", false); width: box.w / 3; label: "Comp"; value: root.comp; tip: "Evens out the level. Click the name to type"; onMoved: (v) => root.set("comp", v) }
                ChannelKnob { objectName: "mx-reverb"; autoKey: "reverb"; automated: lanes.has("reverb"); onGrabbed: lanes.hold("reverb", true); onReleased: lanes.hold("reverb", false); width: box.w / 3; label: "Reverb"; value: root.reverb; tip: "Sends it to the shared reverb. Click the name to type"; onMoved: (v) => root.set("reverb", v) }
                ChannelKnob { objectName: "mx-delay"; autoKey: "delay"; automated: lanes.has("delay"); onGrabbed: lanes.hold("delay", true); onReleased: lanes.hold("delay", false); width: box.w / 3; label: "Delay"; value: root.delay; tip: "Sends it to the shared delay. Click the name to type"; onMoved: (v) => root.set("delay", v) }
            }
            Item { // its variations, when there is room
                id: vars
                y: knobs.y + knobs.height + 8; width: box.w; height: buttons.y - y - 6
                visible: root.canVary && height > 44
                Text { x: 6; text: "Variations"; color: Theme.dim; font.pixelSize: 11 }
                PillButton { x: parent.width - width; y: -5; width: 24; height: 22; icon: "plus"; tip: "Add a variation"; onClicked: root.engine.act("addVariant", [root.track.id]) }
                Text { visible: root.track.variants.length === 0; x: 6; y: 24; width: parent.width - 12; wrapMode: Text.WordWrap; text: "None yet. The Arrange view uses them to change the part over the song."; color: Theme.faint; font.pixelSize: 11 }
                Flickable {
                    y: 21; width: parent.width; height: parent.height - y; contentHeight: list.height; clip: true; boundsBehavior: Flickable.StopAtBounds; interactive: contentHeight > height
                    Column {
                        id: list
                        width: parent.width; spacing: 2
                        Repeater {
                            model: root.track.variants
                            Rectangle {
                                id: vr
                                required property var modelData
                                width: list.width; height: 24; radius: 7; color: hv.hovered ? Theme.surface : "transparent"
                                HoverHandler { id: hv }
                                Rectangle { x: 6; anchors.verticalCenter: parent.verticalCenter; width: 4; height: 12; radius: 2; color: root.tint }
                                Text { x: 17; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 44; elide: Text.ElideRight; text: vr.modelData.name; color: Theme.text2; font.pixelSize: 12; font.weight: Font.Medium }
                                Icon {
                                    visible: hv.hovered; x: parent.width - 20; anchors.verticalCenter: parent.verticalCenter; name: "x"; size: 11; color: dm.containsMouse ? "#e5484d" : Theme.dim
                                    MouseArea { id: dm; anchors.fill: parent; anchors.margins: -5; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.engine.act("removeVariant", [root.track.id, vr.modelData.id]) }
                                }
                            }
                        }
                    }
                }
            }
            Row {
                id: buttons
                visible: box.height >= 260
                y: box.height - height - 8; spacing: 6
                PillButton { objectName: "mx-lock"; visible: root.part; width: 94; icon: root.track.locked ? "lock" : "unlock"; text: root.track.locked ? "Locked" : "Lock"; lit: root.track.locked === true; tip: "Random leaves a locked part as it is"; onClicked: root.engine.act("toggleLock", [root.track.id]) }
                PillButton { objectName: "mx-reset"; width: root.part ? 94 : 194; icon: "undo"; text: "Reset"; enabled: root.touched; opacity: enabled ? 1 : 0.45; tip: "EQ, compressor, sends, and the pan and level of the strip back to neutral"; onClicked: root.engine.act("resetChannel", [root.track.id]) }
            }
        }
    }
}
