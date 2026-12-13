// Native engine API (day-0 contract). Plain C++20, no JUCE. process() is real-time safe.
#pragma once

#include "PatchSnapshot.h"

#include <cstdint>
#include <string>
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
    float masterRms = 0;
    float masterPeak = 0;
};

class Engine
{
public:
    Engine();
    ~Engine();

    void prepare(double sampleRate, int maxBlock);                 // non-RT
    void setSnapshot(const PatchSnapshot&);                        // message thread; compiles + publishes atomically
    void play();                                                   // message thread → SPSC control queue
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
    bool handleToId(uint32_t handle, std::string& id) const;      // message thread
    float moduleMeter(uint32_t handle) const;                      // any thread (atomics)
    TransportView transport() const;                               // any thread (atomics)
    MeterView meters() const;
    uint64_t droppedActivity() const;
    void collectGarbage();                                         // message thread, frees retired graphs
    void seed(uint64_t);                                           // determinism for tests

private:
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
    static Result render(const PatchSnapshot&, int bars, double sampleRate, uint64_t seed);
};
} // namespace phase
