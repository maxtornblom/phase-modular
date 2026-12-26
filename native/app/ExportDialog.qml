import QtQuick
import QtQuick.Dialogs

// Export: the mix as one WAV, one WAV per part, or the patterns as a MIDI file.
Sheet {
    id: root
    property var engine
    property string kind: "mix"          // mix | stems | racks | midi
    property int bits: 24                // 16 or 24 bit WAV
    property var rangeBars: 16           // bars, or -1 for the whole song
    property bool picked: false          // a length was chosen here; until then it is the one from the settings
    property var info: ({ songBars: 0, tracks: [], racks: [], genre: "", bpm: 0 })   // read when the dialog opens
    readonly property int bars: rangeBars < 0 ? Math.max(1, info.songBars) : rangeBars
    readonly property string base: "phase-" + info.genre + "-" + info.bpm + "bpm-" + (rangeBars < 0 ? "arrangement" : rangeBars + "bars")
    property string note: ""
    z: 50
    title: "Export"
    sheetWidth: 560; pageHeight: col.implicitHeight + 32
    busy: engine ? engine.exportBusy : false
    extras: Text { width: 330; color: Theme.dim; font.pixelSize: 12; elide: Text.ElideRight; text: engine.exportBusy || engine.exportStatus !== "" ? engine.exportStatus : root.note }
    actions: Btn {
        text: engine.exportBusy ? "Cancel" : "Export"; accent: !engine.exportBusy
        enabled: engine.exportBusy || (root.kind !== "stems" && root.kind !== "racks") || (root.kind === "stems" ? root.info.tracks.length : root.info.racks.length) > 0
        onClicked: root.start()
    }

    function open() { note = ""; info = engine.eval("phase.exportInfo()"); if (!picked) { const d = engine.settings.exportBars; rangeBars = d === "song" ? -1 : Number(d) || 16 } if (rangeBars < 0 && info.songBars === 0) rangeBars = 16; visible = true }
    function start() {
        if (engine.exportBusy) { engine.cancelExport(); return }
        if (kind === "stems" || kind === "racks") { folderDialog.open(); return }
        const midi = kind === "midi"
        saveDialog.title = midi ? "Save the MIDI file" : "Save the mix"
        saveDialog.defaultSuffix = midi ? "mid" : "wav"
        saveDialog.nameFilters = [midi ? "MIDI files (*.mid)" : "WAV files (*.wav)"]
        saveDialog.currentFile = "file:///" + base + (midi ? ".mid" : ".wav")
        saveDialog.open()
    }

    FileDialog {
        id: saveDialog
        fileMode: FileDialog.SaveFile
        onAccepted: {
            if (root.kind === "midi") { const err = engine.exportMidi(selectedFile, root.rangeBars < 0 ? -1 : root.bars); root.note = err }
            else engine.exportMix(selectedFile, root.rangeBars < 0 ? -1 : root.bars, root.bits, root.kind === "racks")
        }
    }
    FolderDialog {
        id: folderDialog
        title: "Choose a folder for the stems"
        onAccepted: engine.exportStems(selectedFolder, root.rangeBars < 0 ? -1 : root.bars, root.bits)
    }

    Column {
        id: col
        x: 16; y: 16; width: parent.width - 32; spacing: 14
        Grid {
            width: parent.width; columns: 2; spacing: 8
            Repeater {
                model: [{ k: "mix", t: "Mix", s: "One stereo WAV through the master" }, { k: "stems", t: "Part stems", s: "One WAV per part (" + root.info.tracks.length + ")" }, { k: "racks", t: "Rack stems", s: "One WAV per rack (" + root.info.racks.length + ")" }, { k: "midi", t: "MIDI", s: "One track per part, drums on channel 10" }]
                Rectangle { // the chosen one is lit like a mode button
                    required property var modelData
                    readonly property bool on: root.kind === modelData.k
                    width: (col.width - 8) / 2; height: 58; radius: 12
                    color: on ? Theme.selected : km.containsMouse ? Theme.hover : Theme.panel
                    Column {
                        x: 14; anchors.verticalCenter: parent.verticalCenter; spacing: 3
                        Text { text: modelData.t; color: Theme.text; font.pixelSize: 13; font.weight: Font.DemiBold }
                        Text { text: modelData.s; color: on ? Theme.text2 : Theme.dim; font.pixelSize: 11 }
                    }
                    MouseArea { id: km; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; enabled: !engine.exportBusy; onClicked: root.kind = modelData.k }
                }
            }
        }
        Rectangle {
            width: parent.width; height: opts.height + 20; radius: 12; color: Theme.panel
            Column {
                id: opts
                x: 14; y: 10; width: parent.width - 28; spacing: 8
                Row {
                    spacing: 5
                    Text { width: 58; height: 28; verticalAlignment: Text.AlignVCenter; text: "Length"; color: Theme.dim; font.pixelSize: 12 }
                    Repeater {
                        model: [4, 8, 16, 32, 64].concat(root.info.songBars > 0 ? [-1] : [])
                        SmallBtn { required property var modelData; height: 28; radius: 8; enabled: !engine.exportBusy; checked: root.rangeBars === modelData; text: modelData < 0 ? "Song (" + root.info.songBars + " bars)" : modelData + " bars"; onClicked: { root.rangeBars = modelData; root.picked = true } }
                    }
                }
                Row {
                    visible: root.kind !== "midi"; spacing: 5
                    Text { width: 58; height: 28; verticalAlignment: Text.AlignVCenter; text: "Quality"; color: Theme.dim; font.pixelSize: 12 }
                    Repeater {
                        model: [16, 24]
                        SmallBtn { required property var modelData; height: 28; radius: 8; enabled: !engine.exportBusy; checked: root.bits === modelData; text: modelData + "-bit WAV"; onClicked: root.bits = modelData }
                    }
                }
            }
        }
        Text {
            width: parent.width; wrapMode: Text.WordWrap; color: Theme.dim; font.pixelSize: 11
            text: root.kind === "midi" ? "MIDI holds every step the patterns play; the live random extras are left out." : (root.kind === "stems" || root.kind === "racks") ? "Stems leave out the other parts but go through the master; you choose the folder." : ""
            visible: text !== ""
        }
    }
}
