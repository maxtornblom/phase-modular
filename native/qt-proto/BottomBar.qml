import QtQuick

// The bottom bar of the web app: master knobs, a level display and the engine status.
Rectangle {
    id: root
    property var engine
    readonly property var m: engine.master
    height: 88
    color: Theme.topbar
    Rectangle { width: parent.width; height: 1; color: Theme.line }

    Row {
        id: master
        x: 14; anchors.verticalCenter: parent.verticalCenter; spacing: 2
        Item {
            width: 18; height: 66
            Text { anchors.centerIn: parent; rotation: -90; text: "MASTER"; color: Theme.dim; font.pixelSize: 9; font.letterSpacing: 1.8 }
        }
        Repeater {
            model: [
                { k: "volume", l: "VOLUME", lo: 0, hi: 1, d: 0.8, exp: false, unit: "" },
                { k: "lowcut", l: "LOW CUT", lo: 10, hi: 400, d: 25, exp: true, unit: "Hz" },
                { k: "highcut", l: "HIGH CUT", lo: 1000, hi: 20000, d: 18000, exp: true, unit: "Hz" },
                { k: "drive", l: "DRIVE", lo: 0, hi: 1, d: 0.1, exp: false, unit: "" },
                { k: "glue", l: "GLUE", lo: 0, hi: 1, d: 0.4, exp: false, unit: "" }
            ]
            Knob {
                required property var modelData
                label: modelData.l; minimum: modelData.lo; maximum: modelData.hi; def: modelData.d; exp: modelData.exp; unit: modelData.unit
                value: root.m[modelData.k] !== undefined ? root.m[modelData.k] : modelData.d
                color: "#e8e8e8"
                onMoved: (v) => { const p = {}; p[modelData.k] = v; root.engine.act("setMaster", [p]) }
            }
        }
    }

    Rectangle { // level display: spectrum bands under an oscilloscope line (the web app's visualizer)
        id: scope
        anchors { left: master.right; leftMargin: 16; right: status.left; rightMargin: 16; verticalCenter: parent.verticalCenter }
        height: 64; radius: 6; color: Theme.bg; border.width: 1; border.color: Theme.line
        Visualizer {
            anchors.fill: parent; anchors.margins: 1
            engine: root.engine
            ink: Theme.light ? Qt.rgba(28 / 255, 30 / 255, 34 / 255, 0.8) : Qt.rgba(240 / 255, 240 / 255, 240 / 255, 0.85)
        }
    }

    Grid {
        id: status
        anchors { right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter }
        columns: 4; columnSpacing: 14; rowSpacing: 4
        component S: Row {
            property string t: ""
            property color c: Theme.dim
            property bool dot: false
            property color dotColor: Theme.faint
            spacing: 6
            Rectangle { visible: dot; anchors.verticalCenter: parent.verticalCenter; width: 7; height: 7; radius: 3.5; color: dotColor }
            Text { text: parent.t; color: parent.c; font.family: "monospace"; font.pixelSize: 10; font.letterSpacing: 0.6 }
        }
        S { dot: true; dotColor: root.engine.playing ? "#7bd389" : "#c8c8c8"; t: root.engine.playing ? "RUNNING" : "READY" }
        S { t: (root.engine.sampleRate / 1000).toFixed(1) + " kHz" }
        S { t: root.engine.latencyMs.toFixed(0) + " ms" }
        S { t: "" }
        S { t: "VOICES " + root.engine.voices }
        S { t: "DROP " + root.engine.xruns; c: root.engine.xruns > 0 ? "#ff5d5d" : Theme.dim }
        S { t: "GR " + root.engine.reduction.toFixed(1) + " dB" }
        S { t: "" }
    }
}
