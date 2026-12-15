pragma Singleton
import QtQuick

// Interface settings the drawing code reads (set from the app settings in Main.qml).
QtObject {
    property real knobSensitivity: 1
    property bool straightCables: false
    property bool showMeters: true
}
