import QtQuick
import QtQuick.Dialogs

// Export: the mix as one WAV, one WAV per part, or the patterns as a MIDI file.
Item {
    id: root
    property var engine
    property string kind: "mix"          // mix | stems | racks | midi
    property int bits: 24                // 16 or 24 bit WAV
    property var rangeBars: 16           // bars, or -1 for the whole song
    property var info: ({ songBars: 0, tracks: [], racks: [], genre: "", bpm: 0 })   // read when the dialog opens
    readonly property int bars: rangeBars < 0 ? Math.max(1, info.songBars) : rangeBars
    readonly property string base: "phase-" + info.genre + "-" + info.bpm + "bpm-" + (rangeBars < 0 ? "arrangement" : rangeBars + "bars")
    property string note: ""
    visible: false
    anchors.fill: parent
    z: 50

    function open() { note = ""; info = engine.eval("phase.exportInfo()"); if (rangeBars < 0 && info.songBars === 0) rangeBars = 16; visible = true }
    function close() { if (!engine.exportBusy) visible = false }

    Rectangle { anchors.fill: parent; color: Theme.scrim; MouseArea { anchors.fill: parent; onClicked: root.close(); onWheel: (w) => { w.accepted = true } } }   // scrolling in a dialog must not reach the rack behind it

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

    Rectangle {
        anchors.centerIn: parent
        width: 480; height: col.implicitHeight + 40; radius: 12
        color: Theme.bg; border.width: 1; border.color: Theme.hover
        MouseArea { anchors.fill: parent }   // clicks inside do not close

        Column {
            id: col
            x: 20; y: 20; width: parent.width - 40; spacing: 14
            Row {
                width: parent.width
                Text { text: "Export"; color: Theme.text; font.pixelSize: 18; font.weight: Font.DemiBold; width: parent.width - 24 }
                Text { text: "×"; color: Theme.dim; font.pixelSize: 22; MouseArea { anchors.fill: parent; enabled: !engine.exportBusy; onClicked: root.close() } }
            }
            Repeater {
                model: [{ k: "mix", t: "Mix", s: "One stereo WAV through the master" }, { k: "stems", t: "Part stems", s: "One WAV per part (" + root.info.tracks.length + ")" }, { k: "racks", t: "Rack stems", s: "One WAV per rack (" + root.info.racks.length + ")" }, { k: "midi", t: "MIDI", s: "One track per part, drums on channel 10" }]
                Rectangle {
                    required property var modelData
                    width: col.width; height: 50; radius: 8
                    color: root.kind === modelData.k ? Theme.selected : Theme.surface
                    border.width: root.kind === modelData.k ? 1 : 0; border.color: "#ff5a1f"
                    Column {
                        x: 14; anchors.verticalCenter: parent.verticalCenter
                        Text { text: modelData.t; color: Theme.text; font.pixelSize: 14; font.weight: Font.DemiBold }
                        Text { text: modelData.s; color: Theme.dim; font.pixelSize: 11 }
                    }
                    MouseArea { anchors.fill: parent; enabled: !engine.exportBusy; onClicked: root.kind = modelData.k }
                }
            }
            Row {
                spacing: 6
                Text { anchors.verticalCenter: parent.verticalCenter; text: "Range"; color: Theme.dim; font.pixelSize: 12; rightPadding: 8 }
                Repeater {
                    model: [4, 8, 16, 32, 64].concat(root.info.songBars > 0 ? [-1] : [])
                    Rectangle {
                        required property var modelData
                        width: rl.implicitWidth + 20; height: 28; radius: 6
                        color: root.rangeBars === modelData ? Theme.selected : Theme.surface
                        border.width: root.rangeBars === modelData ? 1 : 0; border.color: "#ff5a1f"
                        Text { id: rl; anchors.centerIn: parent; color: Theme.text2; font.pixelSize: 12; text: modelData < 0 ? "Whole song (" + root.info.songBars + ")" : modelData + " bars" }
                        MouseArea { anchors.fill: parent; enabled: !engine.exportBusy; onClicked: root.rangeBars = modelData }
                    }
                }
            }
            Row {
                visible: root.kind !== "midi"; spacing: 6
                Text { anchors.verticalCenter: parent.verticalCenter; text: "Quality"; color: Theme.dim; font.pixelSize: 12; rightPadding: 8 }
                Repeater {
                    model: [16, 24]
                    Rectangle {
                        required property var modelData
                        width: ql.implicitWidth + 20; height: 28; radius: 6
                        color: root.bits === modelData ? Theme.selected : Theme.surface
                        border.width: root.bits === modelData ? 1 : 0; border.color: "#ff5a1f"
                        Text { id: ql; anchors.centerIn: parent; color: Theme.text2; font.pixelSize: 12; text: modelData + "-bit WAV" }
                        MouseArea { anchors.fill: parent; enabled: !engine.exportBusy; onClicked: root.bits = modelData }
                    }
                }
            }
            Text {
                width: parent.width; wrapMode: Text.WordWrap; color: Theme.faint; font.pixelSize: 11
                text: root.kind === "midi" ? "MIDI holds every step the patterns play; the live random extras are left out." : (root.kind === "stems" || root.kind === "racks") ? "Stems leave out the other parts but go through the master; you choose the folder." : ""
                visible: text !== ""
            }
            Row {
                width: parent.width; height: 36
                Text { width: parent.width - 130; anchors.verticalCenter: parent.verticalCenter; color: Theme.dim; font.pixelSize: 12; elide: Text.ElideRight; text: engine.exportBusy || engine.exportStatus !== "" ? engine.exportStatus : root.note }
                Btn {
                    text: engine.exportBusy ? "Cancel" : "Export"; accent: !engine.exportBusy
                    enabled: engine.exportBusy || (root.kind !== "stems" && root.kind !== "racks") || (root.kind === "stems" ? root.info.tracks.length : root.info.racks.length) > 0
                    onClicked: {
                        if (engine.exportBusy) { engine.cancelExport(); return }
                        if (root.kind === "stems" || root.kind === "racks") folderDialog.open()
                        else {
                            saveDialog.title = root.kind === "midi" ? "Save the MIDI file" : "Save the mix"
                            saveDialog.defaultSuffix = root.kind === "midi" ? "mid" : "wav"
                            saveDialog.nameFilters = [root.kind === "midi" ? "MIDI files (*.mid)" : "WAV files (*.wav)"]
                            saveDialog.currentFile = "file:///" + root.base + (root.kind === "midi" ? ".mid" : ".wav")
                            saveDialog.open()
                        }
                    }
                }
            }
        }
    }
    Keys.onEscapePressed: root.close()
}
