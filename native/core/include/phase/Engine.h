// Native engine API (day-0 contract). Plain C++20, no JUCE. process() is real-time safe.
#pragma once

#include "PatchSnapshot.h"

#include <cstdint>
#include <string>
#include <utility>
#include <functional>
#include <vector>

namespace phase
{
struct NoteOut
{
    uint32_t sourceHandle;
    int32_t sampleOffset;
    uint8_t midi;
    float velocity;
    float durationSec;
};

// Caller-owned, preallocated.
struct NoteBlock
{
    NoteOut* data = nullptr;
    int capacity = 0;
    int count = 0;
};

struct ActivityOut
{
    uint32_t moduleHandle;
    double time;
    float value;
};

struct TransportView
{
    bool playing = false;
    int64_t step = 0;
    int64_t bar = 0;
    int64_t songBar = -1; // -1 = song mode inactive
    double startTime = 0;
    double nextBarTime = 0;
    double now = 0; // engine seconds
};

struct MeterView
{
    float masterRms = 0;  // max(rmsL, rmsR): the mono meter for a mono patch
    float masterPeak = 0; // max(peakL, peakR)
    float rmsL = 0, rmsR = 0, peakL = 0, peakR = 0; // per channel, pre-monitor (same 2048-frame window)
};

class Engine
{
public:
    Engine();
    ~Engine();

    void prepare(double sampleRate, int maxBlock);                 // non-RT
    void setSnapshot(const PatchSnapshot&);                        // message thread; compiles + publishes atomically
    void play(bool resume = false);                                // message thread → SPSC control queue; resume = continue from where stop() left off
    void stop();
    void setOutputLevel(float);
    void process(float* const* out, int numCh, int numFrames, NoteBlock& notes) noexcept; // audio thread

    // message thread: calls fn(const ActivityOut&) for every queued activity event
    template <class F>
    void drainActivity(F&& fn)
    {
        ActivityOut a;
        while (popActivity(a))
            fn(a);
    }
    uint32_t handleOf(const std::string& id) const;                // message thread; 0 = unknown id
    bool handleToId(uint32_t handle, std::string& id) const;      // message thread
    // message thread: fills `out` with (module id, meter) for every module with a UI meter (compressor: reduction dB)
    void moduleMeters(std::vector<std::pair<std::string, float>>& out) const;
    /** Message thread: the highest left / right level of every mixer strip since the last call, fn(id, l, r). */
    template <class F>
    void takeStripPeaks(F&& fn)
    {
        stripPeaks(stripPeakList);
        for (const StripPeak& p : stripPeakList) fn(*p.id, p.l, p.r);
    }
    /** Message thread: the newest `want` columns (lowest and highest sample, oldest first) of what this module sounds like, and how many
     *  there have been in all. 0 = the module's display does not show its sound. */
    uint64_t moduleScope(const std::string& id, size_t want, std::vector<std::pair<float, float>>& out) const;
    TransportView transport() const;                               // any thread (atomics)
    MeterView meters() const;
    /** Tests only (process-wide): skip the master chain so module tests see the raw mix (no latency / limiting). */
    static void setMasterBypassForTests(bool bypass);
    /** Gain on the mix before the master chain (default 0.5 = -6 dB headroom); a negative value restores the default. */
    static void setMasterHeadroomForTests(float gain);
    /** Audio thread, valid after process(): the pre-monitor master mix of that call folded to mono, 0.5 * (L + R)
     *  (>= prepare()'s maxBlock frames). */
    const float* preMonitor() const noexcept;
    float masterReduction() const; // any thread: glue + limiter gain reduction (dB, <= 0)
    uint64_t droppedActivity() const;
    int activeVoices() const; // any thread: sounding drum/bass/lead/pad voices (as of the last process())
    void collectGarbage();                                         // message thread, frees retired graphs
    /** Message thread, tests / perf: knob automation built by the last setSnapshot (whole scene set): distinct frames
     *  compiled, step slots mapped, and modules of scene graphs that reuse the root's frames. */
    struct AutomationStats
    {
        size_t frames = 0, slotCount = 0, sharedTracks = 0; // (not `slots`: a Qt macro)
    };
    AutomationStats automationStats() const;
    void keepAutomationFramesForTests(bool on); // off: every setSnapshot compiles all frames again
    void seed(uint64_t);                                           // determinism for tests

private:
    struct StripPeak { const std::string* id; float l, r; };
    std::vector<StripPeak> stripPeakList;
    void stripPeaks(std::vector<StripPeak>& out);
    bool popActivity(ActivityOut&);
    struct Impl;
    Impl* impl;
};

// Offline (non-real-time) render of a snapshot, for exports and tests. Returns interleaved-free L/R buffers.
struct OfflineRenderer
{
    struct Result
    {
        double sampleRate = 48000;
        std::vector<float> left, right;
    };
    // bars < 0 = render the whole song arrangement once
    // `progress` (optional, called on the rendering thread about every 0.7 s of audio) gets 0..1 and returns false
    // to cancel: render() then returns the partial result.
    static Result render(const PatchSnapshot&, int bars, double sampleRate, uint64_t seed,
                         const std::function<bool(double)>& progress = {});
};
} // namespace phase
