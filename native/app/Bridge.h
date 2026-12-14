// JS <-> native bridge. Message thread only.
//   'phase:cmd'  JS -> C++  JSON string of CommandEnvelope  -> handleIncoming()
//   'phase:evt'  C++ -> JS  JSON string of EngineEvent       -> Sink
// Every command gets exactly one reply. Non-droppable events (ready, reply, patchAck, exportProgress, log)
// go through an outbox that is only flushed while the browser is visible and after the page said hello.
// 'frame' (rate via setTelemetry, default 30 Hz, 5 Hz when stopped+idle) and 'stats' (4 Hz) are droppable.
#pragma once

#include <juce_events/juce_events.h>
#include <phase/Engine.h>

#include "MasterAnalyser.h"
#include "ProtocolCodec.h"

#include <deque>
#include <limits>
#include <vector>
#include <functional>
#include <memory>
#include <optional>
#include <unordered_map>

namespace phase
{
namespace hosting { class PluginHost; }
class EngineHost;
class HostServices;

class Bridge final : private juce::Timer
{
public:
    struct Sink
    {
        std::function<void (const juce::String& json)> emit; // must only be called while canEmit()
        std::function<bool()> canEmit;
    };

    struct Options
    {
        bool bench = false;          // --bridge-bench: synthetic 60 fps frames
        int benchActivity = 200;     // activity tuples per bench frame
        std::function<void (const juce::var& result)> onSelftestResult; // host.selftestResult
        std::function<void (const juce::String& line)> log;              // stdout logger
    };

    Bridge (Engine&, EngineHost&, HostServices&, hosting::PluginHost&, Options);
    ~Bridge() override;

    void setSink (Sink);

    /** 'phase:cmd' listener payload. */
    void handleIncoming (const juce::var& payload);

    /** The page is navigating/reloading: drop the connection until the next hello. */
    void pageWillLoad();

    struct Counters
    {
        uint64_t commands = 0, replies = 0, frames = 0, framesDropped = 0, stats = 0, outboxPeak = 0;
        uint64_t frameBytes = 0; // total JSON bytes of frames
        double frameEncodeMs = 0; // total var->JSON time
        double frameEmitMs = 0;   // total time inside emitEventIfBrowserIsVisible (JUCE escaping + pipe write)
    };
    const Counters& counters() const noexcept { return count; }
    bool isConnected() const noexcept { return connected; }

private:
    void timerCallback() override;
    void dispatch (const codec::Envelope&);

    void reply (int64_t id, const juce::var& result = {});
    juce::var audioInfo();
    void replyError (int64_t id, const juce::String& error);
    void enqueue (const juce::var& event);     // non-droppable
    void emitDroppable (const juce::var& event, bool isFrame);
    void flushOutbox();
    void sendFrame();
    void sendBenchFrame();
    void sendStats();
    codec::EngineInfo info() const;
    codec::EngineStats stats() const;
    void refreshHandles();
    void restartTimer();

    Engine& engine;
    EngineHost& engineHost;
    HostServices& host;
    hosting::PluginHost& plugins;
    Options opts;
    Sink sink;

    bool connected = false;
    std::deque<juce::String> outbox;
    static constexpr size_t kOutboxLimit = 4096;
    uint64_t outboxDropped = 0;

    codec::TelemetryConfig telemetry;
    PatchSnapshot snapshot;               // last applied patch (exports render from a copy)
    bool hasSnapshot = false;
    int64_t patchRev = -1;
    std::unordered_map<uint32_t, juce::String> handleIds; // engine module handle -> module id
    std::unordered_map<std::string, uint32_t> idHandles;
    std::vector<std::pair<uint32_t, std::string>> allHandles; // every handle ever assigned
    uint32_t nextProbe = 1;
    double dropActivityAfter = std::numeric_limits<double>::infinity();

    MasterAnalyser analyser;
    std::vector<float> analysisBuf;
    std::vector<std::pair<std::string, float>> meterScratch; // Engine::moduleMeters() output, reused per frame
    double lastFrameMs = 0, lastStatsMs = 0;
    bool lastFrameHadActivity = false;
    uint64_t benchSeq = 0;
    Counters count;
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);

    JUCE_DECLARE_NON_COPYABLE (Bridge)
};
} // namespace phase
