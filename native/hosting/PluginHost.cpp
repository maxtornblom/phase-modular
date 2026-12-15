// VST3 hosting (work package D).
//
// Threading: scan/list/load/unload/openEditor/closeEditor run on the message thread; prepare runs on
// whatever thread starts the device (never concurrently with process); process runs on the audio thread.
// The loaded plugin lives in a Slot published through an atomic pointer. The audio thread marks itself
// busy before loading the pointer and bumps an epoch when done; unload swaps the pointer to nullptr and
// waits until the audio thread is no longer inside a callback that may have seen the old slot, then deletes.
#include "PluginHost.h"

#include <array>
#include <atomic>
#include <mutex>
#include <thread>

namespace phase::hosting
{
namespace
{
constexpr int kMaxChannels = 32;     // juce::AudioBuffer's preallocated channel space: no allocation for views
constexpr int kMidiBytes = 16384;    // preallocated MidiBuffer storage
constexpr double kDefaultRate = 48000.0;
constexpr int kDefaultBlock = 512;

struct Slot
{
    std::unique_ptr<juce::AudioPluginInstance> plugin;
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> scratch;
    int maxBlock = 0;
    int numChannels = 0;
    int numOutputs = 0;
    double sampleRate = kDefaultRate;
    int64_t samplePos = 0;
    std::array<int64_t, 128> offAt {}; // pending note-off per pitch (absolute sample), -1 = none

    void allocate (double sr, int block)
    {
        sampleRate = sr;
        maxBlock = std::max (1, block);
        numOutputs = plugin->getTotalNumOutputChannels();
        numChannels = juce::jlimit (2, kMaxChannels, std::max (plugin->getTotalNumInputChannels(), numOutputs));
        scratch.setSize (numChannels, maxBlock, false, true, false);
        midi.ensureSize ((size_t) kMidiBytes);
        offAt.fill (-1);
    }
};

class EditorWindow final : public juce::DocumentWindow
{
public:
    EditorWindow (const juce::String& name, juce::AudioProcessorEditor* editor, std::function<void()> onClose)
        : DocumentWindow (name, juce::Colours::darkgrey, DocumentWindow::closeButton), closeFn (std::move (onClose))
    {
        setUsingNativeTitleBar (true);
        setContentOwned (editor, true);
        setResizable (editor->isResizable(), false);
        centreWithSize (getWidth(), getHeight());
        setVisible (true);
        toFront (true);
    }
    void closeButtonPressed() override
    {
        // Deleting ourselves from inside our own callback is unsafe; defer to the owner.
        juce::MessageManager::callAsync ([fn = closeFn] { fn(); });
    }

private:
    std::function<void()> closeFn;
};
} // namespace

struct PluginHost::Impl
{
    juce::AudioPluginFormatManager formats;
    juce::KnownPluginList known;

    std::atomic<Slot*> active { nullptr };
    std::atomic<bool> audioBusy { false };
    std::atomic<uint64_t> audioEpoch { 0 };
    std::atomic<uint64_t> statBlocks { 0 }, statNotes { 0 };
    std::atomic<float> statPeak { 0.0f };

    std::mutex lifecycle; // guards slot creation/destruction vs prepare (never taken on the audio thread)
    double sampleRate = kDefaultRate;
    int maxBlock = kDefaultBlock;
    std::unique_ptr<Slot> owned; // the slot `active` points at (owned on the non-RT side)

    std::unique_ptr<EditorWindow> editor;
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);

    Impl() { juce::addDefaultFormatsToManager (formats); }

    void retire (std::unique_ptr<Slot> old)
    {
        if (old == nullptr)
            return;
        // `active` was already swapped. A callback that may still hold `old` is one that was busy at the swap;
        // it acknowledges by bumping the epoch when it finishes. Later callbacks only ever see the new pointer.
        const auto epochAtSwap = audioEpoch.load (std::memory_order_seq_cst);
        const auto deadline = juce::Time::getMillisecondCounter() + 2000;
        while (audioBusy.load (std::memory_order_seq_cst) && audioEpoch.load (std::memory_order_seq_cst) == epochAtSwap)
        {
            if (juce::Time::getMillisecondCounter() > deadline)
            {
                jassertfalse; // audio thread stuck inside the plugin: leak rather than free memory in use
                old.release();
                return;
            }
            std::this_thread::yield();
        }
        old->plugin->releaseResources();
        old.reset();
    }
};

PluginHost::PluginHost() : impl (std::make_unique<Impl>()) {}

PluginHost::~PluginHost()
{
    *impl->alive = false;
    closeEditor();
    unload();
}

juce::Array<juce::PluginDescription> PluginHost::scan (const juce::StringArray& paths)
{
    auto& fm = impl->formats;
    for (auto* format : fm.getFormats())
    {
        if (format->getName() != "VST3")
            continue;

        juce::FileSearchPath dirs;
        for (const auto& p : paths)
        {
            const juce::File f (p);
            if (! f.exists())
                continue;
            // A path naming a plugin bundle (.vst3 is a directory on Linux) is scanned directly.
            if (format->fileMightContainThisPluginType (f.getFullPathName()))
            {
                juce::OwnedArray<juce::PluginDescription> found;
                impl->known.scanAndAddFile (f.getFullPathName(), true, found, *format);
            }
            else if (f.isDirectory())
                dirs.addIfNotAlreadyThere (f);
        }
        for (const auto& d : { juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile (".vst3"),
                               juce::File ("/usr/lib/vst3"), juce::File ("/usr/local/lib/vst3") })
            if (d.isDirectory())
                dirs.addIfNotAlreadyThere (d);

        if (dirs.getNumPaths() > 0)
        {
            juce::PluginDirectoryScanner scanner (impl->known, *format, dirs, true, juce::File(), false);
            juce::String name;
            while (scanner.scanNextFile (true, name))
            {
            }
        }
    }
    return list();
}

juce::Array<juce::PluginDescription> PluginHost::list() const { return impl->known.getTypes(); }

bool PluginHost::load (const juce::String& pluginId, juce::String& error)
{
    JUCE_ASSERT_MESSAGE_THREAD
    std::unique_ptr<juce::PluginDescription> desc;
    for (const auto& d : impl->known.getTypes())
        if (d.createIdentifierString() == pluginId || d.fileOrIdentifier == pluginId || d.name == pluginId)
        {
            desc = std::make_unique<juce::PluginDescription> (d);
            break;
        }
    if (desc == nullptr)
    {
        error = "unknown plugin id '" + pluginId + "' (scan first)";
        return false;
    }

    closeEditor();

    std::lock_guard<std::mutex> lock (impl->lifecycle);
    auto slot = std::make_unique<Slot>();
    slot->plugin = impl->formats.createPluginInstance (*desc, impl->sampleRate, impl->maxBlock, error);
    if (slot->plugin == nullptr)
    {
        if (error.isEmpty())
            error = "createPluginInstance failed";
        return false;
    }
    // Bus layout must be settled before prepareToPlay, so enable buses first.
    slot->plugin->enableAllBuses();
    slot->plugin->setPlayHead (nullptr);
    slot->plugin->setNonRealtime (false);
    slot->plugin->prepareToPlay (impl->sampleRate, impl->maxBlock);
    slot->allocate (impl->sampleRate, impl->maxBlock);

    auto old = std::move (impl->owned);
    impl->owned = std::move (slot);
    impl->active.store (impl->owned.get(), std::memory_order_seq_cst);
    impl->retire (std::move (old));
    error.clear();
    return true;
}

PluginHost::Stats PluginHost::stats() const noexcept
{
    return { impl->statBlocks.load(), impl->statNotes.load(), impl->statPeak.load() };
}
bool PluginHost::isLoaded() const noexcept { return impl->active.load() != nullptr; }
bool PluginHost::isEditorOpen() const noexcept { return impl->editor != nullptr && impl->editor->isVisible(); }

void PluginHost::unload()
{
    closeEditor();
    std::lock_guard<std::mutex> lock (impl->lifecycle);
    impl->active.store (nullptr, std::memory_order_seq_cst);
    impl->retire (std::move (impl->owned));
}

void PluginHost::openEditor()
{
    JUCE_ASSERT_MESSAGE_THREAD
    if (impl->editor != nullptr)
    {
        impl->editor->toFront (true);
        return;
    }
    auto* slot = impl->owned.get();
    if (slot == nullptr)
        return;
    auto& p = *slot->plugin;
    juce::AudioProcessorEditor* ed = p.hasEditor() ? p.createEditorAndMakeActive() : nullptr;
    if (ed == nullptr)
        ed = new juce::GenericAudioProcessorEditor (p);
    std::weak_ptr<bool> weak = impl->alive;
    impl->editor = std::make_unique<EditorWindow> (p.getName(), ed, [this, weak] {
        if (auto a = weak.lock(); a && *a)
            closeEditor();
    });
}

void PluginHost::closeEditor()
{
    impl->editor.reset(); // deletes the editor (owned content) before the plugin goes away
}

void PluginHost::prepare (double sampleRate, int maxBlock)
{
    std::lock_guard<std::mutex> lock (impl->lifecycle);
    impl->sampleRate = sampleRate > 0 ? sampleRate : kDefaultRate;
    impl->maxBlock = maxBlock > 0 ? maxBlock : kDefaultBlock;
    if (auto* slot = impl->owned.get())
    {
        // Called while the device is stopped (no concurrent process), so the slot can be resized in place.
        slot->plugin->releaseResources();
        slot->plugin->prepareToPlay (impl->sampleRate, impl->maxBlock);
        slot->allocate (impl->sampleRate, impl->maxBlock);
    }
}

void PluginHost::process (juce::AudioBuffer<float>& mixInto, const HostNote* notes, int numNotes) noexcept
{
    auto& im = *impl;
    im.audioBusy.store (true, std::memory_order_seq_cst);
    Slot* s = im.active.load (std::memory_order_seq_cst);
    if (s != nullptr && mixInto.getNumChannels() > 0)
    {
        const int total = mixInto.getNumSamples();
        int noteIdx = 0;
        for (int start = 0; start < total; start += s->maxBlock)
        {
            const int len = std::min (s->maxBlock, total - start);
            const int64_t pos0 = s->samplePos;
            auto& midi = s->midi;
            midi.clear();

            // Note-ons in this chunk; a retrigger of a pitch still held ends the held note first.
            for (; noteIdx < numNotes && notes[noteIdx].sampleOffset < start + len; ++noteIdx)
            {
                const auto& n = notes[noteIdx];
                if (n.midi < 0 || n.midi > 127)
                    continue;
                const int off = juce::jlimit (0, len - 1, n.sampleOffset - start);
                auto& pending = s->offAt[(size_t) n.midi];
                if (pending >= 0)
                {
                    midi.addEvent (juce::MidiMessage::noteOff (1, n.midi),
                                   (int) juce::jlimit<int64_t> (0, off, pending - pos0));
                    pending = -1;
                }
                const auto vel = (juce::uint8) juce::jlimit (1, 127, juce::roundToInt (n.velocity * 127.0f));
                midi.addEvent (juce::MidiMessage::noteOn (1, n.midi, vel), off);
                im.statNotes.fetch_add (1, std::memory_order_relaxed);
                const auto durSamples = std::max<int64_t> (1, (int64_t) (n.durationSec * s->sampleRate));
                pending = pos0 + off + durSamples;
            }
            // Note-offs due in this chunk.
            for (int m = 0; m < 128; ++m)
            {
                auto& pending = s->offAt[(size_t) m];
                if (pending >= 0 && pending < pos0 + len)
                {
                    midi.addEvent (juce::MidiMessage::noteOff (1, m), (int) std::max<int64_t> (0, pending - pos0));
                    pending = -1;
                }
            }

            juce::AudioBuffer<float> view (s->scratch.getArrayOfWritePointers(), s->numChannels, len);
            view.clear();
            s->plugin->processBlock (view, midi);

            const int outs = std::max (1, std::min (s->numOutputs, s->numChannels));
            for (int ch = 0; ch < mixInto.getNumChannels(); ++ch)
                mixInto.addFrom (ch, start, view, std::min (ch, outs - 1), 0, len);
            s->samplePos += len;
            im.statPeak.store (view.getMagnitude (0, len), std::memory_order_relaxed);
        }
        im.statBlocks.fetch_add (1, std::memory_order_relaxed);
    }
    im.audioEpoch.fetch_add (1, std::memory_order_seq_cst);
    im.audioBusy.store (false, std::memory_order_seq_cst);
}
} // namespace phase::hosting
