#include "AudioOut.h"

#include <algorithm>
#include <cstring>

std::string AudioOut::open()
{
    const juce::String err = devices_.initialiseWithDefaultDevices(0, 2);
    if (err.isNotEmpty()) return err.toStdString();
    if (devices_.getCurrentAudioDevice() == nullptr) return "no audio output device available";
    devices_.addAudioCallback(this);
    return {};
}

void AudioOut::close()
{
    devices_.removeAudioCallback(this);
    devices_.closeAudioDevice();
    running_ = false;
}

int AudioOut::xruns() const
{
    if (auto* d = const_cast<juce::AudioDeviceManager&>(devices_).getCurrentAudioDevice()) return std::max(0, d->getXRunCount());
    return 0;
}

std::string AudioOut::deviceName() const
{
    if (auto* d = const_cast<juce::AudioDeviceManager&>(devices_).getCurrentAudioDevice()) return d->getName().toStdString();
    return {};
}

void AudioOut::audioDeviceAboutToStart(juce::AudioIODevice* d)
{
    const double sr = d->getCurrentSampleRate();
    const int block = d->getCurrentBufferSizeSamples();
    engine_.prepare(sr, block);
    left_.assign((size_t) block, 0.0f);
    right_.assign((size_t) block, 0.0f);
    notes_.assign(1024, phase::NoteOut {});
    sampleRate_ = sr;
    block_ = block;
    running_ = true;
}

void AudioOut::audioDeviceIOCallbackWithContext(const float* const*, int, float* const* out, int numOut, int n, const juce::AudioIODeviceCallbackContext&)
{
    const juce::ScopedNoDenormals noDenormals;
    n = std::min<int>(n, (int) left_.size());
    float* l[2] = { left_.data(), right_.data() };
    phase::NoteBlock nb { notes_.data(), (int) notes_.size(), 0 };
    engine_.process(l, 2, n, nb);
    auto w = ringWrite_.load(std::memory_order_relaxed);
    for (int i = 0; i < n; ++i) ring_[(w++) & (kRing - 1)].store(0.5f * (left_[(size_t) i] + right_[(size_t) i]), std::memory_order_relaxed);
    ringWrite_.store(w, std::memory_order_release);
    metronome.process(engine_.transport(), left_.data(), right_.data(), n, sampleRate_.load(std::memory_order_relaxed)); // after the display's copy: a click is not part of the sound
    // channel 0 = L, 1 = R, any further channels silent; a mono device gets the fold 0.5 * (L + R)
    for (int ch = 0; ch < numOut; ++ch)
    {
        if (out[ch] == nullptr) continue;
        if (numOut == 1)
            for (int i = 0; i < n; ++i) out[ch][i] = 0.5f * (left_[(size_t) i] + right_[(size_t) i]);
        else if (ch < 2)
            std::memcpy(out[ch], ch == 0 ? left_.data() : right_.data(), sizeof(float) * (size_t) n);
        else
            std::memset(out[ch], 0, sizeof(float) * (size_t) n);
    }
}

void AudioOut::copyRecent(float* dst, int n) const noexcept
{
    n = std::clamp(n, 0, kRing);
    const auto end = ringWrite_.load(std::memory_order_acquire);
    const auto start = end - (uint32_t) n;
    for (int i = 0; i < n; ++i) dst[i] = ring_[(start + (uint32_t) i) & (kRing - 1)].load(std::memory_order_relaxed);
}
