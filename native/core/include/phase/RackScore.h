// How a rendered rack measures up as a mix: Random auditions a few racks offline and keeps the best (native/app).
#pragma once

namespace phase
{
struct RackFeatures
{
    double level = -120;  // RMS of the mid, dBFS
    double crest = 0;     // peak over RMS, dB
    double width = -120;  // side over mid, dB (0 = as much side as mid)
    double band[5] {};    // share of the energy, dB: below 100 Hz, 100-300, 300-1k, 1k-4k, above 4k
    double hits = 0;      // onsets per second
    double dip = 0;       // the quietest second against the average, dB
    double move = 0;      // how much the brightness (above 1 kHz against 100 Hz to 1 kHz) changes from second to second, dB
};

RackFeatures rackFeatures(const float* left, const float* right, int frames, double sampleRate);
/** 0 = right in the range of the reference tracks; grows with every feature that falls outside it. */
double rackPenalty(const RackFeatures&);
/** Integrated loudness in LUFS (ITU-R BS.1770: K-weighted, gated), -120 when silent. */
double loudness(const float* left, const float* right, int frames, double sampleRate);
} // namespace phase
