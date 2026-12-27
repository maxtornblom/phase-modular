import QtQuick

// Draws the tip that is wanted now (Prefs.tip). About a knob or a jack of a module it stands beside the module, level with the knob;
// about anything else just above or under it.
Item {
    id: root
    property Item area: null       // tips about modules stay inside it
    property Item at: null         // the Tip on show
    property bool blocked: false   // a menu is open
    readonly property string text: at ? at.text : ""
    readonly property int cut: text.indexOf("\n")

    Connections {
        target: Prefs
        function onTipChanged() {
            wait.stop()
            if (root.at) { root.at = null; recent.restart() }
            if (Prefs.tip) { wait.interval = recent.running ? 220 : Prefs.tip.delay; wait.restart() }
        }
    }
    Timer { id: recent; interval: 400 }
    Timer { id: wait; onTriggered: { root.at = Prefs.tip; root.put() } }

    function rectOf(item) { return item.mapToItem(root, Qt.rect(0, 0, item.width, item.height)) }
    function put() {
        if (!at) return
        const gap = 8, w = box.width, h = box.height, k = rectOf(at), about = at.surroundings()
        const a = about && area ? rectOf(area) : Qt.rect(6, 6, width - 12, height - 12)
        const inX = (x) => Math.max(a.x, Math.min(a.x + a.width - w, x)), inY = (y) => Math.max(a.y, Math.min(a.y + a.height - h, y))
        const midX = inX(k.x + k.width / 2 - w / 2), midY = inY(k.y + k.height / 2 - h / 2)
        const beside = (r) => [[r.x + r.width + gap, midY], [r.x - w - gap, midY]], over = (r) => [[midX, r.y - h - gap], [midX, r.y + r.height + gap]]
        const fits = (p) => p[0] >= a.x && p[1] >= a.y && p[0] + w <= a.x + a.width && p[1] + h <= a.y + a.height
        let p = null
        if (about) p = beside(rectOf(about)).concat(over(rectOf(about)).reverse()).find(fits)   // (under it before above it)
            || [k.x + k.width / 2 < a.x + a.width / 2 ? a.x + a.width - w : a.x, k.y + k.height / 2 < a.y + a.height / 2 ? a.y + a.height - h : a.y]   // the module fills the view: the far corner
        else p = over(k).concat(beside(k)).find(fits) || over(k)[0]
        box.x = Math.round(p[0]); box.y = Math.round(p[1])
    }

    Rectangle {
        id: box
        objectName: "tip"
        visible: root.at !== null && root.at.visible && !root.blocked
        width: Math.ceil(Math.max(head.width, rest.visible ? rest.width : 0)) + 24; height: Math.ceil(lines.height) + 16; radius: 10
        color: Theme.panel; border.width: 1; border.color: Theme.border
        onWidthChanged: root.put()
        onHeightChanged: root.put()
        TextMetrics { id: headSize; font: head.font; text: head.text }
        Column {
            id: lines
            x: 12; y: 8; spacing: 3
            Text { id: head; width: Math.min(280, Math.ceil(headSize.advanceWidth) + 2); wrapMode: Text.WordWrap; textFormat: Text.PlainText; text: root.cut < 0 ? root.text : root.text.substring(0, root.cut); color: Theme.text; font.pixelSize: 12; font.weight: root.cut < 0 ? Font.Medium : Font.DemiBold }
            Text { id: rest; visible: root.cut >= 0; width: 240; wrapMode: Text.WordWrap; textFormat: Text.PlainText; lineHeight: 1.15; text: root.cut < 0 ? "" : root.text.substring(root.cut + 1); color: Theme.text2; font.pixelSize: 12 }
        }
    }
}
