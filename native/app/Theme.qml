pragma Singleton
import QtQuick

// Colours, dark and light: a grey page with white (or near black) cards on it, and flat grey buttons without outlines.
// Accent and part colours are set where they are used.
QtObject {
    property bool light: false

    readonly property color bg: light ? "#f5f5f7" : "#121214"
    readonly property color topbar: light ? "#ffffff" : "#1b1b1e"
    readonly property color panel: light ? "#ffffff" : "#1b1b1e"
    readonly property color well: light ? "#e9e9ec" : "#161618"
    readonly property color surface: light ? "#eeeeef" : "#29292d"      // buttons and fields (--panel-2)
    readonly property color surface2: light ? "#eeeeef" : "#29292d"
    readonly property color selected: light ? "#d5d5d8" : "#46464c"
    readonly property color hover: light ? "#e3e3e6" : "#333338"
    readonly property color pressed: light ? "#d0d0d4" : "#404046"
    readonly property color line: light ? "#e5e5e8" : "#29292d"
    readonly property color border: light ? "#c4c4c9" : "#4a4a51"       // --line-2
    readonly property color text: light ? "#19191b" : "#ececee"
    readonly property color text2: light ? "#2e2e32" : "#d2d2d6"
    readonly property color dim: light ? "#66666c" : "#97979e"          // --muted
    readonly property color faint: light ? "#98989f" : "#6c6c74"        // --dim
    readonly property color gridDot: light ? "#dde0e5" : "#1f2126"     // minor rack grid lines
    readonly property color gridMajor: light ? "#c9cdd3" : "#2a2d33"   // every fourth line
    readonly property color group: light ? "#e6e7ee" : "#26262c"       // headings of the module browser
    readonly property color accent: "#ff5a1f"
    // module panels: black caps with a value ring, white step cells that fill in, the outputs on a plate
    readonly property color cap: light ? "#151517" : "#0b0c0e"
    readonly property color ring: light ? "#a9a9a6" : "#4a4d55"
    readonly property color ringOn: light ? "#151517" : "#e9eaec"
    readonly property color plate: light ? "#e6e7e2" : "#17181b"
    readonly property color plateLine: light ? "#8f918c" : "#5a5e67"
    readonly property color display: light ? "#f0f1ec" : "#17191d"
    readonly property color displayLine: light ? "#a9aba6" : "#454952"
    readonly property color cell: light ? "#ffffff" : "#26292f"
    readonly property color cellLine: light ? "#6c6e6b" : "#5a5e67"
    readonly property color cellOn: light ? "#1b1b1d" : "#e9eaec"
    readonly property color scrim: light ? "#88000000" : "#aa000000"
}
