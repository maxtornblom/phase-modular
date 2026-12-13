// The WebBrowserComponent hosting the React UI, wired to the Bridge and the resource provider.
#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

#include <functional>

namespace phase
{
class Bridge;
class WebUiResources;

class WebView final : public juce::WebBrowserComponent
{
public:
    struct Config
    {
        juce::String mode = "prod";              // prod | dev | dir | test (exposed to JS as __PHASE_NATIVE__.mode)
        std::optional<juce::String> devOrigin;   // e.g. http://localhost:5199 (navigation + resource allowlist)
        bool hideBackendFromUi = false;          // transitional --webaudio-ui (see Main.cpp)
        std::function<void (const juce::String& url)> onPageLoaded;
        std::function<void (const juce::String& line)> log;
    };

    WebView (Bridge&, const WebUiResources&, Config);

    /** Load the UI: dev URL if configured, else the resource provider root. */
    void loadUi (const juce::String& query = {}); // query: e.g. "?ephemeral"
    void loadPath (const juce::String& resourcePath); // e.g. "__phase/selftest.html"

    /** Emit a 'phase:evt' JSON string. juce mode: emitEventIfBrowserIsVisible (JUCE re-encodes the string
        twice and asks the child for an evaluation result). fast mode: one evaluateJavascript call that
        hands the same string to the same backend listeners, with a single JS-literal escape and no result
        round trip. Listeners see identical input in both modes. */
    enum class EmitMode { juce, fast };
    void emitEvt (const juce::String& json, EmitMode);

private:
    static Options makeOptions (Bridge&, const WebUiResources&, const Config&);
    bool pageAboutToLoad (const juce::String& newURL) override;
    void pageFinishedLoading (const juce::String& url) override;
    bool pageLoadHadNetworkError (const juce::String& error) override;
    bool isAllowedUrl (const juce::String& url) const;

    Bridge& bridge;
    Config config;
};
} // namespace phase
