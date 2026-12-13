// Host-side services exposed over the bridge: file dialogs, audio settings, offline export.
// Message thread only; completions are always delivered on the message thread.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <phase/PatchSnapshot.h>

#include "ProtocolCodec.h"

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <thread>

namespace phase
{
class EngineHost;

class HostServices
{
public:
    /** ok=false -> error is set; ok=true -> result (may be a void var meaning null). */
    using Done = std::function<void (bool ok, const juce::var& result, const juce::String& error)>;
    using Progress = std::function<void (double fraction)>;

    explicit HostServices (EngineHost&);
    ~HostServices();

    void saveFile (const juce::String& name, const std::vector<codec::FileFilter>& filters,
                   std::optional<juce::String> text, std::optional<juce::String> fromPath, Done);
    void openFile (const std::vector<codec::FileFilter>& filters, Done);
    void openAudioSettings();

    void startExport (const juce::String& exportId, const codec::ExportSpec&, PatchSnapshot,
                      double sampleRate, Progress, Done);
    bool cancelExport (const juce::String& exportId);

    /** 16-bit PCM stereo, 44-byte header, byte-identical layout to src/engine/wav.ts encodeWav. */
    static bool writeWav16 (const juce::File&, const std::vector<float>& left, const std::vector<float>& right,
                            double sampleRate, juce::String& error);

private:
    struct ExportJob
    {
        std::atomic<bool> cancelled { false };
        std::thread thread;
    };

    static juce::String toPatterns (const std::vector<codec::FileFilter>&);
    void finishJob (const juce::String& exportId);

    EngineHost& engineHost;
    std::unique_ptr<juce::FileChooser> chooser;
    std::map<juce::String, std::shared_ptr<ExportJob>> jobs;
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);

    JUCE_DECLARE_NON_COPYABLE (HostServices)
};
} // namespace phase
