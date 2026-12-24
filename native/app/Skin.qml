pragma Singleton
import QtQuick

// The hardware of the rack: front panels of metal in a case with rails. (The window around it has its own colours: Theme.qml.)
QtObject {
    readonly property bool fog: Theme.light   // the light theme gets a light case

    readonly property color ink: "#141519"         // print on the light panels
    readonly property color lit: "#E6E7EA"         // print on the dark panels
    readonly property color canvas: fog ? "#C3C5CA" : "#1E1F22"       // inside of the case, behind the modules
    readonly property color rail: fog ? "#DADBDE" : "#A9ABAF"         // the aluminium rails above and below each row
    readonly property color canvasInk: fog ? "#141519" : "#E6E7EA"   // marks drawn on the case
    readonly property color accent: "#FF5A1F"
    readonly property color accentInk: "#FFFFFF"   // text and icons on the accent colour

    // front panel finishes, one per family: panel, print, the knobs' body, the knobs' cap and pointer, a second tone for output fields
    readonly property var finishes: ({
        drums:  { panel: "#1A1B1F", print: "#ECECEE", knob: "#E24A12", cap: "#FF5A1F", line: "#FFFFFF", field: "#E6E7EA", fieldPrint: "#141519" },
        seq:    { panel: "#D9DADC", print: "#141519", knob: "#1C1D21", cap: "#2B2C31", line: "#FFFFFF", field: "#141519", fieldPrint: "#E6E7EA" },
        source: { panel: "#F0F0EE", print: "#141519", knob: "#1C1D21", cap: "#2B2C31", line: "#FF5A1F", field: "#141519", fieldPrint: "#E6E7EA" },
        filter: { panel: "#F2541B", print: "#141519", knob: "#141519", cap: "#26272C", line: "#FFFFFF", field: "#141519", fieldPrint: "#E6E7EA" },
        mod:    { panel: "#A9ABB0", print: "#141519", knob: "#E24A12", cap: "#FF5A1F", line: "#FFFFFF", field: "#141519", fieldPrint: "#E6E7EA" },
        fx:     { panel: "#24252A", print: "#ECECEE", knob: "#D4D5D8", cap: "#ECECEE", line: "#141519", field: "#E6E7EA", fieldPrint: "#141519" },
        mix:    { panel: "#E3E4E6", print: "#141519", knob: "#4A4C52", cap: "#5B5D64", line: "#FFFFFF", field: "#141519", fieldPrint: "#E6E7EA" },
        other:  { panel: "#C6C7CB", print: "#141519", knob: "#1C1D21", cap: "#2B2C31", line: "#FFFFFF", field: "#141519", fieldPrint: "#E6E7EA" } })
    function finish(type) { return finishes[familyOf[type] || "other"] }
    // flat family colours for tabs and tiles in the window
    readonly property var families: ({ drums: "#D9584F", seq: "#D3B45A", source: "#9CB58A", filter: "#6FA3CC", mod: "#9FB0C4", fx: "#B79BC2", mix: "#DADBDC", other: "#A5A7AA" })
    property var familyOf: ({})            // module type -> family name, filled from the module list (see setCategories)
    function family(type) { return families[familyOf[type] || "other"] }
    function familyKey(label) {            // a heading of the module list -> family name
        const l = String(label).toLowerCase()
        return l.indexOf("drum") >= 0 ? "drums" : l.indexOf("seq") >= 0 ? "seq" : l.indexOf("source") >= 0 ? "source" : l.indexOf("filter") >= 0 ? "filter"
             : l.indexOf("modul") >= 0 ? "mod" : l.indexOf("effect") >= 0 ? "fx" : l.indexOf("mix") >= 0 ? "mix" : "other"
    }
    function setCategories(list) {
        const m = {}
        for (const c of list || []) for (const it of c.list || []) if (m[it.type] === undefined) m[it.type] = familyKey(c.label)
        familyOf = m
    }

    readonly property color bg: "#121214"
    readonly property color topbar: "#1B1B1E"
    readonly property color panel: "#1B1B1E"
    readonly property color well: "#0D0D0F"
    readonly property color surface: "#29292D"
    readonly property color surface2: "#29292D"
    readonly property color selected: "#46464C"
    readonly property color hover: "#333338"
    readonly property color pressed: "#404046"
    readonly property color line: "#29292D"
    readonly property color border: "#4A4A51"
    readonly property color text: "#ECECEE"
    readonly property color text2: "#D2D2D6"
    readonly property color dim: "#97979E"
    readonly property color faint: "#77777F"
    readonly property color gridDot: canvas
    readonly property color gridMajor: canvas
    readonly property color group: "#26262C"
    // displays, step buttons and note grids: a black window with orange light
    readonly property color led: "#FF5A1F"
    readonly property color cap: "#1E1F21"
    readonly property color ring: "#55585D"
    readonly property color ringOn: "#F2F0EA"
    readonly property color plate: "#101112"
    readonly property color plateLine: "#4A4D51"
    readonly property color display: "#101112"
    readonly property color displayLine: "#4A4D51"
    readonly property color cell: "#2A2B2E"
    readonly property color cellLine: "#4A4D51"
    readonly property color cellOn: led
    readonly property color scrim: "#aa000000"
}
