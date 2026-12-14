// PhaseNative entry point.
//
//   PhaseNative                               embedded web UI (zip of dist/ served at juce://juce.backend/)
//   PhaseNative --dev-url=http://localhost:5199   Vite dev server (`npm run dev:web`)
//   PhaseNative --webui-dir=/path/to/dist         serve a dist/ directory from disk
//   --bridge-selftest[=ui]    run the bridge selftest on a built-in page (or injected into the loaded UI); exit 0/1
//   --bridge-bench[=seconds]  60 fps synthetic frames (200 activity tuples + scope/spectrum); JS reports fps
//   --test-target=ui          run selftest/bench inside the real UI page instead of the built-in test page
//   --webaudio-ui             transitional: hide window.__JUCE__ from the app so it uses Web Audio (until B2 lands)
//   --emit=fast|juce          C++->JS event path (see WebView::emitEvt); default fast
//   --run-js=<file>           evaluate a JS file in the page after it loads (dev/debug hook)
//   --no-audio                don't open an audio device
//   --quit-after=<seconds>    quit automatically (screenshots, CI)
#include <juce_gui_extra/juce_gui_extra.h>
#include <phase/Engine.h>

#include "Bridge.h"
#include "EngineHost.h"
#include "HostServices.h"
#include "MainWindow.h"
#include "TestPages.h"
#include "WebUiResources.h"
#include "WebView.h"
#include "hosting/PluginHost.h"

#include <cstdlib>
#include <iostream>

namespace
{
// WebKitGTK inside JUCE's XEmbed child does not work on the Wayland GDK backend. This must happen
// before GTK is initialised in this process and in the forked WebKit child (which inherits the env).
#if JUCE_LINUX
const int gdkBackendInit = [] {
    ::setenv ("GDK_BACKEND", "x11", 1);
    return 0;
}();
#endif

void logLine (const juce::String& s)
{
    std::cout << "[phase] " << s << std::endl;
}

struct LaunchOptions
{
    enum class Test { none, selftest, bench };
    juce::String devUrl;
    juce::File webuiDir;
    Test test = Test::none;
    bool testOnUi = false;
    double benchSeconds = 5;
    bool noAudio = false;
    bool webAudioUi = false;
    juce::File runJs;
    phase::WebView::EmitMode emitMode = phase::WebView::EmitMode::fast;
    double quitAfter = 0;
    bool ephemeral = false; // --ephemeral: the UI neither reads nor writes localStorage (self-test)
    juce::String loadPlugin; // --load-plugin=<path>: scan + load a VST3 at startup
    juce::String route;      // --route=<module id or type>: send that module's notes to the plugin

    static LaunchOptions parse (const juce::StringArray& args)
    {
        LaunchOptions o;
        for (const auto& a : args)
        {
            const auto value = a.fromFirstOccurrenceOf ("=", false, false);
            if (a.startsWith ("--dev-url="))
                o.devUrl = value.trimCharactersAtEnd ("/");
            else if (a.startsWith ("--webui-dir="))
                o.webuiDir = juce::File::getCurrentWorkingDirectory().getChildFile (value);
            else if (a == "--bridge-selftest" || a.startsWith ("--bridge-selftest="))
            {
                o.test = Test::selftest;
                o.testOnUi = o.testOnUi || value == "ui";
            }
            else if (a == "--bridge-bench" || a.startsWith ("--bridge-bench="))
            {
                o.test = Test::bench;
                if (value.isNotEmpty())
                    o.benchSeconds = juce::jlimit (1.0, 600.0, value.getDoubleValue());
            }
            else if (a == "--test-target=ui")
                o.testOnUi = true;
            else if (a.startsWith ("--emit="))
                o.emitMode = value == "juce" ? phase::WebView::EmitMode::juce : phase::WebView::EmitMode::fast;
            else if (a.startsWith ("--run-js="))
                o.runJs = juce::File::getCurrentWorkingDirectory().getChildFile (value);
            else if (a == "--webaudio-ui")
                o.webAudioUi = true;
            else if (a == "--no-audio")
                o.noAudio = true;
            else if (a == "--ephemeral")
                o.ephemeral = true;
            else if (a.startsWith ("--load-plugin="))
                o.loadPlugin = value;
            else if (a.startsWith ("--route="))
                o.route = value;
            else if (a.startsWith ("--quit-after="))
                o.quitAfter = value.getDoubleValue();
        }
        return o;
    }
};

juce::String devOrigin (const juce::String& url)
{
    // scheme://host[:port]
    const auto scheme = url.upToFirstOccurrenceOf ("://", true, false);
    const auto rest = url.fromFirstOccurrenceOf ("://", false, false).upToFirstOccurrenceOf ("/", false, false);
    return scheme + rest;
}
} // namespace

class PhaseNativeApp final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return JUCE_APPLICATION_NAME_STRING; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override { return true; }

    void initialise (const juce::String&) override
    {
        launch = LaunchOptions::parse (getCommandLineParameterArray());

        engine = std::make_unique<phase::Engine>();
        pluginHost = std::make_unique<phase::hosting::PluginHost>();
        engineHost = std::make_unique<phase::EngineHost> (*engine, *pluginHost);
        hostServices = std::make_unique<phase::HostServices> (*engineHost);

        phase::Bridge::Options bo;
        bo.bench = launch.test == LaunchOptions::Test::bench;
        bo.log = logLine;
        bo.onSelftestResult = [this] (const juce::var& r) { handleTestResult (r); };
        bridge = std::make_unique<phase::Bridge> (*engine, *engineHost, *hostServices, *pluginHost, bo);

        {
            juce::StringArray types;
            for (auto* t : engineHost->deviceManager().getAvailableDeviceTypes())
                types.add (t->getTypeName());
            logLine ("audio: available device types: " + types.joinIntoString (", "));
        }
        if (launch.noAudio)
            logLine ("audio: disabled (--no-audio)");
        else if (const auto err = engineHost->openDefaultDevice(); err.isNotEmpty())
            logLine ("audio: no device (" + err + ") - continuing without audio");
        else if (auto* dev = engineHost->deviceManager().getCurrentAudioDevice())
            logLine ("audio: " + dev->getTypeName() + " / " + dev->getName() + " @ " + juce::String (dev->getCurrentSampleRate())
                     + " Hz, block " + juce::String (dev->getCurrentBufferSizeSamples()));

        resources = launch.webuiDir != juce::File() ? phase::WebUiResources::fromDirectory (launch.webuiDir)
                                                     : phase::WebUiResources::embedded();
        resources->addPage ("/__phase/selftest.html", phase::testpages::pageFor ("PHASE bridge selftest", phase::testpages::selftestScript (false)));
        resources->addPage ("/__phase/bench.html", phase::testpages::pageFor ("PHASE bridge bench", phase::testpages::benchScript (launch.benchSeconds)));

        phase::WebView::Config wc;
        wc.log = logLine;
        if (launch.devUrl.isNotEmpty())
        {
            wc.devOrigin = devOrigin (launch.devUrl);
            wc.mode = "dev";
        }
        else
            wc.mode = launch.webuiDir != juce::File() ? "dir" : "prod";
        wc.hideBackendFromUi = launch.webAudioUi;
        wc.onPageLoaded = [this] (const juce::String& url) { pageLoaded (url); };

        auto view = std::make_unique<phase::WebView> (*bridge, *resources, wc);
        webView = view.get();
        window = std::make_unique<phase::MainWindow> ("PHASE Native", std::move (view));
        bridge->setSink ({ [wv = webView, mode = launch.emitMode] (const juce::String& json) { wv->emitEvt (json, mode); },
                           [wv = webView] { return wv->isVisible(); } });
        logLine (juce::String ("bridge: emit mode ") + (launch.emitMode == phase::WebView::EmitMode::fast ? "fast" : "juce"));

        logLine ("web ui: " + (launch.devUrl.isNotEmpty() ? "dev server " + launch.devUrl : resources->describe()));
        if (resources->isStub() && launch.devUrl.isEmpty() && launch.webuiDir == juce::File())
            logLine ("web ui: WARNING - no dist/ was embedded at build time; showing stub page");

        if (launch.test != LaunchOptions::Test::none && ! launch.testOnUi)
            webView->loadPath (launch.test == LaunchOptions::Test::bench ? "__phase/bench.html" : "__phase/selftest.html");
        else
            webView->loadUi (launch.ephemeral ? "?ephemeral" : "");

        if (launch.test != LaunchOptions::Test::none)
        {
            const int timeoutMs = (int) (launch.test == LaunchOptions::Test::bench ? launch.benchSeconds * 1000 + 30000 : 90000);
            juce::Timer::callAfterDelay (timeoutMs, [this] {
                if (! testDone)
                {
                    logLine ("TEST TIMEOUT: no result from the page");
                    setApplicationReturnValue (2);
                    quit();
                }
            });
        }
        if (launch.loadPlugin.isNotEmpty())
        {
            const auto found = pluginHost->scan (juce::StringArray (launch.loadPlugin));
            juce::String error;
            if (found.isEmpty())
                logLine ("plugin: nothing found at " + launch.loadPlugin);
            else if (! pluginHost->load (found[0].createIdentifierString(), error))
                logLine ("plugin: load failed: " + error);
            else
                logLine ("plugin: loaded " + found[0].name);
        }
        if (launch.route.isNotEmpty())
            resolveRoute (40);
        if (launch.quitAfter > 0)
            juce::Timer::callAfterDelay ((int) (launch.quitAfter * 1000), [] { quit(); });
    }

    void shutdown() override
    {
        window.reset(); // destroys the WebView first
        bridge.reset();
        hostServices.reset();
        engineHost.reset();
        pluginHost.reset();
        engine.reset();
    }

    void systemRequestedQuit() override { quit(); }

private:
    /** --route: the UI sets the patch some time after startup; retry until a module id (exact, or "<type>-...") matches. */
    void resolveRoute (int attemptsLeft)
    {
        std::string id;
        for (uint32_t h = 2; engine->handleToId (h, id); ++h)
            if (id == launch.route.toStdString() || juce::String (id).startsWith (launch.route + "-"))
            {
                engineHost->setRoutedHandle (h);
                logLine ("plugin: routing notes from " + juce::String (id));
                return;
            }
        if (attemptsLeft > 0)
            juce::Timer::callAfterDelay (500, [this, attemptsLeft] { resolveRoute (attemptsLeft - 1); });
        else
            logLine ("plugin: --route=" + launch.route + " matched no module");
    }

    void pageLoaded (const juce::String& url)
    {
        if (launch.runJs != juce::File() && ! url.startsWith ("about:") && ! ranJs)
        {
            ranJs = true;
            const auto js = launch.runJs.loadFileAsString();
            juce::Timer::callAfterDelay (1500, [this, js] {
                logLine ("run-js: evaluating " + launch.runJs.getFullPathName());
                webView->evaluateJavascript (js, [] (juce::WebBrowserComponent::EvaluationResult r) {
                    if (auto* e = r.getError())
                        logLine ("run-js: error: " + e->message);
                    else if (auto* v = r.getResult())
                        logLine ("run-js: result: " + juce::JSON::toString (*v, true));
                });
            });
        }
        if (launch.test == LaunchOptions::Test::none || ! launch.testOnUi || injected)
            return;
        if (url.startsWith ("data:") || url.startsWith ("about:"))
            return;
        injected = true;
        // Give React a moment to mount before checking #root.
        juce::Timer::callAfterDelay (1500, [this] {
            const auto script = launch.test == LaunchOptions::Test::bench ? phase::testpages::benchScript (launch.benchSeconds)
                                                                          : phase::testpages::selftestScript (true);
            logLine ("test: injecting " + juce::String (launch.test == LaunchOptions::Test::bench ? "bench" : "selftest")
                     + " script into the UI page");
            webView->evaluateJavascript (script, [] (juce::WebBrowserComponent::EvaluationResult r) {
                if (auto* e = r.getError())
                    logLine ("test: script evaluation error: " + e->message);
            });
        });
    }

    void handleTestResult (const juce::var& r)
    {
        if (testDone)
            return;
        testDone = true;
        // Bridge selftest reports {pass, results[{pass}]}; the app's own selftest (src/selftest.ts) {results[{ok}]}.
        auto passed = [] (const juce::var& v) { return (bool) v.getProperty ("pass", v.getProperty ("ok", false)); };
        bool pass = passed (r);
        if (! r.hasProperty ("pass"))
        {
            pass = r.getProperty ("results", juce::var()).getArray() != nullptr;
            if (pass)
                for (const auto& c : *r.getProperty ("results", juce::var()).getArray())
                    pass = pass && passed (c);
        }
        if (auto* results = r.getProperty ("results", juce::var()).getArray())
            for (const auto& c : *results)
                logLine (juce::String (passed (c) ? "PASS " : "FAIL ") + c.getProperty ("name", "").toString()
                         + (c.getProperty ("detail", "").toString().isNotEmpty() ? "  :: " + c.getProperty ("detail", "").toString() : juce::String()));

        auto summary = r.clone();
        if (auto* o = summary.getDynamicObject())
        {
            o->removeProperty ("results");
            if (launch.test == LaunchOptions::Test::bench)
            {
                const auto& c = bridge->counters();
                o->setProperty ("nativeFramesSent", (juce::int64) c.frames);
                o->setProperty ("nativeAvgFrameBytes", c.frames ? (juce::int64) (c.frameBytes / c.frames) : 0);
                o->setProperty ("nativeEncodeMsAvg", c.frames ? c.frameEncodeMs / (double) c.frames : 0.0);
                o->setProperty ("nativeEmitMsAvg", c.frames ? c.frameEmitMs / (double) c.frames : 0.0);
                o->setProperty ("nativeFramesDropped", (juce::int64) c.framesDropped);
            }
        }
        logLine ("RESULT " + juce::JSON::toString (summary, true));
        logLine (pass ? "TEST PASSED" : "TEST FAILED");
        setApplicationReturnValue (pass ? 0 : 1);
        juce::Timer::callAfterDelay (300, [] { quit(); });
    }

    LaunchOptions launch;
    std::unique_ptr<phase::Engine> engine;
    std::unique_ptr<phase::hosting::PluginHost> pluginHost;
    std::unique_ptr<phase::EngineHost> engineHost;
    std::unique_ptr<phase::HostServices> hostServices;
    std::unique_ptr<phase::Bridge> bridge;
    std::unique_ptr<phase::WebUiResources> resources;
    std::unique_ptr<phase::MainWindow> window;
    phase::WebView* webView = nullptr;
    bool injected = false, testDone = false, ranJs = false;
};

START_JUCE_APPLICATION (PhaseNativeApp)
