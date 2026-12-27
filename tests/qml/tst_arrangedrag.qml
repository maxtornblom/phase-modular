// Runs the real ArrangePanel with a stand-in for the engine (started by tests/arrangedrag.test.ts, which copies the app's QML to `app`).
import QtQuick
import QtTest
import "app"

Item {
    id: top
    width: 1200; height: 700

    QtObject {
        id: engine
        property bool hasLogic: true
        property bool playing: false
        property int step: 0
        property var values: ({})
        property var layout: []
        property var acts: []
        property var arrange: top.song(4)
        signal meterTick()
        signal activity(string id, real v)
        signal patternChanged()
        signal structureChanged()
        signal harmonyChanged()
        signal globalsChanged()
        signal paramChanged(string id, string key)
        function call(name, args) { return null }
        function run(code) {}
        function act(name, args) { acts = acts.concat([[name, args]]) }
        function channelPeak(id) { return Qt.point(0, 0) }
    }
    function song(n) {
        const tracks = [], lanes = {}
        for (let i = 0; i < n; ++i) {
            tracks.push({ id: "t" + i, type: "bass", label: "Part " + i, color: "#4db6e8", canVary: true, solo: false, off: false, fader: null, variants: [] })
            lanes["t" + i] = [{ start: 0, len: 8 }]
        }
        return { enabled: true, total: 16, bpm: 120, ownOrder: false, loop: null, parts: [], automation: [], tracks: tracks, lanes: lanes,
            markers: [{ id: "a", name: "A", start: 0, len: 8, color: "", empty: false }, { id: "b", name: "B", start: 8, len: 8, color: "", empty: false }] }
    }
    ArrangePanel { id: panel; anchors.fill: parent; engine: engine }

    TestCase {
        name: "drags"
        when: windowShown
        function init() { engine.arrange = top.song(4); engine.acts = []; wait(30) }
        function drag(item, dy) { mousePress(item, 40, 6); for (let i = 1; i <= 4; ++i) mouseMove(item, 40, 6 + dy * i / 4) }
        function moves() { return engine.acts.filter(a => a[0] === "song.moveTrack") }

        function test_a_part_is_moved() {
            const head = findChild(panel, "track-head")
            drag(head, 70)
            compare(panel.rowFrom, 0)
            mouseRelease(head, 40, 76)
            compare(panel.rowFrom, -1)
            compare(moves().length, 1)
        }
        function test_parts_go_while_one_is_held() {
            drag(findChild(panel, "track-head"), 70)
            compare(panel.rowFrom, 0)
            engine.arrange = top.song(3)
            compare(panel.rowFrom, -1)
            mouseRelease(top, 40, 200)
            compare(moves().length, 0)
        }
        function test_parts_go_while_a_clip_is_held() {
            const lane = findChild(panel, "lane")
            mousePress(lane, 40, 20)
            for (let x = 45; x < 110; x += 10) mouseMove(lane, x, 20)
            verify(panel.drag !== null && panel.draft !== null)
            engine.arrange = top.song(2)
            compare(panel.drag, null)
            compare(panel.draft, null)
            mouseRelease(top, 300, 100)
            compare(engine.acts.filter(a => a[0] === "song.commitLanes").length, 0)
        }
        function test_the_sections_change_while_a_border_is_held() {
            panel.secDrag = { id: "a", start: 0, len: 6, was: 8 }
            engine.arrange = top.song(4)
            compare(panel.secDrag, null)
        }
    }
}
