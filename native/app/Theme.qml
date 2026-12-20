pragma Singleton
import QtQuick

// Colours of the web app's design (src/styles.css), dark and light. Accent and part colours are set where they are used.
QtObject {
    property bool light: false

    readonly property color bg: light ? "#eef0f3" : "#141519"
    readonly property color topbar: light ? "#ffffff" : "#18191d"
    readonly property color panel: light ? "#ffffff" : "#222429"
    readonly property color well: light ? "#e4e7eb" : "#181a1e"
    readonly property color surface: light ? "#f3f4f6" : "#26282e"      // buttons and fields (--panel-2)
    readonly property color surface2: light ? "#f3f4f6" : "#26282e"
    readonly property color selected: light ? "#e6e8ec" : "#2f3239"
    readonly property color hover: light ? "#e3e5e9" : "#31343b"
    readonly property color pressed: light ? "#d6d9de" : "#3a3d45"
    readonly property color line: light ? "#dcdfe4" : "#2f3239"
    readonly property color border: light ? "#c3c7ce" : "#444851"       // --line-2
    readonly property color text: light ? "#1c1e22" : "#e6e7ea"
    readonly property color text2: light ? "#33363d" : "#cfd0d5"
    readonly property color dim: light ? "#6b7078" : "#8b8f98"          // --muted
    readonly property color faint: light ? "#a3a8b0" : "#626670"        // --dim
    readonly property color gridDot: light ? "#dde0e5" : "#1f2126"     // minor rack grid lines
    readonly property color gridMajor: light ? "#c9cdd3" : "#2a2d33"   // every fourth line
    readonly property color accent: "#ff5a1f"
    readonly property color scrim: light ? "#88000000" : "#aa000000"
}
