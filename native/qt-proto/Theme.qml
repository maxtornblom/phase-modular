pragma Singleton
import QtQuick

// Colours for the neutral parts of the UI (backgrounds, text, borders). The accent and part colours stay as they are.
QtObject {
    property bool light: false

    readonly property color bg: light ? "#eceef1" : "#1b1d21"
    readonly property color panel: light ? "#e3e5e9" : "#212429"
    readonly property color well: light ? "#d4d7dd" : "#1d1f23"
    readonly property color surface: light ? "#f8f9fb" : "#25282d"
    readonly property color surface2: light ? "#eaecf0" : "#2a2d33"
    readonly property color selected: light ? "#dde0e6" : "#2e3136"
    readonly property color hover: light ? "#d6d9df" : "#33363d"
    readonly property color pressed: light ? "#c8ccd4" : "#3a3d44"
    readonly property color border: light ? "#b9bdc6" : "#4a4e57"
    readonly property color text: light ? "#1b1d21" : "#f0f0f0"
    readonly property color text2: light ? "#33363d" : "#d8dbe0"
    readonly property color dim: light ? "#5c6068" : "#9aa0a8"
    readonly property color faint: light ? "#7d8089" : "#6a6e76"
    readonly property color scrim: light ? "#88000000" : "#aa000000"
}
