// Mirrors src/engine-client/protocol.ts. Keep both in the same commit.
#pragma once

namespace phase::protocol
{
constexpr int kProtocolVersion = 1;
constexpr const char* kCmdEvent = "phase:cmd";
constexpr const char* kEvtEvent = "phase:evt";

namespace cmd
{
constexpr const char* hello = "hello";
constexpr const char* setPatch = "setPatch";
constexpr const char* play = "play";
constexpr const char* stop = "stop";
constexpr const char* setOutputLevel = "setOutputLevel";
constexpr const char* setLookahead = "setLookahead";
constexpr const char* setTelemetry = "setTelemetry";
constexpr const char* getStats = "getStats";
constexpr const char* exportStart = "exportStart";
constexpr const char* exportCancel = "exportCancel";
constexpr const char* pluginScan = "plugin.scan";
constexpr const char* pluginList = "plugin.list";
constexpr const char* pluginLoad = "plugin.load";
constexpr const char* pluginUnload = "plugin.unload";
constexpr const char* pluginOpenEditor = "plugin.openEditor";
constexpr const char* pluginRoute = "plugin.route";
constexpr const char* hostSaveFile = "host.saveFile";
constexpr const char* hostReadExport = "host.readExport"; // {path} of a finished export -> base64 bytes (self-test)
constexpr const char* hostOpenFile = "host.openFile";
constexpr const char* hostAudioSettings = "host.audioSettings";
constexpr const char* audioGet = "audio.get"; // output device, rate and buffer: current choice and what is available
constexpr const char* audioSet = "audio.set"; // {driver?, device?, sampleRate?, bufferSize?} -> the new audio.get
constexpr const char* hostSelftestResult = "host.selftestResult";
} // namespace cmd

namespace evt
{
constexpr const char* ready = "ready";
constexpr const char* reply = "reply";
constexpr const char* frame = "frame";
constexpr const char* stats = "stats";
constexpr const char* patchAck = "patchAck";
constexpr const char* exportProgress = "exportProgress";
constexpr const char* log = "log";
} // namespace evt
} // namespace phase::protocol
