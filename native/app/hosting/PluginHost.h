// VST3 hosting API (day-0 contract). Work package D owns this directory.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace phase::hosting
{
struct HostNote
{
    int sampleOffset;
    int midi;
    float velocity;
    float durationSec;
};

class PluginHost
{
public:
    PluginHost();
    ~PluginHost();

    juce::Array<juce::PluginDescription> scan(const juce::StringArray& paths); // message thread
    juce::Array<juce::PluginDescription> list() const;
    bool load(const juce::String& pluginId, juce::String& error);             // message thread
    void unload();
    void openEditor();
    void closeEditor();
    void prepare(double sampleRate, int maxBlock);                             // non-RT
    void process(juce::AudioBuffer<float>& mixInto, const HostNote* notes, int numNotes) noexcept; // audio thread

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace phase::hosting
