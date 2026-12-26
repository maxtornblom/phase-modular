import QtQuick

// The knobs of a mixer strip and their automation: which have a lane, their menu, and where the song puts them while it plays.
// The owner names its knobs by a key and says in `place` what that turns: [id, param] for setParam.
QtObject {
    id: root
    property var engine
    property var place: (key) => ["", ""]
    property var keys: []
    signal turned(string id, string param, real value)   // the song moved a knob
    signal rested                                        // ... and stopped: the knobs show their own values again

    readonly property var lanes: { // by key
        const list = engine && engine.arrange ? engine.arrange.automation || [] : [], out = {}
        for (const k of keys) { const at = place(k); for (const l of list) if (l.module === at[0] && l.param === at[1]) out[k] = l }
        return out
    }
    readonly property bool any: Object.keys(lanes).length > 0
    property var held: ({})          // key -> lane id, while the hand is on it
    function has(key) { return lanes[key] !== undefined }

    property real step: Prefs.songStep
    onStepChanged: follow()
    onLanesChanged: { for (const k in held) if (!has(k) || lanes[k].id !== held[k]) hold(k, false); if (moving) rested(); follow() }   // (a lane that is gone, or empty now, turns its knob no more)
    property bool moving: false
    function follow() {
        if (step < 0 || !any) { if (moving) { moving = false; rested() } return }
        moving = true
        for (const k in lanes) {
            if (held[k] !== undefined) continue
            const v = engine.call("automationValueAt", [lanes[k], step])
            if (v !== null && v !== undefined) turned(lanes[k].module, lanes[k].param, v)
        }
    }

    // while a knob is held the user hears the hand, not the lane
    function hold(key, on) {
        const id = on ? (has(key) ? lanes[key].id : undefined) : held[key]
        if (id === undefined || (on && held[key] !== undefined)) return
        if (on) held[key] = id; else delete held[key]
        engine.act("song.holdAutomation", [id, on])
        if (on) rested()      // what sounds now is the knob's own value: it shows that, and is turned from there
        follow()
    }
    // a knob can go while it is held (another track, a drawer that closes): its lane must not stay out of the song
    function letGo() { for (const key in held) hold(key, false) }
    Component.onDestruction: { if (engine) for (const key in held) engine.act("song.holdAutomation", [held[key], false]) }

    /** The key of the knob at this place, or "": the innermost item with an `autoKey`. */
    function keyAt(item, x, y) {
        let key = ""
        while (item) {
            if (item.autoKey) key = item.autoKey
            const inner = item.childAt(x, y)
            if (!inner) break
            const p = item.mapToItem(inner, x, y)
            x = p.x; y = p.y; item = inner
        }
        return key
    }
    /** Shows the lane of a knob in Arrange, a new one if it has none. */
    function reveal(key) {
        const at = place(key)
        if (!has(key)) engine.act("song.addAutomation", at)
        const l = engine.call("song.automationLaneFor", at)
        if (l) Prefs.revealAutomation(l)
    }
    function menu(key, name, reset) {
        const lane = lanes[key], e = engine, items = [{ heading: name }]
        if (!lane) items.push({ label: "Automate", run: () => root.reveal(key) })
        else {
            items.push({ label: "Show lane", run: () => Prefs.revealAutomation(lane.id) })
            items.push({ label: "Remove automation", danger: true, run: () => e.act("song.removeAutomation", [lane.id]) })
        }
        items.push({ sep: true })
        items.push({ label: "Reset to default", run: reset })
        return items
    }
}
