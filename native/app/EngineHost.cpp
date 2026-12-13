#include "EngineHost.h"

#include <algorithm>
#include <cmath>

namespace phase
{
namespace
{
constexpr int kMaxNotesPerBlock = 1024;
}

EngineHost::EngineHost (Engine& e, hosting::PluginHost& p) : engine (e), plugins (p) {}

EngineHost::~EngineHost() { closeDevice(); }

juce::String EngineHost::openDefaultDevice()
{
    // 0 inputs, 2 outputs. JUCE picks the first available type (ALSA, then JACK on Linux).
    deviceError = devices.initialiseWithDefaultDevices (0, 2);
    if (deviceError.isEmpty() && devices.getCurrentAudioDevice() == nullptr)
        deviceError = "no audio output device available";
    devices.addAudioCallback (this);
    return deviceError;
}

void EngineHost::closeDevice()
{
    devices.removeAudioCallback (this);
    devices.closeAudioDevice();
}

int EngineHost::xruns() const
{
    if (auto* d = const_cast<juce::AudioDeviceManager&> (devices).getCurrentAudioDevice())
        return std::max (0, d->getXRunCount());
    return 0;
}

void EngineHost::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    const double sr = device->getCurrentSampleRate();
    const int block = device->getCurrentBufferSizeSamples();

    engine.prepare (sr, block);
    plugins.prepare (sr, block);

    noteStorage.assign ((size_t) kMaxNotesPerBlock, NoteOut {});
    hostNotes.assign ((size_t) kMaxNotesPerBlock, hosting::HostNote {});
    pluginScratch.setSize (2, block, false, true, false);
    engineScratch.setSize (2, block, false, true, false);

    currentRate.store (sr);
    latency.store (1000.0 * (device->getOutputLatencyInSamples() + block) / std::max (1.0, sr));
    loadAvg = 0;
    running.store (true);
}

void EngineHost::audioDeviceStopped() { running.store (false); }

void EngineHost::audioDeviceError (const juce::String& message)
{
    // Called from the device thread on some backends; only store, never touch the UI here.
    juce::ignoreUnused (message);
    running.store (false);
}

void EngineHost::audioDeviceIOCallbackWithContext (const float* const*, int, float* const* out, int numOut,
                                                   int numSamples, const juce::AudioIODeviceCallbackContext&)
{
    const juce::ScopedNoDenormals noDenormals;
    const auto t0 = juce::Time::getHighResolutionTicks();

    // Buffer size may exceed the size announced in aboutToStart on some backends; never reallocate here.
    const int n = std::min (numSamples, engineScratch.getNumSamples());
    float* chans[2] = { engineScratch.getWritePointer (0), engineScratch.getWritePointer (1) };

    NoteBlock notes { noteStorage.data(), (int) noteStorage.size(), 0 };
    engine.process (chans, 2, n, notes);

    // Notes from the routed module -> plugin (monitor gain applied to the plugin's contribution too).
    const auto routed = routedHandle.load (std::memory_order_relaxed);
    int numHostNotes = 0;
    if (routed != 0)
        for (int i = 0; i < notes.count && numHostNotes < (int) hostNotes.size(); ++i)
        {
            const auto& no = notes.data[i];
            if (no.sourceHandle == routed)
                hostNotes[(size_t) numHostNotes++] = { no.sampleOffset, (int) no.midi, no.velocity, no.durationSec };
        }

    juce::AudioBuffer<float> pluginView (pluginScratch.getArrayOfWritePointers(), 2, n);
    pluginView.clear();
    plugins.process (pluginView, hostNotes.data(), numHostNotes);

    const float g = monitorGain.load (std::memory_order_relaxed);
    float pk = 0;
    double sumSq = 0;
    auto w = scopeWrite.load (std::memory_order_relaxed);
    for (int i = 0; i < n; ++i)
    {
        const float l = chans[0][i] + g * pluginView.getSample (0, i);
        const float r = chans[1][i] + g * pluginView.getSample (1, i);
        chans[0][i] = l;
        chans[1][i] = r;
        const float m = 0.5f * (l + r);
        pk = std::max (pk, std::max (std::abs (l), std::abs (r)));
        sumSq += (double) m * m;
        scope[w & (kScopeSize - 1)].store (m, std::memory_order_relaxed);
        ++w;
    }
    scopeWrite.store (w, std::memory_order_release);

    for (int c = 0; c < numOut; ++c)
    {
        if (out[c] == nullptr)
            continue;
        if (c < 2)
        {
            std::copy (chans[c], chans[c] + n, out[c]);
            std::fill (out[c] + n, out[c] + numSamples, 0.0f);
        }
        else
            std::fill (out[c], out[c] + numSamples, 0.0f);
    }

    // Pre-monitor master meter (engine mix + plugin), 2048-sample windows like the engine's own meter.
    const float* pre = engine.preMonitor();
    for (int i = 0; i < n; ++i)
    {
        const float m = pre[i] + 0.5f * (pluginView.getSample (0, i) + pluginView.getSample (1, i));
        masterSumSq += (double) m * m;
        masterPeakAcc = std::max (masterPeakAcc, std::abs (m));
        if (++masterCount >= 2048)
        {
            preRms.store ((float) std::sqrt (masterSumSq / masterCount), std::memory_order_relaxed);
            prePeak.store (masterPeakAcc, std::memory_order_relaxed);
            masterSumSq = 0;
            masterPeakAcc = 0;
            masterCount = 0;
        }
    }

    // Meters: peak with decay, block RMS.
    const float prevPk = peak.load (std::memory_order_relaxed);
    peak.store (std::max (pk, prevPk * 0.95f), std::memory_order_relaxed);
    rms.store (n > 0 ? (float) std::sqrt (sumSq / n) : 0.0f, std::memory_order_relaxed);

    const double ms = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0) * 1000.0;
    loadAvg = loadAvg * 0.95 + ms * 0.05;
    loadMs.store (loadAvg, std::memory_order_relaxed);
}

void EngineHost::copyRecentSamples (float* dst, int n) const noexcept
{
    n = std::clamp (n, 0, kScopeSize);
    const auto end = scopeWrite.load (std::memory_order_acquire);
    const auto start = end - (uint32_t) n;
    for (int i = 0; i < n; ++i)
        dst[i] = scope[(start + (uint32_t) i) & (kScopeSize - 1)].load (std::memory_order_relaxed);
}
} // namespace phase
