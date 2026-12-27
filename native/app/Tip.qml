import QtQuick

// A tip for what it lies on: `shown` is that thing's hover. TipLayer draws it (one for the whole window), clear of the module or mixer strip
// it is about, so that the value, the display and the other knobs stay in sight. The first of several lines is its heading.
Item {
    id: root
    property string text: ""
    property bool shown: false
    property int delay: 600
    readonly property bool on: shown && text !== ""
    anchors.fill: parent
    onOnChanged: if (on) Prefs.tip = root; else if (Prefs.tip === root) Prefs.tip = null
    Component.onDestruction: if (Prefs.tip === root) Prefs.tip = null

    /** What must not be covered: the module or strip around it, or else the thing itself. */
    function surroundings() { for (let p = parent; p; p = p.parent) if (p.objectName === "module" || p.tipClear === true) return p; return null }
}
