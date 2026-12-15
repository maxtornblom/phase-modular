// Reads the engine JSON (src/engine-client/protocol.ts EnginePatch, plus an optional `layout` array) into the
// engine's PatchSnapshot using Qt JSON, so the prototype needs no JUCE.
#pragma once

#include <phase/PatchSnapshot.h>

#include <QString>
#include <QVariantList>

struct LoadedPatch
{
    phase::PatchSnapshot snapshot;
    QVariantList layout; // [{id, type, label, color, x, y, w, h, ports}] for drawing
    QVariantList cables; // [{id, from: {module, port}, to: {module, port}}]
    QString error;
    bool ok = false;
};

LoadedPatch loadPatchFile(const QString& path);
LoadedPatch loadPatchJson(const QByteArray& json);
