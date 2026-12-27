pragma Singleton
import QtQuick

// Interface settings the drawing code reads (set from the app settings in Main.qml).
QtObject {
    property real knobSensitivity: 1
    property bool straightCables: false
    property bool tidyCables: false    // hanging cables, each in its own lane so parallel ones do not lie on top of each other
    property bool ownCableColors: true // each cable its own colour, or (false) one per kind of signal
    property bool showMeters: true
    property bool showScope: true      // the sound display in the bottom bar
    property real cableAlpha: 0.9
    property int snippetsRev: 0        // bumped when saved parts or racks change
    property real songStep: -1         // song position in 16ths while an arranged song plays (-1 otherwise): automated knobs read it for their ghost pointer
    signal revealAutomation(string laneId)   // switch to the Arrange view and scroll to that automation lane
    property Item tip: null            // the Tip under the mouse (TipLayer shows it)
    property bool menuOpen: false      // a menu is up: Escape is for it, not for the window under it
    property int stylesRev: 0          // bumped when the style list changes, so lists built from it refresh
}
