#include "Bridge.h"

#include "EngineHost.h"
#include "HostServices.h"
#include "Protocol.h"
#include "hosting/PluginHost.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace phase
{
namespace cmd = protocol::cmd;
using juce::var;

namespace
{
constexpr double kStatsIntervalMs = 250.0;   // 4 Hz
constexpr double kIdleFrameIntervalMs = 200.0; // 5 Hz when stopped and idle
constexpr double kFixedHorizonMs = 20.0;     // native schedules inside the callback; fixed lead (package C)

double nowMs() { return juce::Time::getMillisecondCounterHiRes(); }

var encodePlugin (const juce::PluginDescription& d)
{
    auto o = new juce::DynamicObject();
    o->setProperty ("id", d.createIdentifierString());
    o->setProperty ("name", d.name);
    o->setProperty ("vendor", d.manufacturerName);
    o->setProperty ("format", "VST3");
    o->setProperty ("isInstrument", d.isInstrument);
    o->setProperty ("path", d.fileOrIdentifier);
    return var (o);
}

var encodePlugins (const juce::Array<juce::PluginDescription>& list)
{
    juce::Array<var> a;
    for (const auto& d : list)
        a.add (encodePlugin (d));
    return a;
}

std::optional<juce::String> optString (const var& o, const char* name)
{
    const auto v = o.getProperty (name, var());
    if (v.isString())
        return v.toString();
    return std::nullopt;
}
} // namespace

Bridge::Bridge (Engine& e, EngineHost& eh, HostServices& hs, hosting::PluginHost& ph, Options o)
    : engine (e), engineHost (eh), host (hs), plugins (ph), opts (std::move (o)),
      analysisBuf ((size_t) MasterAnalyser::kFftSize, 0.0f)
{
    if (opts.bench)
        telemetry.rateHz = 60;
    restartTimer();
}

Bridge::~Bridge()
{
    stopTimer();
    *alive = false;
}

void Bridge::setSink (Sink s) { sink = std::move (s); }

void Bridge::restartTimer()
{
    startTimerHz (std::max (4, (int) std::lround (telemetry.rateHz)));
}

void Bridge::pageWillLoad()
{
    connected = false;
    outbox.clear();
}

//==============================================================================
void Bridge::handleIncoming (const var& payload)
{
    ++count.commands;
    codec::Envelope env;
    juce::String error;
    if (! codec::parseEnvelope (payload, env, error))
    {
        // A page is clearly listening; tell it why nothing came back.
        connected = true;
        if (env.id >= 0)
            replyError (env.id, error);
        else
            enqueue (codec::makeLog ("warn", "bridge: dropped command: " + error));
        if (opts.log)
            opts.log ("bridge: bad envelope: " + error);
        return;
    }
    connected = true;
    dispatch (env);
}

juce::var Bridge::audioInfo()
{
    auto& dm = engineHost.deviceManager();
    auto* o = new juce::DynamicObject();
    juce::Array<juce::var> types;
    for (auto* t : dm.getAvailableDeviceTypes())
    {
        t->scanForDevices();
        juce::Array<juce::var> names;
        for (const auto& n : t->getDeviceNames (false))
            names.add (n);
        auto* e = new juce::DynamicObject();
        e->setProperty ("driver", t->getTypeName());
        e->setProperty ("devices", names);
        types.add (juce::var (e));
    }
    o->setProperty ("types", types);
    o->setProperty ("driver", dm.getCurrentAudioDeviceType());
    if (auto* d = dm.getCurrentAudioDevice())
    {
        juce::Array<juce::var> rates, sizes;
        for (double r : d->getAvailableSampleRates())
            rates.add (r);
        for (int b : d->getAvailableBufferSizes())
            sizes.add (b);
        o->setProperty ("device", d->getName());
        o->setProperty ("sampleRate", d->getCurrentSampleRate());
        o->setProperty ("bufferSize", d->getCurrentBufferSizeSamples());
        o->setProperty ("sampleRates", rates);
        o->setProperty ("bufferSizes", sizes);
        o->setProperty ("latencyMs", 1000.0 * (d->getOutputLatencyInSamples() + d->getCurrentBufferSizeSamples()) / juce::jmax (1.0, d->getCurrentSampleRate()));
    }
    return juce::var (o);
}

void Bridge::dispatch (const codec::Envelope& env)
{
    const auto& c = env.cmd;
    const auto& t = env.type;
    const auto id = env.id;

    if (t == cmd::hello)
    {
        const int proto = (int) c.getProperty ("protocol", 0);
        if (proto != protocol::kProtocolVersion)
            return replyError (id, "protocol mismatch: native speaks " + juce::String (protocol::kProtocolVersion)
                                       + ", client sent " + juce::String (proto));
        if (opts.log)
            opts.log ("bridge: hello from '" + c.getProperty ("client", "?").toString() + "'");
        const auto i = info();
        enqueue (codec::makeReady (i));
        return reply (id, codec::encodeInfo (i));
    }

    if (t == cmd::setPatch)
    {
        PatchSnapshot snap;
        std::vector<std::string> unsupported;
        juce::String error;
        if (! codec::decodePatch (c.getProperty ("patch", var()), snap, unsupported, error))
            return replyError (id, error);
        const auto rev = (int64_t) (juce::int64) c.getProperty ("rev", 0);
        engine.setSnapshot (snap);
        engine.collectGarbage();
        snapshot = std::move (snap);
        hasSnapshot = true;
        patchRev = rev;
        refreshHandles();
        reply (id);
        return enqueue (codec::makePatchAck (rev, unsupported));
    }

    if (t == cmd::play)
    {
        engine.drainActivity ([] (const ActivityOut&) {}); // stale events scheduled before the last stop
        dropActivityAfter = std::numeric_limits<double>::infinity();
        engine.play ((bool) c.getProperty ("resume", false));
        return reply (id);
    }
    if (t == cmd::stop)
    {
        engine.stop();
        // stop() doesn't flush the activity ring (events up to ~70 ms ahead): drop anything after "now".
        dropActivityAfter = engine.transport().now;
        return reply (id);
    }
    if (t == cmd::setOutputLevel)
    {
        const auto v = (float) std::clamp (codec::finite ((double) c.getProperty ("value", 1.0), 1.0), 0.0, 1.0);
        engine.setOutputLevel (v);
        engineHost.setMonitorGain (v * v); // plugin contribution; the engine applies monitor level² itself
        return reply (id);
    }
    if (t == cmd::setLookahead)
        return reply (id); // accepted and ignored (scheduling happens inside the audio callback)
    if (t == cmd::setTelemetry)
    {
        codec::decodeTelemetry (c.getProperty ("config", var()), telemetry);
        restartTimer();
        return reply (id);
    }
    if (t == cmd::getStats)
        return reply (id, codec::encodeStats (stats()));

    if (t == cmd::exportStart)
    {
        const auto exportId = c.getProperty ("exportId", "").toString();
        codec::ExportSpec spec;
        juce::String error;
        if (exportId.isEmpty())
            return replyError (id, "exportStart needs exportId");
        if (! codec::decodeExportSpec (c.getProperty ("spec", var()), spec, error))
            return replyError (id, error);
        if (! hasSnapshot)
            return replyError (id, "no patch has been set");
        const double sr = engineHost.isRunning() ? engineHost.sampleRate() : 48000.0;
        auto weak = std::weak_ptr<bool> (alive);
        host.startExport (exportId, spec, snapshot, sr,
                          [this, weak, exportId] (double f) {
                              if (auto a = weak.lock(); a && *a)
                                  enqueue (codec::makeExportProgress (exportId, f));
                          },
                          [this, weak, id] (bool ok, const var& result, const juce::String& err) {
                              if (auto a = weak.lock(); a && *a)
                                  ok ? reply (id, result) : replyError (id, err);
                          });
        return;
    }
    if (t == cmd::exportCancel)
        return reply (id, host.cancelExport (c.getProperty ("exportId", "").toString()));

    if (t == cmd::pluginScan)
    {
        juce::StringArray paths;
        if (auto* arr = c.getProperty ("paths", var()).getArray())
            for (const auto& p : *arr)
                paths.add (p.toString());
        return reply (id, encodePlugins (plugins.scan (paths)));
    }
    if (t == cmd::pluginList)
        return reply (id, encodePlugins (plugins.list()));
    if (t == cmd::pluginLoad)
    {
        const auto pluginId = c.getProperty ("pluginId", "").toString();
        juce::String error;
        if (! plugins.load (pluginId, error))
            return replyError (id, error.isNotEmpty() ? error : juce::String ("plugin load failed"));
        for (const auto& d : plugins.list())
            if (d.createIdentifierString() == pluginId)
                return reply (id, encodePlugin (d));
        return reply (id);
    }
    if (t == cmd::pluginUnload)
    {
        engineHost.setRoutedHandle (0);
        plugins.unload();
        return reply (id);
    }
    if (t == cmd::pluginOpenEditor)
    {
        plugins.openEditor();
        return reply (id);
    }
    if (t == cmd::pluginRoute)
    {
        const auto src = c.getProperty ("sourceModuleId", var());
        if (src.isVoid() || src.isUndefined() || ! src.isString())
        {
            engineHost.setRoutedHandle (0);
            return reply (id);
        }
        const auto handle = engine.handleOf (src.toString().toStdString());
        if (handle == 0)
            return replyError (id, "unknown module id '" + src.toString() + "'");
        engineHost.setRoutedHandle (handle);
        return reply (id);
    }

    if (t == cmd::hostReadExport)
    {
        // Only finished exports (HostServices::startExport temp files) can be read back.
        const juce::File f (c.getProperty ("path", "").toString());
        if (! juce::File::isAbsolutePath (f.getFullPathName()) || f.getParentDirectory() != juce::File::getSpecialLocation (juce::File::tempDirectory)
            || ! f.getFileName().startsWith ("phase-export-") || f.getFileExtension() != ".wav" || ! f.existsAsFile())
            return replyError (id, "host.readExport: not an export file");
        juce::MemoryBlock bytes;
        if (! f.loadFileAsData (bytes))
            return replyError (id, "host.readExport: could not read the file");
        return reply (id, juce::Base64::toBase64 (bytes.getData(), bytes.getSize()));
    }

    if (t == cmd::hostSaveFile)
    {
        auto weak = std::weak_ptr<bool> (alive);
        // Binary payloads arrive as base64: spill them to a temp file, which saveFile then moves to the chosen path.
        auto fromPath = optString (c, "fromPath");
        juce::File tempFile;
        if (const auto b64 = optString (c, "dataBase64"))
        {
            juce::MemoryOutputStream bytes;
            tempFile = juce::File::getSpecialLocation (juce::File::tempDirectory)
                           .getChildFile ("phase-save-" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt64()) + ".bin");
            if (! juce::Base64::convertFromBase64 (bytes, *b64) || ! tempFile.replaceWithData (bytes.getData(), bytes.getDataSize()))
                return replyError (id, "host.saveFile: could not decode dataBase64");
            fromPath = tempFile.getFullPathName();
        }
        host.saveFile (c.getProperty ("name", "").toString(), codec::decodeFilters (c.getProperty ("filters", var())),
                       optString (c, "text"), fromPath,
                       [this, weak, id, tempFile] (bool ok, const var& result, const juce::String& err) {
                           if (tempFile != juce::File())
                               tempFile.deleteFile(); // left behind when the dialog was cancelled or the move failed
                           if (auto a = weak.lock(); a && *a)
                               ok ? reply (id, result.isVoid() ? var() : result) : replyError (id, err);
                       });
        return;
    }
    if (t == cmd::hostOpenFile)
    {
        auto weak = std::weak_ptr<bool> (alive);
        host.openFile (codec::decodeFilters (c.getProperty ("filters", var())),
                       [this, weak, id] (bool ok, const var& result, const juce::String& err) {
                           if (auto a = weak.lock(); a && *a)
                               ok ? reply (id, result) : replyError (id, err);
                       });
        return;
    }
    if (t == cmd::audioGet)
        return reply (id, audioInfo());
    if (t == cmd::audioSet)
    {
        auto& dm = engineHost.deviceManager();
        juce::String error;
        const auto driver = c.getProperty ("driver", "").toString();
        if (driver.isNotEmpty() && driver != dm.getCurrentAudioDeviceType())
            dm.setCurrentAudioDeviceType (driver, true);
        auto setup = dm.getAudioDeviceSetup();
        const auto device = c.getProperty ("device", "").toString();
        if (device.isNotEmpty())
            setup.outputDeviceName = device;
        setup.inputDeviceName = {};
        setup.useDefaultInputChannels = false;
        setup.inputChannels.clear();
        if (const double sr = (double) c.getProperty ("sampleRate", 0.0); sr > 0)
            setup.sampleRate = sr;
        if (const int bs = (int) c.getProperty ("bufferSize", 0); bs > 0)
            setup.bufferSize = bs;
        error = dm.setAudioDeviceSetup (setup, true);
        if (hasSnapshot)
            engine.setSnapshot (snapshot); // sample-rate dependent state (reverb impulses...) is rebuilt for the new rate
        auto info = audioInfo();
        if (error.isNotEmpty())
            if (auto* o = info.getDynamicObject())
                o->setProperty ("error", error);
        return reply (id, info);
    }
    if (t == cmd::hostAudioSettings)
    {
        host.openAudioSettings();
        return reply (id);
    }
    if (t == cmd::hostSelftestResult)
    {
        if (opts.onSelftestResult)
            opts.onSelftestResult (c.getProperty ("result", var()));
        return reply (id);
    }

    replyError (id, "unknown command '" + t + "'");
}

//==============================================================================
void Bridge::reply (int64_t id, const var& result)
{
    ++count.replies;
    // A void result means "no result" except for explicit nulls (saveFile cancelled), which JSON
    // encodes as a missing field; the TS client treats a missing result as undefined/null alike.
    enqueue (codec::makeReplyOk (id, result));
}

void Bridge::replyError (int64_t id, const juce::String& error)
{
    ++count.replies;
    enqueue (codec::makeReplyError (id, error));
}

void Bridge::enqueue (const var& event)
{
    if (outbox.size() >= kOutboxLimit)
    {
        outbox.pop_front();
        ++outboxDropped;
    }
    outbox.push_back (codec::toWire (event));
    count.outboxPeak = std::max<uint64_t> (count.outboxPeak, outbox.size());
    flushOutbox();
}

void Bridge::flushOutbox()
{
    if (! connected || ! sink.emit || ! sink.canEmit || ! sink.canEmit())
        return;
    while (! outbox.empty())
    {
        sink.emit (outbox.front());
        outbox.pop_front();
    }
}

void Bridge::emitDroppable (const var& event, bool isFrame)
{
    if (! connected || ! sink.emit || ! sink.canEmit || ! sink.canEmit())
    {
        if (isFrame)
            ++count.framesDropped;
        return;
    }
    const auto t0 = nowMs();
    const auto json = codec::toWire (event);
    if (isFrame)
    {
        count.frameEncodeMs += nowMs() - t0;
        count.frameBytes += (uint64_t) json.getNumBytesAsUTF8();
        ++count.frames;
    }
    else
        ++count.stats;
    const auto t1 = nowMs();
    sink.emit (json);
    if (isFrame)
        count.frameEmitMs += nowMs() - t1;
}

//==============================================================================
void Bridge::timerCallback()
{
    flushOutbox();
    if (! connected)
        return;

    const auto now = nowMs();
    if (opts.bench)
        sendBenchFrame();
    else
    {
        const bool playing = engine.transport().playing;
        const double interval = 1000.0 / std::max (1.0, telemetry.rateHz);
        const bool idle = ! playing && ! lastFrameHadActivity;
        const double due = idle ? std::max (interval, kIdleFrameIntervalMs) : interval;
        if (now - lastFrameMs >= due * 0.9)
        {
            lastFrameMs = now;
            sendFrame();
        }
    }

    if (now - lastStatsMs >= kStatsIntervalMs)
    {
        lastStatsMs = now;
        sendStats();
    }
}

void Bridge::sendFrame()
{
    codec::Frame f;
    const auto tv = engine.transport();
    f.now = tv.now;
    f.transport = { tv.playing, tv.step, tv.bar, tv.songBar, tv.startTime, tv.nextBarTime };

    engine.drainActivity ([this, &f] (const ActivityOut& a) {
        auto it = handleIds.find (a.moduleHandle);
        if (it == handleIds.end())
        {
            std::string id;
            if (! engine.handleToId (a.moduleHandle, id))
                return;
            it = handleIds.emplace (a.moduleHandle, juce::String (id)).first;
            idHandles[id] = a.moduleHandle;
        }
        if (telemetry.activity && a.time <= dropActivityAfter)
            f.activity.push_back ({ it->second, a.time, a.value });
    });
    lastFrameHadActivity = ! f.activity.empty();

    // Per-module meters (compressor gain reduction; LFO meters are not ported yet)
    if (telemetry.meters)
    {
        engine.moduleMeters (meterScratch);
        for (const auto& [id, v] : meterScratch)
            f.meters.emplace_back (juce::String (id), (double) v);
    }

    engineHost.copyRecentSamples (analysisBuf.data(), (int) analysisBuf.size());
    analyser.analyse (analysisBuf.data(), engineHost.isRunning() ? engineHost.sampleRate() : 48000.0, f.master);
    const auto mv = engine.meters(); // pre-monitor, 2048-sample windows (package C)
    f.master.rms = engineHost.isRunning() ? engineHost.masterRms() : mv.masterRms; // host meter includes plugin audio
    f.master.peak = engineHost.isRunning() ? engineHost.masterPeak() : mv.masterPeak;
    f.master.reductionDb = (double) engine.masterReduction();
    f.droppedActivity = engine.droppedActivity();

    emitDroppable (codec::makeFrameEvent (f, telemetry), true);
}

void Bridge::sendBenchFrame()
{
    // Synthetic load (spec §3 B1.10): 200 activity tuples + scope + spectrum at 60 fps.
    codec::Frame f;
    const double t = (double) benchSeq / 60.0;
    f.now = t;
    f.transport = { true, (int64_t) benchSeq, (int64_t) (benchSeq / 16), -1, 0.0, std::ceil (t) };
    f.activity.reserve ((size_t) opts.benchActivity);
    for (int i = 0; i < opts.benchActivity; ++i)
        f.activity.push_back ({ "mod-" + juce::String (i % 24), t + i * 0.0001, (double) ((benchSeq + (uint64_t) i) % 16) });
    for (int i = 0; i < 24; ++i)
        f.meters.emplace_back ("mod-" + juce::String (i), 0.5 + 0.5 * std::sin (t + i));
    f.master.rms = 0.3;
    f.master.peak = 0.8;
    f.master.centroidHz = 1200;
    for (int i = 0; i < 128; ++i)
        f.master.scope[(size_t) i] = (int) std::lround (127 * std::sin (i * 0.2 + t * 10));
    for (int i = 0; i < 64; ++i)
        f.master.spectrum[(size_t) i] = (int) ((benchSeq * 7 + (uint64_t) i * 13) % 256);
    f.master.hasScope = f.master.hasSpectrum = true;
    f.droppedActivity = 0;
    ++benchSeq;
    emitDroppable (codec::makeFrameEvent (f, telemetry), true);
}

void Bridge::sendStats() { emitDroppable (codec::makeStatsEvent (stats()), false); }

codec::EngineInfo Bridge::info() const
{
    codec::EngineInfo i;
    i.sampleRate = engineHost.isRunning() ? engineHost.sampleRate() : 48000.0;
    i.version = PHASE_VERSION_STRING;
    i.plugins = true;
    i.offlineExport = true;
    return i;
}

codec::EngineStats Bridge::stats() const
{
    codec::EngineStats s;
    const auto tv = engine.transport();
    auto& dm = engineHost.deviceManager();
    s.state = engineHost.isRunning() ? "running" : (dm.getCurrentAudioDevice() != nullptr ? "suspended" : "no-device");
    s.playing = tv.playing;
    s.sampleRate = engineHost.sampleRate();
    s.latencyMs = engineHost.latencyMs();
    s.loadMs = engineHost.callbackLoadMs();
    s.lateSteps = 0;
    s.voices = engine.activeVoices();
    s.step = tv.step;
    s.reduction = (double) engine.masterReduction();
    s.horizonMs = kFixedHorizonMs;
    s.dspLoad = engineHost.isRunning() ? dm.getCpuUsage() : 0.0;
    s.xruns = engineHost.xruns();
    return s;
}

void Bridge::refreshHandles()
{
    // Engine handles (package C): 1 = "__song", modules from 2, sequential, never reused; handleToId is false only
    // for never-assigned handles. Probe forward from the last known handle, keep the newest handle per live id.
    std::string id;
    while (engine.handleToId (nextProbe, id))
        allHandles.emplace_back (nextProbe++, id);
    handleIds.clear();
    idHandles.clear();
    std::unordered_map<std::string, bool> live;
    for (const auto& m : snapshot.modules)
        live[m.id] = true;
    for (const auto& [h, hid] : allHandles)
        if (live.count (hid) != 0 || hid == "__song")
        {
            handleIds[h] = juce::String (hid);
            idHandles[hid] = h;
        }
}
} // namespace phase
