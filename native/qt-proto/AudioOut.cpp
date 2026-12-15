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
    for (int ch = 0; ch < numOut; ++ch)
    {
        if (out[ch] == nullptr) continue;
        std::memcpy(out[ch], ch == 0 ? left_.data() : right_.data(), sizeof(float) * (size_t) n);
    }
}
