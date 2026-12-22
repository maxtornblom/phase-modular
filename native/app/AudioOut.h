// Audio output for the prototype: JUCE's audio device layer only (no JUCE windows), calling the engine from the
// device thread. Question this answers: does JUCE audio run next to Qt's event loop?
#pragma once

#include "Metronome.h"

#include <phase/Engine.h>

#include <juce_audio_devices/juce_audio_devices.h>

#include <array>
#include <atomic>
#include <string>
#include <vector>

class AudioOut final : private juce::AudioIODeviceCallback
{
public:
    explicit AudioOut(phase::Engine& e) : engine_(e) {}
    ~AudioOut() override { close(); }

    /** Opens the default output (0 in, 2 out). Returns an error text, empty on success. */
    std::string open();
    void close();
    bool running() const { return running_.load(); }
    double sampleRate() const { return sampleRate_.load(); }
    int blockSize() const { return block_.load(); }
    int xruns() const;
    std::string deviceName() const;
    juce::AudioDeviceManager& manager() { return devices_; }
    /** The newest n mono samples of what the device plays (oldest first), for the level display. Any thread. */
    void copyRecent(float* dst, int n) const noexcept;
    Metronome metronome; // (set from the message thread)

private:
    void audioDeviceAboutToStart(juce::AudioIODevice*) override;
    void audioDeviceStopped() override { running_ = false; }
    void audioDeviceIOCallbackWithContext(const float* const*, int, float* const* out, int numOut, int n, const juce::AudioIODeviceCallbackContext&) override;

    phase::Engine& engine_;
    juce::AudioDeviceManager devices_;
    std::vector<float> left_, right_;
    std::vector<phase::NoteOut> notes_;
    std::atomic<bool> running_ { false };
    std::atomic<double> sampleRate_ { 48000 };
    std::atomic<int> block_ { 0 };
    static constexpr int kRing = 8192;
    std::array<std::atomic<float>, kRing> ring_ {};
    std::atomic<uint32_t> ringWrite_ { 0 };
};
