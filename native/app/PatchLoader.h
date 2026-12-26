// Reads the engine JSON (src/engine-client/protocol.ts EnginePatch, plus an optional `layout` array) into the
// engine's PatchSnapshot using Qt JSON, so the prototype needs no JUCE.
#pragma once

#include <phase/PatchSnapshot.h>

#include <QString>
#include <QVariantList>
#include <QVariantMap>

struct LoadedPatch
{
    phase::PatchSnapshot snapshot;
    QVariantList layout; // [{id, type, label, color, x, y, w, h, ports}] for drawing
    QVariantList racks;   // [{id, name, off, solo}] rack tabs
    QVariantMap harmony;  // {labels: ["i", "iv", ...], barsPerChord, locked}
    QVariantMap arrange;  // the Arrange view: tracks, lanes, sections, loop
    QVariantMap mixer;    // {tracks: [...]} the Mixer strips
    QVariantMap quiet;    // {always: ids, parts: [{bars, ids}]} modules that make no sound (src/engine-client/quiet.ts)
    QVariantList notes;   // [{id, x, y, text}] notes pinned on the rack on screen
    QVariantMap globals;  // {bpm, swing, groove, key, scale, genre}
    QVariantMap master;   // {volume, lowcut, highcut, drive, glue}
    QString rackView;     // 'main', 'master' or a rack id
    bool hasChain = false;
    QVariantMap patterns; // module id -> pattern ({kind, length, lanes | steps})
    QVariantMap values;  // module id -> {param: value}, as stored (not the silenced values the engine plays)
    QVariantList cables; // [{id, from: {module, port}, to: {module, port}}]
    int rev = 0;          // the number of a live text (phase.liveJson); 0 = a whole one
    QStringList same;     // the parts a live text leaves out, as they did not change since the one before
    QString error;
    bool ok = false;
};

LoadedPatch loadPatchFile(const QString& path);
LoadedPatch loadPatchJson(const QByteArray& json);
