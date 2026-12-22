pragma Singleton
import QtQuick

// One-line explanations for knobs and jacks (the same texts as the web app), loaded once from the logic bundle.
QtObject {
    property var params: ({})
    property var ports: ({})
    function load(engine) { params = engine.eval("phase.help.params"); ports = engine.eval("phase.help.ports") }
    function param(id, type) { return params[type + "." + id] || params[id] || "" }   // (a text for this module's knob, else the shared one)
    function port(id) { return ports[id] || "" }
}
