pragma Singleton
import QtQuick

// Colours, dark and light: a grey page with white (or near black) cards on it, and flat grey buttons without outlines.
// Accent and part colours are set where they are used.
QtObject {
    property bool light: false

    readonly property color bg: light ? "#E9EAEE" : "#0D0E10"
    readonly property color topbar: light ? "#F8F8FA" : "#17181B"
    readonly property color panel: light ? "#F8F8FA" : "#17181B"
    readonly property color well: light ? "#e9e9ec" : "#161618"
    readonly property color surface: light ? "#E7E8EC" : "#2A2B30"      // buttons and fields (--panel-2)
    readonly property color surface2: light ? "#E7E8EC" : "#2A2B30"
    readonly property color selected: light ? "#CFD0D7" : "#46474E"
    readonly property color hover: light ? "#DBDCE2" : "#3A3B41"
    readonly property color pressed: light ? "#C9CAD2" : "#222327"
    readonly property color line: light ? "#E3E4E8" : "#222327"
    readonly property color border: light ? "#c4c4c9" : "#4a4a51"       // --line-2
    readonly property color text: light ? "#19191b" : "#ececee"
    readonly property color text2: light ? "#2e2e32" : "#d2d2d6"
    readonly property color dim: light ? "#66666c" : "#97979e"          // --muted
    readonly property color faint: light ? "#98989f" : "#6c6c74"        // --dim
    readonly property color gridDot: light ? "#dde0e5" : "#1f2126"     // minor rack grid lines
    readonly property color gridMajor: light ? "#c9cdd3" : "#2a2d33"   // every fourth line
    readonly property color group: light ? "#D9DAE0" : "#26272C"       // headings of the module browser
    readonly property color accent: "#ff5a1f"
    readonly property color screen: light ? "#FFFFFF" : "#0D0E10"     // the glass of displays and fields that show something
    readonly property color ringOff: light ? "#D3D4DA" : "#33343A"    // the empty part of a ring knob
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
