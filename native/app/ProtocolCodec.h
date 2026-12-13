// juce::var <-> plain structs for the wire protocol (src/engine-client/protocol.ts).
// The only place in the app that touches the JSON shape of messages. Message thread only.
#pragma once

#include <juce_core/juce_core.h>
#include <phase/PatchSnapshot.h>

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace phase::codec
{
//==============================================================================
// Plain structs mirroring the TS wire types.

struct EngineInfo
{
    double sampleRate = 48000;
    juce::String version;
    bool plugins = false;
    bool offlineExport = true;
};

struct EngineStats
{
    juce::String state = "no-device"; // AudioState
    bool playing = false;
    double sampleRate = 0;
    double latencyMs = 0;
    double loadMs = 0;
    int lateSteps = 0;
    int voices = 0;
    int64_t step = 0;
    double reduction = 0;
    double horizonMs = 0;
    double dspLoad = 0; // 0..1
    int xruns = 0;
};

struct TransportState
{
    bool playing = false;
    int64_t step = 0;
    int64_t bar = 0;
    int64_t songBar = -1; // -1 -> null on the wire
    double startTime = 0;
    double nextBarTime = 0;
};

struct ActivityTuple
{
    juce::String id;
    double time = 0;
    double value = 0;
};

struct MasterTelemetry
{
    double rms = 0, peak = 0, reductionDb = 0, centroidHz = 0;
    bool hasScope = false, hasSpectrum = false;
    std::array<int, 128> scope {};    // -127..127
    std::array<int, 64> spectrum {};  // 0..255
};

struct Frame
{
    double now = 0;
    TransportState transport;
    std::vector<ActivityTuple> activity;
    std::vector<std::pair<juce::String, double>> meters;
    MasterTelemetry master;
    uint64_t droppedActivity = 0;
};

struct TelemetryConfig
{
    double rateHz = 30;
    bool activity = true, meters = true, scope = true, spectrum = true;
};

struct FileFilter
{
    juce::String name;
    juce::StringArray extensions;
};

struct ExportSpec
{
    bool song = false;
    int bars = 4;
};

struct WireExportResult
{
    juce::String exportId;
    double sampleRate = 48000;
    int channels = 2;
    int64_t frames = 0;
    juce::String path;
};

//==============================================================================
// Decoding (JS -> native)

struct Envelope
{
    int64_t id = -1;     // -1 when absent/invalid (cannot reply)
    juce::String type;   // cmd.type
    juce::var cmd;       // the whole cmd object
};

/** Parses a 'phase:cmd' payload (a JSON string, or an already-parsed object). */
bool parseEnvelope (const juce::var& payload, Envelope& out, juce::String& error);

/** EnginePatch -> PatchSnapshot. Unknown/unsupported module types are reported in `unsupported`. */
bool decodePatch (const juce::var& patch, PatchSnapshot& out, std::vector<std::string>& unsupported, juce::String& error);

void decodeTelemetry (const juce::var& partialConfig, TelemetryConfig& inOut);
bool decodeExportSpec (const juce::var& spec, ExportSpec& out, juce::String& error);
std::vector<FileFilter> decodeFilters (const juce::var& filters);

/** Module types the native engine renders (phase 1). Everything else is bypass/silent. */
const std::vector<ModuleType>& supportedModules();
const char* moduleTypeName (ModuleType);
ModuleType moduleTypeFromName (const juce::String&);

//==============================================================================
// Encoding (native -> JS). Every event is a var; toWire() makes the JSON string.

juce::var encodeInfo (const EngineInfo&);
juce::var encodeStats (const EngineStats&);
juce::var encodeFrame (const Frame&, const TelemetryConfig&);
juce::var encodeExportResult (const WireExportResult&);

juce::var makeReady (const EngineInfo&);
juce::var makeReplyOk (int64_t id, const juce::var& result = {});
juce::var makeReplyError (int64_t id, const juce::String& error);
juce::var makeFrameEvent (const Frame&, const TelemetryConfig&);
juce::var makeStatsEvent (const EngineStats&);
juce::var makePatchAck (int64_t rev, const std::vector<std::string>& unsupported);
juce::var makeExportProgress (const juce::String& exportId, double fraction);
juce::var makeLog (const juce::String& level, const juce::String& message);

/** Single-line JSON. Non-finite numbers must never reach here (encoders clamp). */
juce::String toWire (const juce::var& event);

/** Clamp helper: NaN/Inf -> fallback. */
double finite (double v, double fallback = 0.0) noexcept;
} // namespace phase::codec
