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

    // Additive (D): diagnostics, readable from any thread.
    struct Stats
    {
        uint64_t blocks = 0;        // process() calls that ran a plugin
        uint64_t notesIn = 0;       // note-ons sent to the plugin
        float lastPeak = 0.0f;      // peak of the plugin's output in the last block
    };
    Stats stats() const noexcept;
    bool isLoaded() const noexcept;
    bool isEditorOpen() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace phase::hosting
