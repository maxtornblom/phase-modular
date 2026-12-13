// Resource provider for juce://juce.backend/ : the embedded web UI zip, a dist/ directory on disk,
// and the built-in bridge test pages under /__phase/.
#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

#include <map>
#include <memory>
#include <optional>

namespace phase
{
class WebUiResources
{
public:
    using Resource = juce::WebBrowserComponent::Resource;

    /** The zip embedded at build time (native/cmake/PhaseWebUI.cmake). */
    static std::unique_ptr<WebUiResources> embedded();
    /** Serve a directory (e.g. a Vite dist/) from disk: --webui-dir. */
    static std::unique_ptr<WebUiResources> fromDirectory (const juce::File& dir);

    /** Resource provider entry point. path is "/..." (JUCE passes the URL path, maybe with a query). */
    std::optional<Resource> serve (const juce::String& path) const;

    /** Extra in-memory pages, e.g. "/__phase/selftest.html". */
    void addPage (const juce::String& path, const juce::String& html);

    bool isStub() const noexcept { return stub; }
    juce::String describe() const;

    static juce::String mimeTypeFor (const juce::String& fileName);

private:
    WebUiResources() = default;
    static Resource makeResource (const void* data, size_t size, const juce::String& mime);

    std::unique_ptr<juce::ZipFile> zip;
    juce::File dir;
    bool stub = false;
    size_t zipEntries = 0;
    std::map<juce::String, juce::String> pages;
};
} // namespace phase
