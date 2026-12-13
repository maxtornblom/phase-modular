// phase_hosting_test: scan + load PhaseTestSynth, render offline, check sound/silence, RT allocation, unload.
#include "PluginHost.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <thread>

// ---- allocation counter (global operator new replacement; counts only while armed on this thread) ----
static thread_local bool tArmed = false;
static std::atomic<int> gAllocs { 0 };
static void* countedAlloc (std::size_t n)
{
    if (tArmed)
        gAllocs.fetch_add (1, std::memory_order_relaxed);
    if (void* p = std::malloc (n ? n : 1))
        return p;
    throw std::bad_alloc();
}
void* operator new (std::size_t n) { return countedAlloc (n); }
void* operator new[] (std::size_t n) { return countedAlloc (n); }
void* operator new (std::size_t n, const std::nothrow_t&) noexcept { try { return countedAlloc (n); } catch (...) { return nullptr; } }
void* operator new[] (std::size_t n, const std::nothrow_t&) noexcept { try { return countedAlloc (n); } catch (...) { return nullptr; } }
void operator delete (void* p) noexcept { std::free (p); }
void operator delete[] (void* p) noexcept { std::free (p); }
void operator delete (void* p, std::size_t) noexcept { std::free (p); }
void operator delete[] (void* p, std::size_t) noexcept { std::free (p); }

using phase::hosting::HostNote;
using phase::hosting::PluginHost;

static int failures = 0;
#define CHECK(cond, ...)                                                                                     \
    do {                                                                                                     \
        if (! (cond)) { ++failures; std::printf ("FAIL %s:%d: ", __FILE__, __LINE__); std::printf (__VA_ARGS__); std::printf ("\n"); } \
        else { std::printf ("ok   "); std::printf (__VA_ARGS__); std::printf ("\n"); }                         \
    } while (0)

int main()
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    constexpr double sr = 48000.0;
    constexpr int block = 480;
    const juce::String path (PHASE_TEST_PLUGIN_PATH);

    PluginHost host;
    host.prepare (sr, block);

    const auto found = host.scan ({ path });
    juce::String id;
    for (const auto& d : found)
        if (d.name == "PhaseTestSynth")
            id = d.createIdentifierString();
    CHECK (id.isNotEmpty(), "scan finds PhaseTestSynth at %s (%d found)", path.toRawUTF8(), found.size());
    if (id.isEmpty())
        return 1;

    juce::String err;
    CHECK (host.load (id, err), "load (%s)", err.toRawUTF8());

    // 2 s offline: two notes at 0.1 s / 0.2 s, 0.4 s long; ADSR release 0.25 s -> silent well before 1.2 s.
    const int totalBlocks = (int) (2.0 * sr) / block;
    juce::AudioBuffer<float> buf (2, block);
    double sumOn = 0, peakTail = 0;
    int nOn = 0, allocsInProcess = 0;
    for (int b = 0; b < totalBlocks; ++b)
    {
        const int64_t t0 = (int64_t) b * block;
        HostNote notes[2];
        int n = 0;
        for (auto [at, midi] : { std::pair<int64_t, int> { (int64_t) (0.1 * sr), 60 }, { (int64_t) (0.2 * sr), 67 } })
            if (at >= t0 && at < t0 + block)
                notes[n++] = { (int) (at - t0), midi, 0.9f, 0.4f };
        buf.clear();
        const bool arm = b > 4; // first blocks may lazily initialise plugin internals
        tArmed = arm;
        const int before = gAllocs.load();
        host.process (buf, notes, n);
        allocsInProcess += gAllocs.load() - before;
        tArmed = false;

        const double t = (double) t0 / sr;
        if (t >= 0.15 && t < 0.55)
        {
            sumOn += buf.getRMSLevel (0, 0, block);
            ++nOn;
        }
        if (t >= 1.2)
            peakTail = std::max (peakTail, (double) buf.getMagnitude (0, block));
    }
    const double rmsOn = nOn > 0 ? sumOn / nOn : 0;
    CHECK (rmsOn > 0.01, "non-silent while notes held (mean block RMS %.4f)", rmsOn);
    CHECK (peakTail < 1e-4, "silent after note-offs + release (peak %.2e)", peakTail);
    CHECK (allocsInProcess == 0, "no heap allocation inside process() (%d)", allocsInProcess);

    // Unload while an "audio thread" keeps calling process(): exercises the epoch ack.
    std::atomic<bool> stop { false };
    std::atomic<int> calls { 0 };
    std::thread audio ([&] {
        juce::AudioBuffer<float> b2 (2, block);
        HostNote note { 0, 72, 0.8f, 0.05f };
        while (! stop.load())
        {
            b2.clear();
            host.process (b2, &note, 1);
            calls.fetch_add (1);
        }
    });
    for (int i = 0; i < 3; ++i)
    {
        juce::Thread::sleep (30);
        host.unload();
        juce::Thread::sleep (10);
        CHECK (host.load (id, err), "reload %d under concurrent process (%s)", i, err.toRawUTF8());
    }
    juce::Thread::sleep (30);
    host.unload();
    stop.store (true);
    audio.join();
    CHECK (calls.load() > 0, "concurrent process calls ran (%d)", calls.load());

    buf.clear();
    HostNote late { 0, 60, 1.0f, 0.1f };
    host.process (buf, &late, 1);
    CHECK (buf.getMagnitude (0, block) == 0.0f, "silent after unload");

    std::printf ("%s (%d failures)\n", failures == 0 ? "PASS" : "FAIL", failures);
    return failures == 0 ? 0 : 1;
}
