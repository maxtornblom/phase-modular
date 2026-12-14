#include "ProtocolCodec.h"

#include "Protocol.h"

#include <algorithm>
#include <cmath>

namespace phase::codec
{
namespace
{
using juce::var;

constexpr const char* kTypeNames[] = {
    "output", "clock", "drums", "bass", "lead", "pad", "sequencer", "lfo",
    "reverb", "delay", "distortion", "lowpass", "highpass", "compressor", "bitcrusher", "chorus", "flanger",
};
static_assert (std::size (kTypeNames) == (size_t) ModuleType::unknown);

constexpr const char* kDrumLaneNames[kDrumLanes] = { "kick", "snare", "clap", "chh", "ohh", "perc" };

bool isNumber (const var& v) { return v.isInt() || v.isInt64() || v.isDouble(); }

double num (const var& v, double fallback)
{
    if (isNumber (v))
        return finite ((double) v, fallback);
    if (v.isBool())
        return (bool) v ? 1.0 : 0.0;
    return fallback;
}

int integer (const var& v, int fallback) { return (int) std::lround (num (v, fallback)); }
bool boolean (const var& v, bool fallback) { return v.isBool() ? (bool) v : (isNumber (v) ? ! juce::exactlyEqual ((double) v, 0.0) : fallback); }
std::string str (const var& v, const char* fallback = "") { return v.isString() ? v.toString().toStdString() : std::string (fallback); }

var prop (const var& o, const char* name) { return o.getProperty (juce::Identifier (name), var()); }

juce::DynamicObject::Ptr obj() { return new juce::DynamicObject(); }

void decodeNotePattern (const var& p, NotePattern& out)
{
    out.length = std::clamp (integer (prop (p, "length"), 16), 1, kMaxSteps);
    out.steps.clear();
    if (auto* arr = prop (p, "steps").getArray())
    {
        out.steps.reserve ((size_t) std::min (arr->size(), kMaxSteps));
        for (int i = 0; i < arr->size() && i < kMaxSteps; ++i)
        {
            const auto& s = arr->getReference (i);
            Step st;
            st.w = (float) num (prop (s, "w"), 0);
            st.deg = integer (prop (s, "deg"), 0);
            st.oct = integer (prop (s, "oct"), 0);
            st.len = integer (prop (s, "len"), 1);
            st.acc = boolean (prop (s, "acc"), false);
            st.slide = boolean (prop (s, "slide"), false);
            out.steps.push_back (st);
        }
    }
}

void decodeDrumPattern (const var& p, DrumPattern& out)
{
    out.length = std::clamp (integer (prop (p, "length"), 16), 1, kMaxSteps);
    const auto lanes = prop (p, "lanes");
    for (int l = 0; l < kDrumLanes; ++l)
    {
        const auto lane = prop (lanes, kDrumLaneNames[l]);
        auto& dst = out.lanes[(size_t) l];
        dst = {};
        if (auto* w = prop (lane, "w").getArray())
            for (int i = 0; i < w->size() && i < kMaxSteps; ++i)
                dst.w[(size_t) i] = (float) num (w->getReference (i), 0);
        if (auto* v = prop (lane, "v").getArray())
            for (int i = 0; i < v->size() && i < kMaxSteps; ++i)
                dst.v[(size_t) i] = (float) num (v->getReference (i), 0);
    }
}

var intArray (const int* data, size_t n)
{
    juce::Array<var> a;
    a.ensureStorageAllocated ((int) n);
    for (size_t i = 0; i < n; ++i)
        a.add (data[i]);
    return a;
}
} // namespace

double finite (double v, double fallback) noexcept { return std::isfinite (v) ? v : fallback; }

const std::vector<ModuleType>& supportedModules()
{
    // Native core (package C): clock, drums, bass, output. Keep in sync with native/core.
    static const std::vector<ModuleType> s { ModuleType::output, ModuleType::clock, ModuleType::drums, ModuleType::bass, ModuleType::lead, ModuleType::pad, ModuleType::sequencer, ModuleType::lfo, ModuleType::lowpass, ModuleType::highpass, ModuleType::distortion, ModuleType::bitcrusher, ModuleType::delay, ModuleType::chorus, ModuleType::flanger, ModuleType::compressor, ModuleType::reverb };
    return s;
}

const char* moduleTypeName (ModuleType t)
{
    const auto i = (size_t) t;
    return i < std::size (kTypeNames) ? kTypeNames[i] : "unknown";
}

ModuleType moduleTypeFromName (const juce::String& name)
{
    for (size_t i = 0; i < std::size (kTypeNames); ++i)
        if (name == kTypeNames[i])
            return (ModuleType) i;
    return ModuleType::unknown;
}

//==============================================================================
bool parseEnvelope (const var& payload, Envelope& out, juce::String& error)
{
    var env = payload;
    if (payload.isString())
    {
        const auto r = juce::JSON::parse (payload.toString(), env);
        if (r.failed())
        {
            error = "malformed JSON: " + r.getErrorMessage();
            return false;
        }
    }
    if (! env.isObject())
    {
        error = "envelope is not an object";
        return false;
    }
    const auto id = prop (env, "id");
    out.id = isNumber (id) ? (int64_t) (juce::int64) id : -1;
    out.cmd = prop (env, "cmd");
    out.type = prop (out.cmd, "type").toString();
    if (out.id < 0)
    {
        error = "envelope has no numeric id";
        return false;
    }
    if (! out.cmd.isObject() || out.type.isEmpty())
    {
        error = "envelope has no cmd.type";
        return false;
    }
    return true;
}

bool decodePatch (const var& p, PatchSnapshot& out, std::vector<std::string>& unsupported, juce::String& error)
{
    if (! p.isObject())
    {
        error = "patch is not an object";
        return false;
    }
    const auto modules = prop (p, "modules");
    if (! modules.isArray())
    {
        error = "patch.modules is not an array";
        return false;
    }

    out = PatchSnapshot {};
    out.bpm = std::clamp (num (prop (p, "bpm"), 128), 20.0, 400.0);
    out.swing = num (prop (p, "swing"), 0);
    out.groove = num (prop (p, "groove"), 0);
    out.key = integer (prop (p, "key"), 9);
    out.scale = str (prop (p, "scale"), "minor");

    const auto harmony = prop (p, "harmony");
    out.progression.clear();
    if (auto* prog = prop (harmony, "progression").getArray())
        for (const auto& d : *prog)
            out.progression.push_back (integer (d, 0));
    if (out.progression.empty())
        out.progression.push_back (0);
    out.barsPerChord = std::max (1, integer (prop (harmony, "barsPerChord"), 2));

    const auto master = prop (p, "master");
    out.master.volume = num (prop (master, "volume"), 0.8);
    out.master.lowcut = num (prop (master, "lowcut"), 25);
    out.master.highcut = num (prop (master, "highcut"), 18000);
    out.master.drive = num (prop (master, "drive"), 0.1);
    out.master.glue = num (prop (master, "glue"), 0.4);

    const auto song = prop (p, "song");
    out.song.enabled = boolean (prop (song, "enabled"), false);
    if (auto* parts = prop (song, "parts").getArray())
        for (const auto& part : *parts)
        {
            SongPartSnapshot sp;
            sp.id = str (prop (part, "id"));
            sp.name = str (prop (part, "name"));
            sp.bars = std::clamp (integer (prop (part, "bars"), 8), 1, 128);
            if (auto* muted = prop (part, "muted").getArray())
                for (const auto& m : *muted)
                    sp.muted.push_back (str (m));
            sp.scene = std::max (0, integer (prop (part, "scene"), 0));
            if (auto* ramp = prop (part, "ramp").getArray())
                for (const auto& r : *ramp)
                    sp.ramp.push_back ({ std::max (0, integer (prop (r, "step"), 0)), std::max (0, integer (prop (r, "scene"), 0)) });
            out.song.parts.push_back (std::move (sp));
        }

    const auto& supported = supportedModules();
    const auto decodeModule = [&] (const var& m, ModuleSnapshot& ms) {
        ms.id = str (prop (m, "id"));
        if (ms.id.empty())
            return false;
        ms.type = moduleTypeFromName (prop (m, "type").toString());

        if (auto* params = prop (m, "params").getDynamicObject())
            for (const auto& nv : params->getProperties())
            {
                const auto& v = nv.value;
                if (v.isBool())
                    ms.params.emplace_back (nv.name.toString().toStdString(), ParamValue { (bool) v });
                else if (isNumber (v))
                    ms.params.emplace_back (nv.name.toString().toStdString(), ParamValue { finite ((double) v) });
                else if (v.isString())
                    ms.params.emplace_back (nv.name.toString().toStdString(), ParamValue { v.toString().toStdString() });
            }

        const auto pat = prop (m, "pattern");
        if (pat.isObject())
        {
            const auto kind = prop (pat, "kind").toString();
            if (kind == "notes")
            {
                NotePattern np;
                decodeNotePattern (pat, np);
                ms.pattern = std::move (np);
            }
            else if (kind == "drums")
            {
                DrumPattern dp;
                decodeDrumPattern (pat, dp);
                ms.pattern = std::move (dp);
            }
        }
        return true;
    };

    for (const auto& m : *modules.getArray())
    {
        ModuleSnapshot ms;
        if (! decodeModule (m, ms))
            continue;
        if (std::find (supported.begin(), supported.end(), ms.type) == supported.end())
            unsupported.push_back (ms.id);

        out.modules.push_back (std::move (ms));
    }

    if (auto* scenes = prop (p, "scenes").getArray())
        for (const auto& sc : *scenes)
        {
            SceneSnapshot ss;
            if (auto* mods = prop (sc, "modules").getArray())
                for (const auto& m : *mods)
                {
                    ModuleSnapshot ms;
                    if (decodeModule (m, ms))
                        ss.modules.push_back (std::move (ms));
                }
            out.scenes.push_back (std::move (ss));
        }

    if (auto* cables = prop (p, "cables").getArray())
        for (const auto& c : *cables)
        {
            CableSnapshot cs;
            cs.id = str (prop (c, "id"));
            cs.from = { str (prop (prop (c, "from"), "module")), str (prop (prop (c, "from"), "port")) };
            cs.to = { str (prop (prop (c, "to"), "module")), str (prop (prop (c, "to"), "port")) };
            out.cables.push_back (std::move (cs));
        }

    return true;
}

void decodeTelemetry (const var& c, TelemetryConfig& io)
{
    if (! c.isObject())
        return;
    if (isNumber (prop (c, "rateHz")))
        io.rateHz = std::clamp (num (prop (c, "rateHz"), io.rateHz), 1.0, 120.0);
    io.activity = boolean (prop (c, "activity"), io.activity);
    io.meters = boolean (prop (c, "meters"), io.meters);
    io.scope = boolean (prop (c, "scope"), io.scope);
    io.spectrum = boolean (prop (c, "spectrum"), io.spectrum);
}

bool decodeExportSpec (const var& spec, ExportSpec& out, juce::String& error)
{
    const auto kind = prop (spec, "kind").toString();
    if (kind == "song")
    {
        out.song = true;
        out.bars = -1;
        return true;
    }
    if (kind == "bars")
    {
        out.song = false;
        out.bars = integer (prop (spec, "bars"), 0);
        if (out.bars < 1 || out.bars > 1024)
        {
            error = "export bars out of range (1..1024)";
            return false;
        }
        return true;
    }
    error = "unknown export spec kind '" + kind + "'";
    return false;
}

std::vector<FileFilter> decodeFilters (const var& filters)
{
    std::vector<FileFilter> out;
    if (auto* arr = filters.getArray())
        for (const auto& f : *arr)
        {
            FileFilter ff;
            ff.name = prop (f, "name").toString();
            if (auto* ext = prop (f, "extensions").getArray())
                for (const auto& e : *ext)
                    ff.extensions.add (e.toString());
            out.push_back (std::move (ff));
        }
    return out;
}

//==============================================================================
var encodeInfo (const EngineInfo& i)
{
    auto o = obj();
    o->setProperty ("protocol", protocol::kProtocolVersion);
    o->setProperty ("kind", "native");
    o->setProperty ("version", i.version);
    o->setProperty ("sampleRate", finite (i.sampleRate, 48000));
    juce::Array<var> mods;
    for (auto t : supportedModules())
        mods.add (moduleTypeName (t));
    o->setProperty ("supportedModules", mods);
    auto caps = obj();
    caps->setProperty ("plugins", i.plugins);
    caps->setProperty ("offlineExport", i.offlineExport);
    caps->setProperty ("lookahead", false);
    o->setProperty ("capabilities", caps.get());
    return o.get();
}

var encodeStats (const EngineStats& s)
{
    auto o = obj();
    o->setProperty ("state", s.state);
    o->setProperty ("playing", s.playing);
    o->setProperty ("sampleRate", finite (s.sampleRate));
    o->setProperty ("latencyMs", finite (s.latencyMs));
    o->setProperty ("loadMs", finite (s.loadMs));
    o->setProperty ("lateSteps", s.lateSteps);
    o->setProperty ("voices", s.voices);
    o->setProperty ("step", (juce::int64) s.step);
    o->setProperty ("reduction", finite (s.reduction));
    o->setProperty ("horizonMs", finite (s.horizonMs));
    o->setProperty ("dspLoad", finite (s.dspLoad));
    o->setProperty ("xruns", s.xruns);
    return o.get();
}

var encodeFrame (const Frame& f, const TelemetryConfig& cfg)
{
    auto o = obj();
    o->setProperty ("now", finite (f.now));

    auto t = obj();
    t->setProperty ("playing", f.transport.playing);
    t->setProperty ("step", (juce::int64) f.transport.step);
    t->setProperty ("bar", (juce::int64) f.transport.bar);
    t->setProperty ("songBar", f.transport.songBar < 0 ? var() : var ((juce::int64) f.transport.songBar));
    t->setProperty ("startTime", finite (f.transport.startTime));
    t->setProperty ("nextBarTime", finite (f.transport.nextBarTime));
    o->setProperty ("transport", t.get());

    juce::Array<var> act;
    if (cfg.activity)
    {
        act.ensureStorageAllocated ((int) f.activity.size());
        for (const auto& a : f.activity)
            act.add (juce::Array<var> { var (a.id), var (finite (a.time)), var (finite (a.value)) });
    }
    o->setProperty ("activity", act);

    auto meters = obj();
    if (cfg.meters)
        for (const auto& [id, v] : f.meters)
            meters->setProperty (juce::Identifier (id), finite (v));
    o->setProperty ("meters", meters.get());

    auto m = obj();
    m->setProperty ("rms", finite (f.master.rms));
    m->setProperty ("peak", finite (f.master.peak));
    m->setProperty ("reductionDb", finite (f.master.reductionDb));
    m->setProperty ("centroidHz", finite (f.master.centroidHz));
    if (cfg.scope && f.master.hasScope)
        m->setProperty ("scope", intArray (f.master.scope.data(), f.master.scope.size()));
    if (cfg.spectrum && f.master.hasSpectrum)
        m->setProperty ("spectrum", intArray (f.master.spectrum.data(), f.master.spectrum.size()));
    o->setProperty ("master", m.get());

    o->setProperty ("droppedActivity", (juce::int64) f.droppedActivity);
    return o.get();
}

var encodeExportResult (const WireExportResult& r)
{
    auto o = obj();
    o->setProperty ("exportId", r.exportId);
    o->setProperty ("sampleRate", finite (r.sampleRate, 48000));
    o->setProperty ("channels", r.channels);
    o->setProperty ("frames", (juce::int64) r.frames);
    auto d = obj();
    d->setProperty ("kind", "file");
    d->setProperty ("path", r.path);
    o->setProperty ("data", d.get());
    return o.get();
}

namespace
{
juce::DynamicObject::Ptr event (const char* type)
{
    auto o = obj();
    o->setProperty ("type", type);
    return o;
}
} // namespace

var makeReady (const EngineInfo& i)
{
    auto e = event (protocol::evt::ready);
    e->setProperty ("info", encodeInfo (i));
    return e.get();
}

var makeReplyOk (int64_t id, const var& result)
{
    auto e = event (protocol::evt::reply);
    e->setProperty ("id", (juce::int64) id);
    e->setProperty ("ok", true);
    if (! result.isVoid() && ! result.isUndefined())
        e->setProperty ("result", result);
    return e.get();
}

var makeReplyError (int64_t id, const juce::String& error)
{
    auto e = event (protocol::evt::reply);
    e->setProperty ("id", (juce::int64) id);
    e->setProperty ("ok", false);
    e->setProperty ("error", error);
    return e.get();
}

var makeFrameEvent (const Frame& f, const TelemetryConfig& c)
{
    auto e = event (protocol::evt::frame);
    e->setProperty ("frame", encodeFrame (f, c));
    return e.get();
}

var makeStatsEvent (const EngineStats& s)
{
    auto e = event (protocol::evt::stats);
    e->setProperty ("stats", encodeStats (s));
    return e.get();
}

var makePatchAck (int64_t rev, const std::vector<std::string>& unsupported)
{
    auto ack = obj();
    ack->setProperty ("rev", (juce::int64) rev);
    juce::Array<var> u;
    for (const auto& id : unsupported)
        u.add (juce::String (id));
    ack->setProperty ("unsupported", u);
    auto e = event (protocol::evt::patchAck);
    e->setProperty ("ack", ack.get());
    return e.get();
}

var makeExportProgress (const juce::String& exportId, double fraction)
{
    auto e = event (protocol::evt::exportProgress);
    e->setProperty ("exportId", exportId);
    e->setProperty ("fraction", std::clamp (finite (fraction), 0.0, 1.0));
    return e.get();
}

var makeLog (const juce::String& level, const juce::String& message)
{
    auto e = event (protocol::evt::log);
    e->setProperty ("level", level);
    e->setProperty ("message", message);
    return e.get();
}

juce::String toWire (const var& event)
{
    return juce::JSON::toString (event, juce::JSON::FormatOptions {}.withSpacing (juce::JSON::Spacing::none).withMaxDecimalPlaces (6));
}
} // namespace phase::codec
