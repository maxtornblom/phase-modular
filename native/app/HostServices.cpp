#include "HostServices.h"

#include "EngineHost.h"

#include <juce_audio_utils/juce_audio_utils.h>
#include <phase/Engine.h>

#include <algorithm>
#include <cmath>

namespace phase
{
namespace
{
/** Runs fn on the message thread if the owner is still alive. */
template <class F>
void onMessageThread (const std::shared_ptr<bool>& alive, F&& fn)
{
    juce::MessageManager::callAsync ([weak = std::weak_ptr<bool> (alive), f = std::forward<F> (fn)]() mutable {
        if (weak.lock() != nullptr)
            f();
    });
}
} // namespace

HostServices::HostServices (EngineHost& e) : engineHost (e) {}

HostServices::~HostServices()
{
    alive.reset();
    for (auto& [id, job] : jobs)
    {
        job->cancelled = true;
        if (job->thread.joinable())
            job->thread.join();
    }
}

juce::String HostServices::toPatterns (const std::vector<codec::FileFilter>& filters)
{
    juce::StringArray pats;
    for (const auto& f : filters)
        for (const auto& e : f.extensions)
            pats.addIfNotAlreadyThere (e == "*" ? juce::String ("*") : "*." + e.trimCharactersAtStart ("."));
    return pats.isEmpty() ? juce::String ("*") : pats.joinIntoString (";");
}

void HostServices::saveFile (const juce::String& name, const std::vector<codec::FileFilter>& filters,
                             std::optional<juce::String> text, std::optional<juce::String> fromPath, Done done)
{
    if (chooser != nullptr)
        return done (false, {}, "a file dialog is already open");
    if (! text && ! fromPath)
        return done (false, {}, "host.saveFile needs text or fromPath");
    if (fromPath && ! juce::File::isAbsolutePath (*fromPath))
        return done (false, {}, "fromPath must be absolute");

    const auto initial = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                             .getChildFile (juce::File::createLegalFileName (name.isNotEmpty() ? name : juce::String ("untitled")));
    chooser = std::make_unique<juce::FileChooser> ("Save", initial, toPatterns (filters), true);
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this, text, fromPath, done] (const juce::FileChooser& fc) {
                              const auto dest = fc.getResult();
                              onMessageThread (alive, [this] { chooser.reset(); });
                              if (dest == juce::File())
                                  return done (true, {}, {}); // cancelled -> null

                              if (text)
                              {
                                  if (! dest.replaceWithText (*text))
                                      return done (false, {}, "could not write " + dest.getFullPathName());
                              }
                              else
                              {
                                  const juce::File src (*fromPath);
                                  if (! src.existsAsFile())
                                      return done (false, {}, "source file missing: " + src.getFullPathName());
                                  dest.deleteFile();
                                  if (! src.moveFileTo (dest) && ! (src.copyFileTo (dest) && src.deleteFile()))
                                      return done (false, {}, "could not move export to " + dest.getFullPathName());
                              }
                              done (true, dest.getFullPathName(), {});
                          });
}

void HostServices::openFile (const std::vector<codec::FileFilter>& filters, Done done)
{
    if (chooser != nullptr)
        return done (false, {}, "a file dialog is already open");
    chooser = std::make_unique<juce::FileChooser> ("Open",
                                                   juce::File::getSpecialLocation (juce::File::userDocumentsDirectory),
                                                   toPatterns (filters), true);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this, done] (const juce::FileChooser& fc) {
                              const auto f = fc.getResult();
                              onMessageThread (alive, [this] { chooser.reset(); });
                              if (f == juce::File())
                                  return done (true, {}, {});
                              if (f.getSize() > 64 * 1024 * 1024)
                                  return done (false, {}, "file too large");
                              auto o = new juce::DynamicObject();
                              o->setProperty ("path", f.getFullPathName());
                              o->setProperty ("text", f.loadFileAsString());
                              done (true, juce::var (o), {});
                          });
}

void HostServices::openAudioSettings()
{
    auto* selector = new juce::AudioDeviceSelectorComponent (engineHost.deviceManager(), 0, 0, 0, 2, false, false, true, false);
    selector->setSize (520, 420);
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (selector);
    o.dialogTitle = "Audio Settings";
    o.dialogBackgroundColour = juce::Colour (0xff0d0e10);
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.launchAsync();
}

//==============================================================================
void HostServices::startExport (const juce::String& exportId, const codec::ExportSpec& spec, PatchSnapshot snapshot,
                                double sampleRate, Progress progress, Done done)
{
    if (jobs.count (exportId) != 0)
        return done (false, {}, "export id already in use");

    auto job = std::make_shared<ExportJob>();
    jobs[exportId] = job;
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory)
                          .getChildFile ("phase-export-" + juce::File::createLegalFileName (exportId) + "-"
                                         + juce::String::toHexString (juce::Random::getSystemRandom().nextInt()) + ".wav");
    const auto seed = (uint64_t) juce::Random::getSystemRandom().nextInt64();
    const int bars = spec.song ? -1 : spec.bars;

    progress (0.0);
    job->thread = std::thread ([this, job, exportId, snap = std::move (snapshot), bars, sampleRate, seed, file,
                                progress, done, aliveRef = alive]() {
        auto post = [aliveRef] (auto fn) { onMessageThread (aliveRef, std::move (fn)); };

        auto r = OfflineRenderer::render (snap, bars, sampleRate, seed, [&] (double f) {
            post ([progress, f] { progress (0.9 * f); }); // the WAV write is the last 10%
            return ! job->cancelled.load();
        });
        if (job->cancelled)
            return post ([this, exportId, done] { finishJob (exportId); done (false, {}, "cancelled"); });
        post ([progress] { progress (0.9); });

        juce::String error;
        const bool ok = writeWav16 (file, r.left, r.right, r.sampleRate, error);
        if (job->cancelled || ! ok)
        {
            file.deleteFile();
            return post ([this, exportId, done, error, cancelled = job->cancelled.load()] {
                finishJob (exportId);
                done (false, {}, cancelled ? juce::String ("cancelled") : error);
            });
        }

        codec::WireExportResult res;
        res.exportId = exportId;
        res.sampleRate = r.sampleRate;
        res.channels = 2;
        res.frames = (int64_t) r.left.size();
        res.path = file.getFullPathName();
        post ([this, exportId, progress, done, res] {
            finishJob (exportId);
            progress (1.0);
            done (true, codec::encodeExportResult (res), {});
        });
    });
}

bool HostServices::cancelExport (const juce::String& exportId)
{
    auto it = jobs.find (exportId);
    if (it == jobs.end())
        return false;
    it->second->cancelled = true;
    return true;
}

void HostServices::finishJob (const juce::String& exportId)
{
    auto it = jobs.find (exportId);
    if (it == jobs.end())
        return;
    auto job = it->second;
    jobs.erase (it);
    if (job->thread.joinable())
        job->thread.join(); // the thread posted this as its last action, so this returns immediately
}

bool HostServices::writeWav16 (const juce::File& file, const std::vector<float>& left, const std::vector<float>& right,
                               double sampleRate, juce::String& error)
{
    const auto frames = (uint32_t) std::min (left.size(), right.size());
    const uint32_t numCh = 2, bytesPerSample = 2;
    const uint32_t dataSize = frames * numCh * bytesPerSample;
    const auto sr = (uint32_t) std::lround (sampleRate);

    juce::MemoryOutputStream m ((size_t) dataSize + 44);
    m.write ("RIFF", 4);
    m.writeInt ((int) (36 + dataSize));
    m.write ("WAVE", 4);
    m.write ("fmt ", 4);
    m.writeInt (16);
    m.writeShort (1); // PCM
    m.writeShort ((short) numCh);
    m.writeInt ((int) sr);
    m.writeInt ((int) (sr * numCh * bytesPerSample));
    m.writeShort ((short) (numCh * bytesPerSample));
    m.writeShort (16);
    m.write ("data", 4);
    m.writeInt ((int) dataSize);
    auto toI16 = [] (float x) -> short {
        const float s = std::isfinite (x) ? std::clamp (x, -1.0f, 1.0f) : 0.0f;
        // Same as wav.ts: s < 0 ? s * 0x8000 : s * 0x7fff, truncated toward zero by DataView.setInt16.
        return (short) (s < 0 ? (int) (s * 32768.0f) : (int) (s * 32767.0f));
    };
    for (uint32_t i = 0; i < frames; ++i)
    {
        m.writeShort (toI16 (left[i]));
        m.writeShort (toI16 (right[i]));
    }

    if (! file.replaceWithData (m.getData(), m.getDataSize()))
    {
        error = "could not write " + file.getFullPathName();
        return false;
    }
    return true;
}
} // namespace phase
