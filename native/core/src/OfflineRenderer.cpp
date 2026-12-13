// Offline render of a snapshot (exports, tests). Runs a private Engine faster than real time.
// bars > 0: `bars` bars from the first step (TS exportWav records from a bar line); bars < 0: the whole
// song once from part 1 bar 0 (TS exportSong forces song mode on). No tail is rendered, matching the
// TS recorder window [start, end).
#include "phase/Engine.h"
#include "phase/Semantics.h"

#include <algorithm>
#include <cmath>

namespace phase
{
OfflineRenderer::Result OfflineRenderer::render(const PatchSnapshot& snap, int bars, double sampleRate, uint64_t seed,
                                         const std::function<bool(double)>& progress)
{
    Result r;
    if (!(sampleRate > 0) || !std::isfinite(sampleRate)) sampleRate = 48000;
    r.sampleRate = sampleRate;
    PatchSnapshot s = snap;
    int nBars = bars;
    if (bars < 0)
    {
        s.song.enabled = true; // songOverride
        nBars = songTotalBars(s.song);
    }
    if (nBars <= 0) return r;
    const double bpm = std::isfinite(s.bpm) && s.bpm > 0 ? std::clamp(s.bpm, 1.0, 1000.0) : 128.0;

    constexpr int kBlock = 512;
    Engine e;
    e.prepare(sampleRate, kBlock);
    e.seed(seed);
    e.setSnapshot(s);
    e.play();

    float l[kBlock], rr[kBlock];
    float* out[2] = { l, rr };
    NoteOut noteBuf[512];
    NoteBlock notes { noteBuf, 512, 0 };

    // first block starts the transport; read its start time, then capture [start, start + length)
    e.process(out, 2, kBlock, notes);
    const double start = e.transport().startTime;
    const auto startFrame = (int64_t) std::llround(start * sampleRate);
    const auto length = (size_t) std::llround(nBars * 16 * stepDur(bpm) * sampleRate);
    r.left.reserve(length);
    r.right.reserve(length);
    int64_t pos = 0; // frame index of out[0][0]
    for (;;)
    {
        for (int i = 0; i < kBlock && r.left.size() < length; ++i)
            if (pos + i >= startFrame)
            {
                r.left.push_back(l[i]);
                r.right.push_back(rr[i]);
            }
        if (r.left.size() >= length) break;
        if (progress && (pos / kBlock) % 64 == 0 && ! progress((double) r.left.size() / (double) length)) break;
        pos += kBlock;
        e.process(out, 2, kBlock, notes);
        e.collectGarbage();
    }
    return r;
}
} // namespace phase
