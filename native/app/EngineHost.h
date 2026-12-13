// Owns the audio device and runs phase::Engine (+ the plugin host) in the device callback.
#pragma once

#include <juce_audio_devices/juce_audio_devices.h>
#include <phase/Engine.h>

#include "hosting/PluginHost.h"

#include <array>
#include <atomic>
#include <vector>

namespace phase
{
class EngineHost final : private juce::AudioIODeviceCallback
{
public:
    EngineHost (Engine&, hosting::PluginHost&);
    ~EngineHost() override;

    /** Opens the default output (ALSA/JACK). Returns an error message, empty on success. */
    juce::String openDefaultDevice();
    void closeDevice();

    juce::AudioDeviceManager& deviceManager() noexcept { return devices; }

    // message thread
    void setMonitorGain (float g) noexcept { monitorGain.store (g, std::memory_order_relaxed); }
    /** Route notes from this engine module handle to the plugin (0 = none). */
    void setRoutedHandle (uint32_t h) noexcept { routedHandle.store (h, std::memory_order_relaxed); }

    // any thread
    bool isRunning() const noexcept { return running.load (std::memory_order_relaxed); }
    double sampleRate() const noexcept { return currentRate.load (std::memory_order_relaxed); }
    double latencyMs() const noexcept { return latency.load (std::memory_order_relaxed); }
    double callbackLoadMs() const noexcept { return loadMs.load (std::memory_order_relaxed); }
    float outputPeak() const noexcept { return peak.load (std::memory_order_relaxed); }
    float outputRms() const noexcept { return rms.load (std::memory_order_relaxed); }
    /** Pre-monitor master level including the hosted plugin (2048-sample windows). */
    float masterRms() const noexcept { return preRms.load (std::memory_order_relaxed); }
    float masterPeak() const noexcept { return prePeak.load (std::memory_order_relaxed); }
    int xruns() const;
    juce::String lastError() const { return deviceError; }

    /** Copies the newest `n` (<= kScopeSize) mono output samples, oldest first. Lock-free; may tear
        at the ring boundary by a few samples, which is fine for a scope/spectrum. */
    static constexpr int kScopeSize = 4096;
    void copyRecentSamples (float* dst, int n) const noexcept;

private:
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut,
                                           int numSamples, const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceStopped() override;
    void audioDeviceError (const juce::String&) override;

    Engine& engine;
    hosting::PluginHost& plugins;
    juce::AudioDeviceManager devices;
    juce::String deviceError;

    std::atomic<float> monitorGain { 1.0f };
    std::atomic<uint32_t> routedHandle { 0 };
    std::atomic<bool> running { false };
    std::atomic<double> currentRate { 0 }, latency { 0 }, loadMs { 0 };
    std::atomic<float> peak { 0 }, rms { 0 };

    // audio-thread scratch, sized in audioDeviceAboutToStart
    std::vector<NoteOut> noteStorage;
    std::vector<hosting::HostNote> hostNotes;
    juce::AudioBuffer<float> pluginScratch;
    juce::AudioBuffer<float> engineScratch;

    std::array<std::atomic<float>, kScopeSize> scope {};
    std::atomic<uint32_t> scopeWrite { 0 };
    double loadAvg = 0;
    std::atomic<float> preRms { 0 }, prePeak { 0 };
    double masterSumSq = 0;
    float masterPeakAcc = 0;
    int masterCount = 0;

    JUCE_DECLARE_NON_COPYABLE (EngineHost)
};
} // namespace phase
