import QtQuick

// A whole rack in the mixer: the same strip as a part's, on the sound that goes into the rack's Output.
MixerStrip {
    property var rack            // {id, label, off, solo} of engine.mixer.racks
    track: ({ id: rack.id, type: "rack", label: rack.label, color: "#ff5a1f", rack: "", off: rack.off, solo: rack.solo, locked: false, hasPan: false, fader: { id: "strip:" + rack.id, param: "gain" }, variants: [] })
}
