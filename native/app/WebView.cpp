#include "WebView.h"

#include "Bridge.h"
#include "Protocol.h"
#include "WebUiResources.h"

namespace phase
{
WebView::Options WebView::makeOptions (Bridge& bridge, const WebUiResources& res, const Config& cfg)
{
    const auto nativeInfo = "window.__PHASE_NATIVE__ = Object.freeze({ protocol: " + juce::String (protocol::kProtocolVersion)
                            + ", mode: '" + cfg.mode + "', version: '" + juce::String (PHASE_VERSION_STRING) + "' });";

    // Transitional (--webaudio-ui): until NativeEngineClient (B2) exists, createEngineClient() throws when it sees
    // window.__JUCE__.backend. Stash the JUCE object so the app falls back to Web Audio; test scripts restore it.
    const juce::String hideBackend = cfg.hideBackendFromUi
        ? "if (window.__JUCE__) { Object.defineProperty(window, '__PHASE_HIDDEN_JUCE__', { value: window.__JUCE__, configurable: true });"
          " delete window.__JUCE__; }"
        : "";

#if JUCE_WINDOWS
    // WebView2 is the only Windows backend with the resource provider; keep its profile out of the install folder.
    const auto webView2 = Options::WinWebView2 {}.withUserDataFolder (
        juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("PHASE").getChildFile ("WebView2"));
    constexpr auto backend = Options::Backend::webview2;
#else
    constexpr auto backend = Options::Backend::defaultBackend;
#endif
    return Options {}
        .withBackend (backend)
#if JUCE_WINDOWS
        .withWinWebView2Options (webView2)
#endif
        .withNativeIntegrationEnabled()
        .withKeepPageLoadedWhenBrowserIsHidden()
        .withUserScript (nativeInfo + hideBackend)
        .withEventListener (protocol::kCmdEvent, [&bridge] (juce::var payload) { bridge.handleIncoming (payload); })
        .withResourceProvider ([&res] (const juce::String& path) { return res.serve (path); }, cfg.devOrigin);
}

WebView::WebView (Bridge& b, const WebUiResources& res, Config c)
    : juce::WebBrowserComponent (makeOptions (b, res, c)), bridge (b), config (std::move (c))
{
}

namespace
{
juce::String jsStringLiteral (const juce::String& s)
{
    // Works on UTF-8 bytes: JSON text only needs \ ' CR LF and U+2028/9 (E2 80 A8/A9) escaped for a JS literal.
    const char* p = s.toRawUTF8();
    const size_t n = s.getNumBytesAsUTF8();
    std::string out;
    out.reserve (n + 16);
    out.push_back ('\'');
    for (size_t i = 0; i < n; ++i)
    {
        const char c = p[i];
        switch (c)
        {
            case '\\': out += "\\\\"; break;
            case '\'': out += "\\'"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            default:
                if ((unsigned char) c == 0xE2 && i + 2 < n && (unsigned char) p[i + 1] == 0x80
                    && ((unsigned char) p[i + 2] == 0xA8 || (unsigned char) p[i + 2] == 0xA9))
                {
                    out += (unsigned char) p[i + 2] == 0xA8 ? "\\u2028" : "\\u2029";
                    i += 2;
                }
                else
                    out.push_back (c);
        }
    }
    out.push_back ('\'');
    return juce::String::fromUTF8 (out.data(), (int) out.size());
}
} // namespace

void WebView::emitEvt (const juce::String& json, EmitMode mode)
{
    if (mode == EmitMode::juce)
        return emitEventIfBrowserIsVisible (protocol::kEvtEvent, json);
    if (! isVisible())
        return;
    evaluateJavascript ("window.__JUCE__&&window.__JUCE__.backend.listeners.emitEvent('" + juce::String (protocol::kEvtEvent)
                        + "'," + jsStringLiteral (json) + ");");
}

void WebView::loadUi (const juce::String& query)
{
    if (config.devOrigin)
        goToURL (*config.devOrigin + "/" + query);
    else
        goToURL (getResourceProviderRoot() + query);
}

void WebView::loadPath (const juce::String& resourcePath) { goToURL (getResourceProviderRoot() + resourcePath); }

bool WebView::isAllowedUrl (const juce::String& url) const
{
    if (url.startsWith (getResourceProviderRoot()) || url.startsWith ("about:") || url.startsWith ("data:"))
        return true;
    return config.devOrigin && url.startsWith (*config.devOrigin);
}

bool WebView::pageAboutToLoad (const juce::String& url)
{
    if (! isAllowedUrl (url))
    {
        // External links open in the system browser, never inside the app.
        if (url.startsWith ("http://") || url.startsWith ("https://"))
            juce::URL (url).launchInDefaultBrowser();
        if (config.log)
            config.log ("webview: blocked navigation to " + url);
        return false;
    }
    if (config.log)
        config.log ("webview: loading " + url);
    bridge.pageWillLoad();
    return true;
}

void WebView::pageFinishedLoading (const juce::String& url)
{
    if (config.log)
        config.log ("webview: finished loading " + url);
    if (config.onPageLoaded)
        config.onPageLoaded (url);
}

bool WebView::pageLoadHadNetworkError (const juce::String& error)
{
    if (config.log)
        config.log ("webview: network error: " + error
                    + (config.devOrigin ? " (is `npm run dev:web` running on " + *config.devOrigin + "?)" : juce::String()));
    return true; // show the error page
}
} // namespace phase
